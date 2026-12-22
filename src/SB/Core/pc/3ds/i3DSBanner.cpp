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
    char sIni[128], sRun[128], sLog[128], sGameCia[128], sMark[128];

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
        snprintf(sMark, sizeof(sMark), "%s/banner-maker.running", k3DSRoot);
    }

    bool Exists(const char* path)
    {
        struct stat st;
        return stat(path, &st) == 0 && S_ISREG(st.st_mode);
    }

    uint64_t NowMs()
    {
        return i3DSMonotonicNs() / 1000000;
    }

    // `a` is an older version than `b`; false when either cannot be read.
    bool Older(const std::string& a, const char* b)
    {
        iUpdateVersion va, vb;
        return iUpdateParseVersion(a.c_str(), a.size(), &va) && iUpdateParseVersion(b, strlen(b), &vb) &&
               iUpdateCompareVersions(va, vb) < 0;
    }

    bool SaveSettings(const bm::MakerSettings& settings, std::string& why)
    {
        const std::string pending = std::string(sIni) + ".pending";
        if (!settings.write(pending, why))
        {
            remove(pending.c_str());
            return false;
        }
        if (!iHostRenameReplace(pending.c_str(), sIni))
        {
            remove(pending.c_str());
            why = "cannot replace the banner settings";
            return false;
        }
        return true;
    }

    // Test builds: TSSM_TEST_MAKER_FAIL=install (the installer refuses the made title, as with no room
    // on the SD card) or reboot (the console's restart does not happen), for the late failures
    // emulator runs cannot cause.
    bool TestFail(const char* what)
    {
#ifdef TSSM_UPDATE_TEST_BUILD
        const char* fail = getenv("TSSM_TEST_MAKER_FAIL");
        if (fail != NULL && strcmp(fail, what) == 0)
        {
            FILE* f = fopen((std::string(k3DSRoot) + "/banner-maker.test.log").c_str(), "a");
            if (f != NULL)
            {
                fprintf(f, "test: TSSM_TEST_MAKER_FAIL=%s\n", what);
                fclose(f);
            }
            return true;
        }
#else
        (void)what;
#endif
        return false;
    }

    // A wait on one of the maker's screens. In a test build, TSSM_TEST_MAKER_KEY stands in for the
    // player in emulator runs: "notice:B:1500,result:A:8000" presses that button once on the named
    // screen when it has been up that many milliseconds.
    int ScreenWait(const char* screen, uint64_t shownMs, int timeoutMs)
    {
#ifdef TSSM_UPDATE_TEST_BUILD
        static std::string sPressed;
        const char* keys = getenv("TSSM_TEST_MAKER_KEY");
        const std::string tag = std::string(screen) + ":";
        const char* at = keys != NULL ? strstr(keys, tag.c_str()) : NULL;
        char button = 0;
        unsigned afterMs = 0;
        if (at != NULL && (at == keys || at[-1] == ',') && sPressed.find(tag) == std::string::npos &&
            sscanf(at + tag.size(), "%c:%u", &button, &afterMs) == 2 && (button == 'A' || button == 'B'))
        {
            uint64_t up = NowMs() - shownMs;
            if (up < afterMs && (timeoutMs == 0 || afterMs - up < (uint64_t)timeoutMs))
            {
                const int real = i3DSMakerWait((int)(afterMs - up));
                if (real != 0)
                {
                    return real;
                }
                up = afterMs;
            }
            if (up >= afterMs)
            {
                sPressed += tag;
                // stdout is the maker's screen while it is open: the line goes to a file of its own.
                FILE* f = fopen((std::string(k3DSRoot) + "/banner-maker.test.log").c_str(), "a");
                if (f != NULL)
                {
                    fprintf(f, "test: %c on the %s screen after %llu ms\n", button, screen,
                            (unsigned long long)(NowMs() - shownMs));
                    fclose(f);
                }
                return button == 'A' ? 1 : 2;
            }
        }
#else
        (void)screen;
        (void)shownMs;
#endif
        return i3DSMakerWait(timeoutMs);
    }

    // A notice that goes by itself after `seconds` (A: sooner): what an automatic run says, since
    // nobody may be watching. False when the system is closing the program.
    bool TimedNotice(const char* screen, const char* status, const std::string& text, int seconds)
    {
        const uint64_t shown = NowMs();
        i3DSMakerStatus(status, 0, 0);
        for (int left = seconds; left > 0; --left)
        {
            char line[64];
            snprintf(line, sizeof(line), "\n\nStarting the game in %d second%s (A: now).", left, left == 1 ? "" : "s");
            i3DSMakerMessage((text + line).c_str());
            const uint64_t until = shown + (uint64_t)(seconds - left + 1) * 1000;
            for (uint64_t now = NowMs(); now < until; now = NowMs())
            {
                const int key = ScreenWait(screen, shown, (int)(until - now));
                if (key == 4)
                {
                    return false;
                }
                if (key == 1)
                {
                    return true;
                }
            }
        }
        return true;
    }

    // What a run the player started says when it did not work: they are there and asked for it,
    // so it stays until A. False when the system is closing the program.
    bool WaitForA(const char* screen, const char* status, const std::string& text)
    {
        const uint64_t shown = NowMs();
        i3DSMakerStatus(status, 0, 0);
        i3DSMakerMessage((text + "\n\nPress A to start the game.").c_str());
        for (;;)
        {
            const int key = ScreenWait(screen, shown, 0);
            if (key == 1)
            {
                return true;
            }
            if (key == 4)
            {
                return false;
            }
        }
    }

    // The few seconds before an automatic run: 1 go on (A, or no button), 2 later (B), 4 the
    // system is closing the program.
    int AutoNotice()
    {
        const uint64_t shown = NowMs();
        i3DSMakerStatus("Your HOME Menu banner", 0, 0);
        for (int left = 3; left > 0; --left)
        {
            char text[320];
            snprintf(text, sizeof(text),
                     "A new version was installed. Your HOME Menu banner is being made again (about 1-2 "
                     "minutes, then the console restarts).\n\nStarting in %d second%s.   B: later",
                     left, left == 1 ? "" : "s");
            i3DSMakerMessage(text);
            const uint64_t until = shown + (uint64_t)(4 - left) * 1000;
            for (uint64_t now = NowMs(); now < until; now = NowMs())
            {
                const int key = ScreenWait("notice", shown, (int)(until - now));
                if (key == 1 || key == 2 || key == 4)
                {
                    return key;
                }
            }
        }
        return 1;
    }

    // The system is closing the program (HOME Menu's close, the power button): it ends now, as
    // the old code did, instead of going on into the game's start-up.
    void ExitForSystem(FILE* log, bool homeHeld)
    {
        printf("tssm: banner maker: the system is closing the program\n");
        fflush(stdout);
        if (log != NULL)
        {
            fprintf(log, "\nthe system closed the program\n");
            fclose(log);
        }
        if (homeHeld)
        {
            i3DSHoldHome(0);
        }
        i3DSMakerClose();
        exit(0);
    }

    // Back to the game. A run that got past checking the .cia (the maker's 26 MB, AM, its own
    // screens) restarts the game in a fresh process, as the maker always did; after an early stop
    // this process goes on into the game's start-up.
    void Finish(bool fresh, const char* how)
    {
        i3DSHoldHome(0);
        i3DSMakerClose();
        printf("tssm: banner maker: %s (%s)\n", fresh ? "restarting the game" : "continuing to the game", how);
        fflush(stdout);
        if (fresh)
        {
            i3DSMakerRestartAfterQuit();
            exit(0);
        }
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
            if (TestFail("install"))
            {
                why = "The system's title installer did not start (test). The game was left as it was.";
                return NULL;
            }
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
    // held by the caller. True when the file is there; otherwise `why` says in plain words, and
    // `closing` when the system is closing the program.
    bool FetchSourceCia(uint64_t titleId, std::string& why, bool& closing)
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
            if ((key == 2 || key == 3 || key == 4) && !cancelled)
            {
                cancelled = true;
                iUpdateCancel(); // the updater removes its partial file
                i3DSMakerMessage("Cancelling...");
            }
            if (key == 4)
            {
                closing = true;
                // Wait returns at once when the system is closing the program: a nap, so the
                // lowest-priority worker gets to end.
                i3DSSleepNs(20000000);
            }
        }
        // Joins the worker; each request closed its own TLS connection.
        iUpdateShutdown();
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

    void RunMaker(bm::MakerJob::Mode mode, uint64_t titleId, const bm::MakerSettings& settings,
                  const std::string& localSource)
    {
        const bool automatic = !localSource.empty();
        printf("tssm: banner maker: %s%s run, title %016llx\n", automatic ? "automatic " : "",
               mode == bm::MakerJob::Make ? "make" : "standard look", (unsigned long long)titleId);
        fflush(stdout);

        bm::MakerJob job;
        job.mode = mode;
        job.settings = settings;
        job.gameFiles = GameFiles();
        job.buildName = TSSM_BANNER_NAME;
        job.titleId = titleId;
        job.titleVersion = i3DSMakerInstalledVersion(titleId);
        job.sourceVersion = OwnVersion();
        if (automatic)
        {
            job.ciaCandidates.push_back(localSource);
        }
        else
        {
            Candidates(job.ciaCandidates);
        }

        i3DSMakerOpen(TSSM_BANNER_NAME ": HOME Menu banner");
        i3DSHoldHome(1); // HOME and sleep wait for the work
        Host host;
        host.log = fopen(sLog, "w");
        bm::MakerResult res;
        bool haveSource = true;
        std::string why;
        if (automatic)
        {
            host.say("A new version was installed: the banner is made again");
            const int go = AutoNotice();
            if (go == 4)
            {
                ExitForSystem(host.log, true);
            }
            if (go == 2)
            {
                // Not recorded as tried: the next start offers it again.
                host.say("B: later. Nothing was changed.");
                if (host.log != NULL)
                {
                    fclose(host.log);
                }
                if (!TimedNotice("later", "Later",
                                 "Your banner is made again at a later start. Make my banner (Settings, HOME "
                                 "Menu banner) does it any time.",
                                 2))
                {
                    ExitForSystem(NULL, true);
                }
                Finish(false, "B: later");
                return;
            }
            // Recorded before the work, so a run that fails or is cut off is not repeated at every
            // start.
            job.settings.triedFor = TSSM_BANNER_VERSION;
            if (!SaveSettings(job.settings, why))
            {
                haveSource = false;
                res.message = "The banner settings file could not be saved (" + why + "), so nothing was changed.";
            }
        }
        else if (bm::pickSourceCia(job.ciaCandidates, titleId, job.sourceVersion ? job.sourceVersion : job.titleVersion,
                                   why)
                     .empty())
        {
            host.say("Getting the game's install file");
            bool closing = false;
            haveSource = FetchSourceCia(titleId, why, closing);
            if (closing)
            {
                ExitForSystem(host.log, true);
            }
            if (haveSource)
            {
                host.say("Got it");
                job.ciaCandidates.clear();
                Candidates(job.ciaCandidates);
                // The sockets' 1 MB goes back before the maker takes its memory.
                i3DSNetStop();
            }
            else
            {
                host.say("Could not get it");
                res.message = why;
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
            // There until the result is in: a run that never gets there (the console was turned
            // off) is told at the next start.
            FILE* mark = fopen(sMark, "w");
            if (mark != NULL)
            {
                fprintf(mark, "%s\n", automatic ? "automatic" : mode == bm::MakerJob::Make ? "make" : "standard");
                fclose(mark);
            }
            res = bm::runMaker(job, host);
        }

        if (res.ok && mode == bm::MakerJob::Make)
        {
            bm::MakerSettings s = job.settings;
            s.builtFor = TSSM_BANNER_VERSION;
            s.iconSha = res.iconSha;
            s.bannerSha = res.bannerSha;
            if (!SaveSettings(s, why))
            {
                res.message += " (The settings file could not be saved: " + why + ")";
            }
        }
        else if (res.ok)
        {
            remove(sIni); // the standard look: nothing for the updater to keep
        }
        else if (!res.pastCheck && res.source == sGameCia)
        {
            // The kept file failed its own check: a later run gets a whole one instead.
            remove(sGameCia);
            res.message += " The damaged install file was deleted.";
        }
        remove(sMark);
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
            const uint64_t shown = NowMs();
            for (int left = 3; left > 0; --left)
            {
                char line[64];
                snprintf(line, sizeof(line), "Restarting your 3DS in %d second%s (A: now).", left, left == 1 ? "" : "s");
                i3DSMakerMessage((text + "\n\n" + line).c_str());
                const int key = ScreenWait("restart", shown, 1000);
                if (key == 4)
                {
                    ExitForSystem(NULL, true);
                }
                if (key == 1)
                {
                    break;
                }
            }
            i3DSMakerMessage((text + "\n\nRestarting your 3DS...").c_str());
            if (!TestFail("reboot") && i3DSMakerRebootSystem())
            {
                i3DSMakerClose();
                exit(0);
            }
            text += "\n\nThe 3DS did not restart by itself. Restart it before you open the HOME Menu, "
                    "or the HOME Menu keeps the old icon and name.";
        }
        else if (automatic)
        {
            text = "Your HOME Menu banner could not be made again. " + text +
                   "\n\nMake my banner (Settings, HOME Menu banner) tries again.";
        }
        const char* status = res.ok ? "Done" : "Not done";
        if (!(automatic ? TimedNotice("result", status, text, 5) : WaitForA("result", status, text)))
        {
            ExitForSystem(NULL, true);
        }
        Finish(res.pastCheck, res.ok ? "done" : res.message.c_str());
    }

    // The last run never reached its result (the console was turned off while it worked).
    void InterruptedNotice()
    {
        char kind[16] = "";
        FILE* f = fopen(sMark, "r");
        if (f != NULL)
        {
            if (fgets(kind, sizeof(kind), f) == NULL)
            {
                kind[0] = '\0';
            }
            kind[strcspn(kind, "\r\n")] = '\0';
            fclose(f);
        }
        remove(sMark);
        printf("tssm: banner maker: the last run (%s) did not finish\n", kind);
        fflush(stdout);
        i3DSMakerOpen(TSSM_BANNER_NAME ": HOME Menu banner");
        if (!TimedNotice("interrupted", "Not done",
                         "The last HOME Menu banner run did not finish: the console was turned off while it "
                         "worked. Make my banner (Settings, HOME Menu banner) tries again.",
                         5))
        {
            ExitForSystem(NULL, false);
        }
        i3DSMakerClose();
    }

    // The quiet download (i3DSBannerQuietFrame).
    enum
    {
        kQuietOff,
        kQuietWaiting,
        kQuietRunning,
        kQuietDone,
        kQuietFailed
    };
    int sQuiet = kQuietOff;
    uint64_t sQuietTitle;
    int sQuietSteady;
    uint64_t sQuietLastFrame;
    uint64_t sQuietStarted;
    uint32_t sQuietSleeps;
    int sQuietRestarts;
    const char* sQuietStop; // why it was cancelled, while that is under way

    void QuietEnd(int state, const char* what)
    {
        sQuiet = state;
        printf("tssm: banner maker: quiet download: %s (%.1f s)\n", what,
               (double)(NowMs() - sQuietStarted) / 1000.0);
        fflush(stdout);
    }
} // namespace

int i3DSBannerInstallCiaAs(const char* path, uint16_t version, char* why, size_t whySize)
{
    // The updater's way in when the installed version is a made one (each banner maker run
    // counts the version up, bmRun.cpp): AM refuses an older version than the installed one
    // (0xD8E08027), so the release goes in unchanged but for its version and content ID.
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
    st->sound = s.sound;
    snprintf(st->builtFor, sizeof(st->builtFor), "%s", s.builtFor.c_str());
    if (st->made && s.builtFor != TSSM_BANNER_VERSION)
    {
        st->behind = Older(s.builtFor, TSSM_BANNER_VERSION) ? 1 : 2;
        st->autoTried = s.triedFor == TSSM_BANNER_VERSION ? 1 : 0;
    }
}

void i3DSBannerSetState(const struct i3DSBannerState* st)
{
    Paths();
    bm::MakerSettings s;
    s.read(sIni);
    s.nameKind = st->nameKind;
    s.nameText = st->nameText;
    s.iconSource = st->iconSource;
    s.sound = st->sound;
    std::string why;
    SaveSettings(s, why);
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
    if (Exists(sMark))
    {
        InterruptedNotice();
    }
    bm::MakerSettings s;
    const bool haveSettings = s.read(sIni);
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
        RunMaker(strncmp(word, "standard", 8) == 0 ? bm::MakerJob::Standard : bm::MakerJob::Make, id, s, "");
        return;
    }
    if (!haveSettings || s.builtFor.empty() || s.builtFor == TSSM_BANNER_VERSION || s.triedFor == TSSM_BANNER_VERSION)
    {
        return;
    }
    std::vector<std::string> candidates;
    Candidates(candidates);
    std::string why;
    const std::string source = bm::pickSourceCia(candidates, id, OwnVersion(), why);
    if (!source.empty())
    {
        RunMaker(bm::MakerJob::Make, id, s, source);
        return;
    }
    // No .cia for this version (a QR or FBI install, or an update by 0.9.9's updater): start-up
    // never waits on the network, so the game gets it in the background once it runs.
    if (Older(s.builtFor, TSSM_BANNER_VERSION))
    {
        sQuiet = kQuietWaiting;
        sQuietTitle = id;
        printf("tssm: banner maker: made for %s and no install file for %s on the SD card: it is "
               "downloaded in the background once the game runs\n",
               s.builtFor.c_str(), TSSM_BANNER_VERSION);
        fflush(stdout);
    }
}

void i3DSBannerQuietFrame(int overlayOpen)
{
    if (sQuiet == kQuietWaiting)
    {
        // Like the updater's check at start-up (gui/iGuiUpdates.cpp), after the game's own frames
        // have come at their pace for a while: 150 of them, so that check (60) goes first.
        const uint64_t now = NowMs();
        sQuietSteady = !overlayOpen && now - sQuietLastFrame < 200 ? sQuietSteady + 1 : 0;
        sQuietLastFrame = now;
        if (sQuietSteady < 150 || !iUpdateCanFetch())
        {
            return;
        }
        sQuietStarted = now;
        iUpdateStatus us;
        iUpdateGetStatus(&us);
        if (us.state == IUPDATE_AVAILABLE || us.state == IUPDATE_DONE_RESTART)
        {
            // The newest release is not this version: its update keeps its own .cia instead.
            QuietEnd(kQuietOff, "not started: a newer version is out");
            return;
        }
        char name[96];
        snprintf(name, sizeof(name), "%s%s-3DS.cia", kUpdateAssetPrefix, TSSM_BANNER_VERSION);
        remove((std::string(sGameCia) + ".download").c_str());
        printf("tssm: banner maker: quiet download: %s as %s (try %d)\n", name, sGameCia, sQuietRestarts + 1);
        fflush(stdout);
        iUpdateFetchAsset(name, sGameCia);
        iUpdateFetchStatus fs;
        iUpdateGetFetchStatus(&fs);
        if (fs.state == IUPDATE_IDLE)
        {
            QuietEnd(kQuietFailed, "the updater did not take the request");
            return;
        }
        sQuiet = kQuietRunning;
        sQuietSleeps = i3DSSleepCount();
        sQuietStop = NULL;
        return;
    }
    if (sQuiet != kQuietRunning)
    {
        return;
    }
    iUpdateFetchStatus fs;
    iUpdateGetFetchStatus(&fs);
    if (fs.state == IUPDATE_FETCHED)
    {
        std::vector<std::string> one(1, sGameCia);
        std::string why;
        if (bm::pickSourceCia(one, sQuietTitle, OwnVersion(), why).empty())
        {
            remove(sGameCia);
            QuietEnd(kQuietFailed, "the file is not this title at this version; deleted");
            return;
        }
        QuietEnd(kQuietDone, "saved; the next start makes the banner again");
        return;
    }
    if (fs.state == IUPDATE_ERROR)
    {
        printf("tssm: banner maker: quiet download: %s%s%s\n", fs.message, fs.net != IUPDATE_NET_OK ? " " : "",
               fs.net != IUPDATE_NET_OK ? iUpdateNetName(fs.net) : "");
        QuietEnd(kQuietFailed, "failed; tried again at the next start");
        return;
    }
    if (fs.state == IUPDATE_IDLE)
    {
        // Cancelled below. It starts over once the game runs again, a few times at most.
        const bool again = sQuietStop != NULL && ++sQuietRestarts <= 3;
        printf("tssm: banner maker: quiet download: stopped (%s)\n", sQuietStop != NULL ? sQuietStop : "cancelled");
        QuietEnd(again ? kQuietWaiting : kQuietFailed, again ? "starts again later" : "not again this start");
        sQuietSteady = 0;
        return;
    }
    // The overlay's Updates section and the player's own runs get the updater to themselves, and
    // a connection from before a sleep is gone.
    if (sQuietStop == NULL && (overlayOpen || i3DSSleepCount() != sQuietSleeps))
    {
        sQuietStop = overlayOpen ? "the menu was opened" : "the console slept";
        iUpdateCancel();
    }
}

int i3DSBannerQuietState(void)
{
    return sQuiet;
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
    // Keep the verified update for an existing made banner so startup can rebuild it offline.
    bm::MakerSettings s;
    if (!Exists(sGameCia) && (!s.read(sIni) || s.builtFor.empty()))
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
