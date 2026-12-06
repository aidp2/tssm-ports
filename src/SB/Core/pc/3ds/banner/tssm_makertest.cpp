// tssm_makertest GAME_FILES SOURCE.cia OUT.cia [--standard ART_TXT] [--name short|full|TEXT] [--icon-source S]
//                [--sound patrick|spongebob]
//                [--title-id HEX --title-version N] [--ini FILE]
//
// The 3DS's whole "Make my banner" run (bmRun.cpp, the code the console runs) on the PC, with a
// file for the installer: the game's own .cia in, the new .cia out. With --standard it does "Put
// back the standard look" instead (ART_TXT is the release's romfs/update/art.txt) and needs no
// game files (give "-"). The output holds the player's model, textures and voice: keep it out
// of any repository.
#include <cstdio>
#include <fstream>

#include "bmRun.h"
#include "bmSha256.h"

namespace
{
struct FileSink : bm::ByteSink
{
    std::ofstream f;
    explicit FileSink(const std::string& p) : f(p, std::ios::binary) {}
    bool write(const void* d, size_t n) override
    {
        f.write(static_cast<const char*>(d), (std::streamsize)n);
        return (bool)f;
    }
};
struct TestHost : bm::MakerHost
{
    std::string out, art;
    FileSink* sink = nullptr;
    void say(const char* line) override { std::printf("| %s\n", line); }
    void progress(const char* what, uint64_t done, uint64_t total) override
    {
        if (done == total)
            std::printf("  [%s: %llu bytes]\n", what, (unsigned long long)total);
    }
    bm::ByteSink* beginInstall(std::string&) override
    {
        sink = new FileSink(out);
        return sink;
    }
    bool finishInstall(bm::ByteSink*, std::string&) override
    {
        sink->f.close();
        delete sink;
        return true;
    }
    void cancelInstall(bm::ByteSink*) override
    {
        delete sink;
        std::remove(out.c_str());
    }
    bool packedArt(const char* what, char hex[65]) override
    {
        std::ifstream f(art);
        std::string k, v;
        while (f >> k >> v)
            if (k == what && v.size() == 64)
            {
                std::memcpy(hex, v.c_str(), 65);
                return true;
            }
        return false;
    }
};
}  // namespace

int main(int argc, char** argv)
{
    try
    {
        std::vector<std::string> pos;
        TestHost host;
        bm::MakerJob job;
        job.buildName = "TSSM Dehydrated";
        std::string ini;
        for (int i = 1; i < argc; ++i)
        {
            std::string a = argv[i];
            auto need = [&]() -> std::string {
                if (i + 1 >= argc)
                    bm::fail("%s needs a value", a.c_str());
                return argv[++i];
            };
            if (a == "--standard")
            {
                job.mode = bm::MakerJob::Standard;
                host.art = need();
            }
            else if (a == "--name")
            {
                std::string v = need();
                if (v == "short")
                    job.settings.nameKind = 0;
                else if (v == "full")
                    job.settings.nameKind = 1;
                else
                    job.settings.nameKind = 2, job.settings.nameText = v;
            }
            else if (a == "--icon-source")
                job.settings.iconSource = std::atoi(need().c_str());
            else if (a == "--sound")
            {
                std::string v = need();
                if (v != "patrick" && v != "spongebob")
                    bm::fail("--sound takes patrick or spongebob");
                job.settings.sound = v == "spongebob" ? 1 : 0;
            }
            else if (a == "--title-id")
                job.titleId = std::strtoull(need().c_str(), nullptr, 16);
            else if (a == "--title-version")
                job.titleVersion = (uint16_t)std::atoi(need().c_str());
            else if (a == "--ini")
                ini = need();
            else
                pos.push_back(a);
        }
        if (pos.size() != 3)
        {
            std::fprintf(stderr, "usage: tssm_makertest GAME_FILES SOURCE.cia OUT.cia [options]\n");
            return 2;
        }
        job.gameFiles = pos[0] == "-" ? "" : pos[0];
        job.ciaCandidates.push_back(pos[1]);
        host.out = pos[2];
        {
            bm::FileByteSource s(pos[1]);
            bm::CiaRebuild r(s);
            if (!job.titleId)
                job.titleId = r.titleId();
            if (!job.titleVersion)
                job.titleVersion = r.titleVersion();
        }
        bm::MakerResult res = bm::runMaker(job, host);
        std::printf("%s: %s\n", res.ok ? "OK" : "FAILED", res.message.c_str());
        if (res.ok)
        {
            std::printf("icon sha256   %s\nbanner sha256 %s\n", res.iconSha.c_str(), res.bannerSha.c_str());
            if (!ini.empty())
            {
                bm::MakerSettings s = job.settings;
                s.builtFor = "test";
                s.iconSha = res.iconSha;
                s.bannerSha = res.bannerSha;
                std::string why;
                if (!s.write(ini, why))
                    bm::fail("%s", why.c_str());
                bm::MakerSettings back;
                back.read(ini);
                if (back.iconSha != s.iconSha || back.bannerSha != s.bannerSha || back.nameKind != s.nameKind ||
                    back.nameText != s.nameText || back.iconSource != s.iconSource || back.sound != s.sound)
                    bm::fail("the settings file did not read back the same");
                std::printf("settings file written and read back: %s\n", ini.c_str());
            }
        }
        return res.ok ? 0 : 1;
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "tssm_makertest: %s\n", e.what());
        return 1;
    }
}
