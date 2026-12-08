// tssm_launchercopytest: the one-time copy for players RecompLauncher installed
// before 0.9.9 (iRecompLauncher.h; temporary, removed with it).
//
//   tssm_launchercopytest <scratch folder>
//
// Old data and an empty new place give the data in the new place and the old
// untouched; a new place with data gets nothing; RECOMPLAUNCHER unset copies
// nothing and makes no folder; a copy that fails midway leaves nothing behind,
// and the next start does it. A mod's saves go inside the new saves folder.
// The same place spelled another way, one place inside the other, a file where
// a folder goes and a folder where a file goes get nothing; with only some of
// the variables set, only those things are copied.

#include "iHost.h"
#include "iRecompLauncher.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <share.h>
#include <sys/stat.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

static int sChecks, sFailures;

#define CHECK(c, ...)                                                                              \
    do                                                                                             \
    {                                                                                              \
        sChecks++;                                                                                 \
        if (!(c))                                                                                  \
        {                                                                                          \
            sFailures++;                                                                           \
            printf("  FAIL %s:%d: %s -- ", __FILE__, __LINE__, #c);                                \
            printf(__VA_ARGS__);                                                                   \
            printf("\n");                                                                          \
        }                                                                                          \
    } while (0)

static std::string sRoot;

static std::string Read(const std::string& path)
{
    std::string s;
    FILE* f = fopen(path.c_str(), "rb");
    if (f == NULL)
        return "<missing>";
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0)
        s.append(buf, n);
    fclose(f);
    return s;
}

static void MakeDirs(const std::string& path)
{
    for (size_t i = 1; i <= path.size(); i++)
        if (i == path.size() || path[i] == '/')
            iHostMakeDir(path.substr(0, i).c_str());
}

static void Write(const std::string& path, const char* text)
{
    MakeDirs(path.substr(0, path.rfind('/')));
    FILE* f = fopen(path.c_str(), "wb");
    if (f != NULL)
    {
        fputs(text, f);
        fclose(f);
    }
}

static bool Exists(const std::string& path)
{
    return iHostPathExists(path.c_str());
}

static void Remove(const std::string& p)
{
    iHostFileInfo info;
    if (!iHostStat(p.c_str(), &info))
        return;
    if (info.is_dir)
    {
        iHostDir* d = iHostDirOpen(p.c_str());
        std::string names[256];
        int count = 0;
        if (d != NULL)
        {
            for (const char* n = iHostDirNext(d); n != NULL && count < 256; n = iHostDirNext(d))
                names[count++] = n;
            iHostDirClose(d);
        }
        for (int i = 0; i < count; i++)
            Remove(p + "/" + names[i]);
        iHostRemoveDir(p.c_str());
    }
    else
        iHostRemoveFile(p.c_str());
}

// A fresh folder for one case.
static std::string Case(const char* name)
{
    std::string dir = sRoot + "/" + name;
    Remove(dir);
    MakeDirs(dir);
    return dir;
}

static iRecompLauncherPlaces Places(const std::string& oldDir, const std::string& newDir,
                                    std::string* keep)
{
    // keep[] holds the strings the struct points into.
    keep[0] = oldDir + "/saves";
    keep[1] = newDir + "/saves";
    keep[2] = oldDir + "/local2";
    keep[3] = newDir + "/local2";
    keep[4] = oldDir + "/exe/config.ini";
    keep[5] = newDir + "/config.ini";
    keep[6] = oldDir + "/exe/codes.ini";
    keep[7] = newDir + "/codes.ini";
    keep[8] = oldDir + "/exe/mods";
    keep[9] = newDir + "/mods";
    iRecompLauncherPlaces p = {};
    p.oldSaves = keep[0].c_str();
    p.newSaves = keep[1].c_str();
    p.oldLocal2 = keep[2].c_str();
    p.newLocal2 = keep[3].c_str();
    p.oldConfig = keep[4].c_str();
    p.newConfig = keep[5].c_str();
    p.oldCodes = keep[6].c_str();
    p.newCodes = keep[7].c_str();
    p.oldMods = keep[8].c_str();
    p.newMods = keep[9].c_str();
    return p;
}

static const char kOldConfig[] = "; old\n[assets]\npath = E:/game\n[video]\nmode = windowed\n";

static void OldData(const std::string& oldDir)
{
    Write(oldDir + "/saves/A/78-GGVE-SpongeBobMovie01.gci", "slot one");
    Write(oldDir + "/saves/ghosts/BB01.ghost", "ghost");
    Write(oldDir + "/local2/player2.ini", "[coop]\nname = P2\n");
    Write(oldDir + "/exe/config.ini", kOldConfig);
    Write(oldDir + "/exe/codes.ini", "$Moon jump\n");
    Write(oldDir + "/exe/mods/hat/hat.HIP", "mod");
    Write(oldDir + "/exe/mods/mods.ini", "hat\n");
    iHostSetFileTime((oldDir + "/saves/A/78-GGVE-SpongeBobMovie01.gci").c_str(), 1000000000);
}

static bool OldUntouched(const std::string& oldDir)
{
    iHostFileInfo info;
    return Read(oldDir + "/saves/A/78-GGVE-SpongeBobMovie01.gci") == "slot one" &&
           Read(oldDir + "/saves/ghosts/BB01.ghost") == "ghost" &&
           Read(oldDir + "/local2/player2.ini") == "[coop]\nname = P2\n" &&
           Read(oldDir + "/exe/config.ini") == kOldConfig &&
           Read(oldDir + "/exe/codes.ini") == "$Moon jump\n" &&
           Read(oldDir + "/exe/mods/hat/hat.HIP") == "mod" &&
           iHostStat((oldDir + "/saves/A/78-GGVE-SpongeBobMovie01.gci").c_str(), &info) &&
           info.mtime == 1000000000;
}

// 1. Everything old, nothing new: all five copied, the old left as it was.
static void TestCopy()
{
    printf("-- old data, new place missing or empty\n");
    std::string dir = Case("copy");
    OldData(dir + "/old");
    MakeDirs(dir + "/new/saves"); // the launcher or a run may have made it empty
    std::string keep[10];
    iRecompLauncherPlaces p = Places(dir + "/old", dir + "/new", keep);
    CHECK(iRecompLauncherCopy(&p) == 5, "five things copied");
    CHECK(Read(dir + "/new/saves/A/78-GGVE-SpongeBobMovie01.gci") == "slot one", "save");
    CHECK(Read(dir + "/new/saves/ghosts/BB01.ghost") == "ghost", "ghost in a subfolder");
    CHECK(Read(dir + "/new/local2/player2.ini") == "[coop]\nname = P2\n", "Player 2");
    CHECK(Read(dir + "/new/config.ini") == kOldConfig, "config.ini");
    CHECK(Read(dir + "/new/codes.ini") == "$Moon jump\n", "codes.ini");
    CHECK(Read(dir + "/new/mods/hat/hat.HIP") == "mod" && Read(dir + "/new/mods/mods.ini") == "hat\n",
          "mods");
    iHostFileInfo info;
    CHECK(iHostStat((dir + "/new/saves/A/78-GGVE-SpongeBobMovie01.gci").c_str(), &info) &&
              info.mtime == 1000000000,
          "the save keeps its date");
    CHECK(OldUntouched(dir + "/old"), "old files untouched");
    CHECK(!Exists(dir + "/new/saves.copying") && !Exists(dir + "/new/config.ini.copying"),
          "no temporary left");

    // A second start: the new places have data now, so nothing is copied again,
    // even when the old ones change.
    Write(dir + "/old/saves/A/78-GGVE-SpongeBobMovie01.gci", "changed later");
    Write(dir + "/old/exe/config.ini", "[assets]\npath = elsewhere\n");
    CHECK(iRecompLauncherCopy(&p) == 0, "second start copies nothing");
    CHECK(Read(dir + "/new/saves/A/78-GGVE-SpongeBobMovie01.gci") == "slot one", "save kept");
    CHECK(Read(dir + "/new/config.ini") == kOldConfig, "config kept");
}

// 2. New places with data of their own: nothing copied, nothing changed.
static void TestNewHasData()
{
    printf("-- new place already has data\n");
    std::string dir = Case("hasdata");
    OldData(dir + "/old");
    Write(dir + "/new/saves/A/mine.gci", "new save");
    Write(dir + "/new/local2/player2.ini", "new p2");
    const char* gameConfig = "[assets]\npath = \n[video]\nmode = borderless\n";
    Write(dir + "/new/config.ini", gameConfig);
    Write(dir + "/new/codes.ini", "$Mine\n");
    Write(dir + "/new/mods/mods.ini", "");
    std::string keep[10];
    iRecompLauncherPlaces p = Places(dir + "/old", dir + "/new", keep);
    CHECK(iRecompLauncherCopy(&p) == 0, "nothing copied");
    CHECK(Read(dir + "/new/saves/A/mine.gci") == "new save" &&
              !Exists(dir + "/new/saves/A/78-GGVE-SpongeBobMovie01.gci"),
          "saves as they were");
    CHECK(Read(dir + "/new/local2/player2.ini") == "new p2", "Player 2 as it was");
    CHECK(Read(dir + "/new/config.ini") == gameConfig, "config.ini as it was");
    CHECK(Read(dir + "/new/codes.ini") == "$Mine\n", "codes.ini as it was");
    CHECK(!Exists(dir + "/new/mods/hat"), "mods as they were");
    CHECK(OldUntouched(dir + "/old"), "old files untouched");
}

// 3. A config.ini the launcher wrote first, with only its own settings (no
// [assets]): the player's old one replaces it. An empty one too.
static void TestLauncherConfig()
{
    printf("-- config.ini with only the launcher's settings\n");
    std::string dir = Case("launcherconfig");
    OldData(dir + "/old");
    Write(dir + "/new/config.ini", "[video]\nmode=borderless\nheight=480\n[audio]\nmaster_volume=100\n");
    Write(dir + "/new/codes.ini", "");
    std::string keep[10];
    iRecompLauncherPlaces p = Places(dir + "/old", dir + "/new", keep);
    p.oldSaves = p.oldLocal2 = p.oldMods = NULL;
    CHECK(iRecompLauncherCopy(&p) == 2, "config.ini and the empty codes.ini replaced");
    CHECK(Read(dir + "/new/config.ini") == kOldConfig, "the player's config.ini");
    CHECK(Read(dir + "/new/codes.ini") == "$Moon jump\n", "the player's codes.ini");
}

// 4. Nothing old: nothing made.
static void TestNothingOld()
{
    printf("-- no old data\n");
    std::string dir = Case("nothingold");
    MakeDirs(dir + "/old/saves"); // there, but empty
    std::string keep[10];
    iRecompLauncherPlaces p = Places(dir + "/old", dir + "/new", keep);
    CHECK(iRecompLauncherCopy(&p) == 0, "nothing copied");
    CHECK(!Exists(dir + "/new"), "no new folder made");
}

// Makes one old file unreadable while it is held; true if that worked.
struct Unreadable
{
    std::string path;
    int fd = -1;
    bool on = false;
    explicit Unreadable(const std::string& p) : path(p)
    {
#ifdef _WIN32
        on = _sopen_s(&fd, p.c_str(), _O_RDONLY | _O_BINARY, _SH_DENYRW, _S_IREAD) == 0;
#else
        on = chmod(p.c_str(), 0) == 0 && access(p.c_str(), R_OK) != 0; // not as root
#endif
    }
    ~Unreadable()
    {
#ifdef _WIN32
        if (fd >= 0)
            _close(fd);
#else
        chmod(path.c_str(), 0644);
#endif
    }
};

// 5. A copy that fails midway: the new place is left as it was (missing, or
// empty), no partial copy hides anything, and the next start copies it all.
static void TestFailure()
{
    printf("-- a copy that fails midway\n");
    std::string dir = Case("failure");
    OldData(dir + "/old");
    Write(dir + "/old/saves/Z/last.gci", "last"); // after A/ and ghosts/
    MakeDirs(dir + "/new/saves");
    std::string keep[10];
    iRecompLauncherPlaces p = Places(dir + "/old", dir + "/new", keep);
    p.oldLocal2 = p.oldConfig = p.oldCodes = p.oldMods = NULL;
    {
        Unreadable lock(dir + "/old/saves/Z/last.gci");
        if (!lock.on)
        {
            printf("  (skipped: this system would not make a file unreadable)\n");
            return;
        }
        CHECK(iRecompLauncherCopy(&p) == 0, "the failed copy counts nothing");
        CHECK(!Exists(dir + "/new/saves/A") && !Exists(dir + "/new/saves.copying"),
              "nothing half-copied left behind");
        CHECK(Exists(dir + "/new/saves"), "the empty folder that was there is still there");
    }
    CHECK(iRecompLauncherCopy(&p) == 1, "the next start copies");
    CHECK(Read(dir + "/new/saves/Z/last.gci") == "last" &&
              Read(dir + "/new/saves/A/78-GGVE-SpongeBobMovie01.gci") == "slot one",
          "all of it");
    CHECK(OldUntouched(dir + "/old"), "old files untouched");

    // A leftover from a start that was killed mid-copy is replaced, not merged.
    std::string dir2 = Case("leftover");
    OldData(dir2 + "/old");
    Write(dir2 + "/new/saves.copying/A/stray.gci", "stray");
    std::string keep2[10];
    iRecompLauncherPlaces p2 = Places(dir2 + "/old", dir2 + "/new", keep2);
    p2.oldLocal2 = p2.oldConfig = p2.oldCodes = p2.oldMods = NULL;
    CHECK(iRecompLauncherCopy(&p2) == 1, "copied over the leftover");
    CHECK(!Exists(dir2 + "/new/saves/A/stray.gci") && !Exists(dir2 + "/new/saves.copying"),
          "the leftover is gone");
}

// 6. A mod in use: its saves and Player 2's folder go inside the new saves
// folder (iSaveStoreRoot keeps them there under the launcher), after the
// disc's, which still copy although the mod's now sit in their new folder.
static void TestModSaves()
{
    printf("-- a mod's saves\n");
    std::string dir = Case("modsaves");
    OldData(dir + "/old");
    Write(dir + "/old/user/mods/hat/saves/A/78-GGVE-SpongeBobMovie01.gci", "hat slot");
    Write(dir + "/old/user/mods/hat/local2/player2.ini", "hat p2");
    std::string keep[14];
    iRecompLauncherPlaces p = Places(dir + "/old", dir + "/new", keep);
    keep[10] = dir + "/old/user/mods/hat/saves";
    keep[11] = dir + "/new/saves/mods/hat/saves";
    keep[12] = dir + "/old/user/mods/hat/local2";
    keep[13] = dir + "/new/saves/mods/hat/local2";
    p.oldModSaves = keep[10].c_str();
    p.newModSaves = keep[11].c_str();
    p.oldModLocal2 = keep[12].c_str();
    p.newModLocal2 = keep[13].c_str();
    CHECK(iRecompLauncherCopy(&p) == 7, "the five things and the mod's two copied");
    CHECK(Read(dir + "/new/saves/A/78-GGVE-SpongeBobMovie01.gci") == "slot one", "the disc's save");
    CHECK(Read(dir + "/new/saves/mods/hat/saves/A/78-GGVE-SpongeBobMovie01.gci") == "hat slot",
          "the mod's save, apart");
    CHECK(Read(dir + "/new/saves/mods/hat/local2/player2.ini") == "hat p2", "the mod's Player 2");
    CHECK(Read(dir + "/old/user/mods/hat/saves/A/78-GGVE-SpongeBobMovie01.gci") == "hat slot" &&
              OldUntouched(dir + "/old"),
          "old files untouched");
    CHECK(iRecompLauncherCopy(&p) == 0, "second start copies nothing");

    // The disc's saves failing: the mod's wait, or the new saves folder would
    // hold them and the next start would never copy the disc's.
    std::string dir2 = Case("modsavesfail");
    OldData(dir2 + "/old");
    Write(dir2 + "/old/user/mods/hat/saves/A/78-GGVE-SpongeBobMovie01.gci", "hat slot");
    std::string keep2[14];
    iRecompLauncherPlaces p2 = Places(dir2 + "/old", dir2 + "/new", keep2);
    keep2[10] = dir2 + "/old/user/mods/hat/saves";
    keep2[11] = dir2 + "/new/saves/mods/hat/saves";
    p2.oldModSaves = keep2[10].c_str();
    p2.newModSaves = keep2[11].c_str();
    p2.oldLocal2 = p2.oldConfig = p2.oldCodes = p2.oldMods = NULL;
    {
        Unreadable lock(dir2 + "/old/saves/A/78-GGVE-SpongeBobMovie01.gci");
        if (lock.on)
        {
            CHECK(iRecompLauncherCopy(&p2) == 0, "the disc's saves failed: nothing copied");
            CHECK(!Exists(dir2 + "/new/saves/mods"), "the mod's saves waited");
        }
        else
        {
            printf("  (failure part skipped: this system would not make a file unreadable)\n");
        }
    }
    CHECK(iRecompLauncherCopy(&p2) == 2, "the next start copies both");
    CHECK(Read(dir2 + "/new/saves/A/78-GGVE-SpongeBobMovie01.gci") == "slot one" &&
              Read(dir2 + "/new/saves/mods/hat/saves/A/78-GGVE-SpongeBobMovie01.gci") == "hat slot",
          "both in place");
}

// 7. The mod an old config.ini had in use, by folder name.
static void TestModName()
{
    printf("-- the old config's mod\n");
    std::string dir = Case("modname");
    char name[64];
    Write(dir + "/a.ini", "[assets]\npath = E:/game\nmod = E:/mods/Hat Mod/\nmods = on\n");
    CHECK(iRecompLauncherModName((dir + "/a.ini").c_str(), name, sizeof name) &&
              strcmp(name, "Hat Mod") == 0,
          "a path: its last folder (got %s)", name);
    Write(dir + "/b.ini", "[ASSETS]\nMod = hat\n");
    CHECK(iRecompLauncherModName((dir + "/b.ini").c_str(), name, sizeof name) && strcmp(name, "hat") == 0,
          "a name, any case of section and key (got %s)", name);
    Write(dir + "/c.ini", "[assets]\nmod = hat\nmods = Off\n");
    CHECK(!iRecompLauncherModName((dir + "/c.ini").c_str(), name, sizeof name) && name[0] == '\0',
          "mods off: none (got %s)", name);
    Write(dir + "/d.ini", "[assets]\nmod =\n[game]\nmod = hat\n");
    CHECK(!iRecompLauncherModName((dir + "/d.ini").c_str(), name, sizeof name), "no mod: none");
    CHECK(!iRecompLauncherModName((dir + "/missing.ini").c_str(), name, sizeof name) &&
              !iRecompLauncherModName("", name, sizeof name),
          "no config: none");
}

// 8. Places that must not be copied to: the same folder spelled another way,
// one inside the other, a file where a folder goes and a folder where a file
// goes. Nothing is copied and both places stay as they were.
static void TestGuards()
{
    printf("-- places that must not be copied to\n");
    std::string dir = Case("guards");
    OldData(dir + "/old");
    std::string same = dir + "/old/saves/";
#ifdef _WIN32
    for (char& c : same)
        c = c == '/' ? '\\' : c;
    same.replace(same.size() - 6, 5, "SAVES");
#endif
    iRecompLauncherPlaces p = {};
    std::string oldSaves = dir + "/old/saves";
    p.oldSaves = oldSaves.c_str();
    p.newSaves = same.c_str();
    CHECK(iRecompLauncherCopy(&p) == 0, "the same folder spelled another way (%s): nothing", same.c_str());
    std::string inside = dir + "/old/saves/new";
    p.newSaves = inside.c_str();
    CHECK(iRecompLauncherCopy(&p) == 0 && !Exists(inside) && !Exists(inside + ".copying"),
          "the new place inside the old: nothing");
    std::string outside = dir + "/old";
    std::string deeper = dir + "/old/saves/A";
    p.oldSaves = deeper.c_str();
    p.newSaves = outside.c_str();
    CHECK(iRecompLauncherCopy(&p) == 0, "the old place inside the new: nothing");

    Write(dir + "/new/saves", "a file");
    p.oldSaves = oldSaves.c_str();
    std::string newSaves = dir + "/new/saves";
    p.newSaves = newSaves.c_str();
    CHECK(iRecompLauncherCopy(&p) == 0 && Read(newSaves) == "a file", "a file where the saves go: left alone");

    MakeDirs(dir + "/new/config.ini/inside");
    std::string oldConfig = dir + "/old/exe/config.ini";
    std::string newConfig = dir + "/new/config.ini";
    iRecompLauncherPlaces q = {};
    q.oldConfig = oldConfig.c_str();
    q.newConfig = newConfig.c_str();
    iHostFileInfo info;
    CHECK(iRecompLauncherCopy(&q) == 0 && iHostStat(newConfig.c_str(), &info) && info.is_dir &&
              Exists(newConfig + "/inside"),
          "a folder where config.ini goes: left alone");
    CHECK(OldUntouched(dir + "/old") && !Exists(dir + "/old/saves/A/78-GGVE-SpongeBobMovie01.gci.copying"),
          "old files untouched");
}

// 9. Only some of the variables set: the things whose variables are set are
// copied, the rest skipped.
static void TestPartialEnvironment()
{
    printf("-- only some of the variables\n");
    std::string dir = Case("partial");
    std::string user = dir + "/user";
#if defined(_WIN32)
    iHostSetEnv("APPDATA", user.c_str());
#elif defined(__APPLE__)
    iHostSetEnv("HOME", (dir + "/home").c_str());
    user = dir + "/home/Library/Application Support";
#else
    iHostSetEnv("XDG_DATA_HOME", user.c_str());
#endif
    const std::string old = user + "/" TSSM_USER_DATA_NAME;
    Write(old + "/saves/A/78-GGVE-SpongeBobMovie01.gci", "slot one");
    Write(old + "/mods/hat/hat.HIP", "mod");
    char exe[600];
    const bool exeMods = iHostExeDir(exe, sizeof exe) && iHostPathExists((std::string(exe) + "/mods").c_str());
    const std::string data = dir + "/recompdata";
    iHostSetEnv("TSSM_LOCAL_COOP", NULL);
    iHostSetEnv("TSSM_CONFIG_READONLY", NULL);
    iHostSetEnv("RECOMPLAUNCHER", "1");

    iHostSetEnv("TSSM_SAVE_DIR", (data + "/saves").c_str());
    iHostSetEnv("TSSM_CONFIG", NULL);
    iHostSetEnv("TSSM_MODS_DIR", NULL);
    iRecompLauncherCopyOld();
    CHECK(Read(data + "/saves/A/78-GGVE-SpongeBobMovie01.gci") == "slot one", "TSSM_SAVE_DIR only: the saves");
    CHECK(!Exists(data + "/mods") && !Exists(data + "/config.ini"), "and nothing else");

    if (exeMods)
    {
        printf("  (mods part skipped: there is a mods folder beside this program)\n");
    }
    else
    {
        iHostSetEnv("TSSM_SAVE_DIR", NULL);
        iHostSetEnv("TSSM_MODS_DIR", (data + "/mods").c_str());
        iRecompLauncherCopyOld();
        CHECK(Read(data + "/mods/hat/hat.HIP") == "mod", "TSSM_MODS_DIR only: the mods");
    }
    CHECK(Read(old + "/saves/A/78-GGVE-SpongeBobMovie01.gci") == "slot one" &&
              Read(old + "/mods/hat/hat.HIP") == "mod",
          "old files untouched");

    iHostSetEnv("RECOMPLAUNCHER", NULL);
    iHostSetEnv("TSSM_SAVE_DIR", NULL);
    iHostSetEnv("TSSM_MODS_DIR", NULL);
}

// 10. The game's own entry point, from the environment: only under the launcher.
static void TestEnvironment()
{
    printf("-- from the environment\n");
    std::string dir = Case("env");
    // The per-user folder the game used before, pointed at the scratch folder.
    std::string user = dir + "/user";
#if defined(_WIN32)
    iHostSetEnv("APPDATA", user.c_str());
#elif defined(__APPLE__)
    iHostSetEnv("HOME", (dir + "/home").c_str());
    user = dir + "/home/Library/Application Support";
#else
    iHostSetEnv("XDG_DATA_HOME", user.c_str());
#endif
    const std::string old = user + "/" TSSM_USER_DATA_NAME;
    Write(old + "/saves/A/78-GGVE-SpongeBobMovie01.gci", "slot one");
    Write(old + "/local2/player2.ini", "p2");
    const std::string data = dir + "/recompdata";
    iHostSetEnv("TSSM_SAVE_DIR", (data + "/saves").c_str());
    iHostSetEnv("TSSM_CONFIG", (data + "/config.ini").c_str());
    iHostSetEnv("TSSM_MODS_DIR", (data + "/mods").c_str());
    iHostSetEnv("TSSM_LOCAL_COOP", NULL);
    iHostSetEnv("TSSM_CONFIG_READONLY", NULL);

    iHostSetEnv("RECOMPLAUNCHER", NULL);
    iRecompLauncherCopyOld();
    CHECK(!Exists(data), "RECOMPLAUNCHER unset: no copy and no folder");

    iHostSetEnv("RECOMPLAUNCHER", "1");
    iHostSetEnv("TSSM_LOCAL_COOP", "2");
    iRecompLauncherCopyOld();
    CHECK(!Exists(data), "local co-op's Player 2: nothing");
    iHostSetEnv("TSSM_LOCAL_COOP", NULL);

    iRecompLauncherCopyOld();
    CHECK(Read(data + "/saves/A/78-GGVE-SpongeBobMovie01.gci") == "slot one", "saves copied");
    CHECK(Read(data + "/local2/player2.ini") == "p2", "Player 2's folder copied");
    CHECK(Read(old + "/saves/A/78-GGVE-SpongeBobMovie01.gci") == "slot one" &&
              Read(old + "/local2/player2.ini") == "p2",
          "old files untouched");

    Write(old + "/saves/A/78-GGVE-SpongeBobMovie01.gci", "changed later");
    iRecompLauncherCopyOld();
    CHECK(Read(data + "/saves/A/78-GGVE-SpongeBobMovie01.gci") == "slot one",
          "second start: the new saves are left alone");

    iHostSetEnv("RECOMPLAUNCHER", NULL);
    iHostSetEnv("TSSM_SAVE_DIR", NULL);
    iHostSetEnv("TSSM_CONFIG", NULL);
    iHostSetEnv("TSSM_MODS_DIR", NULL);
}

int main(int argc, char** argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc < 2)
    {
        printf("usage: tssm_launchercopytest <scratch folder>\n");
        return 2;
    }
    sRoot = argv[1];
    for (char& c : sRoot)
        if (c == '\\')
            c = '/';
    MakeDirs(sRoot);

    TestCopy();
    TestNewHasData();
    TestLauncherConfig();
    TestNothingOld();
    TestFailure();
    TestModSaves();
    TestModName();
    TestGuards();
    TestPartialEnvironment();
    TestEnvironment();

    printf("%d checks, %d failed\n", sChecks, sFailures);
    return sFailures == 0 ? 0 : 1;
}
