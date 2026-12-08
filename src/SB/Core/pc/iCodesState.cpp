// The Codes tab's running state; see iCodesState.h.

#include "iCodesState.h"

#include "iBuildInfo.h"
#include "iCheats.h"
#include "iConfig.h"
#include "iConfigTable.h"
#include "iHost.h"
#include "iMod.h"
#include "iModIni.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace
{
    const S32 kMaxReports = 64;

    struct State
    {
        bool loaded; // codes.ini (and the mods' codes) read
        iCodesIni ini; // codes.ini: the player's codes, the mod choices, the rest kept
        std::vector<iCodesMine> mine; // the player's own (first, as in ini.codes), then the mods'
        S32 own; // how many of `mine` are the player's own
        std::vector<std::string> problems;
        char path[1024];
    };

    State sState;

    void Log(const char* text)
    {
        printf("tssm: codes: %s\n", text);
        fflush(stdout);
    }

    bool ReadFile(const char* path, std::string* out)
    {
        FILE* f = fopen(path, "rb");
        if (f == NULL)
        {
            return false;
        }
        char buf[16384];
        size_t n;
        out->clear();
        while ((n = fread(buf, 1, sizeof(buf), f)) > 0)
        {
            out->append(buf, n);
            if (out->size() > (size_t)4 << 20)
            {
                break; // no codes file is this big; the limits stop it below anyway
            }
        }
        fclose(f);
        return true;
    }

    bool WriteFileSafely(const char* path, const std::string& text)
    {
        char tmp[1100];
        snprintf(tmp, sizeof(tmp), "%s.new", path);
        FILE* f = fopen(tmp, "wb");
        if (f == NULL)
        {
            return false;
        }
        const bool ok = fwrite(text.data(), 1, text.size(), f) == text.size();
        fclose(f);
        if (!ok || !iHostRenameReplace(tmp, path))
        {
            remove(tmp);
            return false;
        }
        return true;
    }

    void ResolvePath()
    {
        const char* file = iConfigGetString("codes.file", "codes.ini");
        if (file == NULL || file[0] == '\0')
        {
            file = "codes.ini";
        }
        const bool absolute = file[0] == '/' || file[0] == '\\' || (file[0] != '\0' && file[1] == ':');
        const char* config = iConfigPath();
        if (absolute || config == NULL)
        {
            snprintf(sState.path, sizeof(sState.path), "%s", file);
            return;
        }
        const char* slash = strrchr(config, '/');
        const char* back = strrchr(config, '\\');
        if (back != NULL && (slash == NULL || back > slash))
        {
            slash = back;
        }
        if (slash == NULL)
        {
            snprintf(sState.path, sizeof(sState.path), "%s", file);
            return;
        }
        snprintf(sState.path, sizeof(sState.path), "%.*s/%s", (int)(slash - config), config, file);
    }

    void Check(iCodesMine* m)
    {
        iCodesRecognise(iCodesJoin(m->code.lines).c_str(), &m->match);
        const std::string text = iCodesRunText(*m);
        // About 13 KB: on the heap, not the stack (the 3DS's is small).
        std::vector<iGeckoLineReport> reports(kMaxReports);
        m->check = iGeckoCheck(text.c_str(), m->code.format, reports.data(), kMaxReports);
        const S32 n = m->check.lineCount < kMaxReports ? m->check.lineCount : kMaxReports;
        // The stand-in reports one line for the whole code.
        S32 shown = 0;
        for (S32 i = 0; i < kMaxReports && i < (n > 0 ? n : 1); i++)
        {
            if (reports[i].line > 0)
            {
                shown = i + 1;
            }
        }
        m->reports.assign(reports.begin(), reports.begin() + shown);
    }

    // A code of a setting row runs as that setting, never as a code (design 8.1).
    bool SettingRow(const iCodesMine& m)
    {
        if (!m.match.exact || m.match.entry < 0)
        {
            return false;
        }
        const iCodeRoute r = iCodeListAt(m.match.entry)->route;
        return r == ICODE_ROUTE_SETTING || r == ICODE_ROUTE_PLANNED_SETTING;
    }

    void Feed()
    {
        // A co-op guest runs no codes of its own: the two games would drift apart. They
        // are handed over again when the session ends (FollowChanged).
        if (!sState.loaded || !iCodesOn() || iCheatsFollowing())
        {
            iGeckoSetActive(NULL, 0);
            return;
        }
        std::vector<std::string> texts;
        std::vector<const iCodesMine*> which;
        for (size_t i = 0; i < sState.mine.size(); i++)
        {
            const iCodesMine& m = sState.mine[i];
            if (!m.code.enabled || !m.modOn || SettingRow(m))
            {
                continue;
            }
            S32 width = 0;
            if (iCodesValueRuns(iCodesJoin(m.code.lines).c_str(), &width) > 0 && !m.code.hasValue)
            {
                continue; // X digits and no value: nothing to run
            }
            texts.push_back(iCodesRunText(m));
            which.push_back(&m);
        }
        std::vector<iGeckoActiveCode> active(texts.size());
        for (size_t i = 0; i < texts.size(); i++)
        {
            active[i].name = which[i]->code.name.c_str();
            active[i].text = texts[i].c_str();
            active[i].format = which[i]->code.format;
        }
        iGeckoSetActive(active.empty() ? NULL : &active[0], (S32)active.size());
    }

    void Save()
    {
        if (!sState.loaded)
        {
            return;
        }
        if (sState.ini.overLimit)
        {
            Log("codes.ini was over a limit when read: not written, so nothing in it is lost");
            return;
        }
        sState.ini.codes.clear();
        for (S32 i = 0; i < sState.own; i++)
        {
            sState.ini.codes.push_back(sState.mine[i].code);
        }
        if (!WriteFileSafely(sState.path, iCodesIniWrite(sState.ini)))
        {
            char line[1200];
            snprintf(line, sizeof(line), "could not write %s", sState.path);
            Log(line);
            sState.problems.push_back("codes.ini could not be written: your last change lasts "
                                      "until the game closes.");
        }
    }

    void Changed()
    {
        Save();
        Feed();
    }

    iCodesModChoice* ModChoice(const std::string& mod, const iCodesIniCode& code)
    {
        for (size_t i = 0; i < sState.ini.modChoices.size(); i++)
        {
            iCodesModChoice& c = sState.ini.modChoices[i];
            if (c.mod == mod && c.format == code.format && c.name == code.name)
            {
                return &c;
            }
        }
        return NULL;
    }

    // The player's choice for a mod's code, made if there is none yet.
    iCodesModChoice* MakeModChoice(const iCodesMine& m)
    {
        iCodesModChoice* c = ModChoice(m.mod, m.code);
        if (c == NULL)
        {
            iCodesModChoice n;
            n.mod = m.mod;
            n.format = m.code.format;
            n.name = m.code.name;
            n.hasOn = false;
            n.on = false;
            n.hasValue = false;
            n.value = 0;
            sState.ini.modChoices.push_back(n);
            c = &sState.ini.modChoices.back();
        }
        return c;
    }

    void FollowChanged(bool following)
    {
        (void)following;
        if (sState.loaded && iCodesOn())
        {
            Feed();
        }
    }

    // A mod's codes.ini, named by its mod.ini ([codes] file = ...), inside its folder.
    void ReadModCodes()
    {
        for (S32 i = 0; i < iModCount(); i++)
        {
            const iModInfo* mod = iModGet(i);
            if (mod == NULL)
            {
                continue;
            }
            std::string iniText;
            if (!ReadFile((std::string(mod->path) + "mod.ini").c_str(), &iniText))
            {
                continue;
            }
            std::vector<iModIniEntry> ini = iModIniRead(iniText.data(), iniText.size());
            const std::string file = iModIniGet(ini, "codes", "file", "");
            if (file.empty())
            {
                continue;
            }
            char line[512];
            if (file.find("..") != std::string::npos || file[0] == '/' || file[0] == '\\' ||
                file.find(':') != std::string::npos)
            {
                snprintf(line, sizeof(line), "%s: its codes file must be inside the mod's folder.",
                         mod->name);
                sState.problems.push_back(line);
                continue;
            }
            std::string text;
            if (!ReadFile((std::string(mod->path) + file).c_str(), &text))
            {
                snprintf(line, sizeof(line), "%s: its codes file %s could not be read.", mod->name,
                         file.c_str());
                sState.problems.push_back(line);
                continue;
            }
            iCodesIni codes;
            iCodesIniParse(text.data(), text.size(), &codes);
            for (size_t p = 0; p < codes.problems.size(); p++)
            {
                snprintf(line, sizeof(line), "%s: %s", mod->name, codes.problems[p].c_str());
                sState.problems.push_back(line);
            }
            for (size_t c = 0; c < codes.codes.size(); c++)
            {
                if ((S32)sState.mine.size() >= 2 * ICODES_MAX_CODES)
                {
                    break;
                }
                iCodesMine m;
                m.code = codes.codes[c];
                m.mod = mod->folder;
                m.modName = mod->name;
                m.modOn = mod->enabled != 0;
                const iCodesModChoice* choice = ModChoice(m.mod, m.code);
                if (choice != NULL && choice->hasOn)
                {
                    m.code.enabled = choice->on;
                }
                if (choice != NULL && choice->hasValue)
                {
                    m.code.hasValue = true;
                    m.code.value = choice->value;
                }
                Check(&m);
                sState.mine.push_back(m);
            }
        }
    }

    void Load()
    {
        sState.mine.clear();
        sState.problems.clear();
        sState.ini = iCodesIni();
        sState.own = 0;
        ResolvePath();

        std::string text;
        if (ReadFile(sState.path, &text))
        {
            iCodesIniParse(text.data(), text.size(), &sState.ini);
            for (size_t i = 0; i < sState.ini.problems.size(); i++)
            {
                sState.problems.push_back("codes.ini: " + sState.ini.problems[i]);
                Log(sState.ini.problems[i].c_str());
            }
        }
        else
        {
            iCodesIniParse("", 0, &sState.ini);
        }
        for (size_t i = 0; i < sState.ini.codes.size(); i++)
        {
            iCodesMine m;
            m.code = sState.ini.codes[i];
            m.modOn = true;
            Check(&m);
            sState.mine.push_back(m);
        }
        sState.own = (S32)sState.mine.size();
        ReadModCodes();
        sState.loaded = true;

        S32 on = 0;
        for (size_t i = 0; i < sState.mine.size(); i++)
        {
            on += sState.mine[i].code.enabled && sState.mine[i].modOn;
        }
        char line[1300];
        snprintf(line, sizeof(line), "%d codes from %s and the mods, %d on", (int)sState.mine.size(),
                 sState.path, (int)on);
        Log(line);
    }

    void Unload()
    {
        sState.loaded = false;
        sState.mine.clear();
        sState.ini = iCodesIni();
        sState.own = 0;
        sState.problems.clear();
    }

    void EnsureLoaded()
    {
        if (!sState.loaded && iCodesOn())
        {
            Load();
        }
    }

    S32 TotalLines()
    {
        S32 n = 0;
        for (S32 i = 0; i < sState.own; i++)
        {
            n += (S32)sState.mine[i].code.lines.size();
        }
        return n;
    }

    // The player's own codes go before the mods' in `mine`.
    S32 InsertOwn(const iCodesIniCode& code)
    {
        iCodesMine m;
        m.code = code;
        m.modOn = true;
        Check(&m);
        sState.mine.insert(sState.mine.begin() + sState.own, m);
        return sState.own++;
    }

    bool NameTaken(const iCodesIniCode& code)
    {
        for (S32 i = 0; i < sState.own; i++)
        {
            if (sState.mine[i].code.format == code.format &&
                iCodesEnabledName(sState.mine[i].code) == iCodesEnabledName(code))
            {
                return true;
            }
        }
        return false;
    }

    void UniqueName(iCodesIniCode* code)
    {
        const std::string base = code->name.empty() ? std::string("My code") : code->name;
        code->name = base;
        for (S32 n = 2; NameTaken(*code); n++)
        {
            char suffix[16];
            snprintf(suffix, sizeof(suffix), " (%d)", (int)n);
            code->name = base + suffix;
        }
    }

    // Name a value-pasted list row's code after the row, e.g. "Chests per level".
    void SetMessage(iCodesAdd* out, const char* text)
    {
        snprintf(out->message, sizeof(out->message), "%s", text);
    }
} // namespace

// --- the switch ---------------------------------------------------------------------------------

bool iCodesOn()
{
    return iConfigGetBool("codes.enabled", FALSE) != 0;
}

void iCodesStartup()
{
    iCheatsSetFollowHook(FollowChanged);
    // Off: the engine is not called at all, so the game is exactly as without codes.
    if (iCodesOn())
    {
        Load();
        Feed();
    }
}

void iCodesSetOn(bool on, void (*commit)(const char* key, const char* value))
{
    if (commit != NULL)
    {
        commit("codes.enabled", on ? "on" : "off");
    }
    else
    {
        iConfigSet("codes.enabled", on ? "on" : "off");
    }
    if (on && !sState.loaded)
    {
        Load();
    }
    else if (!on)
    {
        Unload();
    }
    Feed();
}

const char* iCodesFilePath()
{
    if (sState.path[0] == '\0')
    {
        ResolvePath();
    }
    return sState.path;
}

S32 iCodesMineCount()
{
    EnsureLoaded();
    return sState.loaded ? (S32)sState.mine.size() : 0;
}

const iCodesMine* iCodesMineAt(S32 index)
{
    return index >= 0 && index < (S32)sState.mine.size() ? &sState.mine[index] : NULL;
}

const std::vector<std::string>& iCodesProblems()
{
    return sState.problems;
}

bool iCodesWritable()
{
    return sState.loaded && !sState.ini.overLimit;
}

// --- changes ------------------------------------------------------------------------------------

bool iCodesAddText(const char* text, iGeckoFormat format, const char* name, iCodesAdd* out)
{
    iCodesAdd local;
    if (out == NULL)
    {
        out = &local;
    }
    out->added = 0;
    out->first = -1;
    out->entry = -1;
    out->settingRow = false;
    out->message[0] = '\0';
    EnsureLoaded();
    if (!sState.loaded)
    {
        SetMessage(out, "Turn codes on first.");
        return false;
    }
    if (!iCodesWritable())
    {
        SetMessage(out, "codes.ini was over a limit when it was read, so codes cannot be added "
                        "(nothing in it would be kept). Make it smaller first.");
        return false;
    }

    // A Dolphin INI block, or one code.
    iCodesIni pasted;
    const size_t len = text != NULL ? strlen(text) : 0;
    iCodesIniParse(text != NULL ? text : "", len, &pasted);
    if (pasted.codes.empty())
    {
        iCodesIniCode c;
        S32 bad = 0;
        bool encrypted = false;
        c.lines = iCodesLines(text, &bad, &encrypted);
        if (encrypted)
        {
            SetMessage(out, "This is an encrypted Action Replay code (XXXX-XXXX-XXXXX). The port "
                            "takes decrypted codes only: Dolphin can show a code decrypted.");
            return false;
        }
        if (c.lines.empty() || (S32)c.lines.size() == bad)
        {
            SetMessage(out, "There is no code in the text.");
            return false;
        }
        c.name = name != NULL ? name : "";
        c.format = format != IGECKO_FORMAT_UNKNOWN ? format : iCodesGuessFormat(text);
        // A known code needs no format: it is the list row's.
        iCodeMatch known;
        if (c.format == IGECKO_FORMAT_UNKNOWN && iCodesRecognise(text, &known) && known.exact)
        {
            c.format = iCodeListAt(known.entry)->format;
        }
        c.enabled = false;
        c.hasValue = false;
        c.value = 0;
        if (c.format == IGECKO_FORMAT_UNKNOWN)
        {
            SetMessage(out, "Gecko or Action Replay? This code could be either: choose one and add it "
                            "again.");
            return false;
        }
        pasted.codes.push_back(c);
    }

    S32 lines = 0;
    for (size_t i = 0; i < pasted.codes.size(); i++)
    {
        lines += (S32)pasted.codes[i].lines.size();
    }
    if (pasted.overLimit || sState.own + (S32)pasted.codes.size() > ICODES_MAX_CODES ||
        TotalLines() + lines > ICODES_MAX_LINES)
    {
        char why[200];
        snprintf(why, sizeof(why), "That is more than the %d codes or %d code lines the port keeps. "
                                   "Nothing was added.",
                 (int)ICODES_MAX_CODES, (int)ICODES_MAX_LINES);
        SetMessage(out, why);
        return false;
    }

    // One code that is a setting row: that setting, not a code (the owner's question 1).
    if (pasted.codes.size() == 1)
    {
        iCodeMatch match;
        iCodesRecognise(iCodesJoin(pasted.codes[0].lines).c_str(), &match);
        if (match.exact && match.entry >= 0)
        {
            const iCodeListEntry* e = iCodeListAt(match.entry);
            out->entry = match.entry;
            if (e->route == ICODE_ROUTE_SETTING || e->route == ICODE_ROUTE_PLANNED_SETTING)
            {
                out->settingRow = true;
                char msg[320];
                snprintf(msg, sizeof(msg), "This is %s (%s). It is a port setting%s%s: turn it on "
                                           "there, or with the list's tick.",
                         e->id, e->name, e->place[0] != '\0' ? ", in " : "", e->place);
                SetMessage(out, msg);
                return true;
            }
            if (pasted.codes[0].name.empty())
            {
                pasted.codes[0].name = iCodesPlainText(e->name);
            }
        }
    }

    for (size_t i = 0; i < pasted.codes.size(); i++)
    {
        iCodesIniCode c = pasted.codes[i];
        if (c.format == IGECKO_FORMAT_UNKNOWN)
        {
            c.format = iCodesGuessFormat(iCodesJoin(c.lines).c_str());
            if (c.format == IGECKO_FORMAT_UNKNOWN)
            {
                c.format = format != IGECKO_FORMAT_UNKNOWN ? format : IGECKO_FORMAT_GECKO;
            }
        }
        c.enabled = false;
        S32 width = 0;
        if (iCodesValueRuns(iCodesJoin(c.lines).c_str(), &width) > 0 && !c.hasValue)
        {
            c.hasValue = true;
            c.value = 0;
            iCodeMatch match;
            if (iCodesRecognise(iCodesJoin(c.lines).c_str(), &match) && match.exact)
            {
                const iCodeListEntry* e = iCodeListAt(match.entry);
                if (e->valueLabel[0] != '\0')
                {
                    c.value = (U32)e->valueDefault;
                }
            }
        }
        UniqueName(&c);
        const S32 at = InsertOwn(c);
        if (out->first < 0)
        {
            out->first = at;
        }
        out->added++;
    }
    char msg[320];
    if (out->added == 1)
    {
        snprintf(msg, sizeof(msg), "Added \"%s\" to My codes, off: tick it to turn it on.",
                 sState.mine[out->first].code.name.c_str());
    }
    else
    {
        snprintf(msg, sizeof(msg), "Added %d codes to My codes, all off.", (int)out->added);
    }
    SetMessage(out, msg);
    Changed();
    return true;
}

void iCodesSetEnabled(S32 index, bool on)
{
    if (index < 0 || index >= (S32)sState.mine.size())
    {
        return;
    }
    iCodesMine& m = sState.mine[index];
    m.code.enabled = on;
    if (!m.mod.empty())
    {
        iCodesModChoice* c = MakeModChoice(m);
        c->hasOn = true;
        c->on = on;
    }
    Changed();
}

void iCodesSetValue(S32 index, U32 value)
{
    if (index < 0 || index >= (S32)sState.mine.size())
    {
        return;
    }
    iCodesMine& m = sState.mine[index];
    m.code.hasValue = true;
    m.code.value = value;
    if (!m.mod.empty())
    {
        // A mod's code is not written to codes.ini: its value is kept as the player's choice.
        iCodesModChoice* c = MakeModChoice(m);
        c->hasValue = true;
        c->value = value;
    }
    Check(&m);
    Changed();
}

void iCodesRemove(S32 index)
{
    if (index < 0 || index >= sState.own)
    {
        return;
    }
    sState.mine.erase(sState.mine.begin() + index);
    sState.own--;
    Changed();
}

bool iCodesIsModChoice(S32 index)
{
    const iCodesMine* m = iCodesMineAt(index);
    const iCodesModChoice* c = m != NULL && !m->mod.empty() ? ModChoice(m->mod, m->code) : NULL;
    return c != NULL && c->hasOn;
}

S32 iCodesImport(const char* path, char* message, size_t size)
{
    EnsureLoaded();
    std::string text;
    if (!sState.loaded || !iCodesWritable())
    {
        snprintf(message, size, "%s", !sState.loaded ? "Turn codes on first." :
                                                       "codes.ini was over a limit when read: "
                                                       "nothing can be added to it.");
        return -1;
    }
    if (path == NULL || !ReadFile(path, &text))
    {
        snprintf(message, size, "That file could not be read.");
        return -1;
    }
    iCodesIni from;
    iCodesIniParse(text.data(), text.size(), &from);
    iCodesIni into;
    for (S32 i = 0; i < sState.own; i++)
    {
        into.codes.push_back(sState.mine[i].code);
    }
    S32 refused = 0;
    const S32 before = (S32)into.codes.size();
    const S32 added = iCodesIniMerge(&into, from, &refused);
    for (size_t i = (size_t)before; i < into.codes.size(); i++)
    {
        InsertOwn(into.codes[i]);
    }
    if (added == 0 && from.codes.empty())
    {
        snprintf(message, size, "That file has no [Gecko] or [ActionReplay] codes.");
    }
    else if (refused > 0)
    {
        snprintf(message, size, "Added %d codes, all off. %d more would pass the limit of %d codes "
                                "or %d lines, and were left out.",
                 (int)added, (int)refused, (int)ICODES_MAX_CODES, (int)ICODES_MAX_LINES);
    }
    else
    {
        snprintf(message, size, "Added %d codes, all off (%d were in My codes already).", (int)added,
                 (int)((S32)from.codes.size() - added));
    }
    if (added > 0)
    {
        Changed();
    }
    return added;
}

std::string iCodesRunText(const iCodesMine& code)
{
    const std::string text = iCodesJoin(code.code.lines);
    if (iCodesValueRuns(text.c_str(), NULL) > 0 && code.code.hasValue)
    {
        return iCodesFillValue(text.c_str(), code.code.value);
    }
    return text;
}

bool iCodesHasValueField(const iCodesMine& code, U32* max)
{
    S32 width = 0;
    if (iCodesValueRuns(iCodesJoin(code.code.lines).c_str(), &width) == 0)
    {
        return false;
    }
    if (max != NULL)
    {
        *max = width >= 8 ? 0xFFFFFFFFu : (1u << (4 * width)) - 1;
    }
    return true;
}

// --- the list's ticks ----------------------------------------------------------------------------

S32 iCodesListCopy(S32 entry)
{
    EnsureLoaded();
    for (S32 i = 0; i < sState.own; i++)
    {
        const iCodeMatch& m = sState.mine[i].match;
        if (m.exact && m.entry == entry)
        {
            return i;
        }
    }
    return -1;
}

bool iCodesListTicked(S32 entry)
{
    const S32 at = iCodesListCopy(entry);
    return at >= 0 && sState.mine[at].code.enabled;
}

void iCodesListSetTicked(S32 entry, bool on)
{
    const iCodeListEntry* e = iCodeListAt(entry);
    if (e == NULL || e->run == NULL)
    {
        return;
    }
    S32 at = iCodesListCopy(entry);
    if (at < 0)
    {
        if (!on || !iCodesWritable() || sState.own >= ICODES_MAX_CODES)
        {
            return;
        }
        iCodesIniCode c;
        c.name = iCodesPlainText(e->name);
        c.format = e->format;
        c.lines = iCodesLines(e->run, NULL, NULL);
        c.enabled = true;
        c.hasValue = e->valueLabel[0] != '\0';
        c.value = (U32)e->valueDefault;
        UniqueName(&c);
        InsertOwn(c);
        Changed();
        return;
    }
    iCodesSetEnabled(at, on);
}

bool iCodesSettingExists(const iCodeListEntry* e)
{
    return e != NULL && e->set[0] != '\0';
}

bool iCodesSettingTicked(const iCodeListEntry* e)
{
    if (!iCodesSettingExists(e))
    {
        return false;
    }
    char key[64], value[64];
    for (S32 n = 0; iCodeNthPair(e->set, n, key, sizeof(key), value, sizeof(value)); n++)
    {
        const char* now = iConfigGetString(key, "");
        if (iHostStrCaseCmp(now, value) != 0)
        {
            // A number setting (the nitro limit) counts as on whenever it is not off.
            const iConfigSetting* row = iConfigTableFind(key);
            if (!(row != NULL && row->kind == ICONFIG_INT && atoi(now) != atoi(row->value)))
            {
                return false;
            }
        }
    }
    return true;
}

namespace
{
    // The "earlier" entry for `key` in codes.ini's [TSSM_Codes], or -1.
    S32 EarlierAt(const char* key)
    {
        const size_t len = strlen(key);
        for (size_t i = 0; i < sState.ini.earlier.size(); i++)
        {
            const std::string& kv = sState.ini.earlier[i];
            if (kv.size() > len && kv.compare(0, len, key) == 0 && kv[len] == '=')
            {
                return (S32)i;
            }
        }
        return -1;
    }
} // namespace

void iCodesSettingApply(const iCodeListEntry* e, bool on, S32 value,
                        void (*commit)(const char* key, const char* value))
{
    if (!iCodesSettingExists(e))
    {
        return;
    }
    bool remembered = false;
    // Ticked from unticked: every value it changes is the player's own choice, kept for
    // unticking. Again while ticked (a new value for the nitro limit): what was kept stays.
    const bool fresh = on && !iCodesSettingTicked(e);
    char key[64], word[64];
    for (S32 n = 0; iCodeNthPair(e->set, n, key, sizeof(key), word, sizeof(word)); n++)
    {
        const iConfigSetting* row = iConfigTableFind(key);
        char put[64];
        if (on)
        {
            const char* now = iConfigGetString(key, "");
            if (fresh && row != NULL && now != NULL)
            {
                const S32 at = EarlierAt(key);
                const std::string kv = std::string(key) + "=" + now;
                if (at >= 0)
                {
                    sState.ini.earlier[(size_t)at] = kv;
                }
                else
                {
                    sState.ini.earlier.push_back(kv);
                }
                remembered = true;
            }
            snprintf(put, sizeof(put), "%s", word);
            if (value >= 0 && e->valueSet[0] != '\0' && strcmp(e->valueSet, key) == 0 && row != NULL)
            {
                S32 v = value;
                if (row->max > row->min)
                {
                    v = v < (S32)row->min ? (S32)row->min : v > (S32)row->max ? (S32)row->max : v;
                }
                if (v < 1)
                {
                    v = 1; // 0 is the setting's "off"; the closest to a limit of none is one
                }
                snprintf(put, sizeof(put), "%d", (int)v);
            }
        }
        else
        {
            // The player's own earlier choice, else the row's own "off" value, else the
            // setting's default when this row changed it.
            char offKey[64], offWord[64];
            bool given = false;
            const S32 at = EarlierAt(key);
            if (at >= 0)
            {
                const std::string& kv = sState.ini.earlier[(size_t)at];
                snprintf(put, sizeof(put), "%s", kv.c_str() + strlen(key) + 1);
                sState.ini.earlier.erase(sState.ini.earlier.begin() + at);
                remembered = true;
                given = true;
            }
            for (S32 o = 0;
                 !given && iCodeNthPair(e->off, o, offKey, sizeof(offKey), offWord, sizeof(offWord)); o++)
            {
                if (strcmp(offKey, key) == 0)
                {
                    snprintf(put, sizeof(put), "%s", offWord);
                    given = true;
                }
            }
            if (!given)
            {
                if (row == NULL || strcmp(iConfigTableStartValue(row), word) == 0)
                {
                    continue; // a detail at its default (the dash button): left as it is
                }
                snprintf(put, sizeof(put), "%s", iConfigTableStartValue(row));
            }
        }
        if (commit != NULL)
        {
            commit(key, put);
        }
        else
        {
            iConfigSet(key, put);
        }
    }
    if (remembered)
    {
        Save();
    }
}

// --- the request file ------------------------------------------------------------------------

bool iCodesRequestFolder(char* out, size_t size)
{
    // Under RecompLauncher everything the game writes stays in the launcher's
    // data folder, which it moves, backs up and uninstalls with the game.
    const char* launcher = getenv("RECOMPLAUNCHER_DATA");
    if (launcher != NULL && launcher[0] != '\0')
    {
        snprintf(out, size, "%s/requests", launcher);
        return true;
    }
    char base[900];
    if (iHostUserDataDir(base, sizeof(base)))
    {
        snprintf(out, size, "%s/%s/requests", base, TSSM_USER_DATA_NAME);
        return true;
    }
    snprintf(out, size, "requests");
    return true;
}

bool iCodesSaveRequest(S32 index, const char* note, char* shown, size_t shownSize, char* why,
                       size_t whySize)
{
    const iCodesMine* m = iCodesMineAt(index);
    if (m == NULL)
    {
        snprintf(why, whySize, "There is no such code.");
        return false;
    }
    char folder[1000];
    iCodesRequestFolder(folder, sizeof(folder));
    // The user folder's own "tssm" level first, then requests/.
    char parent[1000];
    snprintf(parent, sizeof(parent), "%s", folder);
    char* slash = strrchr(parent, '/');
    if (slash != NULL)
    {
        *slash = '\0';
        iHostMakeDir(parent);
    }
    if (!iHostMakeDir(folder) && !iHostPathExists(folder))
    {
        snprintf(why, whySize, "The requests folder could not be made.");
        return false;
    }
    const std::string text = iCodesRunText(*m);
    iCodesRequest r;
    r.version = iBuildVersion;
    r.build = iBuildCommit;
    r.platform = iCodesPlatformName();
    r.name = m->code.name.c_str();
    r.format = m->code.format;
    r.text = text.c_str();
    r.reports = m->reports.empty() ? NULL : &m->reports[0];
    r.reportCount = (S32)m->reports.size();
    r.note = note;
    const std::string body = iCodesRequestText(r);
    const std::string name = iCodesRequestFileName(text.c_str());
    char path[1100];
    snprintf(path, sizeof(path), "%s/%s", folder, name.c_str());
    if (!WriteFileSafely(path, body))
    {
        snprintf(why, whySize, "The request file could not be written.");
        return false;
    }
    const char* launcher = getenv("RECOMPLAUNCHER_DATA");
    snprintf(shown, shownSize, "requests/%s in %s", name.c_str(),
             launcher != NULL && launcher[0] != '\0' ? "the game's RecompLauncher data folder"
                                                      : "your user folder");
    return true;
}

void iCodesTestReset()
{
    Unload();
    sState.path[0] = '\0';
}
