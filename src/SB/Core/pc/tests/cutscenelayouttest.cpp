// tssm_cutscenelayouttest: the two layouts of a cutscene header (iCutsceneLayout.h)
// and the GameCube converter's handling of both (iGCSwap.cpp), on made-up
// headers; with folders of game files, every cutscene header in them too.
//
//     tssm_cutscenelayouttest [--expect 64|128] [<files> | gc:<files>]...
//
// The made-up part: a US header (64-byte audio tracks) and a dubbed European
// one (128-byte tracks) are each told apart by HeaderSize alone; a header that
// fits neither, or whose counts only fit when the sum wraps around in 32 bits,
// is refused; a header cut short is refused without a read past its end (the
// buffer ends at an inaccessible page, so such a read stops the test where it
// happens). The GameCube converter turns both layouts around (the sound ids
// and the data after the tracks, the names left as bytes) and refuses a
// damaged header without changing it.
//
// The folder part: every CTOC in every .HIP/.HOP below each folder (gc: for a
// GameCube files folder, converted first) is walked header by header, and
// each header must fit the layout given by --expect (64 when not given).
// Exit code 0 when every check passed.

#include "iCutsceneLayout.h"
#include "iGCSwap.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <filesystem>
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
    int sChecks;
    int sFailures;

    void Check(bool ok, const char* what)
    {
        sChecks++;
        if (!ok)
        {
            sFailures++;
            printf("FAIL: %s\n", what);
        }
    }

    // 64 KB readable, then a page that is not. Bytes placed at the end of the
    // readable part have nothing readable after them.
    struct Guarded
    {
        U8* base = NULL;
        size_t page = 4096;
        size_t room = 0;

        bool Make()
        {
#ifdef _WIN32
            SYSTEM_INFO si;
            GetSystemInfo(&si);
            page = si.dwPageSize;
            room = (0x10000 + page - 1) / page * page;
            base = (U8*)VirtualAlloc(NULL, room + page, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
            if (base == NULL)
            {
                return false;
            }
            DWORD old;
            VirtualProtect(base + room, page, PAGE_NOACCESS, &old);
#else
            page = (size_t)sysconf(_SC_PAGESIZE);
            room = (0x10000 + page - 1) / page * page;
            base = (U8*)mmap(NULL, room + page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS,
                             -1, 0);
            if (base == (U8*)MAP_FAILED)
            {
                base = NULL;
                return false;
            }
            mprotect(base + room, page, PROT_NONE);
#endif
            return true;
        }

        // Copies n bytes (at most 64 KB) so that they end where the readable
        // part ends.
        U8* AtEnd(const U8* src, size_t n)
        {
            if (n > room)
            {
                printf("FAIL: %u bytes do not fit the guarded buffer\n", (unsigned)n);
                exit(1);
            }
            U8* p = base + room - n;
            memcpy(p, src, n);
            return p;
        }
    };

    void PutLE(U8* p, U32 v)
    {
        p[0] = (U8)v;
        p[1] = (U8)(v >> 8);
        p[2] = (U8)(v >> 16);
        p[3] = (U8)(v >> 24);
    }

    void PutBE(U8* p, U32 v)
    {
        p[0] = (U8)(v >> 24);
        p[1] = (U8)(v >> 16);
        p[2] = (U8)(v >> 8);
        p[3] = (U8)v;
    }

    U32 GetLE(const U8* p)
    {
        return iCSReadLE32(p);
    }

    U32 GetBE(const U8* p)
    {
        return ((U32)p[0] << 24) | ((U32)p[1] << 16) | ((U32)p[2] << 8) | p[3];
    }

    struct Counts
    {
        U32 numData, numTime, visSize, breaks;
    };

    U32 Tail(const Counts& c)
    {
        return c.numData * 16 + (c.numTime + 1) * 4 + c.visSize * 4 + c.breaks * 8;
    }

    // A whole header of `track`-byte tracks, little- or big-endian, with sound
    // ids in language slot 4 (German) and a name after them, the data entries
    // numbered, the time chunk offsets 0, 0x100, ...; HeaderSize + `skew`.
    std::vector<U8> MakeHeader(U32 track, const Counts& c, bool big, S32 skew = 0)
    {
        void (*put)(U8*, U32) = big ? PutBE : PutLE;
        U32 info = ICS_INFO_COUNTS + ICS_TRACKS * track;
        U32 size = info + Tail(c);
        std::vector<U8> h(size, 0);
        put(&h[0x0], 0x4E534300); // magic, as it happens
        put(&h[0x4], 0x85D41ADA); // asset id
        put(&h[0x8], c.numData);
        put(&h[0xC], c.numTime);
        put(&h[0x10], 3);
        put(&h[0x14], 0x8000);
        put(&h[0x18], 0x6000);
        put(&h[0x1C], (U32)((S32)size + skew));
        put(&h[0x20], c.visSize);
        put(&h[0x24], c.visSize);
        put(&h[0x28], c.breaks);
        U8* slot = &h[ICS_INFO_COUNTS + 4 * track];
        put(slot, 0x1369CDC7);
        put(slot + 4, 0x2468ACE0);
        const char* name = "the_manager_intro_DE.dsp";
        memcpy(slot + 8, name, strlen(name));
        U32 o = info;
        for (U32 i = 0; i < c.numData; i++, o += 16)
        {
            put(&h[o], 1);              // a model
            put(&h[o + 4], 0xA000 + i); // its id
            put(&h[o + 8], 0);          // no chunk
            put(&h[o + 12], 0);
        }
        for (U32 i = 0; i <= c.numTime; i++, o += 4)
        {
            put(&h[o], i * 0x100);
        }
        return h;
    }

    void TestSizes()
    {
        const Counts kBB02 = { 9, 12, 5, 2 };
        U32 tail = Tail(kBB02);

        Check(iCSTrackSize(0x830 + tail, 9, 12, 5, 2) == ICS_TRACK_US, "US header: 64-byte tracks");
        Check(iCSTrackSize(0x1030 + tail, 9, 12, 5, 2) == ICS_TRACK_DUB,
              "dubbed header: 128-byte tracks");
        Check(iCSInfoSize(ICS_TRACK_US) == 0x830, "US info is 0x830 bytes (sizeof xCutsceneInfo)");
        Check(iCSInfoSize(ICS_TRACK_DUB) == 0x1030, "dubbed info is 0x1030 bytes");
        Check(iCSInfoSize(0) == 0, "no info size for a refused header");

        // Every size that is not exactly one of the two is refused.
        Check(iCSTrackSize(0x830 + tail + 4, 9, 12, 5, 2) == 0, "US size + 4 refused");
        Check(iCSTrackSize(0x830 + tail - 4, 9, 12, 5, 2) == 0, "US size - 4 refused");
        Check(iCSTrackSize(0x1030 + tail + 8, 9, 12, 5, 2) == 0, "dubbed size + 8 refused");
        Check(iCSTrackSize(0xC30 + tail, 9, 12, 5, 2) == 0, "96-byte tracks refused");
        Check(iCSTrackSize(0, 0, 0, 0, 0) == 0, "all zero refused");
        Check(iCSTrackSize(0x834, 0, 0, 0, 0) == ICS_TRACK_US, "smallest US header");
        Check(iCSTrackSize(0x1034, 0, 0, 0, 0) == ICS_TRACK_DUB, "smallest dubbed header");

        // Counts whose sum only fits after wrapping around in 32 bits: NumTime
        // 0xFFFFFFFF makes (NumTime + 1) * 4 zero, NumData 0x10000000 makes
        // NumData * 16 zero, BreakCount 0x20000000 makes BreakCount * 8 zero.
        Check(iCSTrackSize(0x830, 0, 0xFFFFFFFFu, 0, 0) == 0, "NumTime wrap refused");
        Check(iCSTrackSize(0x834, 0x10000000u, 0, 0, 0) == 0, "NumData wrap refused");
        Check(iCSTrackSize(0x834, 0, 0, 0x40000000u, 0) == 0, "VisSize wrap refused");
        Check(iCSTrackSize(0x834, 0, 0, 0, 0x20000000u) == 0, "BreakCount wrap refused");
        Check(iCSTrackSize(0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu) == 0,
              "all ones refused");

        // The two layouts are 2048 bytes apart, so no header fits both: walk
        // a range of counts and sizes and see at most one answer, the right one.
        int both = 0, wrong = 0;
        for (U32 nd = 0; nd < 20; nd++)
        {
            for (U32 nt = 0; nt < 20; nt++)
            {
                for (U32 vs = 0; vs < 8; vs++)
                {
                    for (U32 bc = 0; bc < 4; bc++)
                    {
                        U32 t = nd * 16 + (nt + 1) * 4 + vs * 4 + bc * 8;
                        for (U32 hs = 0x800; hs < 0x1400 + t; hs += 4)
                        {
                            U32 r = iCSTrackSize(hs, nd, nt, vs, bc);
                            U32 want = hs == 0x830 + t ? 64 : hs == 0x1030 + t ? 128 : 0;
                            if (r != want)
                            {
                                wrong++;
                            }
                            if (hs == 0x830 + t && hs == 0x1030 + t)
                            {
                                both++;
                            }
                        }
                    }
                }
            }
        }
        Check(both == 0 && wrong == 0, "every size in the range gets exactly its layout");
    }

    void TestBuffers(Guarded& g)
    {
        const Counts c = { 3, 4, 2, 1 };
        std::vector<U8> us = MakeHeader(ICS_TRACK_US, c, false);
        std::vector<U8> dub = MakeHeader(ICS_TRACK_DUB, c, false);

        Check(iCSHeaderTrackSize(g.AtEnd(us.data(), us.size()), (U32)us.size()) == ICS_TRACK_US,
              "US header in a buffer of its size");
        Check(iCSHeaderTrackSize(g.AtEnd(dub.data(), dub.size()), (U32)dub.size()) == ICS_TRACK_DUB,
              "dubbed header in a buffer of its size");
        Check(iCSHeaderTrackSize(NULL, 0x2000) == 0, "no buffer refused");

        // HeaderSize larger than the bytes there are: refused.
        Check(iCSHeaderTrackSize(g.AtEnd(dub.data(), dub.size() - 4), (U32)dub.size() - 4) == 0,
              "dubbed header 4 bytes short refused");
        Check(iCSHeaderTrackSize(g.AtEnd(us.data(), 0x830), 0x830) == 0,
              "US header cut after the tracks refused");

        // Cut inside the counts: every length 0..47 ends at the guard page, so
        // a read of a count that is not there would stop the test here.
        bool all = true;
        for (U32 n = 0; n < ICS_INFO_COUNTS; n++)
        {
            if (iCSHeaderTrackSize(g.AtEnd(dub.data(), n), n) != 0)
            {
                all = false;
            }
        }
        Check(all, "headers cut inside the counts refused (0..47 bytes)");

        // Damaged copies: every count word changed in turn; each must be
        // refused or, where the change keeps the sum, give a layout whose
        // header still fits the bytes there are.
        int bad = 0;
        for (U32 w = 2; w < 12; w++)
        {
            for (U32 v : { 0u, 1u, 0x7FFFFFFFu, 0xFFFFFFFFu, 0x10000000u, 0x830u, 0x1030u })
            {
                std::vector<U8> d = dub;
                PutLE(&d[w * 4], v);
                U8* p = g.AtEnd(d.data(), d.size());
                U32 r = iCSHeaderTrackSize(p, (U32)d.size());
                if (r != 0 && GetLE(p + 0x1C) > d.size())
                {
                    bad++;
                }
            }
        }
        Check(bad == 0, "damaged counts never give a header past the buffer");
    }

    // The GameCube converter on a big-endian header of each layout.
    void TestGameCube(Guarded& g)
    {
        const U32 kCTOC = ((U32)'C' << 24) | ((U32)'T' << 16) | ((U32)'O' << 8) | 'C';
        const Counts c = { 3, 4, 2, 1 };

        for (U32 track : { (U32)ICS_TRACK_US, (U32)ICS_TRACK_DUB })
        {
            std::vector<U8> h = MakeHeader(track, c, true);
            std::vector<U8> toc(4 + h.size());
            PutBE(&toc[0], 1);
            memcpy(&toc[4], h.data(), h.size());
            U8* p = g.AtEnd(toc.data(), toc.size());
            iGCSwapResult r = iGCSwapAsset(kCTOC, p, (U32)toc.size());
            const U8* q = p + 4;
            U32 info = iCSInfoSize(track);
            char what[96];
            snprintf(what, sizeof what, "GameCube CTOC with %u-byte tracks converted", track);
            Check(r == IGCSWAP_DONE, what);
            snprintf(what, sizeof what, "%u-byte tracks: counts and HeaderSize little-endian", track);
            Check(GetLE(q + 0x8) == c.numData && GetLE(q + 0x1C) == h.size(), what);
            snprintf(what, sizeof what, "%u-byte tracks: German slot's sound ids", track);
            Check(GetLE(q + ICS_INFO_COUNTS + 4 * track) == 0x1369CDC7 &&
                      GetLE(q + ICS_INFO_COUNTS + 4 * track + 4) == 0x2468ACE0,
                  what);
            snprintf(what, sizeof what, "%u-byte tracks: the name is left as it was", track);
            Check(memcmp(q + ICS_INFO_COUNTS + 4 * track + 8, "the_manager_intro_DE.dsp", 24) == 0,
                  what);
            snprintf(what, sizeof what, "%u-byte tracks: data entries after the tracks", track);
            Check(GetLE(q + info) == 1 && GetLE(q + info + 4) == 0xA000 &&
                      GetLE(q + info + 16 + 4) == 0xA001,
                  what);
            snprintf(what, sizeof what, "%u-byte tracks: time chunk offsets", track);
            Check(GetLE(q + info + c.numData * 16 + 4) == 0x100, what);
            snprintf(what, sizeof what, "%u-byte tracks: the layout reads back from the result",
                     track);
            Check(iCSHeaderTrackSize(q, (U32)h.size()) == track, what);

            // Damaged: HeaderSize 4 more than the counts say. Refused, and
            // the bytes stay as they were.
            std::vector<U8> d = toc;
            PutBE(&d[4 + 0x1C], (U32)h.size() + 4);
            d.resize(d.size() + 4);
            U8* pd = g.AtEnd(d.data(), d.size());
            r = iGCSwapAsset(kCTOC, pd, (U32)d.size());
            snprintf(what, sizeof what, "%u-byte tracks, HeaderSize off by 4: refused untouched",
                     track);
            Check(r == IGCSWAP_MALFORMED && memcmp(pd + 4, d.data() + 4, d.size() - 4) == 0, what);

            // Cut short at every length from 4 bytes to one byte under the
            // whole asset: refused, no read past.
            bool refused = true;
            for (size_t n = 4; n < toc.size(); n++)
            {
                U8* pc = g.AtEnd(toc.data(), n);
                if (iGCSwapAsset(kCTOC, pc, (U32)n) != IGCSWAP_MALFORMED)
                {
                    refused = false;
                }
            }
            snprintf(what, sizeof what, "%u-byte tracks: every cut-short CTOC refused", track);
            Check(refused, what);
        }
    }

    // The log line for a dubbed cutscene comes once per cutscene: A, B, A
    // again logs A and B once each (a single remembered id logged A twice).
    void TestFirstSeen()
    {
        U32 seen[4];
        U32 count = 0;
        const U32 ids[] = { 0xA, 0xB, 0xA, 0xB, 0xA };
        const int want[] = { 1, 1, 0, 0, 0 };
        bool ok = true;
        for (int i = 0; i < 5; i++)
        {
            if (iCSFirstSeen(seen, &count, 4, ids[i]) != want[i])
            {
                ok = false;
            }
        }
        Check(ok && count == 2, "cutscenes A, B, A, B, A: logged A and B once each");

        // A full list: ids already in it stay seen, new ones still count as new
        // and nothing is written past the list.
        U32 small[3] = { 0, 0, 0xDEAD };
        U32 n = 0;
        Check(iCSFirstSeen(small, &n, 2, 1) == 1 && iCSFirstSeen(small, &n, 2, 2) == 1 && n == 2,
              "two ids fill a list of two");
        Check(iCSFirstSeen(small, &n, 2, 1) == 0 && iCSFirstSeen(small, &n, 2, 2) == 0,
              "full list: ids in it are not new");
        Check(iCSFirstSeen(small, &n, 2, 3) == 1 && iCSFirstSeen(small, &n, 2, 3) == 1,
              "full list: an id that did not fit always counts as new");
        Check(n == 2 && small[2] == 0xDEAD, "full list: nothing written past it");
    }

    // --- game files -------------------------------------------------------------

    struct Asset
    {
        U32 type, offset, size;
    };

    // The assets of a HIP/HOP package: the container is big-endian on every
    // platform (HIPA, then PACK and DICT; DICT's ATOC holds an AHDR per asset).
    std::vector<Asset> Assets(const std::vector<U8>& b)
    {
        std::vector<Asset> out;
        if (b.size() < 8 || memcmp(b.data(), "HIPA", 4) != 0)
        {
            return out;
        }
        struct Span
        {
            size_t from, to;
        };
        auto walk = [&](Span s, const char* id, auto&& fn) {
            size_t o = s.from;
            while (o + 8 <= s.to)
            {
                U32 n = GetBE(&b[o + 4]);
                if (n > s.to - o - 8)
                {
                    return;
                }
                if (memcmp(&b[o], id, 4) == 0)
                {
                    fn(Span{ o + 8, o + 8 + n });
                }
                o += 8 + n;
            }
        };
        walk(Span{ 8, b.size() }, "DICT", [&](Span dict) {
            walk(dict, "ATOC", [&](Span atoc) {
                walk(atoc, "AHDR", [&](Span a) {
                    if (a.to - a.from >= 16)
                    {
                        out.push_back(Asset{ GetBE(&b[a.from + 4]), GetBE(&b[a.from + 8]),
                                             GetBE(&b[a.from + 12]) });
                    }
                });
            });
        });
        return out;
    }

    void TestFolder(const std::string& arg, U32 expect)
    {
        const U32 kCTOC = ((U32)'C' << 24) | ((U32)'T' << 16) | ((U32)'O' << 8) | 'C';
        bool gc = arg.compare(0, 3, "gc:") == 0;
        fs::path root = gc ? arg.substr(3) : arg;
        int headers = 0, fit = 0, tocs = 0;
        std::error_code ec;
        for (fs::recursive_directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec))
        {
            if (!it->is_regular_file())
            {
                continue;
            }
            std::string ext = it->path().extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
            if (ext != ".hip" && ext != ".hop")
            {
                continue;
            }
            FILE* f = fopen(it->path().string().c_str(), "rb");
            if (f == NULL)
            {
                continue;
            }
            std::vector<U8> b;
            fseek(f, 0, SEEK_END);
            long len = ftell(f);
            fseek(f, 0, SEEK_SET);
            if (len > 0)
            {
                b.resize((size_t)len);
                if (fread(b.data(), 1, b.size(), f) != b.size())
                {
                    b.clear();
                }
            }
            fclose(f);

            for (const Asset& a : Assets(b))
            {
                if (a.type != kCTOC || a.offset > b.size() || a.size > b.size() - a.offset ||
                    a.size < 4)
                {
                    continue;
                }
                std::vector<U8> t(b.begin() + a.offset, b.begin() + a.offset + a.size);
                if (gc && iGCSwapAsset(kCTOC, t.data(), (U32)t.size()) != IGCSWAP_DONE)
                {
                    printf("  %s: CTOC not converted\n", it->path().string().c_str());
                    headers++;
                    continue;
                }
                tocs++;
                U32 count = GetLE(t.data());
                U32 c = 4;
                for (U32 i = 0; i < count && c < t.size(); i++)
                {
                    headers++;
                    U32 r = iCSHeaderTrackSize(&t[c], (U32)(t.size() - c));
                    if (r != expect)
                    {
                        printf("  %s: cutscene %08x: %u-byte tracks\n", it->path().string().c_str(),
                               c + 8 <= t.size() ? GetLE(&t[c + 4]) : 0, r);
                        break;
                    }
                    fit++;
                    c += GetLE(&t[c + 0x1C]);
                }
            }
        }
        printf("%s: %d CTOC, %d cutscene headers, %d with %u-byte tracks\n", arg.c_str(), tocs,
               headers, fit, expect);
        char what[64];
        snprintf(what, sizeof what, "every header in the folder has %u-byte tracks", expect);
        Check(headers > 0 && fit == headers, what);
    }
} // namespace

int main(int argc, char** argv)
{
    Guarded g;
    if (!g.Make())
    {
        printf("FAIL: no guard page\n");
        return 1;
    }

    TestSizes();
    TestBuffers(g);
    TestGameCube(g);
    TestFirstSeen();

    U32 expect = ICS_TRACK_US;
    for (int i = 1; i < argc; i++)
    {
        std::string a = argv[i];
        if (a == "--expect" && i + 1 < argc)
        {
            expect = (U32)atoi(argv[++i]);
        }
        else if (!a.empty() && a != "gc:")
        {
            TestFolder(a, expect);
        }
    }

    printf("%d checks, %d failed\n", sChecks, sFailures);
    return sFailures == 0 ? 0 : 1;
}
