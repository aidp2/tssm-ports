// PC-only: the one-time copy for players RecompLauncher installed before 0.9.9.
// Temporary; iRecompLauncher.h says why and how to remove it.
#include "iRecompLauncher.h"
#include "iHost.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

namespace
{
    enum
    {
        kNothing,
        kCopied,
        kFailed
    };

    bool Set(const char* s)
    {
        return s != NULL && s[0] != '\0';
    }

    std::string Clean(const char* s)
    {
        std::string r(s != NULL ? s : "");
        for (char& c : r)
        {
            if (c == '\\')
            {
                c = '/';
            }
        }
        while (r.size() > 1 && r.back() == '/')
        {
            r.pop_back();
        }
        return r;
    }

    std::string Parent(const std::string& p)
    {
        size_t slash = p.rfind('/');
        if (slash == std::string::npos)
        {
            return ".";
        }
        if (slash == 0 || (slash == 2 && p[1] == ':'))
        {
            return p.substr(0, slash + 1);
        }
        return p.substr(0, slash);
    }

    // The same folder, or one inside the other: a copy would read what it writes.
    bool Overlap(const std::string& a, const std::string& b)
    {
        std::string x = a, y = b;
#ifdef _WIN32
        for (char& c : x)
            c = (char)tolower((unsigned char)c);
        for (char& c : y)
            c = (char)tolower((unsigned char)c);
#endif
        if (x == y)
        {
            return true;
        }
        return y.compare(0, x.size() + 1, x + "/") == 0 || x.compare(0, y.size() + 1, y + "/") == 0;
    }

    bool Stat(const std::string& p, iHostFileInfo* info)
    {
        return iHostStat(p.c_str(), info);
    }

    std::vector<std::string> Entries(const std::string& dir)
    {
        std::vector<std::string> names;
        iHostDir* d = iHostDirOpen(dir.c_str());
        if (d != NULL)
        {
            for (const char* n = iHostDirNext(d); n != NULL; n = iHostDirNext(d))
            {
                names.push_back(n);
            }
            iHostDirClose(d);
        }
        return names;
    }

    bool HasEntries(const std::string& dir)
    {
        iHostFileInfo info;
        return Stat(dir, &info) && info.is_dir && !Entries(dir).empty();
    }

    bool CopyBytes(const std::string& from, const std::string& to)
    {
        FILE* in = fopen(from.c_str(), "rb");
        if (in == NULL)
        {
            return false;
        }
        FILE* out = fopen(to.c_str(), "wb");
        if (out == NULL)
        {
            fclose(in);
            return false;
        }
        static char buf[64 * 1024];
        bool ok = true;
        size_t n;
        while ((n = fread(buf, 1, sizeof(buf), in)) > 0)
        {
            if (fwrite(buf, 1, n, out) != n)
            {
                ok = false;
                break;
            }
        }
        ok = ok && !ferror(in);
        fclose(in);
        ok = (fclose(out) == 0) && ok;
        // The save list shows a save's date from its file.
        iHostFileInfo info;
        if (ok && Stat(from, &info))
        {
            iHostSetFileTime(to.c_str(), info.mtime);
        }
        return ok;
    }

    bool CopyTree(const std::string& from, const std::string& to)
    {
        if (!iHostMakeDir(to.c_str()))
        {
            return false;
        }
        for (const std::string& name : Entries(from))
        {
            const std::string src = from + "/" + name;
            const std::string dst = to + "/" + name;
            iHostFileInfo info;
            if (!Stat(src, &info))
            {
                return false;
            }
            if (info.is_dir ? !CopyTree(src, dst) : !CopyBytes(src, dst))
            {
                return false;
            }
        }
        return true;
    }

    // Every folder above `p` that is missing.
    void MakeParents(const std::string& p)
    {
        const std::string parent = Parent(p);
        iHostFileInfo info;
        if (parent == p || parent == "." || Stat(parent, &info))
        {
            return;
        }
        MakeParents(parent);
        iHostMakeDir(parent.c_str());
    }

    // Only ever given this file's own "<new>.copying".
    void RemoveTree(const std::string& p)
    {
        iHostFileInfo info;
        if (!Stat(p, &info))
        {
            return;
        }
        if (!info.is_dir)
        {
            iHostRemoveFile(p.c_str());
            return;
        }
        for (const std::string& name : Entries(p))
        {
            RemoveTree(p + "/" + name);
        }
        iHostRemoveDir(p.c_str());
    }

    void Said(int result, const char* what, const std::string& from, const std::string& to)
    {
        if (result == kCopied)
        {
            printf("tssm: RecompLauncher: copied %s from %s to %s, once; the old files are left "
                   "as they were\n",
                   what, from.c_str(), to.c_str());
        }
        else if (result == kFailed)
        {
            printf("tssm: RecompLauncher: could not copy %s from %s to %s; nothing was left "
                   "half-copied, and the next start tries again\n",
                   what, from.c_str(), to.c_str());
        }
        fflush(stdout);
    }

    // Copied whole into "<new>.copying", then renamed into place: the new place
    // is either untouched or complete, never a part that would hide the rest.
    int CopyFolder(const char* what, const char* oldPlace, const char* newPlace)
    {
        if (!Set(oldPlace) || !Set(newPlace))
        {
            return kNothing;
        }
        const std::string from = Clean(oldPlace);
        const std::string to = Clean(newPlace);
        iHostFileInfo info;
        if (Overlap(from, to) || !HasEntries(from) || HasEntries(to) ||
            (Stat(to, &info) && !info.is_dir))
        {
            return kNothing;
        }
        const std::string tmp = to + ".copying";
        RemoveTree(tmp); // a copy a start before this one did not finish
        MakeParents(to); // a mod's saves sit two folders inside the new saves
        bool ok = CopyTree(from, tmp);
        if (ok && Stat(to, &info))
        {
            ok = iHostRemoveDir(to.c_str()); // empty: checked above
        }
        ok = ok && iHostRenameReplace(tmp.c_str(), to.c_str());
        if (!ok)
        {
            RemoveTree(tmp);
        }
        Said(ok ? kCopied : kFailed, what, from, to);
        return ok ? kCopied : kFailed;
    }

    // config.ini as iConfig.cpp reads it: ';' and '#' start comments,
    // sections and keys in any case. The last value wins.
    std::string IniValue(const std::string& path, const char* section, const char* key,
                         bool* hasSection)
    {
        std::string value;
        FILE* f = fopen(path.c_str(), "rb");
        if (f == NULL)
        {
            return value;
        }
        char line[1200];
        std::string current;
        while (fgets(line, sizeof(line), f) != NULL)
        {
            line[strcspn(line, ";#\r\n")] = '\0';
            std::string s(line);
            s.erase(0, s.find_first_not_of(" \t"));
            s.erase(s.find_last_not_of(" \t") + 1);
            // Sections and keys in any case; values as written.
            const size_t eq = s.find('=');
            const size_t lowerTo =
                (!s.empty() && s[0] == '[') ? s.size() : (eq == std::string::npos ? 0 : eq);
            for (size_t i = 0; i < lowerTo; i++)
            {
                s[i] = (char)tolower((unsigned char)s[i]);
            }
            if (!s.empty() && s[0] == '[')
            {
                size_t close = s.find(']');
                current = s.substr(1, close == std::string::npos ? std::string::npos : close - 1);
                current.erase(0, current.find_first_not_of(" \t"));
                current.erase(current.find_last_not_of(" \t") + 1);
                if (current == section && hasSection != NULL)
                {
                    *hasSection = true;
                }
                continue;
            }
            if (eq == std::string::npos || current != section)
            {
                continue;
            }
            std::string name = s.substr(0, eq);
            name.erase(name.find_last_not_of(" \t") + 1);
            if (key != NULL && name == key)
            {
                value = s.substr(eq + 1);
                value.erase(0, value.find_first_not_of(" \t"));
            }
        }
        fclose(f);
        return value;
    }

    // The game's own config.ini always has an [assets] section (it writes every
    // setting); the launcher writes only the settings recomplauncher.json names,
    // none of them in [assets] (tools/recomplauncher/validate.py checks that).
    // So a file without one holds the launcher's first values, not the player's.
    int CopyOneFile(const char* what, const char* oldPlace, const char* newPlace, bool config)
    {
        if (!Set(oldPlace) || !Set(newPlace))
        {
            return kNothing;
        }
        const std::string from = Clean(oldPlace);
        const std::string to = Clean(newPlace);
        iHostFileInfo info;
        if (Overlap(from, to) || !Stat(from, &info) || info.is_dir || info.size == 0)
        {
            return kNothing;
        }
        if (Stat(to, &info))
        {
            bool assets = false;
            if (config && !info.is_dir)
            {
                IniValue(to, "assets", NULL, &assets);
            }
            if (info.is_dir || (info.size > 0 && (!config || assets)))
            {
                return kNothing;
            }
        }
        const std::string tmp = to + ".copying";
        iHostRemoveFile(tmp.c_str());
        iHostMakeDir(Parent(to).c_str());
        const bool ok = CopyBytes(from, tmp) && iHostRenameReplace(tmp.c_str(), to.c_str());
        if (!ok)
        {
            iHostRemoveFile(tmp.c_str());
        }
        Said(ok ? kCopied : kFailed, what, from, to);
        return ok ? kCopied : kFailed;
    }

    bool IsDir(const std::string& p)
    {
        iHostFileInfo info;
        return Stat(p, &info) && info.is_dir;
    }

    bool IsFile(const std::string& p)
    {
        iHostFileInfo info;
        return Stat(p, &info) && !info.is_dir;
    }
}

bool iRecompLauncherModName(const char* config, char* out, size_t size)
{
    if (size > 0)
    {
        out[0] = '\0';
    }
    if (!Set(config) || size == 0)
    {
        return false;
    }
    std::string mods = IniValue(config, "assets", "mods", NULL);
    mods.erase(mods.find_last_not_of(" \t") + 1);
    for (char& c : mods)
    {
        c = (char)tolower((unsigned char)c);
    }
    if (mods == "0" || mods == "off" || mods == "false" || mods == "no")
    {
        return false;
    }
    std::string mod = IniValue(config, "assets", "mod", NULL);
    mod.erase(mod.find_last_not_of(" \t") + 1);
    mod = Clean(mod.c_str());
    const size_t cut = mod.find_last_of("/:");
    if (cut != std::string::npos)
    {
        mod.erase(0, cut + 1);
    }
    if (mod.empty() || mod.size() >= size)
    {
        return false;
    }
    snprintf(out, size, "%s", mod.c_str());
    return true;
}

int iRecompLauncherCopy(const iRecompLauncherPlaces* p)
{
    int copied = 0;
    const int saves = CopyFolder("the saves", p->oldSaves, p->newSaves);
    copied += saves == kCopied;
    copied += CopyFolder("local co-op Player 2's folder", p->oldLocal2, p->newLocal2) == kCopied;
    // A mod's go inside the new saves folder: after the disc's, and not while
    // those failed (the next start would find the new folder taken and never
    // copy the disc's).
    if (saves != kFailed)
    {
        copied += CopyFolder("the mod's saves", p->oldModSaves, p->newModSaves) == kCopied;
        copied += CopyFolder("the mod's local co-op Player 2 folder", p->oldModLocal2, p->newModLocal2) ==
                  kCopied;
    }
    copied += CopyOneFile("config.ini", p->oldConfig, p->newConfig, true) == kCopied;
    copied += CopyOneFile("codes.ini", p->oldCodes, p->newCodes, false) == kCopied;
    copied += CopyFolder("the mods", p->oldMods, p->newMods) == kCopied;
    return copied;
}

void iRecompLauncherCopyOld()
{
    const char* launcher = getenv("RECOMPLAUNCHER");
    if (!Set(launcher) || strcmp(launcher, "0") == 0)
    {
        return;
    }
    // Local co-op's Player 2 inherits RECOMPLAUNCHER but has folders of its own.
    if (Set(getenv("TSSM_LOCAL_COOP")) || Set(getenv("TSSM_CONFIG_READONLY")))
    {
        return;
    }

    // Where the game looked before recomplauncher.json set the variables
    // (iConfig.cpp, iSaveStore.cpp, iMod.cpp FindFolder).
    char buf[600];
    const std::string exe = iHostExeDir(buf, sizeof(buf)) ? Clean(buf) : std::string();
    const std::string user =
        iHostUserDataDir(buf, sizeof(buf)) ? Clean(buf) + "/" TSSM_USER_DATA_NAME : std::string();

    std::string oldConfig;
    if (!exe.empty() && IsFile(exe + "/config.ini"))
    {
        oldConfig = exe + "/config.ini";
    }
#ifdef __APPLE__
    else if (!user.empty())
    {
        oldConfig = user + "/config.ini";
    }
#endif
    std::string oldCodes = oldConfig.empty() ? std::string() : Parent(oldConfig) + "/codes.ini";

    std::string oldSaves = oldConfig.empty() ? std::string()
                                             : Clean(IniValue(oldConfig, "game", "save_folder",
                                                              NULL).c_str());
    const bool saveFolderSet = !oldSaves.empty();
    if (oldSaves.empty() && !user.empty())
    {
        oldSaves = user + "/saves";
    }
    std::string oldLocal2 = oldSaves.empty() ? std::string() : Parent(oldSaves) + "/local2";

    // The mod in use then. Its saves were the per-user <user>/mods/<name>/saves,
    // or [game] save_folder (shared with the disc's) when that was set.
    char modBuf[256];
    const std::string mod =
        iRecompLauncherModName(oldConfig.c_str(), modBuf, sizeof(modBuf)) ? modBuf : std::string();
    std::string oldModSaves, oldModLocal2;
    if (!mod.empty())
    {
        oldModSaves = saveFolderSet ? oldSaves : (user.empty() ? std::string() : user + "/mods/" + mod + "/saves");
        oldModLocal2 = oldModSaves.empty() ? std::string() : Parent(oldModSaves) + "/local2";
    }

    std::string oldMods = oldConfig.empty() ? std::string()
                                            : Clean(IniValue(oldConfig, "assets", "mods_folder",
                                                             NULL).c_str());
    if (oldMods.empty())
    {
        if (!exe.empty() && IsDir(exe + "/mods"))
        {
            oldMods = exe + "/mods";
        }
        else if (!user.empty())
        {
            oldMods = user + "/mods";
        }
    }

    const char* newSaves = getenv("TSSM_SAVE_DIR");
    const char* newConfig = getenv("TSSM_CONFIG");
    std::string newLocal2 = Set(newSaves) ? Parent(Clean(newSaves)) + "/local2" : std::string();
    std::string newCodes = Set(newConfig) ? Parent(Clean(newConfig)) + "/codes.ini" : std::string();
    std::string newModSaves =
        Set(newSaves) && !mod.empty() ? Clean(newSaves) + "/mods/" + mod + "/saves" : std::string();
    std::string newModLocal2 = newModSaves.empty() ? std::string() : Parent(newModSaves) + "/local2";

    iRecompLauncherPlaces p;
    p.oldSaves = oldSaves.c_str();
    p.newSaves = newSaves;
    p.oldLocal2 = oldLocal2.c_str();
    p.newLocal2 = newLocal2.c_str();
    p.oldModSaves = oldModSaves.c_str();
    p.newModSaves = newModSaves.c_str();
    p.oldModLocal2 = oldModLocal2.c_str();
    p.newModLocal2 = newModLocal2.c_str();
    p.oldConfig = oldConfig.c_str();
    p.newConfig = newConfig;
    p.oldCodes = oldCodes.c_str();
    p.newCodes = newCodes.c_str();
    p.oldMods = oldMods.c_str();
    p.newMods = getenv("TSSM_MODS_DIR");
    iRecompLauncherCopy(&p);
}
