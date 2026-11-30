// tssm_ps2sndtest: the PlayStation 2 sound data (iSndPS2.h) over every package
// of a PS2 disc, without the game.
//
//     tssm_ps2sndtest <PS2 files> [<Xbox files>] [options]
//
//       --fuzz N      N damaged copies of each sound table and effect (default 4)
//       --seed S      the damage's random seed
//       --pkg TEXT    only packages whose path contains TEXT
//       --show N      list up to N examples of each kind of finding (8)
//       --dump DIR    write each cutscene track and music stream, decoded, as
//                     DIR/<id>.wav
//
// Every SNDI asset is read with iSndPS2ReadTable and every sound decoded as
// iSnd.cpp plays it: an effect's shape from its flags (iSndPS2Layout), then
// iSndPS2DecodeSound; a stream a read at a time with the history carried
// (iPumpStream's reads), checked against one whole decode; a cutscene track
// from its cutscene's SOUND records on their 64-byte boundary
// (iSndXboxCsnAudioAligned, which iCSSoundPull calls), with the history
// carried from chunk to chunk. Tables and samples are read from copies that
// end where an inaccessible page begins, so a read past them stops the test
// where it happens.
//
// With an Xbox folder each sound is compared with the Xbox sound of the same
// id in the package of the same path: its length, its loop flag against the
// PS2's loop rules, how well the loudness over time (10 ms windows) agrees,
// and the level. A PS2 music stream whose Xbox twin is stereo is compared
// with the Xbox's left, right and mixed channels sample by sample, which
// tells a mono mix from one channel. A cutscene track is compared with the
// Xbox cutscene of the same name's left track.
//
// The mix law (iSndPS2Mix) is checked against the PS2's numbers: centre,
// sides, front and back, the fade, mono, the flags and the clamp.
//
// Damaged data: a set of hand-made bad tables and frames always, and with
// --fuzz each table damaged in its header and entries and cut short, and each
// effect's frames damaged and cut short; nothing may be read outside them.
//
// Exit code 0 when every table reads, every sound and track decodes, the
// stream reads agree with the whole decode, and no damaged copy was read
// outside its bytes.

#include "iGCPackage.h"
#include "iModPackage.h"
#include "iSndPS2.h"
#include "iSndXbox.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/mman.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace
{
    U32 RdLE(const U8* p)
    {
        return (U32)p[0] | ((U32)p[1] << 8) | ((U32)p[2] << 16) | ((U32)p[3] << 24);
    }

    void WrLE(U8* p, U32 v)
    {
        p[0] = (U8)v;
        p[1] = (U8)(v >> 8);
        p[2] = (U8)(v >> 16);
        p[3] = (U8)(v >> 24);
    }

    const U32 kSNDI = 0x534E4449;
    const U32 kSND = 0x534E4420;
    const U32 kSNDS = 0x534E4453;
    const U32 kCSSS = 0x43535353;
    const U32 kCSN = 0x43534E20;

    // iSnd.cpp's stream read: as many frames as its read buffer holds.
    const U32 kStreamReadFrames = 128 * 36 * 8 / ISNDPS2_FRAME_BYTES;

    S32 sShow = 8;
    S32 sFailures;

    void Fail(const char* fmt, ...)
    {
        sFailures++;
        va_list ap;
        va_start(ap, fmt);
        fprintf(stdout, "FAIL: ");
        vfprintf(stdout, fmt, ap);
        fprintf(stdout, "\n");
        va_end(ap);
    }

    // A buffer whose end is an inaccessible page.
    struct Guarded
    {
        U8* base = NULL;
        size_t cap = 0;
        size_t page = 4096;

        bool Reserve(size_t want)
        {
            if (want <= cap)
            {
                return true;
            }
            Free();
#ifdef _WIN32
            SYSTEM_INFO si;
            GetSystemInfo(&si);
            page = si.dwPageSize;
#else
            page = (size_t)sysconf(_SC_PAGESIZE);
#endif
            size_t c = (want + page - 1) / page * page;
#ifdef _WIN32
            U8* p = (U8*)VirtualAlloc(NULL, c + page, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
            if (p == NULL)
            {
                return false;
            }
            DWORD old;
            VirtualProtect(p + c, page, PAGE_NOACCESS, &old);
#else
            U8* p = (U8*)mmap(NULL, c + page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS,
                              -1, 0);
            if (p == (U8*)MAP_FAILED)
            {
                return false;
            }
            mprotect(p + c, page, PROT_NONE);
#endif
            base = p;
            cap = c;
            return true;
        }

        void Free()
        {
            if (base != NULL)
            {
#ifdef _WIN32
                VirtualFree(base, 0, MEM_RELEASE);
#else
                munmap(base, cap + page);
#endif
            }
            base = NULL;
            cap = 0;
        }

        // `n` bytes placed against the guard page.
        U8* Place(const U8* src, U32 n)
        {
            if (!Reserve(n != 0 ? n : 1))
            {
                fprintf(stderr, "ps2sndtest: out of memory for %u bytes\n", n);
                exit(2);
            }
            U8* dst = base + cap - n;
            if (n != 0)
            {
                memcpy(dst, src, n);
            }
            return dst;
        }
    };

    Guarded sTableBuf, sSoundBuf;

    struct Package
    {
        std::vector<U8> bytes;
        iModPkgToc toc;
        std::map<U32, S32> byId;
    };

    bool LoadPackage(const fs::path& path, Package* pkg)
    {
        FILE* fp = fopen(path.string().c_str(), "rb");
        if (fp == NULL)
        {
            return false;
        }
        bool ok = iModPkgReadToc(fp, NULL, &pkg->toc);
        fseek(fp, 0, SEEK_END);
        long len = ftell(fp);
        fseek(fp, 0, SEEK_SET);
        ok = ok && len > 0;
        if (ok)
        {
            pkg->bytes.resize((size_t)len);
            ok = fread(pkg->bytes.data(), 1, (size_t)len, fp) == (size_t)len;
        }
        fclose(fp);
        for (size_t i = 0; ok && i < pkg->toc.assets.size(); i++)
        {
            pkg->byId[pkg->toc.assets[i].id] = (S32)i;
        }
        return ok;
    }

    const iModPkgTocAsset* Find(const Package& pkg, U32 id, U32 type)
    {
        auto it = pkg.byId.find(id);
        if (it == pkg.byId.end())
        {
            return NULL;
        }
        const iModPkgTocAsset& a = pkg.toc.assets[(size_t)it->second];
        return (type == 0 || a.type == type) ? &a : NULL;
    }

    const U8* Bytes(const Package& pkg, const iModPkgTocAsset& a)
    {
        if (a.off > pkg.bytes.size() || a.size > pkg.bytes.size() - a.off)
        {
            return NULL;
        }
        return pkg.bytes.data() + a.off;
    }

    // The name as the game's packer keeps it (31 characters), which is what
    // xSTAssetName gives the loop rule.
    std::string GameName(const Package& pkg, U32 id)
    {
        const iModPkgTocAsset* a = Find(pkg, id, 0);
        return a != NULL ? a->name.substr(0, 31) : std::string();
    }

    std::map<std::string, fs::path> FindPackages(const fs::path& root)
    {
        std::map<std::string, fs::path> out;
        std::error_code ec;
        for (fs::recursive_directory_iterator it(root, ec), end; it != end; it.increment(ec))
        {
            if (ec || !it->is_regular_file())
            {
                continue;
            }
            std::string ext = it->path().extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
            if (ext != ".hip" && ext != ".hop")
            {
                continue;
            }
            std::string rel = fs::relative(it->path(), root).generic_string();
            std::transform(rel.begin(), rel.end(), rel.begin(), ::tolower);
            out[rel] = it->path();
        }
        return out;
    }

    // --- signals ------------------------------------------------------------------------

    // Loudness in 10 ms windows, of the channels mixed.
    std::vector<F32> Envelope(const S16* pcm, U32 frames, U32 channels, U32 rate)
    {
        std::vector<F32> env;
        const U32 win = rate / 100 != 0 ? rate / 100 : 1;
        for (U32 start = 0; start + win <= frames; start += win)
        {
            double sum = 0.0;
            for (U32 i = start; i < start + win; i++)
            {
                double m = 0.0;
                for (U32 c = 0; c < channels; c++)
                {
                    m += pcm[(size_t)i * channels + c];
                }
                m /= channels;
                sum += m * m;
            }
            env.push_back((F32)sqrt(sum / win));
        }
        return env;
    }

    double Pearson(const F32* a, const F32* b, size_t n)
    {
        if (n < 4)
        {
            return 0.0;
        }
        double ma = 0.0, mb = 0.0;
        for (size_t i = 0; i < n; i++)
        {
            ma += a[i];
            mb += b[i];
        }
        ma /= n;
        mb /= n;
        double sab = 0.0, sa = 0.0, sb = 0.0;
        for (size_t i = 0; i < n; i++)
        {
            sab += (a[i] - ma) * (b[i] - mb);
            sa += (a[i] - ma) * (a[i] - ma);
            sb += (b[i] - mb) * (b[i] - mb);
        }
        if (sa <= 0.0 || sb <= 0.0)
        {
            return (sa <= 0.0 && sb <= 0.0) ? 1.0 : 0.0;
        }
        return sab / sqrt(sa * sb);
    }

    // The best agreement of two envelopes with one up to 100 ms ahead or behind.
    double EnvelopeMatch(const std::vector<F32>& a, const std::vector<F32>& b, S32* lag)
    {
        double best = -2.0;
        *lag = 0;
        for (S32 l = -10; l <= 10; l++)
        {
            size_t ia = l > 0 ? (size_t)l : 0;
            size_t ib = l < 0 ? (size_t)-l : 0;
            if (ia >= a.size() || ib >= b.size())
            {
                continue;
            }
            size_t n = std::min(a.size() - ia, b.size() - ib);
            double r = Pearson(a.data() + ia, b.data() + ib, n);
            if (r > best)
            {
                best = r;
                *lag = l;
            }
        }
        return best;
    }

    double RmsDb(const S16* pcm, size_t n)
    {
        double sum = 0.0;
        for (size_t i = 0; i < n; i++)
        {
            sum += (double)pcm[i] * pcm[i];
        }
        double rms = n != 0 ? sqrt(sum / n) : 0.0;
        return rms > 0.5 ? 20.0 * log10(rms / 32768.0) : -120.0;
    }

    // The best sample-by-sample correlation of `a` with `b` (both at one rate),
    // over `len` samples from `at` in a, with b up to `maxLag` either way.
    double SampleMatch(const std::vector<F32>& a, const std::vector<F32>& b, size_t at, size_t len,
                       S32 maxLag, S32* lagOut)
    {
        double best = -2.0;
        *lagOut = 0;
        if (at + len > a.size())
        {
            return best;
        }
        for (S32 l = -maxLag; l <= maxLag; l++)
        {
            S64 from = (S64)at + l;
            if (from < 0 || (size_t)from + len > b.size())
            {
                continue;
            }
            double r = Pearson(a.data() + at, b.data() + (size_t)from, len);
            if (r > best)
            {
                best = r;
                *lagOut = l;
            }
        }
        return best;
    }

    double Median(std::vector<double> v)
    {
        if (v.empty())
        {
            return 0.0;
        }
        std::sort(v.begin(), v.end());
        return v[v.size() / 2];
    }

    // --- the Xbox side ------------------------------------------------------------------

    struct XboxSound
    {
        std::vector<S16> pcm;
        U32 channels = 0;
        U32 rate = 0;
        bool loop = false;
    };

    bool XboxDecode(const Package& x, const iSndXboxEntry& e, XboxSound* out)
    {
        const iModPkgTocAsset* a = Find(x, e.assetID, 0);
        if (a == NULL || (a->type != kSND && a->type != kSNDS))
        {
            return false;
        }
        const U8* p = Bytes(x, *a);
        if (p == NULL)
        {
            return false;
        }
        U32 n = 0;
        void* pcm = iSndXboxDecode(p, a->size, e.format_tag, e.channels, e.block_align,
                                   e.bits_per_sample, &n);
        if (pcm == NULL)
        {
            return false;
        }
        out->channels = e.channels != 0 ? e.channels : 1;
        out->rate = e.samples_per_sec;
        out->loop = e.loop_flag != 0;
        out->pcm.assign((const S16*)pcm, (const S16*)pcm + n / 2);
        free(pcm);
        return true;
    }

    // --- cutscenes ----------------------------------------------------------------------

    struct Chunk
    {
        U32 off;
        U32 size;
    };

    // The time chunks of a cutscene asset, as iCutscene.cpp reads them (the
    // GameCube test's walk, in little-endian).
    bool CsnChunks(const U8* p, U32 size, std::vector<Chunk>* out, U32* left)
    {
        const U32 kInfo = 0x830;
        if (size < kInfo)
        {
            return false;
        }
        const U32 nd = RdLE(p + 0x8);
        const U32 nt = RdLE(p + 0xC);
        const U32 header = RdLE(p + 0x1C);
        if (nd > 4096 || nt > 4096 || (U64)kInfo + nd * 16ull + (nt + 1) * 4ull > size)
        {
            return false;
        }
        *left = RdLE(p + 0x30); // AudioTracks[0] (US).uLeftSoundId
        U64 pos = (header + 2047ull) / 2048 * 2048;
        for (U32 i = 0; i < nd; i++)
        {
            U32 len = RdLE(p + kInfo + i * 16 + 8);
            if (len != 0)
            {
                pos += (len + 2047ull) / 2048 * 2048;
            }
        }
        const U32 offs = kInfo + nd * 16;
        for (U32 i = 0; i < nt; i++)
        {
            U32 from = RdLE(p + offs + i * 4);
            U32 to = RdLE(p + offs + i * 4 + 4);
            if (to < from || pos + (to - from) > size)
            {
                return false;
            }
            out->push_back({ (U32)pos, to - from });
            pos += to - from;
        }
        return true;
    }

    // --- the run --------------------------------------------------------------------------

    struct Totals
    {
        S32 tables = 0, tablesFailed = 0, skipped = 0;
        S32 effects = 0, effectsDecoded = 0, effectLoops = 0, effectNoData = 0;
        S32 streams = 0, streamsDecoded = 0, streamLoops = 0, streamReadMismatch = 0;
        S32 csss = 0;
        U64 adpcmBytes = 0;
        S32 paired = 0, noTwin = 0;
        S32 env95 = 0, env90 = 0, env80 = 0, envLow = 0;
        S32 lenClose = 0, lenFar = 0;
        S32 loopAgree = 0, loopDisagree = 0;
        S32 nameRuleAgree = 0, nameRuleDisagree = 0;
        S32 loopSeams = 0, loopSeamJumps = 0, loopSeamZeroJumps = 0, loopNotSteady = 0;
        std::vector<double> dbEffect, dbStream, dbMusic;
        S32 music = 0, musicMix = 0, musicLeft = 0, musicRight = 0;
        S32 tracks = 0, tracksDecoded = 0, tracksPaired = 0, trackEnv90 = 0;
        S32 seams = 0, seamJumps = 0, align32Longer = 0;
        S32 fuzzCopies = 0, fuzzRefused = 0, fuzzBad = 0, frameFuzz = 0;
        S32 handmade = 0;
        std::map<std::string, S32> rates;
    };

    Totals T;
    std::vector<std::string> sLowEnv, sFarLen, sLoopNotes, sMusicNotes, sTrackNotes;

    void Note(std::vector<std::string>& v, const char* fmt, ...)
    {
        char b[600];
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(b, sizeof(b), fmt, ap);
        va_end(ap);
        v.push_back(b);
    }

    U32 sSeed = 12345;
    U32 Rand()
    {
        sSeed = sSeed * 1103515245u + 12345u;
        return sSeed >> 8;
    }

    std::string sDumpDir;

    void WriteWav(U32 id, const std::vector<S16>& pcm, U32 rate)
    {
        if (sDumpDir.empty() || pcm.empty())
        {
            return;
        }
        char path[1024];
        snprintf(path, sizeof(path), "%s/%08x.wav", sDumpDir.c_str(), id);
        iSndXboxWriteWav(path, pcm.data(), (U32)pcm.size(), 1, rate);
    }

    // An effect as iSnd.cpp plays it: the shape from its flags, then the decode,
    // both from a copy against the guard page.
    bool PlayEffect(const U8* asset, U32 assetSize, iSndPS2Sound* s, std::vector<S16>* out)
    {
        U32 n = std::min(s->bytes, assetSize - assetSize % ISNDPS2_FRAME_BYTES);
        const U8* body = sSoundBuf.Place(asset, n);
        iSndPS2Shape shape;
        iSndPS2Layout(body, n, &shape);
        s->samples = shape.samples;
        s->loopStart = shape.loops ? shape.loopStart : 0;
        s->flags = (U8)((s->flags & ~0x1) | (shape.loops ? 0x1 : 0));
        U32 got = 0;
        S16* pcm = (S16*)iSndPS2DecodeSound(s, body, n, &got);
        if (pcm == NULL)
        {
            return false;
        }
        out->assign(pcm, pcm + got / 2);
        free(pcm);
        return true;
    }

    // A stream as iPumpStream feeds it: reads of whole frames, the history
    // carried. `whole` gets one decode of all of it, for comparison.
    void PlayStream(const U8* data, U32 bytes, U32 samples, std::vector<S16>* out,
                    std::vector<S16>* whole)
    {
        const U8* body = sSoundBuf.Place(data, bytes);
        const U32 frames = bytes / ISNDPS2_FRAME_BYTES;
        out->assign((size_t)frames * ISNDPS2_FRAME_SAMPLES, 0);
        whole->assign((size_t)frames * ISNDPS2_FRAME_SAMPLES, 0);
        iSndPS2State st = { 0, 0 };
        for (U32 f = 0; f < frames; f += kStreamReadFrames)
        {
            U32 n = std::min(kStreamReadFrames, frames - f);
            iSndPS2Decode(body + (size_t)f * ISNDPS2_FRAME_BYTES, n, &st,
                          out->data() + (size_t)f * ISNDPS2_FRAME_SAMPLES);
        }
        iSndPS2State w = { 0, 0 };
        iSndPS2Decode(body, frames, &w, whole->data());
        out->resize(std::min<size_t>(out->size(), samples));
        whole->resize(std::min<size_t>(whole->size(), samples));
    }

    // Every sound a damaged table describes is a plain value; the reader must
    // only not have read outside, which the guard page enforces.
    void FuzzTable(const U8* asset, U32 size, S32 copies, const std::string& label)
    {
        std::vector<U32> cuts = { 0, 1, 7, 8, 9, 12, size / 2, size - 1, size };
        for (U32 i = 0; 8 + 0x30 * i <= size && i < 4; i++)
        {
            cuts.push_back(8 + 0x30 * i + 4);
        }
        for (U32 cut : cuts)
        {
            if (cut > size)
            {
                continue;
            }
            const U8* c = sTableBuf.Place(asset, cut);
            iSndPS2Table t;
            char why[256];
            T.fuzzCopies++;
            if (iSndPS2ReadTable(c, cut, &t, why, sizeof(why)))
            {
                if (cut != size)
                {
                    T.fuzzBad++;
                    Fail("%s cut to %u bytes: read as a table", label.c_str(), cut);
                }
                iSndPS2FreeTable(&t);
            }
            else
            {
                T.fuzzRefused++;
            }
        }

        U8* copy = sTableBuf.Place(asset, size);
        for (S32 k = 0; k < copies; k++)
        {
            std::vector<std::pair<U32, U8> > saved;
            S32 hits = 1 + (S32)(Rand() % 4);
            for (S32 h = 0; h < hits; h++)
            {
                // The header, or a field of an entry.
                U32 at = (Rand() % 3 == 0 || size <= 8) ? Rand() % std::min<U32>(size, 8) :
                                                          8 + Rand() % (size - 8);
                U32 kind = Rand() % 3;
                U32 v = kind == 0 ? 0xFFFFFFFF : (kind == 1 ? 0 : Rand());
                for (U32 w = 0; w < 4 && at + w < size; w++)
                {
                    saved.push_back({ at + w, copy[at + w] });
                    copy[at + w] = (U8)(v >> (8 * w));
                }
            }
            iSndPS2Table t;
            char why[256];
            T.fuzzCopies++;
            if (iSndPS2ReadTable(copy, size, &t, why, sizeof(why)))
            {
                for (U32 i = 0; i < t.numSounds; i++)
                {
                    const iSndPS2Sound& s = t.sounds[i];
                    if (s.bytes % ISNDPS2_FRAME_BYTES != 0 ||
                        (s.bytes != 0 && (s.rate < 1000 || s.rate > 192000)))
                    {
                        T.fuzzBad++;
                        Fail("%s damaged copy %d: sound %u passed with %u bytes at %u Hz",
                             label.c_str(), k, i, s.bytes, s.rate);
                    }
                }
                iSndPS2FreeTable(&t);
            }
            else
            {
                T.fuzzRefused++;
            }
            for (size_t i = saved.size(); i-- > 0;)
            {
                copy[saved[i].first] = saved[i].second;
            }
        }
    }

    // An effect's frames damaged (headers and flags) and cut short; the shape
    // and decode must stay inside the copy.
    void FuzzEffect(const U8* data, U32 bytes, S32 copies)
    {
        if (bytes < ISNDPS2_FRAME_BYTES)
        {
            return;
        }
        std::vector<U8> copy(data, data + bytes);
        for (S32 k = 0; k < copies; k++)
        {
            for (S32 h = 0; h < 6; h++)
            {
                U32 f = Rand() % (bytes / ISNDPS2_FRAME_BYTES);
                copy[(size_t)f * ISNDPS2_FRAME_BYTES + (Rand() & 1)] = (U8)Rand();
            }
            U32 cut = bytes - (Rand() % (bytes / 2 + 1));
            const U8* c = sSoundBuf.Place(copy.data(), cut);
            iSndPS2Shape shape;
            iSndPS2Layout(c, cut, &shape);
            iSndPS2Sound s;
            memset(&s, 0, sizeof(s));
            s.rate = 22050;
            s.bytes = cut - cut % ISNDPS2_FRAME_BYTES;
            s.samples = shape.samples;
            s.loopStart = shape.loopStart;
            s.flags = shape.loops ? 0x1 : 0;
            U32 got = 0;
            void* pcm = iSndPS2DecodeSound(&s, c, cut, &got);
            const U32 want = shape.samples + (shape.loops ? shape.samples - shape.loopStart : 0);
            if (shape.samples > s.bytes / ISNDPS2_FRAME_BYTES * ISNDPS2_FRAME_SAMPLES ||
                (shape.loops && shape.loopStart >= shape.samples) ||
                (pcm != NULL && got != want * 2))
            {
                T.fuzzBad++;
                Fail(
                    "a damaged effect's shape is outside its bytes (%u samples, loop %u, %u bytes)",
                    shape.samples, shape.loopStart, cut);
            }
            free(pcm);
            T.frameFuzz++;
        }
    }

    // Hand-made damage, the same every run.
    void HandMade()
    {
        auto expectRefused = [](const std::vector<U8>& b, const char* what) {
            const U8* c = sTableBuf.Place(b.data(), (U32)b.size());
            iSndPS2Table t;
            char why[256];
            T.handmade++;
            if (iSndPS2ReadTable(c, (U32)b.size(), &t, why, sizeof(why)))
            {
                Fail("hand-made table (%s) was read", what);
                iSndPS2FreeTable(&t);
            }
        };
        auto entry = [](std::vector<U8>& b, U32 i, U32 id, U32 bytes, U32 rate, U32 isz, U32 icnt) {
            U8* e = &b[8 + 0x30 * i];
            memcpy(e, "VAGp", 4);
            WrLE(e + 4, 0x20);
            WrLE(e + 8, id);
            WrLE(e + 12, bytes);
            WrLE(e + 16, rate);
            WrLE(e + 20, isz);
            WrLE(e + 24, icnt);
        };

        std::vector<U8> b(8 + 0x30 * 3, 0);
        WrLE(&b[0], 2);
        WrLE(&b[4], 1);
        entry(b, 0, 0x11, 0x105, 22050, 0, 0);
        entry(b, 1, 0x12, 0x100, 0, 0, 0); // no rate
        entry(b, 2, 0x13, 0x800, 44100, 0x800, 2); // interleaved
        {
            const U8* c = sTableBuf.Place(b.data(), (U32)b.size());
            iSndPS2Table t;
            char why[256];
            T.handmade++;
            if (!iSndPS2ReadTable(c, (U32)b.size(), &t, why, sizeof(why)) || t.numSkipped != 2 ||
                t.sounds[0].bytes != 0x100 || t.sounds[1].bytes != 0 || t.sounds[2].bytes != 0 ||
                t.sounds[2].flags != 0x2)
            {
                Fail("hand-made table with two bad sounds: not read as expected");
            }
            iSndPS2FreeTable(&t);
        }

        std::vector<U8> bad = b;
        memcpy(&bad[8 + 0x30], "VAGq", 4);
        expectRefused(bad, "a bad tag");
        bad = b;
        WrLE(&bad[0], 0xFFFFFFFF);
        expectRefused(bad, "counts that wrap");
        bad = b;
        WrLE(&bad[4], 2);
        expectRefused(bad, "counts past the bytes");
        bad.assign(b.begin(), b.begin() + 7);
        expectRefused(bad, "shorter than the header");
        bad = b;
        bad.push_back(0);
        expectRefused(bad, "a stray byte");
        {
            std::vector<U8> e(8, 0);
            const U8* c = sTableBuf.Place(e.data(), 8);
            iSndPS2Table t;
            char why[256];
            T.handmade++;
            if (!iSndPS2ReadTable(c, 8, &t, why, sizeof(why)) || t.numSounds != 0)
            {
                Fail("an empty table was not read");
            }
            iSndPS2FreeTable(&t);
        }

        // Frames: a one-shot, a loop, the terminator alone, no end at all, and
        // a header past the SPU's filters and shifts.
        struct Case
        {
            std::vector<U8> flags;
            U32 samples, loopStart;
            bool loops;
        };
        const Case cases[] = {
            { { 0, 0, 1, 7 }, 3 * 28, 0, false },
            { { 0, 4, 0, 3 }, 4 * 28, 28, true },
            { { 7 }, 0, 0, false },
            { { 0, 0, 0 }, 3 * 28, 0, false },
            { { 6, 2, 3 }, 3 * 28, 0, true },
        };
        for (const Case& c : cases)
        {
            std::vector<U8> d(c.flags.size() * 16, 0x11);
            for (size_t f = 0; f < c.flags.size(); f++)
            {
                d[f * 16] = (U8)(0x70 | 0xF); // filter 7, shift 15: clamped
                d[f * 16 + 1] = c.flags[f];
            }
            const U8* p = sSoundBuf.Place(d.data(), (U32)d.size());
            iSndPS2Shape s;
            iSndPS2Layout(p, (U32)d.size(), &s);
            T.handmade++;
            if (s.samples != c.samples || s.loops != c.loops ||
                (s.loops && s.loopStart != c.loopStart))
            {
                Fail("hand-made frames: %u samples loop %d at %u, expected %u, %d at %u", s.samples,
                     s.loops, s.loopStart, c.samples, c.loops, c.loopStart);
            }
            iSndPS2Sound snd;
            memset(&snd, 0, sizeof(snd));
            snd.bytes = (U32)d.size();
            snd.samples = s.samples;
            snd.rate = 22050;
            U32 got = 0;
            void* pcm = iSndPS2DecodeSound(&snd, p, (U32)d.size() - 1, &got); // one byte short
            if (pcm != NULL && s.samples > ((U32)d.size() - 1) / 16 * 28)
            {
                Fail("a sound decoded past the bytes it was given");
            }
            free(pcm);
            pcm = iSndPS2DecodeSound(&snd, p, (U32)d.size(), &got);
            if ((pcm == NULL) != (s.samples == 0))
            {
                Fail("hand-made frames did not decode");
            }
            free(pcm);
        }
        iSndPS2Shape s;
        iSndPS2Layout(NULL, 64, &s);
        T.handmade++;
        if (s.samples != 0)
        {
            Fail("no data has a length");
        }
    }

    struct Track
    {
        U32 rate = 0;
        U32 samples = 0;
    };

    void Cutscenes(const std::string& rel, const Package& g, const Package* x,
                   const std::map<U32, Track>& tracks)
    {
        for (const iModPkgTocAsset& a : g.toc.assets)
        {
            if (a.type != kCSN)
            {
                continue;
            }
            const U8* p = Bytes(g, a);
            std::vector<Chunk> chunks;
            U32 left = 0;
            if (p == NULL || !CsnChunks(p, a.size, &chunks, &left))
            {
                Fail("%s: cutscene %08x '%s' cannot be walked", rel.c_str(), a.id, a.name.c_str());
                continue;
            }
            auto ti = tracks.find(left);
            if (ti == tracks.end())
            {
                Fail("%s: cutscene %08x '%s': its track %08x is in no sound table", rel.c_str(),
                     a.id, a.name.c_str(), left);
                continue;
            }
            const Track& track = ti->second;
            T.tracks++;

            // As iPumpFeed: each chunk's record from its 64-byte boundary, the
            // history carried; and from the 32-byte one, to show it is wrong.
            std::vector<S16> pcm;
            std::vector<size_t> seams;
            iSndPS2State st = { 0, 0 };
            U64 bytes32 = 0;
            for (const Chunk& c : chunks)
            {
                U32 n = 0, n32 = 0;
                const U8* chunk = sSoundBuf.Place(p + c.off, c.size);
                const U8* au = (const U8*)iSndXboxCsnAudioAligned(chunk, c.size, left, &n, 64);
                iSndXboxCsnAudioAligned(chunk, c.size, left, &n32, 32);
                bytes32 += n32;
                if (au == NULL || n == 0)
                {
                    continue;
                }
                const U32 frames = n / ISNDPS2_FRAME_BYTES;
                size_t at = pcm.size();
                if (at != 0)
                {
                    seams.push_back(at);
                }
                pcm.resize(at + (size_t)frames * ISNDPS2_FRAME_SAMPLES);
                iSndPS2Decode(au, frames, &st, pcm.data() + at);
            }
            const size_t decoded = pcm.size();
            if (pcm.size() > track.samples)
            {
                pcm.resize(track.samples);
            }
            if (pcm.empty())
            {
                Fail("%s: cutscene %08x '%s' has no audio for track %08x", rel.c_str(), a.id,
                     a.name.c_str(), left);
                continue;
            }
            T.tracksDecoded++;
            // A 32-byte start takes a silent frame or two more every chunk.
            T.align32Longer += bytes32 / ISNDPS2_FRAME_BYTES * ISNDPS2_FRAME_SAMPLES > decoded;
            WriteWav(left, pcm, track.rate);

            std::vector<S32> steps;
            for (size_t i = 1; i < pcm.size(); i++)
            {
                steps.push_back(abs(pcm[i] - pcm[i - 1]));
            }
            std::vector<S32> sorted = steps;
            std::sort(sorted.begin(), sorted.end());
            const S32 p999 = sorted.empty() ? 0 : sorted[sorted.size() * 999 / 1000];
            S32 jumps = 0;
            for (size_t s : seams)
            {
                if (s < pcm.size() && abs(pcm[s] - pcm[s - 1]) > p999)
                {
                    jumps++;
                }
            }
            T.seams += (S32)seams.size();
            T.seamJumps += jumps;

            std::string vs = "no Xbox twin";
            if (x != NULL)
            {
                // The Xbox cutscene of the same name (its ids differ).
                const iModPkgTocAsset* xa = NULL;
                for (const iModPkgTocAsset& c : x->toc.assets)
                {
                    if (c.type == kCSN && c.name == a.name)
                    {
                        xa = &c;
                    }
                }
                const U8* xp = xa != NULL ? Bytes(*x, *xa) : NULL;
                std::vector<Chunk> xc;
                U32 xl = 0;
                if (xp != NULL && CsnChunks(xp, xa->size, &xc, &xl))
                {
                    std::vector<S16> xpcm;
                    for (const Chunk& c : xc)
                    {
                        U32 n = 0;
                        const U8* au = (const U8*)iSndXboxCsnAudio(xp + c.off, c.size, xl, &n);
                        if (au != NULL)
                        {
                            xpcm.insert(xpcm.end(), (const S16*)au, (const S16*)au + n / 2);
                        }
                    }
                    U32 xrate = 0, xch = 1;
                    for (const iModPkgTocAsset& s : x->toc.assets)
                    {
                        if (s.type != kSNDI)
                        {
                            continue;
                        }
                        U32 cnt = 0;
                        const iSndXboxEntry* e = iSndXboxTableEntries(Bytes(*x, s), s.size, &cnt);
                        for (U32 k = 0; e != NULL && k < cnt; k++)
                        {
                            if (e[k].assetID == xl)
                            {
                                xrate = e[k].samples_per_sec;
                                xch = e[k].channels != 0 ? e[k].channels : 1;
                            }
                        }
                    }
                    if (!xpcm.empty() && xrate != 0)
                    {
                        S32 lag = 0;
                        double r = EnvelopeMatch(
                            Envelope(pcm.data(), (U32)pcm.size(), 1, track.rate),
                            Envelope(xpcm.data(), (U32)(xpcm.size() / xch), xch, xrate), &lag);
                        T.tracksPaired++;
                        T.trackEnv90 += r >= 0.9;
                        char b[200];
                        snprintf(
                            b, sizeof(b),
                            "Xbox %u Hz %u ch %.2f s, envelope %.3f (lag %d ms), level %+.1f dB",
                            xrate, xch, (double)(xpcm.size() / xch) / xrate, r, lag * 10,
                            RmsDb(pcm.data(), pcm.size()) - RmsDb(xpcm.data(), xpcm.size()));
                        vs = b;
                    }
                }
            }
            Note(
                sTrackNotes,
                "%-12s %-24s %08x %u Hz %6.2f s (header %6.2f s), %zu seams, %d past the 99.9%% step; %s",
                rel.c_str(), a.name.c_str(), left, track.rate, (double)pcm.size() / track.rate,
                (double)track.samples / track.rate, seams.size(), jumps, vs.c_str());
        }
    }

    void Music(const std::string& rel, const std::string& name, U32 id, const std::vector<S16>& ps2,
               U32 rate, const XboxSound& xs)
    {
        // Each channel and the mix of the Xbox twin, against the PS2 mono.
        const U32 frames = (U32)(xs.pcm.size() / 2);
        std::vector<F32> a(ps2.begin(), ps2.end()), l(frames), r(frames), m(frames);
        for (U32 i = 0; i < frames; i++)
        {
            l[i] = xs.pcm[2 * i];
            r[i] = xs.pcm[2 * i + 1];
            m[i] = 0.5f * (l[i] + r[i]);
        }
        T.music++;
        std::string how = "rates differ";
        if (xs.rate == rate && a.size() > (size_t)rate * 2)
        {
            const size_t len = rate / 2;
            const size_t at = a.size() / 2 - len / 2;
            S32 lagL, lagR, lagM;
            double cl = SampleMatch(a, l, at, len, 1024, &lagL);
            double cr = SampleMatch(a, r, at, len, 1024, &lagR);
            double cm = SampleMatch(a, m, at, len, 1024, &lagM);
            const char* best = (cm >= cl && cm >= cr) ? "mix" : (cl >= cr ? "left" : "right");
            T.musicMix += best[0] == 'm';
            T.musicLeft += best[0] == 'l';
            T.musicRight += best[0] == 'r';
            char b[200];
            snprintf(b, sizeof(b),
                     "samples vs Xbox left %.3f, right %.3f, (L+R)/2 %.3f (lag %d): %s", cl, cr, cm,
                     lagM, best);
            how = b;
        }
        WriteWav(id, ps2, rate);
        Note(sMusicNotes, "%-12s %08x %-28s %7.2f s %s", rel.c_str(), id, name.c_str(),
             (double)ps2.size() / rate, how.c_str());
    }

    // The PS2's mix law (iSndPS2Mix), against the numbers its iSndCalcVol
    // gives: a listener at the origin looking along +z, its right at -x
    // (RenderWare's "right" vector is +x, the viewer's left).
    S32 sMixChecks;
    F32 sMixCentreDb;
    void MixLaw()
    {
        auto mix = [](U32 flags, F32 vol, F32 x, F32 z, F32 inner, F32 outer, bool mono, F32* l,
                      F32* r) {
            iSndPS2MixIn in;
            memset(&in, 0, sizeof(in));
            in.flags = flags;
            in.vol = vol;
            in.damped = 1.0f;
            in.dx = x;
            in.dz = z;
            in.dist = sqrtf(x * x + z * z);
            in.innerRadius = inner;
            in.outerRadius = outer;
            in.atZ = 1.0f;
            in.rightX = 1.0f;
            in.mono = mono;
            iSndPS2Mix(&in, l, r);
        };
        auto expect = [](F32 a, F32 b, F32 tol, const char* what) {
            sMixChecks++;
            if (!(fabsf(a - b) <= tol))
            {
                Fail("mix law: %s is %.5f, expected %.5f", what, a, b);
            }
        };
        F32 l, r;
        const F32 h = 0.70710677f;

        mix(0, 1.0f, 0, 0, 0, 0, false, &l, &r); // music, speech, a cutscene track
        expect(l, h, 1e-5f, "a centred (unplaced) voice's left");
        expect(r, h, 1e-5f, "a centred (unplaced) voice's right");
        F32 centre = l;
        mix(0x8000, 1.0f, -10, 0, 20, 50, false, &l, &r);
        expect(r, 1.0f, 1e-3f, "a sound at the right's right");
        expect(l, 0.0f, 1e-3f, "a sound at the right's left");
        sMixCentreDb = 20.0f * log10f(r / centre);
        expect(sMixCentreDb, 3.01f, 0.05f, "the side over the centre, dB");
        mix(0x8000, 1.0f, 10, 0, 20, 50, false, &l, &r);
        expect(l, 1.0f, 1e-3f, "a sound at the left's left");
        expect(r, 0.0f, 1e-3f, "a sound at the left's right");
        mix(0x8000, 1.0f, 0, 10, 20, 50, false, &l, &r);
        expect(l, h, 2e-3f, "a sound ahead's left");
        expect(r, h, 2e-3f, "a sound ahead's right");
        mix(0x8000, 1.0f, 0, -10, 20, 50, false, &l, &r);
        expect(l, h, 2e-3f, "a sound behind's left");
        expect(r, h, 2e-3f, "a sound behind's right");
        mix(0x8000, 1.0f, 0, 0, 20, 50, false, &l, &r);
        expect(l, h, 2e-3f, "a sound on the listener's left");
        expect(r, h, 2e-3f, "a sound on the listener's right");

        // Around the listener: equal power (within the PS2's polynomials), the
        // near side louder, and front and back alike.
        for (S32 deg = 0; deg < 360; deg += 5)
        {
            F32 a = deg * 3.14159265f / 180.0f;
            mix(0x8000, 1.0f, -10.0f * sinf(a), 10.0f * cosf(a), 20, 50, false, &l, &r);
            expect(l * l + r * r, 1.0f, 0.05f, "the power around the listener");
            sMixChecks++;
            if ((deg > 0 && deg < 180 && !(r > l)) || (deg > 180 && !(l > r)))
            {
                Fail("mix law: at %d degrees the far side is louder (%.3f, %.3f)", deg, l, r);
            }
            F32 bl, br;
            mix(0x8000, 1.0f, -10.0f * sinf(3.14159265f - a), 10.0f * cosf(3.14159265f - a), 20, 50,
                false, &bl, &br);
            expect(bl, l, 0.04f, "the mirror behind's left");
            expect(br, r, 0.04f, "the mirror behind's right");
        }

        // The fade: full to the inner radius, then linear to the outer, then
        // nothing; unplaced voices do not fade.
        mix(0x8000, 1.0f, -20, 0, 20, 50, false, &l, &r);
        expect(r, 1.0f, 1e-3f, "at the inner radius");
        mix(0x8000, 1.0f, -35, 0, 20, 50, false, &l, &r);
        expect(r, 0.5f, 1e-3f, "half way to the outer radius");
        mix(0x8000, 1.0f, -50, 0, 20, 50, false, &l, &r);
        expect(r, 0.0f, 1e-3f, "at the outer radius");
        mix(0x8000, 1.0f, -60, 0, 20, 50, false, &l, &r);
        expect(l + r, 0.0f, 0.0f, "past the outer radius");
        mix(0, 1.0f, -60, 0, 20, 50, false, &l, &r);
        expect(l, h, 1e-5f, "an unplaced voice far away");

        // Mono, the level, the side flags and the clamp.
        mix(0x8000, 1.0f, -10, 0, 20, 50, true, &l, &r);
        expect(l, h, 1e-5f, "mono: a sound at the right's left");
        expect(r, h, 1e-5f, "mono: a sound at the right's right");
        mix(0, 0.5f, 0, 0, 0, 0, false, &l, &r);
        expect(l, 0.5f * h, 1e-5f, "half level");
        mix(0x10, 1.0f, 0, 0, 0, 0, false, &l, &r);
        expect(r, 0.0f, 0.0f, "flag 0x10's right");
        expect(l, h, 1e-5f, "flag 0x10's left");
        mix(0x20, 1.0f, 0, 0, 0, 0, false, &l, &r);
        expect(l, 0.0f, 0.0f, "flag 0x20's left");
        expect(r, h, 1e-5f, "flag 0x20's right");
        mix(0, 4.0f, 0, 0, 0, 0, false, &l, &r);
        expect(l, 1.0f, 0.0f, "a level past full");

        // Nothing NaN from a listener looking straight down or a NaN level.
        iSndPS2MixIn in;
        memset(&in, 0, sizeof(in));
        in.flags = 0x8000;
        in.vol = 1.0f;
        in.damped = 1.0f;
        in.outerRadius = 10.0f;
        iSndPS2Mix(&in, &l, &r);
        expect(l, h, 1e-5f, "no forward axis: left");
        expect(r, h, 1e-5f, "no forward axis: right");
        in.vol = nanf("");
        iSndPS2Mix(&in, &l, &r);
        expect(l + r, 0.0f, 0.0f, "a NaN level");
    }
} // namespace

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        fprintf(stderr, "usage: tssm_ps2sndtest <PS2 files> [<Xbox files>] [--fuzz N] [--seed S] "
                        "[--pkg TEXT] [--show N] [--dump DIR]\n");
        return 2;
    }

    fs::path psRoot = argv[1];
    fs::path xbRoot;
    S32 fuzz = 4;
    std::string only;
    for (int i = 2; i < argc; i++)
    {
        std::string a = argv[i];
        if (a == "--fuzz" && i + 1 < argc)
        {
            fuzz = atoi(argv[++i]);
        }
        else if (a == "--seed" && i + 1 < argc)
        {
            sSeed = (U32)strtoul(argv[++i], NULL, 0);
        }
        else if (a == "--pkg" && i + 1 < argc)
        {
            only = argv[++i];
        }
        else if (a == "--show" && i + 1 < argc)
        {
            sShow = atoi(argv[++i]);
        }
        else if (a == "--dump" && i + 1 < argc)
        {
            sDumpDir = argv[++i];
        }
        else if (a.size() > 0 && a[0] != '-' && xbRoot.empty())
        {
            xbRoot = a;
        }
    }

    HandMade();
    MixLaw();

    std::map<std::string, fs::path> psFiles = FindPackages(psRoot);
    std::map<std::string, fs::path> xbFiles;
    if (!xbRoot.empty())
    {
        xbFiles = FindPackages(xbRoot);
    }
    if (psFiles.empty())
    {
        fprintf(stderr, "ps2sndtest: no packages under %s\n", psRoot.string().c_str());
        return 2;
    }

    for (const auto& kv : psFiles)
    {
        const std::string& rel = kv.first;
        if (!only.empty() && rel.find(only) == std::string::npos)
        {
            continue;
        }

        Package g;
        if (!LoadPackage(kv.second, &g))
        {
            continue;
        }
        char id[8], nm[32];
        if (iGCPackagePlatform(g.bytes.data(), (U32)std::min<size_t>(g.bytes.size(), 512), id,
                               sizeof(id), nm, sizeof(nm)) != IGCPLAT_PS2)
        {
            continue;
        }

        Package x;
        bool haveX = false;
        auto xi = xbFiles.find(rel);
        if (xi != xbFiles.end())
        {
            haveX = LoadPackage(xi->second, &x);
        }
        std::map<U32, iSndXboxEntry> xbox;
        for (const iModPkgTocAsset& a : x.toc.assets)
        {
            U32 cnt = 0;
            const iSndXboxEntry* e =
                a.type == kSNDI ? iSndXboxTableEntries(Bytes(x, a), a.size, &cnt) : NULL;
            for (U32 k = 0; e != NULL && k < cnt; k++)
            {
                xbox[e[k].assetID] = e[k];
            }
        }

        std::map<U32, Track> tracks;
        for (const iModPkgTocAsset& a : g.toc.assets)
        {
            if (a.type != kSNDI)
            {
                continue;
            }
            const U8* raw = Bytes(g, a);
            if (raw == NULL)
            {
                Fail("%s: SNDI %08x runs past the file", rel.c_str(), a.id);
                continue;
            }
            T.tables++;
            const U8* asset = sTableBuf.Place(raw, a.size);
            iSndPS2Table t;
            char why[256];
            if (!iSndPS2ReadTable(asset, a.size, &t, why, sizeof(why)))
            {
                T.tablesFailed++;
                Fail("%s: SNDI %08x: %s", rel.c_str(), a.id, why);
                continue;
            }
            T.skipped += (S32)t.numSkipped;

            for (U32 i = 0; i < t.numSounds; i++)
            {
                iSndPS2Sound& s = t.sounds[i];
                const bool streamed = (s.flags & 0x2) != 0;
                const iModPkgTocAsset* sa = Find(g, s.assetID, 0);
                char rk[48];
                snprintf(rk, sizeof(rk), "%s %u Hz", streamed ? "stream" : "effect", s.rate);
                T.rates[rk]++;
                T.adpcmBytes += s.bytes;

                if (sa != NULL && sa->type == kCSSS)
                {
                    T.csss++;
                    tracks[s.assetID] = { s.rate, s.samples };
                    continue;
                }
                if (sa == NULL || (sa->type != kSND && sa->type != kSNDS) || Bytes(g, *sa) == NULL)
                {
                    Fail("%s: sound %08x has no SND or SNDS asset", rel.c_str(), s.assetID);
                    continue;
                }
                if (s.bytes > sa->size)
                {
                    Fail("%s: sound %08x's data_size %u runs past its asset (%u)", rel.c_str(),
                         s.assetID, s.bytes, sa->size);
                    continue;
                }

                std::vector<S16> pcm, whole;
                const std::string name = GameName(g, s.assetID);
                if (!streamed)
                {
                    T.effects++;
                    if (!PlayEffect(Bytes(g, *sa), sa->size, &s, &pcm))
                    {
                        T.effectNoData++;
                        Fail("%s: effect %08x '%s' does not decode", rel.c_str(), s.assetID,
                             name.c_str());
                        continue;
                    }
                    T.effectsDecoded++;
                    if (s.flags & 0x1)
                    {
                        // The voice loops over the second pass: the turn is
                        // from its end to its start, and a third pass, decoded
                        // on from the second, must be the second again.
                        T.effectLoops++;
                        T.loopSeams++;
                        const size_t pass = s.samples - s.loopStart;
                        if (pcm.size() != s.samples + pass)
                        {
                            Fail("%s: effect %08x's loop copy is %zu samples, not %zu", rel.c_str(),
                                 s.assetID, pcm.size() - s.samples, pass);
                            continue;
                        }
                        const S16* second = pcm.data() + s.samples;
                        S32 jump = abs(pcm.back() - second[0]);
                        S32 zeroJump = abs(pcm.back() - pcm[s.loopStart]);
                        T.loopSeamJumps += jump > 2048;
                        T.loopSeamZeroJumps += zeroJump > 2048;
                        iSndPS2State st = { pcm.back(), pcm[pcm.size() - 2] };
                        std::vector<S16> third(pass);
                        const U8* body = Bytes(g, *sa) +
                                         s.loopStart / ISNDPS2_FRAME_SAMPLES * ISNDPS2_FRAME_BYTES;
                        iSndPS2Decode(body, (U32)(pass / ISNDPS2_FRAME_SAMPLES), &st, third.data());
                        if (memcmp(third.data(), second, pass * sizeof(S16)) != 0)
                        {
                            T.loopNotSteady++;
                        }
                    }
                    if (fuzz > 0)
                    {
                        FuzzEffect(Bytes(g, *sa), s.bytes, fuzz);
                    }
                }
                else
                {
                    T.streams++;
                    if (iSndPS2NameLoops(name.c_str()))
                    {
                        s.flags |= 0x1;
                        T.streamLoops++;
                    }
                    PlayStream(Bytes(g, *sa), s.bytes, s.samples, &pcm, &whole);
                    if (pcm != whole)
                    {
                        T.streamReadMismatch++;
                        Fail("%s: stream %08x read by read differs from its whole decode",
                             rel.c_str(), s.assetID);
                    }
                    if (pcm.empty())
                    {
                        Fail("%s: stream %08x '%s' has no samples", rel.c_str(), s.assetID,
                             name.c_str());
                        continue;
                    }
                    T.streamsDecoded++;
                }

                auto xe = xbox.find(s.assetID);
                XboxSound xs;
                if (xe == xbox.end() || !XboxDecode(x, xe->second, &xs))
                {
                    T.noTwin++;
                    continue;
                }
                T.paired++;

                const bool loops = (s.flags & 0x1) != 0;
                if (loops == xs.loop)
                {
                    T.loopAgree++;
                }
                else
                {
                    T.loopDisagree++;
                    Note(sLoopNotes, "%-12s %08x %-31s %s: PS2 %s, Xbox %s", rel.c_str(), s.assetID,
                         name.c_str(), streamed ? "stream" : "effect", loops ? "loops" : "once",
                         xs.loop ? "loops" : "once");
                }
                if (!streamed)
                {
                    // The PS2's own is_looped for effects is the name rule too.
                    if (iSndPS2NameLoops(name.c_str()) == loops)
                    {
                        T.nameRuleAgree++;
                    }
                    else
                    {
                        T.nameRuleDisagree++;
                        Note(sLoopNotes, "%-12s %08x %-31s effect: flags say %s, the name rule %s",
                             rel.c_str(), s.assetID, name.c_str(), loops ? "loops" : "once",
                             loops ? "once" : "loops");
                    }
                }

                if (!streamed && pcm.size() > s.samples)
                {
                    pcm.resize(s.samples); // the first pass, against the Xbox's
                }
                const double psec = (double)pcm.size() / s.rate;
                const double xsec = (double)(xs.pcm.size() / xs.channels) / xs.rate;
                if (fabs(psec - xsec) <= 0.05 + 0.02 * std::max(psec, xsec))
                {
                    T.lenClose++;
                }
                else
                {
                    T.lenFar++;
                    Note(sFarLen, "%-12s %08x %-31s PS2 %.2f s, Xbox %.2f s", rel.c_str(),
                         s.assetID, name.c_str(), psec, xsec);
                }

                S32 lag = 0;
                const double r =
                    EnvelopeMatch(Envelope(pcm.data(), (U32)pcm.size(), 1, s.rate),
                                  Envelope(xs.pcm.data(), (U32)(xs.pcm.size() / xs.channels),
                                           xs.channels, xs.rate),
                                  &lag);
                T.env95 += r >= 0.95;
                T.env90 += r >= 0.9 && r < 0.95;
                T.env80 += r >= 0.8 && r < 0.9;
                T.envLow += r < 0.8;
                if (r < 0.9)
                {
                    char extra[64] = "";
                    if (xs.rate == s.rate && xs.channels == 1 && pcm.size() > s.rate / 5)
                    {
                        std::vector<F32> a(pcm.begin(), pcm.end()), b(xs.pcm.begin(), xs.pcm.end());
                        S32 sl = 0;
                        const size_t len = std::min<size_t>(a.size() / 2, s.rate / 2);
                        double c = SampleMatch(a, b, a.size() / 4, len, 256, &sl);
                        snprintf(extra, sizeof(extra), ", samples %.3f", c);
                    }
                    Note(
                        sLowEnv,
                        "%-12s %08x %-31s envelope %.3f (lag %d ms), PS2 %.2f s %u Hz, Xbox %.2f s %u Hz%s",
                        rel.c_str(), s.assetID, name.c_str(), r, lag * 10, psec, s.rate, xsec,
                        xs.rate, extra);
                }

                const double db =
                    RmsDb(pcm.data(), pcm.size()) - RmsDb(xs.pcm.data(), xs.pcm.size());
                if (xs.channels == 2)
                {
                    T.dbMusic.push_back(db);
                    Music(rel, name, s.assetID, pcm, s.rate, xs);
                }
                else
                {
                    (streamed ? T.dbStream : T.dbEffect).push_back(db);
                }
            }

            if (fuzz > 0)
            {
                FuzzTable(raw, a.size, fuzz, rel + " SNDI");
            }
            iSndPS2FreeTable(&t);
        }

        Cutscenes(rel, g, haveX ? &x : NULL, tracks);
    }

    auto show = [](const char* head, const std::vector<std::string>& v) {
        for (size_t i = 0; i < v.size() && (S32)i < sShow; i++)
        {
            printf("    %s%s\n", head, v[i].c_str());
        }
        if ((S32)v.size() > sShow)
        {
            printf("    (%zu more)\n", v.size() - (size_t)sShow);
        }
    };

    printf("-- tables\n");
    printf("  %d PS2 sound tables, %d could not be read; %d sounds skipped as unplayable\n",
           T.tables, T.tablesFailed, T.skipped);
    printf("-- sounds (%.1f MB of PS-ADPCM)\n", (double)T.adpcmBytes / (1024.0 * 1024.0));
    printf("  %d effects, %d decoded, %d loop by their flags\n", T.effects, T.effectsDecoded,
           T.effectLoops);
    printf("    loop seams: %d, %d with a step over 2048 (%d if the loop were decoded from zero "
           "history); %d loops whose third pass differs from the second\n",
           T.loopSeams, T.loopSeamJumps, T.loopSeamZeroJumps, T.loopNotSteady);
    printf("  %d streams, %d decoded, %d loop by name; %d read by read unlike the whole decode\n",
           T.streams, T.streamsDecoded, T.streamLoops, T.streamReadMismatch);
    printf("  %d cutscene tracks (CSSS)\n", T.csss);
    for (const auto& kv : T.rates)
    {
        printf("    %-20s %d\n", kv.first.c_str(), kv.second);
    }
    if (!xbRoot.empty())
    {
        printf("  against the Xbox sound of the same id: %d paired, %d with no Xbox twin\n",
               T.paired, T.noTwin);
        printf("    loop rule (effects by flags, streams by name) agrees with the Xbox's flag: %d, "
               "differs: %d\n",
               T.loopAgree, T.loopDisagree);
        printf("    effects whose flags agree with the name rule: %d, differ: %d\n",
               T.nameRuleAgree, T.nameRuleDisagree);
        show("loop: ", sLoopNotes);
        printf("    length within 0.05 s + 2%%: %d; further apart: %d\n", T.lenClose, T.lenFar);
        show("length: ", sFarLen);
        printf("    envelope agreement >= 0.95: %d, 0.90-0.95: %d, 0.80-0.90: %d, below 0.80: %d\n",
               T.env95, T.env90, T.env80, T.envLow);
        show("envelope: ", sLowEnv);
        printf(
            "    level, PS2 against Xbox (median dB): effects %+.1f, streams %+.1f, stereo music %+.1f\n",
            Median(T.dbEffect), Median(T.dbStream), Median(T.dbMusic));
        printf("-- music: PS2 streams whose Xbox twin is stereo\n");
        printf(
            "  %d, of which the PS2 samples follow the Xbox (L+R)/2 best: %d, left: %d, right: %d\n",
            T.music, T.musicMix, T.musicLeft, T.musicRight);
        for (const std::string& s : sMusicNotes)
        {
            printf("  %s\n", s.c_str());
        }
    }
    printf("-- cutscene tracks\n");
    printf("  %d tracks, %d decoded, %d with an Xbox twin, %d of those with envelope >= 0.9\n",
           T.tracks, T.tracksDecoded, T.tracksPaired, T.trackEnv90);
    printf("  %d chunk seams, %d with a step past their track's 99.9th percentile\n", T.seams,
           T.seamJumps);
    printf("  read from the 32-byte boundary instead, %d of them would be longer than their own "
           "records (silent frames each chunk)\n",
           T.align32Longer);
    for (const std::string& s : sTrackNotes)
    {
        printf("  %s\n", s.c_str());
    }
    printf("-- mix law (iSndPS2Mix)\n");
    printf("  %d checks; a sound at the side is %+.2f dB over a centred one\n", sMixChecks,
           sMixCentreDb);
    printf("-- damaged data\n");
    printf("  %d hand-made cases\n", T.handmade);
    if (fuzz > 0)
    {
        printf(
            "  %d table copies read: %d refused, %d passed bad values; %d damaged effects decoded\n",
            T.fuzzCopies, T.fuzzRefused, T.fuzzBad, T.frameFuzz);
    }

    printf("\n%s: %d failure(s)\n", sFailures == 0 ? "PASS" : "FAIL", sFailures);
    return sFailures == 0 ? 0 : 1;
}
