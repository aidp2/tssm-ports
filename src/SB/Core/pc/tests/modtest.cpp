// Checks the mod system by running it: tssm_modtest (CMake target).
//
//     tssm_modtest <asset folder> <scratch folder> [<GameCube files>]
//
// The asset folder is your own extracted Xbox disc (TSSM_ASSETS); the scratch
// folder is where the test writes its mods. Without an asset folder only the
// parts that need no game file run (INI overlays, sound decoding, scanning).
// The GameCube folder (an extracted GameCube disc's files/, or
// TSSM_TEST_GC_ASSETS) adds the GameCube package checks.
//
// What it checks:
//   * INI overlays: replace, repeated keys, add, remove, sections, CRLF.
//   * .txt files for TEXT assets: accents as the game's two-byte characters,
//     Windows-1252 files, punctuation, letters no font draws, modkit's older
//     files; every TEXT of the disc survives modkit extract and back.
//   * Sound decoding: WAV at 8/16/24/32 bits and float, mono, stereo and
//     6-channel; with FFmpeg, a movie's soundtrack.
//   * Package views (iModPackage), against real packages: an asset replaced in
//     place, one too big for its slot (its layer moves), several layers at
//     once, and a sound with its SNDI entry. Each view is read back the way
//     the packer reads it -- layer by layer from the first asset, laysize
//     bytes, every asset at `layer + (d_off - first d_off)` -- and every
//     asset's bytes are compared with what they should be; the DICT, the
//     chunk sizes, the alignments and random reads across extents too.
//   * Tables of contents (iModPkgCheck): every package of both discs holds
//     together; damaged copies (cut short, garbage after the header, a count,
//     a size, a chunk size that wraps around) do not, and are said so quickly.
//   * GameCube packages read through their converted view (iModOpenPackage):
//     a retail one converts, plat.HIP (no assets) is fine with nothing to
//     convert, and cut-short, garbage and damaged copies fail rather than
//     being read as they are; a zero-length file is not a package; a JSP that
//     is neither a clump nor JSPINFO is malformed.
//   * The manager (iMod): two mods, by name and by ID, scoped and not; load
//     order from folder names, priorities and mods.ini; conflicts; enable,
//     disable, move, save; loose files, textures, movies, INI overlays; the
//     global switch; and nothing at all when there are no mods.
//
// Exit code 0 when every check passed.

#include "iGCPackage.h"
#include "iGCSwap.h"
#include "iHost.h"
#include "iMod.h"
#include "iModAudio.h"
#include "iModIni.h"
#include "iModPackage.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

// --- the two settings iMod reads, and the texture hook it installs ----------------

static std::map<std::string, std::string> sConfig;

const char* iConfigGetString(const char* key, const char* def)
{
    std::map<std::string, std::string>::const_iterator it = sConfig.find(key);
    return it != sConfig.end() ? it->second.c_str() : def;
}

S32 iConfigGetBool(const char* key, S32 def)
{
    std::map<std::string, std::string>::const_iterator it = sConfig.find(key);
    if (it == sConfig.end())
    {
        return def;
    }
    return it->second == "on" || it->second == "1" ? 1 : 0;
}

// Local co-op's Player 2 (iConfig.h), when a test says so.
static bool sReadOnly;

bool iConfigReadOnly()
{
    return sReadOnly;
}

void iModTextureInstall()
{
}

// --- checking ----------------------------------------------------------------------------

static int sChecks;
static int sFailures;

#define CHECK(cond, ...)                                                                           \
    do                                                                                             \
    {                                                                                              \
        sChecks++;                                                                                 \
        if (!(cond))                                                                               \
        {                                                                                          \
            sFailures++;                                                                           \
            printf("FAIL %s:%d: %s -- ", __FILE__, __LINE__, #cond);                               \
            printf(__VA_ARGS__);                                                                   \
            printf("\n");                                                                          \
        }                                                                                          \
    } while (0)

static std::string sAssets;
static std::string sScratch;
static std::string sGameCube; // an extracted GameCube disc's files/, or ""

static bool WriteFile(const std::string& path, const void* data, size_t len)
{
    FILE* fp = fopen(path.c_str(), "wb");
    if (fp == NULL)
    {
        return false;
    }
    bool ok = len == 0 || fwrite(data, 1, len, fp) == len;
    return fclose(fp) == 0 && ok;
}

static bool WriteText(const std::string& path, const std::string& text)
{
    return WriteFile(path, text.data(), text.size());
}

static void MakeDirs(const std::string& path)
{
    for (size_t i = 1; i <= path.size(); i++)
    {
        if (i == path.size() || path[i] == '/')
        {
            iHostMakeDir(path.substr(0, i).c_str());
        }
    }
}

static std::vector<U8> ReadRange(FILE* fp, U32 off, U32 size)
{
    std::vector<U8> out(size);
    if (size > 0)
    {
        fseek(fp, (long)off, SEEK_SET);
        size_t got = fread(&out[0], 1, size, fp);
        (void)got;
    }
    return out;
}

static std::vector<U8> ReadView(const iModPkg* pkg, FILE* fp, U32 off, U32 size)
{
    std::vector<U8> out(size);
    if (size > 0)
    {
        iModPkgRead(pkg, fp, off, &out[0], size);
    }
    return out;
}

// --- INI overlays ---------------------------------------------------------------------

static void TestIni()
{
    printf("-- INI overlays\n");
    std::string original = "PATH=.\r\n"
                           "\r\n"
                           "# comment\r\n"
                           "BOOT = BB02\r\n"
                           "LanguageSetting = US\r\n"
                           "LanguageSetting = JP\r\n"
                           "G.TakeDamage = 1 # yes\r\n"
                           "[Sec]\r\n"
                           "a = 1\r\n"
                           "b = 2\r\n";
    std::string overlay = "; a mod's overlay\n"
                          "boot = MNU3\n"
                          "LanguageSetting = UK\n"
                          "NewKey = 5\n"
                          "-G.TakeDamage\n"
                          "[sec]\n"
                          "B = 3\n"
                          "c = 4\n"
                          "[New]\n"
                          "x = y\n";
    std::string expect = "PATH=.\r\n"
                         "\r\n"
                         "# comment\r\n"
                         "boot = MNU3\r\n"
                         "LanguageSetting = UK\r\n"
                         "NewKey = 5\r\n"
                         "[Sec]\r\n"
                         "a = 1\r\n"
                         "B = 3\r\n"
                         "c = 4\r\n"
                         "[New]\r\n"
                         "x = y\r\n";
    std::vector<std::string> log;
    std::string got = iModIniMerge(original, overlay, &log);
    CHECK(got == expect, "merged:\n%s", got.c_str());
    CHECK(log.size() == 7, "%d log lines", (int)log.size());

    // Repeated overlay keys, and a file with no newline at the end.
    got = iModIniMerge("A = 1\nB = 2", "A = x\nA = y\nC = 3\n", NULL);
    CHECK(got == "A = x\nA = y\nB = 2\nC = 3\n", "merged:\n%s", got.c_str());

    // An empty overlay changes nothing.
    CHECK(iModIniMerge(original, "; nothing\n", NULL) == original, "empty overlay");

    std::string modIni = "\xEF\xBB\xBF[mod]\nname = \"Solid Colours\"\nauthor=me\n; c\nversion = 2\n"
                         "[other]\nname = no\n";
    std::vector<iModIniEntry> ini = iModIniRead(modIni.data(), modIni.size());
    CHECK(iModIniGet(ini, "mod", "name", "") == "Solid Colours", "name");
    CHECK(iModIniGet(ini, "MOD", "Author", "") == "me", "author");
    CHECK(iModIniGet(ini, "mod", "version", "") == "2", "version");
    CHECK(iModIniGet(ini, "mod", "missing", "dflt") == "dflt", "default");
    CHECK(iModIniGet(ini, "other", "name", "") == "no", "section");
}

// --- sound decoding -------------------------------------------------------------------

static std::vector<U8> MakeWav(U16 format, U16 channels, U32 rate, U16 bits, U32 frames)
{
    U16 block = (U16)(channels * bits / 8);
    U32 dataLen = frames * block;
    std::vector<U8> w(44 + dataLen);
    U8* p = &w[0];
    memcpy(p, "RIFF", 4);
    U32 v = 36 + dataLen;
    memcpy(p + 4, &v, 4);
    memcpy(p + 8, "WAVEfmt ", 8);
    v = 16;
    memcpy(p + 16, &v, 4);
    memcpy(p + 20, &format, 2);
    memcpy(p + 22, &channels, 2);
    memcpy(p + 24, &rate, 4);
    v = rate * block;
    memcpy(p + 28, &v, 4);
    memcpy(p + 32, &block, 2);
    memcpy(p + 34, &bits, 2);
    memcpy(p + 36, "data", 4);
    memcpy(p + 40, &dataLen, 4);
    for (U32 f = 0; f < frames; f++)
    {
        for (U16 c = 0; c < channels; c++)
        {
            // A known 16-bit value per frame and channel.
            S32 s16 = (S32)((f * 97 + c * 1000) % 60000) - 30000;
            U8* q = p + 44 + f * block + c * (bits / 8);
            switch (bits)
            {
            case 8:
                q[0] = (U8)((s16 >> 8) + 128);
                break;
            case 16:
                q[0] = (U8)s16;
                q[1] = (U8)(s16 >> 8);
                break;
            case 24:
                q[0] = 0;
                q[1] = (U8)s16;
                q[2] = (U8)(s16 >> 8);
                break;
            case 32:
                if (format == 3)
                {
                    float fl = s16 / 32767.0f;
                    memcpy(q, &fl, 4);
                }
                else
                {
                    S32 s32 = s16 << 16;
                    memcpy(q, &s32, 4);
                }
                break;
            }
        }
    }
    return w;
}

static S32 Sample(const iModPcm& pcm, U32 frame, U32 ch)
{
    const U8* p = &pcm.bytes[(frame * pcm.channels + ch) * 2];
    return (S16)(p[0] | (p[1] << 8));
}

static void TestAudio()
{
    printf("-- sound decoding (%s)\n", iModAudioDecoders());
    MakeDirs(sScratch + "/audio");

    struct Case
    {
        U16 format, channels, bits;
        S32 tolerance;
    } cases[] = { { 1, 1, 16, 0 }, { 1, 2, 16, 0 }, { 1, 2, 8, 256 }, { 1, 1, 24, 0 },
                  { 1, 2, 32, 0 }, { 3, 2, 32, 2 } };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
    {
        const Case& c = cases[i];
        std::vector<U8> wav = MakeWav(c.format, c.channels, 22050, c.bits, 500);
        char path[512];
        snprintf(path, sizeof(path), "%s/audio/t%d.wav", sScratch.c_str(), (int)i);
        WriteFile(path, &wav[0], wav.size());

        iModPcm pcm;
        std::string error;
        bool ok = iModDecodeAudio(path, &pcm, &error);
        CHECK(ok, "%s: %s", path, error.c_str());
        if (!ok)
        {
            continue;
        }
        CHECK(pcm.rate == 22050 && pcm.channels == c.channels, "%s: %u Hz x%u", path, pcm.rate,
              pcm.channels);
        CHECK(pcm.bytes.size() == 500u * c.channels * 2, "%s: %u bytes", path,
              (U32)pcm.bytes.size());
        S32 worst = 0;
        for (U32 f = 0; f < 500 && pcm.bytes.size() >= 500u * c.channels * 2; f++)
        {
            for (U32 ch = 0; ch < c.channels; ch++)
            {
                S32 want = (S32)((f * 97 + ch * 1000) % 60000) - 30000;
                S32 d = abs(Sample(pcm, f, ch) - want);
                worst = d > worst ? d : worst;
            }
        }
        CHECK(worst <= c.tolerance, "%s: off by %d", path, worst);
    }

    // Six channels mix down to two.
    {
        std::vector<U8> wav = MakeWav(1, 6, 48000, 16, 100);
        std::string path = sScratch + "/audio/six.wav";
        WriteFile(path, &wav[0], wav.size());
        iModPcm pcm;
        std::string error;
        CHECK(iModDecodeAudio(path.c_str(), &pcm, &error) && pcm.channels == 2 &&
                  pcm.bytes.size() == 100u * 2 * 2,
              "six channels: %s", error.c_str());
    }

    // Not audio at all.
    {
        std::string path = sScratch + "/audio/junk.ogg";
        WriteText(path, "this is not a sound");
        iModPcm pcm;
        std::string error;
        CHECK(!iModDecodeAudio(path.c_str(), &pcm, &error), "junk decoded");
    }

#ifdef TSSM_HAVE_FFMPEG
    // A movie's soundtrack: Bink audio, through FFmpeg.
    if (!sAssets.empty())
    {
        std::string path = sAssets + "/FMV/LogoHI.bik";
        iModPcm pcm;
        std::string error;
        bool ok = iModDecodeAudio(path.c_str(), &pcm, &error);
        CHECK(ok && pcm.channels >= 1 && pcm.rate >= 8000 && pcm.bytes.size() > 48000,
              "%s: %s", path.c_str(), error.c_str());
        printf("   FFmpeg: %s -> %u Hz x%u, %.1f s\n", path.c_str(), pcm.rate, pcm.channels,
               pcm.rate ? pcm.bytes.size() / 2.0 / pcm.channels / pcm.rate : 0.0);
    }
#endif
}

// --- package views --------------------------------------------------------------------

typedef std::map<U32, iModPkgReplacement> Replacements;

static bool MapLookup(void* ctx, const iModPkgAsset& a, iModPkgReplacement* out)
{
    Replacements* r = (Replacements*)ctx;
    Replacements::const_iterator it = r->find(a.id);
    if (it == r->end())
    {
        return false;
    }
    *out = it->second;
    return true;
}

static U32 LowBit(U32 v)
{
    return v == 0 ? 0x800 : (v & (~v + 1));
}

// Reads the view the way the packer would and compares every asset.
static void VerifyView(const std::string& path, const iModPkg* pkg,
                       const std::map<U32, std::vector<U8> >& expect, const char* label)
{
    FILE* fp = fopen(path.c_str(), "rb");
    CHECK(fp != NULL, "%s", path.c_str());
    if (fp == NULL)
    {
        return;
    }

    iModPkgToc orig, mod;
    CHECK(iModPkgReadToc(fp, NULL, &orig), "%s: original TOC", label);
    CHECK(iModPkgReadToc(fp, pkg, &mod), "%s: modded TOC", label);
    CHECK(orig.assets.size() == mod.assets.size() && orig.layers.size() == mod.layers.size(),
          "%s: %d/%d assets, %d/%d layers", label, (int)orig.assets.size(),
          (int)mod.assets.size(), (int)orig.layers.size(), (int)mod.layers.size());
    if (orig.assets.size() != mod.assets.size() || orig.layers.size() != mod.layers.size())
    {
        fclose(fp);
        return;
    }

    // The chunks: HIPA, then PACK DICT STRM, STRM and DPAK running to the end.
    {
        std::vector<U8> h = ReadView(pkg, fp, 0, 8);
        CHECK(memcmp(&h[0], "HIPA", 4) == 0, "%s: HIPA", label);
        U32 pos = 8;
        U32 strmEnd = 0;
        while (pos + 8 <= mod.fileSize)
        {
            h = ReadView(pkg, fp, pos, 8);
            U32 size = (h[4] << 24) | (h[5] << 16) | (h[6] << 8) | h[7];
            if (memcmp(&h[0], "STRM", 4) == 0)
            {
                strmEnd = pos + 8 + size;
            }
            pos += 8 + size;
        }
        CHECK(strmEnd == mod.fileSize && pos == mod.fileSize, "%s: STRM ends at %X, file at %X",
              label, strmEnd, mod.fileSize);
    }

    S32 moved = 0;
    for (size_t i = 0; i < mod.assets.size(); i++)
    {
        const iModPkgTocAsset& o = orig.assets[i];
        const iModPkgTocAsset& m = mod.assets[i];
        CHECK(o.id == m.id && o.type == m.type && o.name == m.name && o.layer == m.layer &&
                  o.flags == m.flags,
              "%s: asset %d header", label, (int)i);

        std::map<U32, std::vector<U8> >::const_iterator e = expect.find(o.id);
        std::vector<U8> want = e != expect.end() ? e->second : ReadRange(fp, o.off, o.size);
        std::vector<U8> got = ReadView(pkg, fp, m.off, m.size);
        CHECK(m.size == want.size() && got == want, "%s: %08X '%s' bytes (%u vs %u)", label,
              o.id, o.name.c_str(), m.size, (U32)want.size());

        if (m.off != o.off)
        {
            moved++;
            U32 align = LowBit(o.off) > 0x800 ? 0x800 : LowBit(o.off);
            CHECK(m.off % align == 0, "%s: %08X moved to %X, was aligned to %X", label, o.id,
                  m.off, align);
            CHECK(m.off >= orig.fileSize, "%s: %08X moved inside the original file", label,
                  o.id);
        }
    }

    // Layer by layer, as PKR_LoadStep_Async and PKR_updateLayerAssets read them.
    for (size_t l = 0; l < mod.layers.size(); l++)
    {
        const std::vector<S32>& as = mod.layers[l].assets;
        if (as.empty())
        {
            continue;
        }
        U32 laysize = iModPkgLayerSize(mod, (S32)l);
        const iModPkgTocAsset& first = mod.assets[as[0]];
        CHECK(first.off % 32 == 0, "%s: layer %d at %X", label, (int)l, first.off);
        std::vector<U8> layer = ReadView(pkg, fp, first.off, laysize);
        for (size_t k = 0; k < as.size(); k++)
        {
            const iModPkgTocAsset& a = mod.assets[as[k]];
            U32 rel = a.off - first.off;
            CHECK(a.off >= first.off && rel + a.size <= laysize, "%s: %08X outside its layer",
                  label, a.id);
            if (k + 1 < as.size())
            {
                CHECK(a.off + a.size + a.pad == mod.assets[as[k + 1]].off,
                      "%s: %08X pad %u does not reach the next asset", label, a.id, a.pad);
            }
            if (rel + a.size <= laysize)
            {
                std::map<U32, std::vector<U8> >::const_iterator e = expect.find(a.id);
                const iModPkgTocAsset& o = orig.assets[as[k]];
                std::vector<U8> want = e != expect.end() ? e->second : ReadRange(fp, o.off, o.size);
                CHECK(a.size == want.size() &&
                          (a.size == 0 || memcmp(&layer[rel], &want[0], a.size) == 0),
                      "%s: %08X wrong in its layer", label, a.id);
            }
        }
    }

    // Random reads across extents agree with one read of the whole view.
    {
        std::vector<U8> whole = ReadView(pkg, fp, 0, mod.fileSize);
        U32 seed = 12345;
        bool same = true;
        for (int i = 0; i < 2000 && same; i++)
        {
            seed = seed * 1103515245 + 12345;
            U32 off = (seed >> 8) % mod.fileSize;
            seed = seed * 1103515245 + 12345;
            U32 len = 1 + (seed >> 8) % 0x3000;
            std::vector<U8> part = ReadView(pkg, fp, off, len);
            for (U32 j = 0; j < len && same; j++)
            {
                U8 want = off + j < mod.fileSize ? whole[off + j] : 0;
                same = part[j] == want;
            }
        }
        CHECK(same, "%s: random reads", label);
    }

    printf("   %s: %d assets, %d layers, %d replaced, %d moved, %u -> %u bytes\n", label,
           (int)mod.assets.size(), (int)mod.layers.size(), (int)iModPkgReplacedCount(pkg),
           moved, orig.fileSize, mod.fileSize);
    fclose(fp);
}

static const iModPkgTocAsset* FindAsset(const iModPkgToc& toc, const char* name)
{
    for (size_t i = 0; i < toc.assets.size(); i++)
    {
        if (toc.assets[i].name == name)
        {
            return &toc.assets[i];
        }
    }
    return NULL;
}

static std::vector<U8> Pattern(size_t n, U8 seed)
{
    std::vector<U8> v(n);
    for (size_t i = 0; i < n; i++)
    {
        v[i] = (U8)(seed + i * 7);
    }
    return v;
}

static void TestPackages()
{
    printf("-- package views\n");
    std::string fontUS = sAssets + "/font_US.hip";
    std::string font = sAssets + "/font.HIP";
    std::string boot = sAssets + "/boot.HIP";

    iModPkgToc tocUS, tocFont, tocBoot;
    FILE* fp = fopen(fontUS.c_str(), "rb");
    CHECK(fp != NULL && iModPkgReadToc(fp, NULL, &tocUS), "%s", fontUS.c_str());
    if (fp)
        fclose(fp);
    fp = fopen(font.c_str(), "rb");
    CHECK(fp != NULL && iModPkgReadToc(fp, NULL, &tocFont), "%s", font.c_str());
    if (fp)
        fclose(fp);
    fp = fopen(boot.c_str(), "rb");
    CHECK(fp != NULL && iModPkgReadToc(fp, NULL, &tocBoot), "%s", boot.c_str());
    if (fp)
        fclose(fp);

    const iModPkgTocAsset* loading = FindAsset(tocUS, "startup_loading_text");
    const iModPkgTocAsset* cont = FindAsset(tocUS, "text_menu_continue");
    const iModPkgTocAsset* bkg = FindAsset(tocFont, "ui_loading_bkg");
    const iModPkgTocAsset* btn = FindAsset(tocFont, "pad_button1");
    const iModPkgTocAsset* snd = FindAsset(tocBoot, "genenemy_throw.WAV");
    CHECK(loading && cont && bkg && btn && snd, "the assets these tests use");
    if (!(loading && cont && bkg && btn && snd))
    {
        return;
    }

    // Nothing replaced: no view.
    {
        Replacements none;
        CHECK(iModPkgBuild(fontUS.c_str(), MapLookup, &none, NULL) == NULL, "empty view");
    }

    // In place: a TEXT no bigger than its slot.
    {
        Replacements r;
        r[loading->id].bytes = Pattern(loading->size > 4 ? loading->size - 4 : 1, 1);
        std::map<U32, std::vector<U8> > expect;
        expect[loading->id] = r[loading->id].bytes;
        std::vector<std::string> log;
        iModPkg* pkg = iModPkgBuild(fontUS.c_str(), MapLookup, &r, &log);
        CHECK(pkg != NULL && iModPkgMovedLayers(pkg) == 0 && iModPkgSize(pkg) == tocUS.fileSize,
              "in place");
        if (pkg)
        {
            VerifyView(fontUS, pkg, expect, "font_US in place");
            iModPkgRelease(pkg);
        }
    }

    // Too big for its slot: the layer moves to the end.
    {
        Replacements r;
        r[cont->id].bytes = Pattern(cont->size + cont->pad + 1000, 2);
        r[loading->id].bytes = Pattern(3, 3);
        std::map<U32, std::vector<U8> > expect;
        expect[cont->id] = r[cont->id].bytes;
        expect[loading->id] = r[loading->id].bytes;
        iModPkg* pkg = iModPkgBuild(fontUS.c_str(), MapLookup, &r, NULL);
        CHECK(pkg != NULL && iModPkgMovedLayers(pkg) == 1 && iModPkgSize(pkg) > tocUS.fileSize &&
                  iModPkgSize(pkg) % 0x800 == 0,
              "moved");
        if (pkg)
        {
            VerifyView(fontUS, pkg, expect, "font_US moved");
            iModPkgRelease(pkg);
        }
    }

    // Textures: one bigger (moves its layer), one smaller (in place, another layer).
    {
        Replacements r;
        r[bkg->id].bytes = Pattern(bkg->size * 2, 4);
        r[btn->id].bytes = Pattern(100, 5);
        std::map<U32, std::vector<U8> > expect;
        expect[bkg->id] = r[bkg->id].bytes;
        expect[btn->id] = r[btn->id].bytes;
        iModPkg* pkg = iModPkgBuild(font.c_str(), MapLookup, &r, NULL);
        CHECK(pkg != NULL && iModPkgReplacedCount(pkg) == 2, "font textures");
        if (pkg)
        {
            VerifyView(font, pkg, expect, "font textures");
            iModPkgRelease(pkg);
        }
    }

    // A sound, decoded PCM, twice its old size: the SRAM layer moves (2 KB
    // alignment kept) and the SNDI entry is rewritten.
    {
        Replacements r;
        iModPkgReplacement& s = r[snd->id];
        s.bytes = Pattern(snd->size * 3 + 6, 6);
        s.pcm = true;
        s.channels = 2;
        s.rate = 32000;
        iModPkg* pkg = iModPkgBuild(boot.c_str(), MapLookup, &r, NULL);
        CHECK(pkg != NULL, "sound view");
        if (pkg)
        {
            FILE* f = fopen(boot.c_str(), "rb");
            iModPkgToc mod;
            iModPkgReadToc(f, pkg, &mod);
            std::map<U32, std::vector<U8> > expect;
            expect[snd->id] = s.bytes;
            bool patched = false;
            for (size_t i = 0; i < mod.assets.size(); i++)
            {
                if (mod.assets[i].type != 0x534E4449) // 'SNDI'
                {
                    continue;
                }
                std::vector<U8> table = ReadView(pkg, f, mod.assets[i].off, mod.assets[i].size);
                std::vector<U8> before = ReadRange(f, tocBoot.assets[i].off, tocBoot.assets[i].size);
                for (size_t e = 12; e + 44 <= table.size(); e += 44)
                {
                    U32 aid;
                    memcpy(&aid, &table[e + 0x18], 4);
                    if (aid != snd->id)
                    {
                        CHECK(memcmp(&table[e], &before[e], 44) == 0, "other SNDI entry changed");
                        continue;
                    }
                    U16 tag, ch, block, bits;
                    U32 rate, avg, dsize;
                    memcpy(&tag, &table[e], 2);
                    memcpy(&ch, &table[e + 2], 2);
                    memcpy(&rate, &table[e + 4], 4);
                    memcpy(&avg, &table[e + 8], 4);
                    memcpy(&block, &table[e + 12], 2);
                    memcpy(&bits, &table[e + 14], 2);
                    memcpy(&dsize, &table[e + 0x14], 4);
                    CHECK(tag == 1 && ch == 2 && rate == 32000 && avg == 128000 && block == 4 &&
                              bits == 16 && dsize == s.bytes.size(),
                          "SNDI entry: tag %u ch %u rate %u avg %u block %u bits %u size %u", tag,
                          ch, rate, avg, block, bits, dsize);
                    patched = true;
                }
                expect[mod.assets[i].id] = table;
            }
            CHECK(patched, "no SNDI entry for the sound");
            const iModPkgTocAsset* moved = FindAsset(mod, "genenemy_throw.WAV");
            CHECK(moved != NULL && moved->off % 0x800 == 0, "sound alignment");
            fclose(f);
            VerifyView(boot, pkg, expect, "boot sound");
            iModPkgRelease(pkg);
        }
    }

    // Not a package.
    {
        Replacements r;
        r[1].bytes = Pattern(4, 7);
        CHECK(iModPkgBuild((sAssets + "/sb04.ini").c_str(), MapLookup, &r, NULL) == NULL,
              "an INI as a package");
    }
}

// --- tables of contents and GameCube packages -------------------------------------------

static std::vector<U8> ReadAll(const std::string& path)
{
    std::vector<U8> out;
    FILE* fp = fopen(path.c_str(), "rb");
    if (fp == NULL)
    {
        return out;
    }
    fseek(fp, 0, SEEK_END);
    long len = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (len > 0)
    {
        out.resize((size_t)len);
        if (fread(&out[0], 1, out.size(), fp) != out.size())
        {
            out.clear();
        }
    }
    fclose(fp);
    return out;
}

static U32 Be32(const U8* p)
{
    return ((U32)p[0] << 24) | ((U32)p[1] << 16) | ((U32)p[2] << 8) | (U32)p[3];
}

static void PutBe32(U8* p, U32 v)
{
    p[0] = (U8)(v >> 24);
    p[1] = (U8)(v >> 16);
    p[2] = (U8)(v >> 8);
    p[3] = (U8)v;
}

// The offset of the first chunk `id` at or after `from` in a package's bytes,
// by search (the chunks are where the packer put them): 0 when there is none.
static U32 FindChunk(const std::vector<U8>& b, const char* id, U32 from = 8)
{
    for (U32 i = from; i + 8 <= b.size(); i++)
    {
        if (memcmp(&b[i], id, 4) == 0)
        {
            return i;
        }
    }
    return 0;
}

static std::vector<std::string> PackagesUnder(const std::string& root)
{
    std::vector<std::string> out;
    std::error_code ec;
    for (std::filesystem::recursive_directory_iterator it(root, ec), end; !ec && it != end;
         it.increment(ec))
    {
        if (!it->is_regular_file(ec))
        {
            continue;
        }
        std::string ext = it->path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
        if (ext == ".hip" || ext == ".hop")
        {
            out.push_back(it->path().generic_string());
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

// Every package under `root` holds together.
static void CheckDisc(const std::string& root, bool exact, const char* label)
{
    std::vector<std::string> pkgs = PackagesUnder(root);
    int ok = 0;
    for (size_t i = 0; i < pkgs.size(); i++)
    {
        std::string why;
        bool good = iModPkgCheck(pkgs[i].c_str(), exact, &why);
        CHECK(good, "%s: %s: %s", label, pkgs[i].c_str(), why.c_str());
        ok += good;
    }
    CHECK(!pkgs.empty(), "%s: no packages under %s", label, root.c_str());
    printf("   %s: %d of %d packages hold together\n", label, ok, (int)pkgs.size());
}

// A damaged copy of `bytes`, written under the scratch folder as `name`: false
// from iModPkgCheck (with a reason), quickly, and, as a GameCube package, a
// failure from iModOpenPackage rather than the file read as it is.
static void CheckDamaged(const std::vector<U8>& bytes, const std::string& name, bool gamecube)
{
    std::string path = sScratch + "/gc/" + name;
    CHECK(WriteFile(path, bytes.empty() ? NULL : &bytes[0], bytes.size()), "write %s", name.c_str());

    std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
    std::string why;
    bool good = iModPkgCheck(path.c_str(), gamecube, &why);
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    CHECK(!good && !why.empty(), "%s: iModPkgCheck said it holds together", name.c_str());
    CHECK(ms < 2000.0, "%s: the check took %.0f ms", name.c_str(), ms);
    printf("   %s: refused (%.1f ms): %s\n", name.c_str(), ms, why.c_str());

    if (gamecube)
    {
        bool failed = false;
        iModPkg* view = iModOpenPackage(path.c_str(), true, &failed);
        CHECK(failed && view == NULL, "%s: the GameCube view did not fail", name.c_str());
        iModPkgRelease(view);
    }
}

static void TestGameCubePackages()
{
    printf("-- tables of contents and GameCube packages\n");
    MakeDirs(sScratch + "/gc");

    if (!sAssets.empty())
    {
        CheckDisc(sAssets, false, "Xbox disc");
        CheckDisc(sAssets, true, "Xbox disc, exact counts");
    }
    if (sGameCube.empty())
    {
        printf("   no GameCube folder: the GameCube checks are skipped\n");
        return;
    }
    CheckDisc(sGameCube, true, "GameCube disc");

    // A retail level package converts; plat.HIP (no assets) has nothing to
    // convert and is not a failure.
    std::string jk01 = sGameCube + "/JK/jk01.HIP";
    std::string jk01hop = sGameCube + "/JK/jk01.HOP";
    std::string plat = sGameCube + "/plat.HIP";
    {
        bool failed = true;
        iModPkg* view = iModOpenPackage(jk01.c_str(), true, &failed);
        CHECK(!failed && view != NULL, "jk01.HIP: converted view");
        iModPkgRelease(view);
        failed = true;
        view = iModOpenPackage(plat.c_str(), true, &failed);
        CHECK(!failed && view == NULL, "plat.HIP: a package with nothing to convert");
        iModPkgRelease(view);
    }

    std::vector<U8> hip = ReadAll(jk01);
    std::vector<U8> hop = ReadAll(jk01hop);
    CHECK(hip.size() > 0x10000 && hop.size() > 0x10000, "jk01.HIP and jk01.HOP");
    if (hip.size() <= 0x10000 || hop.size() <= 0x10000)
    {
        return;
    }

    // Cut short.
    CheckDamaged(std::vector<U8>(hip.begin(), hip.begin() + hip.size() / 2), "trunc.HIP", true);
    CheckDamaged(std::vector<U8>(hop.begin(), hop.begin() + hop.size() * 3 / 10), "trunc.HOP", true);

    // Garbage after the first 0x200 bytes (the PACK and the start of the DICT).
    {
        std::vector<U8> b = hip;
        U32 seed = 1;
        for (size_t i = 0x200; i < b.size(); i++)
        {
            seed = seed * 1103515245 + 12345;
            b[i] = (U8)(seed >> 16);
        }
        CheckDamaged(b, "garbage.HIP", true);
    }

    // One AHDR's size made huge: refused before anything is allocated.
    {
        std::vector<U8> b = hip;
        U32 ahdr = FindChunk(b, "AHDR");
        for (int n = 0; n < 100 && ahdr != 0; n++)
        {
            ahdr = FindChunk(b, "AHDR", ahdr + 8);
        }
        CHECK(ahdr != 0, "an AHDR to damage");
        if (ahdr != 0)
        {
            PutBe32(&b[ahdr + 8 + 12], 0x7FFFFFF0);
            CheckDamaged(b, "ahdrsize.HIP", true);
        }
    }

    // PCNT's asset count one more than the AHDRs.
    {
        std::vector<U8> b = hip;
        U32 pcnt = FindChunk(b, "PCNT");
        CHECK(pcnt != 0, "PCNT");
        if (pcnt != 0)
        {
            PutBe32(&b[pcnt + 8], Be32(&b[pcnt + 8]) + 1);
            CheckDamaged(b, "pcnt.HIP", true);
        }
    }

    // A chunk inside STRM whose size wraps the walk around (it used to loop
    // forever); the same in an Xbox package.
    {
        std::vector<U8> b = hip;
        U32 strm = FindChunk(b, "STRM");
        CHECK(strm != 0 && memcmp(&b[strm + 8], "DHDR", 4) == 0, "STRM starting with DHDR");
        if (strm != 0)
        {
            PutBe32(&b[strm + 12], 0xFFFFFFF8);
            CheckDamaged(b, "strmwrap.HIP", true);
        }
        if (!sAssets.empty())
        {
            std::vector<U8> x = ReadAll(sAssets + "/JK/jk01.HIP");
            U32 xs = FindChunk(x, "STRM");
            if (xs != 0 && memcmp(&x[xs + 8], "DHDR", 4) == 0)
            {
                PutBe32(&x[xs + 12], 0xFFFFFFF8);
                CheckDamaged(x, "strmwrap_xbox.HIP", false);
            }
        }
    }

    // A layer naming an asset that is not there.
    {
        std::vector<U8> b = hip;
        U32 lhdr = FindChunk(b, "LHDR");
        while (lhdr != 0 && Be32(&b[lhdr + 12]) == 0)
        {
            lhdr = FindChunk(b, "LHDR", lhdr + 8);
        }
        CHECK(lhdr != 0, "an LHDR with assets");
        if (lhdr != 0)
        {
            PutBe32(&b[lhdr + 16], 0xDEADBEEF);
            CheckDamaged(b, "lhdr.HIP", true);
        }
    }

    // Not a package: empty, and not starting with HIPA.
    {
        CHECK(iGCPackagePlatform(NULL, 0, NULL, 0, NULL, 0) == IGCPLAT_NONE, "no bytes");
        U8 none[16] = { 0 };
        CHECK(iGCPackagePlatform(none, 0, NULL, 0, NULL, 0) == IGCPLAT_NOTPACKAGE, "empty");
        CHECK(iGCPackagePlatform(none, sizeof(none), NULL, 0, NULL, 0) == IGCPLAT_NOTPACKAGE,
              "zeros");
        CHECK(iGCPackagePlatform(&hip[0], 512, NULL, 0, NULL, 0) == IGCPLAT_GAMECUBE, "jk01.HIP");
        // The PS2 disc's PLAT, and one id the port does not read.
        static const U8 ps2[] = { 'H', 'I', 'P', 'A', 0, 0, 0, 0, 'P', 'A', 'C', 'K', 0, 0, 0, 20,
                                  'P', 'L', 'A', 'T', 0, 0, 0, 12, 'P', 'S', '2', 0, 'U', 'S', 0, 0,
                                  'N', 'T', 'S', 'C' };
        char id[8];
        char region[8];
        CHECK(iGCPackagePlatform(ps2, sizeof(ps2), id, sizeof(id), region, sizeof(region)) ==
                      IGCPLAT_PS2 &&
                  strcmp(id, "PS2") == 0 && strcmp(region, "US") == 0,
              "PS2 PLAT");
        U8 other[sizeof(ps2)];
        memcpy(other, ps2, sizeof(ps2));
        other[26] = '3';
        CHECK(iGCPackagePlatform(other, sizeof(other), NULL, 0, NULL, 0) == IGCPLAT_OTHER, "PS3 PLAT");
        std::string empty = sScratch + "/gc/empty.HIP";
        CHECK(WriteFile(empty, NULL, 0), "write empty.HIP");
        std::string why;
        CHECK(!iModPkgCheck(empty.c_str(), false, &why), "empty.HIP holds together");
        bool failed = false;
        iModPkg* view = iModOpenPackage(empty.c_str(), true, &failed);
        CHECK(failed && view == NULL, "empty.HIP as a GameCube package did not fail");
        iModPkgRelease(view);
    }

    // JSP: a clump is left as it is, JSPINFO is converted, anything else is
    // malformed.
    {
        iModPkgToc toc;
        FILE* fp = fopen(jk01hop.c_str(), "rb");
        bool have = fp != NULL && iModPkgReadToc(fp, NULL, &toc);
        if (fp)
        {
            fclose(fp);
        }
        CHECK(have, "jk01.HOP's table of contents");
        int clumps = 0, infos = 0, damaged = 0;
        for (size_t i = 0; have && i < toc.assets.size(); i++)
        {
            const iModPkgTocAsset& a = toc.assets[i];
            if (a.type != 0x4A535020 || a.size < 16 || a.off + a.size > hop.size()) // 'JSP '
            {
                continue;
            }
            std::vector<U8> j(hop.begin() + a.off, hop.begin() + a.off + a.size);
            iGCSwapResult r = iGCSwapCheck(a.type, &j[0], a.size);
            if (j[0] == 0x10 && j[1] == 0 && j[2] == 0 && j[3] == 0)
            {
                CHECK(r == IGCSWAP_ASIS, "JSP clump %08X: %d", a.id, (int)r);
                clumps++;
            }
            else
            {
                CHECK(r == IGCSWAP_DONE, "JSPINFO %08X: %d", a.id, (int)r);
                infos++;
            }
            j[1] ^= 0x60; // 0xBEEF01 becomes 0xBE8F01, a clump's 0x10 becomes 0x6010
            r = iGCSwapCheck(a.type, &j[0], a.size);
            CHECK(r == IGCSWAP_MALFORMED, "damaged JSP %08X: %d", a.id, (int)r);
            damaged++;
        }
        CHECK(clumps > 0 && infos > 0, "JSP clumps %d, JSPINFO %d", clumps, infos);
        printf("   JSP: %d clump(s) as they are, %d JSPINFO converted, %d damaged malformed\n",
               clumps, infos, damaged);

        // MODL: every model holds together; a damaged one fails the package
        // instead of reaching the game (iGCPackageModelFits).
        int models = 0, refused = 0;
        U32 firstModel = 0, firstSize = 0;
        for (size_t i = 0; have && i < toc.assets.size(); i++)
        {
            const iModPkgTocAsset& a = toc.assets[i];
            if (a.type != 0x4D4F444C || a.size < 64 || a.off + a.size > hop.size()) // 'MODL'
            {
                continue;
            }
            std::vector<U8> m(hop.begin() + a.off, hop.begin() + a.off + a.size);
            CHECK(iGCPackageModelFits(&m[0], a.size), "MODL %08X does not fit", a.id);
            models++;
            if (firstModel == 0)
            {
                firstModel = a.off;
                firstSize = a.size;
            }

            std::vector<U8> b = m;
            memset(&b[0], 0xEE, 24); // the clump and struct headers
            refused += !iGCPackageModelFits(&b[0], a.size);
            refused += !iGCPackageModelFits(&m[0], a.size / 2); // cut short
            b = m;
            b[24] ^= 0x01; // the clump's atomic count off by one
            refused += !iGCPackageModelFits(&b[0], a.size);
        }
        CHECK(models > 0 && refused == models * 3, "MODL: %d models, %d of %d damaged refused",
              models, refused, models * 3);
        printf("   MODL: %d model(s) hold together, %d of %d damaged copies refused\n", models,
               refused, models * 3);
        CHECK(!iGCPackageModelFits(NULL, 0) && !iGCPackageModelFits(&hop[0], 11),
              "MODL: no bytes, or too few");

        if (firstModel != 0)
        {
            std::vector<U8> b = hop;
            memset(&b[firstModel], 0xEE, 24);
            std::string path = sScratch + "/gc/modl.HOP";
            CHECK(WriteFile(path, &b[0], b.size()), "write modl.HOP");
            bool failed = false;
            iModPkg* view = iModOpenPackage(path.c_str(), true, &failed);
            CHECK(failed && view == NULL, "modl.HOP: a damaged model did not fail the package");
            iModPkgRelease(view);
            printf("   modl.HOP (one model's first 24 bytes 0xEE, %u bytes): refused\n",
                   firstSize);
        }
    }
}

// --- the manager ---------------------------------------------------------------------

// --- .txt files for TEXT assets ----------------------------------------------------------

static std::string Hex(const std::vector<U8>& v)
{
    std::string s;
    char b[4];
    for (size_t i = 0; i < v.size(); i++)
    {
        snprintf(b, sizeof(b), "%02X ", v[i]);
        s += b;
    }
    return s;
}

// The TEXT asset iModEncodeText makes of `utf8`; *missing gets its list.
static std::vector<U8> Encode(const std::string& utf8, std::string* missing = NULL)
{
    U32 size = 0;
    char undrawable[256] = "";
    U8* p = iModEncodeText((const U8*)utf8.data(), (U32)utf8.size(), &size, undrawable,
                           sizeof(undrawable));
    std::vector<U8> out;
    if (p != NULL)
    {
        out.assign(p, p + size);
        free(p);
    }
    if (missing != NULL)
    {
        *missing = undrawable;
    }
    return out;
}

// A TEXT asset of `chars` (the game's bytes), as the port builds one.
static std::vector<U8> TextAsset(const std::string& chars)
{
    std::vector<U8> v(4 + ((chars.size() + 1 + 3) & ~(size_t)3), 0);
    v[0] = (U8)chars.size();
    v[1] = (U8)(chars.size() >> 8);
    memcpy(&v[4], chars.data(), chars.size());
    return v;
}

static void AppendUtf8(std::string* s, U32 cp)
{
    if (cp < 0x80)
    {
        *s += (char)cp;
    }
    else if (cp < 0x800)
    {
        *s += (char)(0xC0 | (cp >> 6));
        *s += (char)(0x80 | (cp & 0x3F));
    }
    else
    {
        *s += (char)(0xE0 | (cp >> 12));
        *s += (char)(0x80 | ((cp >> 6) & 0x3F));
        *s += (char)(0x80 | (cp & 0x3F));
    }
}

// A TEXT asset's characters as `modkit.py extract` writes them (its text_of):
// a pair is one letter, Windows-1252's for codes 0x80-0x9F.
static std::string ExtractLikeModkit(const U8* p, U32 n)
{
    static const U16 kCp1252[32] = { 0x20AC, 0,      0x201A, 0x0192, 0x201E, 0x2026, 0x2020,
                                     0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0,
                                     0x017D, 0,      0,      0x2018, 0x2019, 0x201C, 0x201D,
                                     0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A,
                                     0x0153, 0,      0x017E, 0x0178 };
    std::string s;
    for (U32 i = 0; i < n;)
    {
        U8 c = p[i];
        if (c < 0x80 || i + 1 >= n)
        {
            AppendUtf8(&s, c);
            i++;
            continue;
        }
        U32 code = ((c & 0x7F) << 7) | (p[i + 1] & 0x7F);
        U32 letter = code >= 0xA0 && code < 0x100 ? code :
                     code >= 0x80 && code < 0xA0  ? kCp1252[code - 0x80] :
                                                    0;
        if (letter != 0)
        {
            AppendUtf8(&s, letter);
        }
        else
        {
            AppendUtf8(&s, c);
            AppendUtf8(&s, p[i + 1]);
        }
        i += 2;
    }
    return s;
}

static void TestText()
{
    printf("-- .txt files for TEXT assets\n");

    // ASCII and the game's markup as they are; a BOM and one line end dropped.
    CHECK(Encode("Load Game") == TextAsset("Load Game"), "ASCII");
    CHECK(Encode("\xEF\xBB\xBF{i:text_button_center_01} Go\r\n") ==
              TextAsset("{i:text_button_center_01} Go"),
          "BOM, markup, CRLF");
    CHECK(Encode("") == TextAsset(""), "empty");

    // Each letter above ASCII as the game's two bytes (xFont.cpp's
    // nextCharacter), the way the discs store the copyright sign (81 A9).
    std::string missing = "x";
    std::vector<U8> v = Encode("D\xC3\xA9j\xC3\xA0 \xC3\x89t\xC3\xA9 \xC3\x87" "a", &missing);
    CHECK(v == TextAsset("D\x81\xE9j\x81\xE0 \x81\xC9t\x81\xE9 \x81\xC7" "a"), "accents: %s",
          Hex(v).c_str());
    CHECK(missing.empty(), "accents the font draws are not listed: '%s'", missing.c_str());
    v = Encode("\xC2\xA9 \xC2\xAE \xE2\x84\xA2");
    CHECK(v == TextAsset("\x81\xA9 \x81\xAE \x81\x99"), "(c) (R) TM: %s", Hex(v).c_str());

    // A file saved as Windows-1252 rather than UTF-8 reads as it looks.
    v = Encode("Caf\xE9 \x99");
    CHECK(v == TextAsset("Caf\x81\xE9 \x81\x99"), "Windows-1252 file: %s", Hex(v).c_str());
    // Even where a capital and the curly quote after it look like one UTF-8
    // letter (C9 94 would be U+0254, C7 AA U+01EA): the file as a whole is
    // not UTF-8.
    v = Encode("\x93\xC9\x94 \xC7\xAA");
    CHECK(v == TextAsset("\"\x81\xC9\" \x81\xC7\x81\xAA"), "Windows-1252 capital, quote: %s",
          Hex(v).c_str());

    // Editors' punctuation becomes ASCII.
    v = Encode("\xE2\x80\x9CIt\xE2\x80\x99s\xE2\x80\x9D \xE2\x80\x93 ok\xE2\x80\xA6");
    CHECK(v == TextAsset("\"It's\" - ok..."), "punctuation: %s", Hex(v).c_str());

    // Letters no font draws are kept (the game skips them) and listed once;
    // anything past U+00FF has no game code at all and is dropped.
    v = Encode("Op\xC3\xA7\xC3\xB5" "es n\xC3\xA3o \xC3\xA3 \xE6\x97\xA5", &missing);
    CHECK(v == TextAsset("Op\x81\xE7\x81\xF5" "es n\x81\xE3o \x81\xE3 "), "undrawable: %s",
          Hex(v).c_str());
    CHECK(missing == "\xC3\xB5 \xC3\xA3 \xE6\x97\xA5", "undrawable list: '%s'", missing.c_str());

    // What modkit wrote before it read pairs: U+0081 then the letter.
    v = Encode("\xC2\x81\xC2\xA9 2004 \xC2\x81\xC3\xA9");
    CHECK(v == TextAsset("\x81\xA9 2004 \x81\xE9"), "old modkit pairs: %s", Hex(v).c_str());

    // Every TEXT asset of the Xbox disc, written out the way modkit extracts it
    // and read back, is the same characters. TSSM_TEST_MODKIT_TEXT names the
    // files modkit_text_check wrote with modkit itself (ctest runs it first):
    // then those are read back, and each has to match ExtractLikeModkit.
    if (sAssets.empty())
    {
        return;
    }
    std::string modkitText =
        getenv("TSSM_TEST_MODKIT_TEXT") != NULL ? getenv("TSSM_TEST_MODKIT_TEXT") : "";
    std::replace(modkitText.begin(), modkitText.end(), '\\', '/');
    if (!modkitText.empty() && !iHostPathExists((modkitText + "/done").c_str()))
    {
        printf("   no files from modkit_text_check in %s: the round trip uses this test's copy "
               "of modkit's text_of only\n",
               modkitText.c_str());
        modkitText.clear();
    }
    std::vector<std::string> pkgs = PackagesUnder(sAssets);
    int texts = 0;
    int same = 0;
    int skipped = 0;
    int fromModkit = 0;
    for (size_t p = 0; p < pkgs.size(); p++)
    {
        std::string folder;
        if (!modkitText.empty())
        {
            std::string rel = pkgs[p].substr(std::min(pkgs[p].size(), sAssets.size()));
            rel.erase(0, rel.find_first_not_of('/'));
            std::replace(rel.begin(), rel.end(), '/', '~');
            folder = modkitText + "/" + rel;
        }
        std::vector<U8> bytes = ReadAll(pkgs[p]);
        iModPkgToc toc;
        FILE* fp = fopen(pkgs[p].c_str(), "rb");
        bool ok = fp != NULL && iModPkgReadToc(fp, NULL, &toc);
        if (fp != NULL)
        {
            fclose(fp);
        }
        if (!ok)
        {
            continue;
        }
        for (size_t i = 0; i < toc.assets.size(); i++)
        {
            const iModPkgTocAsset& a = toc.assets[i];
            if (a.type != 0x54455854 || a.size < 4 || (size_t)a.off + a.size > bytes.size())
            {
                continue;
            }
            const U8* d = &bytes[a.off];
            U32 n = d[0] | (d[1] << 8) | (d[2] << 16) | ((U32)d[3] << 24);
            if (n > a.size - 4)
            {
                continue;
            }
            texts++;
            // A .txt loses one line end at its end, by design.
            if (n > 0 && (d[4 + n - 1] == '\n' || d[4 + n - 1] == '\r'))
            {
                skipped++;
                continue;
            }
            std::string utf8 = ExtractLikeModkit(d + 4, n);
            if (!folder.empty())
            {
                char name[16];
                snprintf(name, sizeof(name), "/%08X.txt", a.id);
                std::vector<U8> file = ReadAll(folder + name);
                std::string written(file.begin(), file.end());
                CHECK(written == utf8, "%s: %08X '%s': modkit's extract and ExtractLikeModkit differ",
                      pkgs[p].c_str(), a.id, a.name.c_str());
                utf8 = written;
                fromModkit++;
            }
            std::vector<U8> back = Encode(utf8);
            bool match = back.size() >= 4 + n && memcmp(&back[0], d, 4 + n) == 0;
            CHECK(match, "%s: %08X '%s' does not survive extract and back", pkgs[p].c_str(), a.id,
                  a.name.c_str());
            same += match;
        }
    }
    CHECK(texts > 1000, "%d TEXT assets on the disc", texts);
    printf("   %d of %d TEXT assets round-trip (%d end in a line end; %d as modkit wrote them)\n",
           same, texts - skipped, skipped, fromModkit);
}

static void Setenv(const char* name, const char* value)
{
    iHostSetEnv(name, value);
}

static void TestManager()
{
    printf("-- the manager\n");
    std::string mods = sScratch + "/mods";
    MakeDirs(mods + "/ModA/assets/font_US");
    MakeDirs(mods + "/ModA/textures/ui");
    MakeDirs(mods + "/ModA/fmv");
    MakeDirs(mods + "/ModA/ini");
    MakeDirs(mods + "/ModA/files/FMV");
    MakeDirs(mods + "/ModB/assets");
    MakeDirs(mods + "/ModB/sounds");
    MakeDirs(mods + "/ModB/textures");
    MakeDirs(mods + "/ModB/ini");
    MakeDirs(mods + "/NotAMod/saves");
    iHostRemoveFile((mods + "/mods.ini").c_str());

    // What the end of a previous run added.
    const char* const kLater[] = { "ModC", "AModD" };
    for (int i = 0; i < 2; i++)
    {
        std::string d = mods + "/" + kLater[i];
        iHostRemoveFile((d + "/mod.ini").c_str());
        iHostRemoveFile((d + "/ini/water.ini").c_str());
        iHostRemoveDir((d + "/ini").c_str());
        iHostRemoveDir(d.c_str());
    }

    WriteText(mods + "/ModA/mod.ini", "[mod]\nname = Mod A\nauthor = test\nversion = 1.2\n"
                                      "description = the first\npriority = 0\n");
    WriteText(mods + "/ModA/assets/font_US/startup_loading_text.txt", "Hello from A\n");
    WriteText(mods + "/ModA/textures/ui/ui_loading_bkg.png", "not decoded here");
    WriteText(mods + "/ModA/textures/readme.txt", "ignored, not an image");
    WriteText(mods + "/ModA/fmv/HILogo.webm", "a movie");
    WriteText(mods + "/ModA/files/FMV/LogoTHQ.bik", "a movie");
    WriteText(mods + "/ModA/files/water.ini", "loose");
    WriteText(mods + "/ModA/ini/sb04.ini", "G.TakeDamage = 0\nModdedBy = A\n");

    WriteText(mods + "/ModB/mod.ini", "name = Mod B\n");
    U8 textB[] = { 1, 0, 0, 0, 'B', 0, 0, 0 };
    WriteFile(mods + "/ModB/assets/20D7D45E.bin", textB, sizeof(textB)); // startup_loading_text
    std::vector<U8> wav = MakeWav(1, 1, 16000, 16, 1600);
    WriteFile(mods + "/ModB/sounds/genenemy_throw.wav", &wav[0], wav.size());
    WriteText(mods + "/ModB/textures/UI_LOADING_BKG.dds", "not decoded here");
    WriteText(mods + "/ModB/ini/SB04.INI", "ModdedBy = B\n");

    Setenv("TSSM_MODS_DIR", mods.c_str());
    Setenv("TSSM_MODS", NULL);
    iModInit();

    CHECK(iModCount() == 2, "%d mods (NotAMod is not one)", (int)iModCount());
    S32 a = iModFind("moda");
    S32 b = iModFind("ModB");
    CHECK(a == 0 && b == 1, "order A, B: %d %d", (int)a, (int)b);
    if (a != 0 || b != 1)
    {
        return;
    }
    const iModInfo* ia = iModGet(a);
    CHECK(strcmp(ia->name, "Mod A") == 0 && strcmp(ia->author, "test") == 0 &&
              strcmp(ia->version, "1.2") == 0 && ia->enabled,
          "mod.ini");
    CHECK(strcmp(iModGet(b)->name, "Mod B") == 0, "mod.ini without a section");
    CHECK(ia->counts[IMOD_KIND_ASSET] == 1 && ia->counts[IMOD_KIND_TEXTURE] == 1 &&
              ia->counts[IMOD_KIND_MOVIE] == 1 && ia->counts[IMOD_KIND_FILE] == 2 &&
              ia->counts[IMOD_KIND_INI] == 1,
          "A's counts %d %d %d %d %d", ia->counts[IMOD_KIND_ASSET],
          ia->counts[IMOD_KIND_TEXTURE], ia->counts[IMOD_KIND_MOVIE], ia->counts[IMOD_KIND_FILE],
          ia->counts[IMOD_KIND_INI]);
    CHECK(ia->problem[0] != '\0', "readme.txt in textures/ is reported");

    // The texture both replace: B, later, wins, and it is a conflict.
    const char* tex = iModFindTexture("UI_Loading_Bkg");
    CHECK(tex != NULL && strstr(tex, "ModB") != NULL, "texture winner %s", tex ? tex : "none");
    bool texConflict = false;
    for (S32 i = 0; i < iModConflictCount(); i++)
    {
        const iModConflict* c = iModGetConflict(i);
        texConflict = texConflict ||
                      (c->kind == IMOD_KIND_TEXTURE && c->winner == b && c->loser == a);
    }
    CHECK(texConflict, "texture conflict listed");

    char path[512];
    CHECK(iModResolveFile("WATER.ini", path, sizeof(path)) && strstr(path, "ModA") != NULL,
          "loose file");
    CHECK(iModResolveFile("./water.ini", path, sizeof(path)), "./ prefix");
    CHECK(!iModResolveFile("explode.ini", path, sizeof(path)), "not replaced");
    CHECK(iModFindMovie("FMV\\HILogo.bik", path, sizeof(path)) && strstr(path, ".webm") != NULL,
          "movie from fmv/");
    CHECK(iModFindMovie("FMV\\logothq.bik", path, sizeof(path)) && strstr(path, "files") != NULL,
          "movie from files/FMV/");
    CHECK(!iModFindMovie("FMV\\Intro.bik", path, sizeof(path)), "movie not replaced");

    // INI overlays stack in load order.
    {
        std::string ini = "PATH=.\nG.TakeDamage = 1\nModdedBy = nobody\n";
        U32 size = 0;
        char* merged = (char*)iModApplyIniOverlays("SB04.INI", ini.data(), (U32)ini.size(), &size);
        CHECK(merged != NULL && size % 32 == 0, "overlay applied");
        if (merged)
        {
            std::string m(merged);
            CHECK(m == "PATH=.\nG.TakeDamage = 0\nModdedBy = B\n", "overlays:\n%s", m.c_str());
            free(merged);
        }
        CHECK(iModApplyIniOverlays("explode.ini", ini.data(), (U32)ini.size(), &size) == NULL,
              "no overlay for explode.ini");
    }

    // The package: B's startup_loading_text (by ID, any package) beats A's (by
    // name, font_US only) because B is later; the sound is decoded and its
    // SNDI entry rewritten.
    if (!sAssets.empty())
    {
        std::string fontUS = sAssets + "/font_US.hip";
        iModPkg* pkg = iModOpenPackage(fontUS.c_str());
        CHECK(pkg != NULL, "font_US view");
        std::map<U32, std::vector<U8> > expect;
        expect[0x20D7D45E] = std::vector<U8>(textB, textB + sizeof(textB));
        if (pkg)
        {
            VerifyView(fontUS, pkg, expect, "manager: B wins");
            iModPkgRelease(pkg);
        }
        bool assetConflict = false;
        for (S32 i = 0; i < iModConflictCount(); i++)
        {
            const iModConflict* c = iModGetConflict(i);
            assetConflict = assetConflict || (c->kind == IMOD_KIND_ASSET && c->winner == b);
        }
        CHECK(assetConflict, "ID/name conflict found when the package opened");

        // The same package again comes from the cache: the same view.
        iModPkg* again = iModOpenPackage(fontUS.c_str());
        iModPkg* third = iModOpenPackage(fontUS.c_str());
        CHECK(again != NULL && again == third, "cached view");
        iModPkgRelease(again);
        iModPkgRelease(third);

        // font.HIP has nothing replaced (A's text is scoped to font_US).
        CHECK(iModOpenPackage((sAssets + "/font.HIP").c_str()) == NULL, "scoped override");

        iModPkg* bootPkg = iModOpenPackage((sAssets + "/boot.HIP").c_str());
        CHECK(bootPkg != NULL, "boot view (sound)");
        iModPkgRelease(bootPkg);

        // Swap the order: A wins now, with its text encoded as a TEXT asset.
        CHECK(iModMove(1, 0), "move");
        CHECK(iModFind("ModB") == 0 && iModRestartAdvised(), "moved, restart advised");
        pkg = iModOpenPackage(fontUS.c_str());
        std::string hello = "Hello from A";
        std::vector<U8> textA(4 + ((hello.size() + 1 + 3) & ~3u), 0);
        textA[0] = (U8)hello.size();
        memcpy(&textA[4], hello.data(), hello.size());
        expect[0x20D7D45E] = textA;
        CHECK(pkg != NULL, "font_US view after the move");
        if (pkg)
        {
            VerifyView(fontUS, pkg, expect, "manager: A wins after the move");
            iModPkgRelease(pkg);
        }

        // A off: B's again.
        CHECK(iModSetEnabled(iModFind("ModA"), 0), "disable");
        pkg = iModOpenPackage(fontUS.c_str());
        expect[0x20D7D45E] = std::vector<U8>(textB, textB + sizeof(textB));
        if (pkg)
        {
            VerifyView(fontUS, pkg, expect, "manager: A off");
            iModPkgRelease(pkg);
        }
        CHECK(pkg != NULL, "font_US view with A off");
    }
    else
    {
        CHECK(iModMove(1, 0), "move");
        CHECK(iModSetEnabled(iModFind("ModA"), 0), "disable");
    }

    // Saved and read back: B first, A off.
    CHECK(iModSaveList(), "save");
    iModRescan();
    CHECK(iModCount() == 2 && iModFind("ModB") == 0 && iModFind("ModA") == 1 &&
              !iModGet(1)->enabled && iModGet(0)->enabled,
          "mods.ini read back");

    // Local co-op's Player 2: its log in its own folder, and mods.ini left alone.
    {
        std::string own = sScratch + "/player2";
        MakeDirs(own);
        iHostRemoveFile((own + "/mods.log").c_str());
        iHostFileInfo before, after;
        bool had = iHostStat((mods + "/mods.ini").c_str(), &before);
        Setenv("TSSM_CONFIG_READONLY", (own + "/player2.ini").c_str());
        sReadOnly = true;
        iModInit();
        CHECK(iHostPathExists((own + "/mods.log").c_str()),
              "Player 2's mods.log in its own folder");
        CHECK(iModMove(1, 0) && !iModSaveList(), "Player 2 does not write mods.ini");
        CHECK(had && iHostStat((mods + "/mods.ini").c_str(), &after) && after.size == before.size &&
                  after.mtime == before.mtime,
              "mods.ini unchanged by Player 2");
        sReadOnly = false;
        Setenv("TSSM_CONFIG_READONLY", NULL);
        iModInit();
        CHECK(iModFind("ModB") == 0 && iModFind("ModA") == 1, "the saved order again");
    }

    // A new mod not in mods.ini goes last; a higher priority goes later still.
    MakeDirs(mods + "/ModC/ini");
    WriteText(mods + "/ModC/mod.ini", "[mod]\npriority = 5\n");
    WriteText(mods + "/ModC/ini/water.ini", "x = 1\n");
    MakeDirs(mods + "/AModD/ini");
    WriteText(mods + "/AModD/ini/water.ini", "x = 2\n");
    iModRescan();
    CHECK(iModCount() == 4 && iModFind("AModD") == 2 && iModFind("ModC") == 3,
          "new mods: D at %d, C at %d", (int)iModFind("AModD"), (int)iModFind("ModC"));

    iModDisableAll();
    CHECK(iModSaveList(), "save all mods disabled");
    iModRescan();
    CHECK(iModCount() == 4 && iModFind("ModB") == 0 &&
              !iModGet(0)->enabled && !iModGet(1)->enabled &&
              !iModGet(2)->enabled && !iModGet(3)->enabled &&
              iModFindTexture("ui_loading_bkg") == NULL,
          "all mods stay disabled and in order after a rescan");

    CHECK(iModSetEnabled(iModFind("ModC"), 1) && iModSaveList(), "save mod C enabled");
    WriteText(mods + "/ModC/mod.json", "{\"MergeFiles\":\"MN/MNUC.HIP\"}");
    iModRescan();
    S32 partial = iModFind("ModC");
    CHECK(partial >= 0 && iModGet(partial)->needsPreparation && !iModGet(partial)->enabled &&
              !iModSetEnabled(partial, 1), "partial packages stay off even with a saved on switch");
    remove((mods + "/ModC/mod.json").c_str());

    // The global switch.
    Setenv("TSSM_MODS", "0");
    iModInit();
    CHECK(!iModsEnabled() && iModFindTexture("ui_loading_bkg") == NULL &&
              !iModResolveFile("water.ini", path, sizeof(path)),
          "mods off");
    if (!sAssets.empty())
    {
        CHECK(iModOpenPackage((sAssets + "/font_US.hip").c_str()) == NULL, "mods off: package");
    }
    // The switch as the settings say it, which iFileModRoot asks: off turns the
    // single mod folder ([assets] mod) off too.
    CHECK(iModsSwitchOn() == 0, "switch: TSSM_MODS=0");
    Setenv("TSSM_MODS", "off");
    CHECK(iModsSwitchOn() == 0, "switch: TSSM_MODS=off");
    Setenv("TSSM_MODS", "1");
    CHECK(iModsSwitchOn() == 1, "switch: TSSM_MODS=1");
    Setenv("TSSM_MODS", NULL);
    CHECK(iModsSwitchOn() == 1, "switch: default on");

    // No mods at all: an empty folder.
    std::string empty = sScratch + "/nomods";
    MakeDirs(empty);
    Setenv("TSSM_MODS_DIR", empty.c_str());
    iModInit();
    U32 size;
    CHECK(iModCount() == 0 && iModConflictCount() == 0 &&
              !iModResolveFile("boot.HIP", path, sizeof(path)) &&
              iModApplyIniOverlays("sb04.ini", "A=1\n", 4, &size) == NULL &&
              iModFindTexture("ui_loading_bkg") == NULL,
          "no mods");
    if (!sAssets.empty())
    {
        CHECK(iModOpenPackage((sAssets + "/boot.HIP").c_str()) == NULL, "no mods: package");
    }

    // A folder that does not exist.
    Setenv("TSSM_MODS_DIR", (sScratch + "/does-not-exist").c_str());
    iModInit();
    CHECK(iModCount() == 0 && iModFolder()[0] == '\0', "missing folder");

    // Under RecompLauncher the folder its file names is made, so its Open Mods
    // Folder button finds it on a fresh install.
    std::string made = sScratch + "/launcher-mods";
    iHostRemoveDir(made.c_str());
    Setenv("RECOMPLAUNCHER", "1");
    Setenv("TSSM_MODS_DIR", made.c_str());
    iModInit();
    iHostFileInfo madeInfo;
    CHECK(iHostStat(made.c_str(), &madeInfo) && madeInfo.is_dir && iModCount() == 0 &&
              std::string(iModFolder()) == made,
          "missing folder under RecompLauncher: made");
    Setenv("RECOMPLAUNCHER", NULL);
    Setenv("TSSM_MODS_DIR", NULL);
}

// A PS2 package's sound table is VAG headers: a sound replaced in it, or an
// Xbox table put over it, is kept as the original (iModPackage.cpp).
static void TestPS2Sounds(const std::string& root)
{
    printf("-- PS2 sound tables\n");
    std::string boot = root + "/BOOT.HIP";
    iModPkgToc toc;
    FILE* fp = fopen(boot.c_str(), "rb");
    CHECK(fp != NULL && iModPkgReadToc(fp, NULL, &toc), "%s", boot.c_str());
    if (fp)
        fclose(fp);
    const iModPkgTocAsset* snd = NULL;
    const iModPkgTocAsset* sndi = NULL;
    const iModPkgTocAsset* other = NULL;
    for (size_t i = 0; i < toc.assets.size(); i++)
    {
        const iModPkgTocAsset& a = toc.assets[i];
        if (a.type == 0x534E4420 && snd == NULL) // 'SND '
            snd = &a;
        if (a.type == 0x534E4449) // 'SNDI'
            sndi = &a;
        if (a.type != 0x534E4420 && a.type != 0x534E4453 && a.type != 0x534E4449 && a.size > 16 &&
            other == NULL)
            other = &a;
    }
    CHECK(snd && sndi && other, "the assets these tests use");
    if (!(snd && sndi && other))
        return;

    {
        Replacements r;
        r[snd->id].bytes = Pattern(snd->size * 2, 8);
        r[snd->id].pcm = true;
        r[snd->id].channels = 1;
        r[snd->id].rate = 22050;
        std::vector<std::string> log;
        iModPkg* pkg = iModPkgBuild(boot.c_str(), MapLookup, &r, &log);
        bool said = false;
        for (size_t i = 0; i < log.size(); i++)
            said = said || log[i].find("PlayStation 2 sound table") != std::string::npos;
        CHECK(pkg == NULL && said, "a sound in a PS2 table was replaced");
        iModPkgRelease(pkg);
    }
    {
        // An Xbox-shaped table: a 12-byte header and 44-byte entries.
        Replacements r;
        r[sndi->id].bytes = Pattern(12 + 44, 9);
        memset(&r[sndi->id].bytes[0], 0, 12);
        r[sndi->id].bytes[0] = 1;
        std::vector<std::string> log;
        iModPkg* pkg = iModPkgBuild(boot.c_str(), MapLookup, &r, &log);
        CHECK(pkg == NULL, "an Xbox sound table replaced a PS2 one");
        iModPkgRelease(pkg);
    }
    {
        // Anything else is replaced, and the table is left as it is.
        Replacements r;
        r[other->id].bytes = Pattern(other->size + 100, 10);
        std::map<U32, std::vector<U8> > expect;
        expect[other->id] = r[other->id].bytes;
        iModPkg* pkg = iModPkgBuild(boot.c_str(), MapLookup, &r, NULL);
        CHECK(pkg != NULL && iModPkgReplacedCount(pkg) == 1, "another asset in a PS2 package");
        if (pkg)
        {
            FILE* f = fopen(boot.c_str(), "rb");
            std::vector<U8> table = ReadView(pkg, f, sndi->off, sndi->size);
            std::vector<U8> before = ReadRange(f, sndi->off, sndi->size);
            fclose(f);
            CHECK(iModPkgMovedLayers(pkg) != 0 || table == before, "the PS2 sound table changed");
            VerifyView(boot, pkg, expect, "PS2 other asset");
            iModPkgRelease(pkg);
        }
    }
}

// A PS2 package read through its view (iModOpenPS2Package): every texture
// named after its asset, as the Xbox disc's are, and every other asset the
// file's own bytes; damaged dictionaries are given no names and read nothing
// outside themselves.
static void TestPS2TextureNames(const std::string& root)
{
    printf("-- PS2 texture names\n");
    std::string font = root + "/FONT.HIP";
    iModPkgToc toc;
    FILE* fp = fopen(font.c_str(), "rb");
    CHECK(fp != NULL && iModPkgReadToc(fp, NULL, &toc), "%s", font.c_str());
    if (fp == NULL)
    {
        return;
    }

    std::map<U32, std::vector<U8> > expect;
    S32 named = 0;
    for (size_t i = 0; i < toc.assets.size(); i++)
    {
        const iModPkgTocAsset& a = toc.assets[i];
        if (a.type != 0x52575458 && a.type != 0x54455853) // 'RWTX', 'TEXS'
        {
            continue;
        }
        std::vector<U8> bytes = ReadRange(fp, a.off, a.size);
        U32 need = 0;
        if (iPS2PackageRestoreTextureNames(&bytes[0], a.size, a.name.c_str(), NULL, 0, &need) == 0)
        {
            continue;
        }
        std::vector<U8> out(need);
        U32 got = 0;
        named += (S32)iPS2PackageRestoreTextureNames(&bytes[0], a.size, a.name.c_str(), &out[0],
                                                     need, &got);
        CHECK(got == need && need > a.size, "%s: named copy", a.name.c_str());
        // The name is in the copy, NUL-terminated, where the file had none.
        std::string want = a.name.substr(0, a.name.size() >= 4 &&
                                                    a.name.compare(a.name.size() - 4, 4, ".RW3") == 0 ?
                                                a.name.size() - 4 :
                                                a.name.size());
        CHECK(std::search(out.begin(), out.end(), want.begin(), want.end()) != out.end(),
              "%s: its name is in the copy", a.name.c_str());
        expect[a.id] = out;

        // Cut short and damaged: no name, or a copy that holds together;
        // never a read past the bytes given (ASan builds).
        for (U32 cut = 0; cut < a.size; cut += 1 + a.size / 61)
        {
            std::vector<U8> part(bytes.begin(), bytes.begin() + cut);
            U32 n2 = 0;
            iPS2PackageRestoreTextureNames(part.empty() ? NULL : &part[0], cut, a.name.c_str(),
                                           NULL, 0, &n2);
            CHECK(n2 == 0 || n2 > cut, "%s cut to %u", a.name.c_str(), cut);
        }
        std::vector<U8> bad = bytes;
        bad[4] ^= 0x40; // the dictionary's size
        U32 n3 = 0;
        CHECK(iPS2PackageRestoreTextureNames(&bad[0], a.size, a.name.c_str(), NULL, 0, &n3) == 0,
              "%s: a dictionary larger than its asset", a.name.c_str());
        std::vector<U8> small(need - 1);
        U32 n4 = 0;
        CHECK(iPS2PackageRestoreTextureNames(&bytes[0], a.size, a.name.c_str(), &small[0],
                                             need - 1, &n4) == 0 &&
                  n4 == 0,
              "%s: no room for the copy", a.name.c_str());
    }
    fclose(fp);
    CHECK(named >= 12, "%d PS2 textures named in FONT.HIP", (int)named);

    iModPkg* view = iModOpenPS2Package(font.c_str());
    CHECK(view != NULL, "FONT.HIP's PS2 view");
    if (view != NULL)
    {
        VerifyView(font, view, expect, "PS2 texture names");
        iModPkgRelease(view);
    }
}

int main(int argc, char** argv)
{
    if (argc > 1)
    {
        sAssets = argv[1];
    }
    else if (getenv("TSSM_ASSETS") != NULL)
    {
        sAssets = getenv("TSSM_ASSETS");
    }
    sScratch = argc > 2 ? argv[2] : "modtest-scratch";
    if (argc > 3)
    {
        sGameCube = argv[3];
    }
    else if (getenv("TSSM_TEST_GC_ASSETS") != NULL)
    {
        sGameCube = getenv("TSSM_TEST_GC_ASSETS");
    }
    for (size_t i = 0; i < sGameCube.size(); i++)
    {
        sGameCube[i] = sGameCube[i] == '\\' ? '/' : sGameCube[i];
    }
    if (!sGameCube.empty() && !iHostPathExists((sGameCube + "/boot.HIP").c_str()))
    {
        printf("no boot.HIP in %s: the GameCube checks are skipped\n", sGameCube.c_str());
        sGameCube.clear();
    }
    for (size_t i = 0; i < sAssets.size(); i++)
    {
        sAssets[i] = sAssets[i] == '\\' ? '/' : sAssets[i];
    }
    for (size_t i = 0; i < sScratch.size(); i++)
    {
        sScratch[i] = sScratch[i] == '\\' ? '/' : sScratch[i];
    }
    if (!sAssets.empty() && !iHostPathExists((sAssets + "/boot.HIP").c_str()))
    {
        printf("no boot.HIP in %s: the package tests are skipped\n", sAssets.c_str());
        sAssets.clear();
    }
    MakeDirs(sScratch);

    TestIni();
    TestText();
    TestAudio();
    if (!sAssets.empty())
    {
        TestPackages();
    }
    TestGameCubePackages();
    {
        // argv[4] or TSSM_TEST_PS2_ASSETS: a PS2 disc's files, optional.
        std::string ps2 =
            argc > 4 ? argv[4] :
                       (getenv("TSSM_TEST_PS2_ASSETS") ? getenv("TSSM_TEST_PS2_ASSETS") : "");
        std::replace(ps2.begin(), ps2.end(), '\\', '/');
        if (!ps2.empty() && iHostPathExists((ps2 + "/BOOT.HIP").c_str()))
        {
            TestPS2Sounds(ps2);
            TestPS2TextureNames(ps2);
        }
    }
    TestManager();

    printf("%d checks, %d failed\n", sChecks, sFailures);
    return sFailures == 0 ? 0 : 1;
}
