// The 3DS banner maker's game side (3ds/i3DSBanner.h): the settings file, the start-up run and
// what the overlay's "HOME Menu banner" section calls. Built with the updater (TSSM_UPDATE): the
// install goes through AM, which the .cia's service list has only then.

#include "3ds/i3DSBanner.h"

#include "3ds/banner/bmRun.h"
#include "3ds/i3DS.h"
#include "3ds/i3DSUpdate.h"
#include "iUpdate.h"

#include "iFile.h"
#include "iHost.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <vector>

#ifndef TSSM_BANNER_VERSION
#error "CMakeLists.txt sets TSSM_BANNER_VERSION (the build's version text) for this file"
#endif
#ifndef TSSM_BANNER_NAME
#define TSSM_BANNER_NAME "TSSM Dehydrated"
#endif

namespace
{
    char sIni[128], sRun[128], sLog[128], sGameCia[128];

    void Paths()
    {
        if (sIni[0] != '\0')
        {
            return;
        }
        snprintf(sIni, sizeof(sIni), "%s/banner-maker.ini", k3DSRoot);
        snprintf(sRun, sizeof(sRun), "%s/banner-maker.run", k3DSRoot);
        snprintf(sLog, sizeof(sLog), "%s/banner-maker.log", k3DSRoot);
        snprintf(sGameCia, sizeof(sGameCia), "%s/game.cia", k3DSRoot);
    }

    bool Exists(const char* path)
    {
        struct stat st;
        return stat(path, &st) == 0 && S_ISREG(st.st_mode);
    }

    // Files that may be the game's own .cia: the one the updater keeps, then any .cia in the
    // game's folder, sdmc:/cias and the SD card's top.
    void Candidates(std::vector<std::string>& out)
    {
        Paths();
        if (Exists(sGameCia))
        {
            out.push_back(sGameCia);
        }
        const char* const dirs[] = { k3DSRoot, "sdmc:/cias", "sdmc:/3ds", "sdmc:/" };
        for (const char* dir : dirs)
        {
            DIR* d = opendir(dir);
            if (d == NULL)
            {
                continue;
            }
            int seen = 0;
            while (struct dirent* e = readdir(d))
            {
                const size_t n = strlen(e->d_name);
                if (n < 5 || strcasecmp(e->d_name + n - 4, ".cia") != 0 || ++seen > 60)
                {
                    continue;
                }
                std::string p = std::string(dir) + (dir[strlen(dir) - 1] == '/' ? "" : "/") + e->d_name;
                if (p != sGameCia)
                {
                    out.push_back(p);
                }
            }
            closedir(d);
        }
    }

    // The folder with the player's game files; the disc's "files" folder inside it when that is
    // where the files are.
    std::string GameFiles()
    {
        const char* root = iFileAssetRoot();
        return root != NULL && root[0] != '\0' ? root : "sdmc:/3ds/tssm/files";
    }

    // The running build's own title version, as the release .cia holds it (major << 10 |
    // minor << 4 | micro, tools/3ds/cia_version.py): "0.9.8" is 152.
    uint16_t OwnVersion()
    {
        unsigned a = 0, b = 0, c = 0;
        if (sscanf(TSSM_BANNER_VERSION, "%u.%u.%u", &a, &b, &c) < 2)
        {
            return 0;
        }
        return (uint16_t)(((a & 63) << 10) | ((b & 63) << 4) | (c & 15));
    }

    // AM takes the stream in whole 128 KB blocks, as FBI and the updater write it.
    struct AmSink : bm::ByteSink
    {
        static const size_t kBlock = 128 * 1024;
        uint64_t off = 0;
        std::vector<uint8_t> buf;
        bool flush()
        {
            if (buf.empty())
            {
                return true;
            }
            if (!i3DSMakerAmWrite(buf.data(), buf.size(), off))
            {
                return false;
            }
            off += buf.size();
            buf.clear();
            return true;
        }
        bool write(const void* d, size_t n) override
        {
            const uint8_t* p = (const uint8_t*)d;
            while (n > 0)
            {
                if (buf.capacity() < kBlock)
                {
                    buf.reserve(kBlock);
                }
                const size_t take = n < kBlock - buf.size() ? n : kBlock - buf.size();
                buf.insert(buf.end(), p, p + take);
                p += take;
                n -= take;
                if (buf.size() == kBlock && !flush())
                {
                    return false;
                }
            }
            return true;
        }
    };

    struct Host : bm::MakerHost
    {
        FILE* log = NULL;
        uint64_t off = 0;
        bool ami = false;

        void say(const char* line) override
        {
            i3DSMakerLog(line);
            if (log != NULL)
            {
                fprintf(log, "%s\n", line);
                fflush(log);
            }
        }
        void progress(const char* what, uint64_t done, uint64_t total) override
        {
            i3DSMakerStatus(what, done, total);
        }
        AmSink sink;
        uint64_t need = 0;
        bm::ByteSink* beginInstall(std::string& why) override
        {
            char w[256];
            w[0] = '\0';
            if (!i3DSMakerAmBegin(need, w, sizeof(w)))
            {
                why = w;
                return NULL;
            }
            sink.off = 0;
            sink.buf.clear();
            return &sink;
        }
        bool finishInstall(bm::ByteSink*, std::string& why) override
        {
            char w[256];
            w[0] = '\0';
            if (!sink.flush())
            {
                i3DSMakerAmCancel();
                why = "Stopped: writing stopped. The game was left as it was.";
                return false;
            }
            if (!i3DSMakerAmFinish(w, sizeof(w)))
            {
                why = w;
                return false;
            }
            return true;
        }
        void cancelInstall(bm::ByteSink*) override
        {
            i3DSMakerAmCancel();
        }
        bool packedArt(const char* what, char hex[65]) override
        {
            FILE* f = fopen(k3DSUpdateArtPath, "r");
            if (f == NULL)
            {
                return false;
            }
            char line[160];
            bool found = false;
            const size_t n = strlen(what);
            while (!found && fgets(line, sizeof(line), f) != NULL)
            {
                if (strncmp(line, what, n) == 0 && line[n] == ' ' && strlen(line + n + 1) >= 64)
                {
                    memcpy(hex, line + n + 1, 64);
                    hex[64] = '\0';
                    found = true;
                }
            }
            fclose(f);
            return found;
        }
    };

    // The game's own .cia, got from the release when the SD card has none (a player who installed
    // from the release's QR code never had a file): this version's TSSM-Dehydrated-<version>-3DS.cia,
    // saved as game.cia once the updater has checked it against the release's SHA256SUMS and it is
    // this title at this version. Progress and B (cancel) on the maker's screens. HOME and sleep are
    // held by the caller. True when the file is there; otherwise `why` says in plain words.
    bool FetchSourceCia(uint64_t titleId, std::string& why)
    {
        const char* kByHand = "\n\nOr copy the .cia you installed the game from to the SD card as "
                              "3ds/tssm/game.cia.";
        char name[96];
        snprintf(name, sizeof(name), "%s%s-3DS.cia", kUpdateAssetPrefix, TSSM_BANNER_VERSION);
        iUpdateSettings settings;
        settings.repo = TSSM_UPDATE_REPO;
        settings.currentVersion = TSSM_BANNER_VERSION;
        iUpdatePlatform* platform = iUpdateCreatePlatform();
        if (platform == NULL || !iUpdateInit(platform, settings))
        {
            why = std::string("This copy of the game cannot download its install file.") + kByHand;
            return false;
        }
        mkdir(k3DSRoot, 0777); // the game's folder, when nothing has made it yet
        remove((std::string(sGameCia) + ".download").c_str()); // what an earlier stop left behind
        i3DSMakerStatus("Getting the game's install file (about 5 MB)...", 0, 0);
        i3DSMakerMessage("The game needs it once to make the banner. Press B to cancel.");
        printf("tssm: banner maker: fetching %s as %s\n", name, sGameCia);
        fflush(stdout);
        iUpdateFetchAsset(name, sGameCia);

        iUpdateFetchStatus st;
        bool cancelled = false;
        for (;;)
        {
            iUpdateGetFetchStatus(&st);
            // IDLE: cancelled, or the updater did not take the request (it says "checking" at once
            // when it does)
            if (st.state == IUPDATE_FETCHED || st.state == IUPDATE_ERROR || st.state == IUPDATE_IDLE)
            {
                break;
            }
            i3DSMakerStatus("Getting the game's install file (about 5 MB)...", st.done, st.total);
            const int key = i3DSMakerWait(150);
            if ((key == 2 || key == 3) && !cancelled)
            {
                cancelled = true;
                iUpdateCancel(); // the updater removes its partial file
                i3DSMakerMessage("Cancelling...");
            }
            if (key == 3)
            {
                // Wait returns at once when the system is closing the program: a nap, so the
                // lowest-priority worker gets to end.
                i3DSSleepNs(20000000);
            }
        }
        iUpdateShutdown(); // joins the worker: nothing uses the sockets after this
        i3DSNetStop();     // and the SOC memory goes back before the maker takes its own
        iUpdateGetFetchStatus(&st);

        if (st.state == IUPDATE_FETCHED)
        {
            std::vector<std::string> one;
            one.push_back(sGameCia);
            std::string w;
            if (!bm::pickSourceCia(one, titleId, OwnVersion(), w).empty())
            {
                return true;
            }
            remove(sGameCia);
            why = "The downloaded file is not this game's install file for this version, so it was deleted.";
            return false;
        }
        remove((std::string(sGameCia) + ".download").c_str());
        if (cancelled)
        {
            why = "Cancelled. Nothing was changed.";
            return false;
        }
        if (st.state == IUPDATE_IDLE)
        {
            why = std::string("The download could not be started. Try again in a moment.") + kByHand;
            return false;
        }
        switch (st.net)
        {
        case IUPDATE_NET_OFFLINE:
        case IUPDATE_NET_DNS:
        case IUPDATE_NET_CONNECT:
        case IUPDATE_NET_TIMEOUT:
            why = std::string("The game needs to download its install file once. Connect your 3DS to the "
                              "internet and try again.") + kByHand;
            break;
        default:
            why = std::string("The game could not get its install file. ") + st.message + kByHand;
            break;
        }
        return false;
    }

    // The line of a run's log on the bottom screen and in banner-maker.log.
    void RunMaker(bm::MakerJob::Mode mode, bool automatic)
    {
        Paths();
        uint64_t titleId = 0;
        i3DSUpdateInstalled(&titleId);
        printf("tssm: banner maker: %s run, title %016llx\n", mode == bm::MakerJob::Make ? "make" : "standard look",
               (unsigned long long)titleId);
        fflush(stdout);

        bm::MakerJob job;
        job.mode = mode;
        job.settings.read(sIni);
        job.gameFiles = GameFiles();
        job.buildName = TSSM_BANNER_NAME;
        job.titleId = titleId;
        job.titleVersion = i3DSMakerInstalledVersion(titleId);
        job.sourceVersion = OwnVersion();
        Candidates(job.ciaCandidates);

        i3DSMakerOpen(TSSM_BANNER_NAME ": HOME Menu banner");
        i3DSHoldHome(1); // HOME and sleep wait for the work
        Host host;
        host.log = fopen(sLog, "w");
        if (automatic)
        {
            i3DSMakerMessage("A new version was installed. Your HOME Menu banner is made again, from your game files.\n\n"
                             "It starts in a few seconds. Press B to skip it.");
            if (i3DSMakerWait(5000) == 2)
            {
                bm::MakerSettings s = job.settings;
                s.triedFor = TSSM_BANNER_VERSION;
                std::string why;
                s.write(sIni, why);
                i3DSMakerMessage("Skipped. The game starts again. Settings, HOME Menu banner makes it again.");
                i3DSMakerWait(2500);
                i3DSHoldHome(0);
                if (host.log != NULL)
                {
                    fclose(host.log);
                }
                i3DSMakerClose();
                i3DSMakerRestartAfterQuit();
                exit(0);
            }
        }
        // The game's own .cia: found on the SD card, or fetched now (the player never has to
        // know it exists).
        bm::MakerResult res;
        bool haveSource = true;
        {
            std::string w;
            if (bm::pickSourceCia(job.ciaCandidates, titleId, job.sourceVersion ? job.sourceVersion : job.titleVersion, w).empty())
            {
                host.say("Getting the game's install file");
                if (FetchSourceCia(titleId, w))
                {
                    host.say("Got it");
                    job.ciaCandidates.clear();
                    Candidates(job.ciaCandidates);
                }
                else
                {
                    host.say("Could not get it");
                    haveSource = false;
                    res.message = w;
                    if (automatic)
                    {
                        res.message += "\n\nSettings, HOME Menu banner makes it again.";
                    }
                }
            }
        }
        if (haveSource)
        {
            i3DSMakerStatus("Working...", 0, 0);
            i3DSMakerMessage(mode == bm::MakerJob::Make
                                 ? "Making your banner. This takes a minute or two. Do not turn the console off."
                                 : "Putting back the standard look. Do not turn the console off.");
            host.need = 0;
            // the new .cia is about the size of the one it is made from
            for (const std::string& c : job.ciaCandidates)
            {
                struct stat st;
                if (stat(c.c_str(), &st) == 0)
                {
                    host.need = (uint64_t)st.st_size + 1024 * 1024; // the banner may be bigger than the standard one
                    break;
                }
            }
            host.need += 1024 * 1024;
            res = bm::runMaker(job, host);
        }

        bm::MakerSettings s = job.settings;
        if (automatic)
        {
            s.triedFor = TSSM_BANNER_VERSION;
        }
        std::string why;
        if (res.ok && mode == bm::MakerJob::Make)
        {
            s.builtFor = TSSM_BANNER_VERSION;
            s.iconSha = res.iconSha;
            s.bannerSha = res.bannerSha;
            if (!s.write(sIni, why))
            {
                res.message += " (The settings file could not be saved: " + why + ")";
            }
        }
        else if (res.ok)
        {
            remove(sIni); // the standard look: nothing for the updater to keep
        }
        else if (automatic)
        {
            s.write(sIni, why);
        }
        if (host.log != NULL)
        {
            fprintf(host.log, "\n%s: %s\n", res.ok ? "done" : "failed", res.message.c_str());
            if (!res.ok && i3DSMakerAmLastError()[0] != '\0')
            {
                fprintf(host.log, "%s\n", i3DSMakerAmLastError());
            }
            fclose(host.log);
        }
        printf("tssm: banner maker: %s: %s\n", res.ok ? "done" : "failed", res.message.c_str());
        fflush(stdout);
        std::string text = res.message;
        if (res.ok)
        {
            // The HOME Menu takes the new icon and name only after the console restarts: opened
            // before that (from this screen), it kept the old ones even across later restarts.
            // So the console restarts by itself, with HOME held until then.
            text += "\n\nThis title is for this console only: do not share it.";
            i3DSMakerStatus("Done", 0, 0);
            for (int left = 3; left > 0; --left)
            {
                char line[64];
                snprintf(line, sizeof(line), "Restarting your 3DS in %d second%s (A: now).", left, left == 1 ? "" : "s");
                i3DSMakerMessage((text + "\n\n" + line).c_str());
                if (i3DSMakerWait(1000) == 1)
                {
                    break;
                }
            }
            i3DSMakerMessage((text + "\n\nRestarting your 3DS...").c_str());
            if (i3DSMakerRebootSystem())
            {
                i3DSMakerClose();
                exit(0);
            }
            text += "\n\nThe 3DS did not restart by itself. Restart it before you open the HOME Menu, "
                    "or the HOME Menu keeps the old icon and name.";
        }
        i3DSHoldHome(0);
        text += "\n\nPress A to start the game.";
        i3DSMakerStatus(res.ok ? "Done" : "Not done", 0, 0);
        i3DSMakerMessage(text.c_str());
        i3DSMakerWait(0);
        i3DSMakerClose();
        i3DSMakerRestartAfterQuit();
        exit(0);
    }
} // namespace

int i3DSBannerInstallCiaAs(const char* path, uint16_t version, char* why, size_t whySize)
{
    // The updater's way in when the installed version is a made one (each banner maker run
    // counts the version up, bmRun.cpp): AM refuses an older version than the installed one
    // (0xD8E08027), so the release goes in unchanged but for its version.
    AmSink sink;
    bool begun = false;
    try
    {
        bm::FileByteSource src(path);
        if (!src.ok())
        {
            snprintf(why, whySize, "The downloaded file could not be read. The installed version is unchanged.");
            return 0;
        }
        bm::CiaRebuild r(src);
        r.verifySource(NULL, NULL);
        r.setTitleVersion(version);
        r.prepare(NULL, NULL);
        if (!i3DSMakerAmBegin(r.outputSize(), why, whySize))
        {
            return 0;
        }
        begun = true;
        r.emit(sink, NULL, NULL);
        if (!sink.flush())
        {
            bm::fail("writing stopped");
        }
        begun = false;
        if (!i3DSMakerAmFinish(why, whySize))
        {
            return 0;
        }
        printf("tssm: update: 3ds: installed as version %u, above the installed (made) one\n", (unsigned)version);
        fflush(stdout);
        return 1;
    }
    catch (const std::exception& e)
    {
        if (begun)
        {
            i3DSMakerAmCancel();
        }
        printf("tssm: update: 3ds: the install as version %u stopped: %s %s\n", (unsigned)version, e.what(),
               i3DSMakerAmLastError());
        fflush(stdout);
        snprintf(why, whySize, "The update could not be installed (%s). The installed version is unchanged.", e.what());
        return 0;
    }
}

int i3DSBannerAvailable(void)
{
    uint64_t id = 0;
    return i3DSUpdateInstalled(&id);
}

void i3DSBannerGetState(struct i3DSBannerState* st)
{
    Paths();
    memset(st, 0, sizeof(*st));
    bm::MakerSettings s;
    st->made = s.read(sIni) && !s.builtFor.empty() ? 1 : 0; // the file also holds a choice made before any run
    st->nameKind = s.nameKind;
    snprintf(st->nameText, sizeof(st->nameText), "%s", s.nameText.c_str());
    st->iconSource = s.iconSource;
    snprintf(st->builtFor, sizeof(st->builtFor), "%s", s.builtFor.c_str());
}

void i3DSBannerSetState(const struct i3DSBannerState* st)
{
    Paths();
    bm::MakerSettings s;
    s.read(sIni);
    s.nameKind = st->nameKind;
    s.nameText = st->nameText;
    s.iconSource = st->iconSource;
    std::string why;
    s.write(sIni, why);
}

int i3DSBannerSourceReady(void)
{
    uint64_t id = 0;
    if (!i3DSUpdateInstalled(&id))
    {
        return 0;
    }
    std::vector<std::string> all;
    Candidates(all);
    std::string w;
    return bm::pickSourceCia(all, id, OwnVersion(), w).empty() ? 0 : 1;
}

int i3DSBannerKeptFile(void)
{
    Paths();
    return Exists(sGameCia) ? 1 : 0;
}

int i3DSBannerDeleteKept(void)
{
    Paths();
    const bool ok = remove(sGameCia) == 0;
    printf("tssm: banner maker: the kept install file %s\n", ok ? "was deleted" : "could not be deleted");
    fflush(stdout);
    return ok ? 1 : 0;
}

int i3DSBannerRequestRun(int mode)
{
    Paths();
    FILE* f = fopen(sRun, "w");
    if (f == NULL)
    {
        return 0;
    }
    fprintf(f, "%s\n", mode == 1 ? "standard" : "make");
    fclose(f);
    return i3DSMakerRestartAfterQuit();
}

void i3DSBannerStartup(void)
{
    uint64_t id = 0;
    if (!i3DSUpdateInstalled(&id))
    {
        return;
    }
    Paths();
    if (Exists(sRun))
    {
        char word[16] = "";
        FILE* f = fopen(sRun, "r");
        if (f != NULL)
        {
            if (fgets(word, sizeof(word), f) == NULL)
            {
                word[0] = '\0';
            }
            fclose(f);
        }
        remove(sRun); // first, so that a crash cannot repeat the run at every start
        RunMaker(strncmp(word, "standard", 8) == 0 ? bm::MakerJob::Standard : bm::MakerJob::Make, false);
        return;
    }
    bm::MakerSettings s;
    if (s.read(sIni) && !s.builtFor.empty() && s.builtFor != TSSM_BANNER_VERSION && s.triedFor != TSSM_BANNER_VERSION)
    {
        // The maker reads Xbox and GameCube files only: with PS2 files the run could only fail,
        // after fetching and checking the install file. This version keeps the standard look;
        // the next one tries again, in case the files were changed back.
        if (bm::ps2GameFiles(GameFiles()))
        {
            s.triedFor = TSSM_BANNER_VERSION;
            std::string why;
            s.write(sIni, why);
            printf("tssm: banner maker: the game files are the PlayStation 2 release's; the banner is not made again\n");
            fflush(stdout);
            return;
        }
        RunMaker(bm::MakerJob::Make, true);
    }
}

int i3DSBannerArtIsMakers(const char* iconHex, const char* bannerHex)
{
    Paths();
    bm::MakerSettings s;
    if (!s.read(sIni) || s.iconSha.empty() || s.bannerSha.empty())
    {
        return 0;
    }
    return s.iconSha == iconHex && s.bannerSha == bannerHex ? 1 : 0;
}

void i3DSBannerKeepUpdate(const char* ciaPath)
{
    Paths();
    // Only a file that is there is replaced by the new version's: a player who deleted it gets it
    // again by the run's own fetch, when one is needed.
    if (!Exists(sGameCia))
    {
        return;
    }
    if (iHostRenameReplace(ciaPath, sGameCia))
    {
        printf("tssm: banner maker: the new version's .cia is kept as %s\n", sGameCia);
    }
    else
    {
        printf("tssm: banner maker: could not keep the new .cia as %s\n", sGameCia);
    }
    fflush(stdout);
}
