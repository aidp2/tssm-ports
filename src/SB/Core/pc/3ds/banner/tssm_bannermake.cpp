// tssm_bannermake GAME_FILES OUT_DIR [--anim NAME] [--no-fit | --scale S --offset X,Y,Z] [--preview]
//                 [--name TEXT] [--long-name TEXT] [--publisher TEXT] [--release xbox|gamecube|ps2]
//                 [--sound patrick|spongebob]
//
// The Windows/host test tool for the 3DS banner maker (src/SB/Core/pc/3ds/banner/): reads the
// player's own Xbox, GameCube or PS2 game files (it finds out which) and writes
//     banner.bnr, banner.cgfx, banner_sound.bcwav, icon.icn, icon-48.png, icon-24.png, icon-source.png,
//     banner_report.txt (and banner_preview_N.png with --preview)
// into OUT_DIR. These hold the game's model, textures and voice: keep them to yourself. It
// refuses an OUT_DIR inside a git work tree so they cannot end up in a commit.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>

#include "bmMaker.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#endif

namespace fs = std::filesystem;

#ifdef _WIN32
// The program's own heap use, so the report can say what the maker holds at its peak.
#include <malloc.h>
#include <new>
static size_t gHeapNow = 0, gHeapPeak = 0;
void* operator new(size_t n)
{
    void* p = std::malloc(n ? n : 1);
    if (!p)
        throw std::bad_alloc();
    gHeapNow += _msize(p);
    if (gHeapNow > gHeapPeak)
        gHeapPeak = gHeapNow;
    return p;
}
void operator delete(void* p) noexcept
{
    if (p)
    {
        gHeapNow -= _msize(p);
        std::free(p);
    }
}
void operator delete(void* p, size_t) noexcept
{
    operator delete(p);
}
#endif

static std::string gitWorkTree(const fs::path& path)
{
    std::error_code ec;
    fs::path p = fs::absolute(path, ec).lexically_normal();
    while (true)
    {
        if (fs::exists(p / ".git", ec))
            return p.string();
        fs::path up = p.parent_path();
        if (up == p || up.empty())
            return std::string();
        p = up;
    }
}

static void writeFile(const fs::path& p, const bm::Bytes& b)
{
    std::ofstream f(p, std::ios::binary);
    if (!f)
        bm::fail("cannot write %s", p.string().c_str());
    f.write(reinterpret_cast<const char*>(b.data()), (std::streamsize)b.size());
}

static std::u16string toU16(const std::string& s)
{
    std::u16string r;
    for (size_t i = 0; i < s.size();)
    {
        unsigned char c = (unsigned char)s[i];
        uint32_t cp;
        int n;
        if (c < 0x80)
            cp = c, n = 1;
        else if ((c >> 5) == 6)
            cp = c & 0x1F, n = 2;
        else if ((c >> 4) == 14)
            cp = c & 0x0F, n = 3;
        else
            cp = c & 0x07, n = 4;
        for (int k = 1; k < n && i + k < s.size(); ++k)
            cp = (cp << 6) | ((unsigned char)s[i + k] & 0x3F);
        i += n;
        if (cp >= 0x10000)
        {
            cp -= 0x10000;
            r.push_back((char16_t)(0xD800 + (cp >> 10)));
            r.push_back((char16_t)(0xDC00 + (cp & 0x3FF)));
        }
        else
            r.push_back((char16_t)cp);
    }
    return r;
}

int main(int argc, char** argv)
{
    bm::BannerOptions opt;
    std::string game, outDir;
    bool preview = false;
    try
    {
        for (int i = 1; i < argc; ++i)
        {
            std::string a = argv[i];
            auto need = [&](const char* what) -> std::string {
                if (i + 1 >= argc)
                    bm::fail("%s needs a value", what);
                return argv[++i];
            };
            if (a == "--anim")
                opt.anim = need("--anim");
            else if (a == "--no-fit")
                opt.fit = false;
            else if (a == "--fit")
                opt.fit = true;
            else if (a == "--scale")
                opt.scale = std::atof(need("--scale").c_str());
            else if (a == "--offset")
            {
                std::string v = need("--offset");
                char* e = nullptr;
                const char* s = v.c_str();
                for (int k = 0; k < 3; ++k)
                {
                    opt.offset[k] = std::strtod(s, &e);
                    if (e == s || (k < 2 && *e != ',') || (k == 2 && *e))
                        bm::fail("--offset takes X,Y,Z");
                    s = e + 1;
                }
            }
            else if (a == "--preview")
                preview = true;
            else if (a == "--release")
            {
                std::string v = need("--release");
                if (v == "xbox")
                    opt.forceRelease = 0;
                else if (v == "gamecube" || v == "gc")
                    opt.forceRelease = 1;
                else if (v == "ps2")
                    opt.forceRelease = 2;
                else
                    bm::fail("--release takes xbox, gamecube or ps2");
            }
            else if (a == "--icon-source")
            {
                std::string v = need("--icon-source");
                if (v == "auto")
                    opt.iconSource = bm::BannerOptions::kIconAuto;
                else if (v == "xbe")
                    opt.iconSource = bm::BannerOptions::kIconXbe;
                else if (v == "gcsave")
                    opt.iconSource = bm::BannerOptions::kIconGcSave;
                else if (v == "gcbanner")
                    opt.iconSource = bm::BannerOptions::kIconGcBanner;
                else
                    bm::fail("--icon-source takes auto, xbe, gcsave or gcbanner");
            }
            else if (a == "--sound")
            {
                std::string v = need("--sound");
                if (v == "patrick")
                    opt.sound = bm::BannerOptions::kSoundPatrick;
                else if (v == "spongebob")
                    opt.sound = bm::BannerOptions::kSoundSpongeBob;
                else
                    bm::fail("--sound takes patrick or spongebob");
            }
            else if (a == "--no-icon")
                opt.wantIcon = false;
            else if (a == "--name")
                opt.names.shortName = toU16(need("--name"));
            else if (a == "--long-name")
                opt.names.longName = toU16(need("--long-name"));
            else if (a == "--publisher")
                opt.names.publisher = toU16(need("--publisher"));
            else if (a.size() > 1 && a[0] == '-')
                bm::fail("unknown option %s", a.c_str());
            else if (game.empty())
                game = a;
            else if (outDir.empty())
                outDir = a;
            else
                bm::fail("too many arguments");
        }
        if (game.empty() || outDir.empty())
        {
            std::fprintf(stderr,
                         "usage: tssm_bannermake GAME_FILES OUT_DIR [--anim NAME.anm] [--no-fit | --scale S --offset "
                         "X,Y,Z] [--preview] [--release xbox|gamecube|ps2] [--no-icon] [--icon-source auto|xbe|gcsave|gcbanner] [--sound patrick|spongebob] [--name TEXT] [--long-name TEXT] [--publisher TEXT]\n"
                         "GAME_FILES is the folder with BB/, MN/, PL/ and DEFAULT.XBE (your own Xbox files), or your GameCube or PS2 files.\n"
                         "The output holds the game's model, textures and voice: keep it to yourself.\n");
            return 2;
        }
        std::error_code ec;
        fs::path out = fs::absolute(outDir, ec);
        std::string tree = gitWorkTree(out);
        if (!tree.empty())
            bm::fail("%s is inside the git work tree %s: the banner holds the game's model, textures and voice, so "
                     "it must not go where a commit can pick it up. Choose a folder outside any repository.",
                     out.string().c_str(), tree.c_str());
        fs::create_directories(out, ec);
        opt.gameFiles = fs::absolute(game).string();
        opt.previews = preview;
        bm::Report rep;
        bm::BannerResult res;
        bm::makeBanner(opt, res, rep);
        writeFile(out / "banner.cgfx", res.cgfx);
        writeFile(out / "banner_sound.bcwav", res.bcwav);
        writeFile(out / "banner.bnr", res.bnr);
        if (!res.icn.empty())
        {
            writeFile(out / "icon.icn", res.icn);
            writeFile(out / "icon-48.png", res.icon48png);
            writeFile(out / "icon-24.png", res.icon24png);
            writeFile(out / "icon-source.png", res.iconSourcePng);
        }
        for (size_t i = 0; i < res.previews.size(); ++i)
            writeFile(out / ("banner_preview_" + std::to_string(i) + ".png"), res.previews[i]);
#ifdef _WIN32
        rep.log("peak heap (everything the maker allocated at once, counted in this program): %.1f MB",
                gHeapPeak / 1048576.0);
        PROCESS_MEMORY_COUNTERS pmc;
        if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof pmc))
            rep.log("peak memory of this process (Windows' peak working set, including the program and the C "
                    "library): %.1f MB; the model buffers above are the part the 3DS has to hold",
                    pmc.PeakWorkingSetSize / 1048576.0);
#endif
        std::ofstream rf(out / "banner_report.txt");
        for (const std::string& l : rep.lines)
            rf << l << "\n";
        return 0;
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "tssm_bannermake: %s\n", e.what());
        return 1;
    }
}
