// tssm_codestest: the Codes tab's data and state (iCodes.h, iCodesState.h),
// without the game.
//
//   tssm_codestest <scratch folder>
//
// What it checks:
//   - the list: 158 rows, every id once, the route counts, every row with one route
//     of the seven, short labels within 18 characters; every setting a row ticks is
//     in the settings table with a value it admits, every game cheat and Extras item
//     is in iCheats.cpp; the 0.9.9 mappings (all movies off, hold to dash, player
//     speed, Always Portal, the SpongeBall rows, the nitro limit);
//   - the recogniser: every row's own text is that row (or a byte-identical twin),
//     every corrected list version its row, values read from X places (one, many,
//     8-digit, left as X), a wiki paste with comments, a near miss named with the
//     lines that differ, an unknown code unknown;
//   - value filling, and the format guess (Gecko only, Action Replay only, both);
//   - codes.ini: a Dolphin file round trip (unknown sections and lines kept, a
//     Gecko "$Name [author]" ticked by its name, a tick for a missing code kept,
//     values), a broken file, the limits (codes and lines; past them nothing is
//     written back), Import from Dolphin's merge (duplicates, names, all off);
//   - the request file: its name and content, and nothing personal in it (no paths,
//     no user name, no settings);
//   - the running state over a config.ini and codes.ini in the scratch folder:
//     [codes] enabled off and file codes.ini in a new config.ini, nothing read or run
//     while off; adding codes (one, an INI block, a setting row, an encrypted one,
//     an ambiguous one, past the limits), the list's ticks (engine rows into My
//     codes and codes.ini, setting rows through config.ini, the nitro limit's value,
//     a row whose "on" is the default), what the engine is handed (values filled,
//     setting rows and codes left at X never, everything off with the switch), a
//     mod's codes (its switch, the player's choice kept, a path outside the mod
//     refused), and the request file written in the user folder;
//   - the engine's stand-in (iCodesEngineStub.cpp, while it is in the tree): does not run,
//     one line saying why.
//
// The engine is a recorder here (below), so what the tab hands it can be seen.

#include "iBuildInfo.h"
#include "iCheats.h"
#include "iCodes.h"
#include "iCodesState.h"
#include "iConfig.h"
#include "iConfigTable.h"
#include "iGecko.h"
#include "iMod.h"
#include "iPadBind.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

#ifdef _WIN32
#include <direct.h>
#else
#include <sys/stat.h>
#endif

// --- the engine's stand-in, renamed, so it can be checked beside the recorder ------------

#if __has_include("../iCodesEngineStub.cpp")
#define TSSM_TEST_ENGINE_STUB 1
#define iGeckoCheck StubGeckoCheck
#define iGeckoSetActive StubGeckoSetActive
#define iGeckoGameTick StubGeckoGameTick
#define iGeckoMenuTick StubGeckoMenuTick
#define iGeckoStartupPass StubGeckoStartupPass
#include "../iCodesEngineStub.cpp"
#endif
#undef iGeckoCheck
#undef iGeckoSetActive
#undef iGeckoGameTick
#undef iGeckoMenuTick
#undef iGeckoStartupPass

// --- stand-ins ---------------------------------------------------------------------

const iPadBindButton kPadBindButtons[] = { { "a", 0, "a", "space", NULL, 0 } };
const S32 kPadBindButtonCount = 1;

const iPadBindButton* iPadBindFind(const char* name)
{
    return strcmp(name, "a") == 0 ? &kPadBindButtons[0] : NULL;
}

const char* iPadBindDescribe(const iPadBindButton*)
{
    return NULL;
}

const char* iPadBindPadDefault(const iPadBindButton* button)
{
    return button->pad;
}

const char iBuildVersion[] = "0.9.9";
const char iBuildCommit[] = "0123456789";
const char iBuildTime[] = "2026-12-05 12:00:00";

// The mods: a list the test fills.
static std::vector<iModInfo> sMods;

S32 iModCount()
{
    return (S32)sMods.size();
}

const iModInfo* iModGet(S32 index)
{
    return index >= 0 && index < (S32)sMods.size() ? &sMods[index] : NULL;
}

// The engine: a code runs unless a line has "BAD" in it; SetActive is recorded.
struct Active
{
    std::string name;
    std::string text;
    iGeckoFormat format;
};
static std::vector<Active> sActive;
static S32 sSetActiveCalls;

iGeckoCheckResult iGeckoCheck(const char* text, iGeckoFormat format, iGeckoLineReport* reports,
                              S32 maxReports)
{
    iGeckoCheckResult r;
    r.format = format;
    r.changesSave = false;
    r.appliesNextLoad = false;
    r.lineCount = 0;
    r.status = IGECKO_CODE_RUNS;
    std::vector<std::string> lines = iCodesLines(text, NULL, NULL);
    for (size_t i = 0; i < lines.size(); i++)
    {
        const bool bad = lines[i].find("BAD") != std::string::npos || lines[i].find('X') != std::string::npos;
        if (bad)
        {
            r.status = IGECKO_CODE_DOES_NOT_RUN;
        }
        if ((S32)i < maxReports)
        {
            reports[i].line = (S32)i + 1;
            reports[i].status = bad ? IGECKO_LINE_UNKNOWN : IGECKO_LINE_RUNS;
            snprintf(reports[i].text, sizeof(reports[i].text), "%s", bad ? "cannot be mapped" : "a field");
        }
        r.lineCount++;
    }
    return r;
}

void iGeckoSetActive(const iGeckoActiveCode* codes, S32 n)
{
    sSetActiveCalls++;
    sActive.clear();
    for (S32 i = 0; i < n; i++)
    {
        Active a;
        a.name = codes[i].name;
        a.text = codes[i].text;
        a.format = codes[i].format;
        sActive.push_back(a);
    }
}

// --- checks ------------------------------------------------------------------------

static int sFailures;
static int sChecks;

#define CHECK(cond)                                                                                \
    do                                                                                             \
    {                                                                                              \
        sChecks++;                                                                                 \
        if (!(cond))                                                                               \
        {                                                                                          \
            sFailures++;                                                                           \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                 \
        }                                                                                          \
    } while (0)

static std::string ReadText(const char* path)
{
    std::string s;
    FILE* f = fopen(path, "rb");
    if (f == NULL)
    {
        return s;
    }
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0)
    {
        s.append(buf, n);
    }
    fclose(f);
    return s;
}

static void WriteText(const char* path, const std::string& text)
{
    FILE* f = fopen(path, "wb");
    if (f != NULL)
    {
        fwrite(text.data(), 1, text.size(), f);
        fclose(f);
    }
}

static void MakeDir(const char* path)
{
#ifdef _WIN32
    _mkdir(path);
#else
    mkdir(path, 0777);
#endif
}

static bool Has(const std::string& s, const char* what)
{
    return s.find(what) != std::string::npos;
}

static const iCodeListEntry* Row(const char* id)
{
    return iCodeListAt(iCodeListFind(id));
}

static bool SetIs(const char* id, const char* set)
{
    const iCodeListEntry* e = Row(id);
    return e != NULL && strcmp(e->set, set) == 0;
}

// --- the list ----------------------------------------------------------------------------

static void TestList()
{
    CHECK(iCodeListCount() == 158);
    CHECK(iCodeListAt(-1) == NULL && iCodeListAt(158) == NULL);
    S32 routes[ICODE_ROUTE_COUNT] = { 0 };
    for (S32 i = 0; i < iCodeListCount(); i++)
    {
        const iCodeListEntry* e = iCodeListAt(i);
        CHECK(e != NULL && e->id != NULL && strlen(e->id) == 5);
        CHECK(iCodeListFind(e->id) == i); // every id once
        CHECK(e->route >= 0 && e->route < ICODE_ROUTE_COUNT);
        routes[e->route]++;
        CHECK(strlen(e->shortLabel) > 0 && strlen(e->shortLabel) <= 18 && strchr(e->shortLabel, '{') == NULL);
        CHECK(e->name[0] != '\0' && e->description[0] != '\0' && e->pattern[0] != '\0');
        CHECK(e->format == IGECKO_FORMAT_AR || e->format == IGECKO_FORMAT_GECKO);
        CHECK((e->source == ICODE_SOURCE_WIKI_AR) == (e->format == IGECKO_FORMAT_AR));
        // Engine rows run something; the others never do.
        const bool engine = e->route == ICODE_ROUTE_ENGINE || e->route == ICODE_ROUTE_ENGINE_PLUS;
        CHECK(engine == (e->run != NULL));
        // Ticks only where a setting is: and every setting is real, with a value it admits.
        char key[64], value[64];
        for (S32 n = 0; iCodeNthPair(e->set, n, key, sizeof(key), value, sizeof(value)); n++)
        {
            const iConfigSetting* s = iConfigTableFind(key);
            CHECK(s != NULL);
            CHECK(s != NULL && iConfigTableValidate(s, value, NULL, 0));
            CHECK(e->route == ICODE_ROUTE_SETTING || e->route == ICODE_ROUTE_PLANNED_SETTING);
        }
        for (S32 n = 0; iCodeNthPair(e->off, n, key, sizeof(key), value, sizeof(value)); n++)
        {
            const iConfigSetting* s = iConfigTableFind(key);
            CHECK(s != NULL && iConfigTableValidate(s, value, NULL, 0));
        }
        for (S32 n = 0; iCodeNthPair(e->game, n, key, sizeof(key), value, sizeof(value)); n++)
        {
            CHECK(strcmp(key, "code") == 0 ? iCheatCodeFind(value) >= 0 :
                                             iCheatExtraFindWord(value) != NULL);
        }
        if (e->valueSet[0] != '\0')
        {
            const iConfigSetting* s = iConfigTableFind(e->valueSet);
            CHECK(s != NULL && s->kind == ICONFIG_INT);
        }
        if (e->valueLabel[0] != '\0')
        {
            S32 width = 0;
            CHECK(iCodesValueRuns(e->run, &width) > 0 && width == 2);
            CHECK(e->valueMin <= e->valueDefault && e->valueDefault <= e->valueMax && e->valueMax <= 255);
        }
    }
    CHECK(routes[ICODE_ROUTE_SETTING] == 48);
    CHECK(routes[ICODE_ROUTE_PLANNED_SETTING] == 42);
    CHECK(routes[ICODE_ROUTE_ENGINE] == 1);
    CHECK(routes[ICODE_ROUTE_ENGINE_PLUS] == 5);
    CHECK(routes[ICODE_ROUTE_PLANNED] == 50);
    CHECK(routes[ICODE_ROUTE_NOT_NEEDED] == 3);
    CHECK(routes[ICODE_ROUTE_COOP] == 9);

    // 0.9.9's mappings.
    CHECK(SetIs("WA-67", "game.skip_all_movies=on"));
    CHECK(SetIs("WA-74", "game.skip_all_movies=on"));
    CHECK(SetIs("KM-07", "game.skip_all_movies=on"));
    CHECK(SetIs("KE-14", "gameplay.hold_dash=on\ngameplay.dash_button=back"));
    CHECK(SetIs("WG-03", "cheats.player_speed=double"));
    CHECK(SetIs("WA-02", "developer.always_portal=on"));
    CHECK(SetIs("WA-42", "cheats.nitro_limit=99") && strcmp(Row("WA-42")->valueSet, "cheats.nitro_limit") == 0);
    CHECK(SetIs("WA-72", "cheats.no_hans=all") && SetIs("WA-66", "cheats.no_hans=world_edge"));
    CHECK(SetIs("WA-29", "cheats.points_button=on"));
    CHECK(Row("WG-06")->route == ICODE_ROUTE_PLANNED && Row("WG-06")->release == ICODE_RELEASE_100);
    CHECK(Row("KM-39")->route == ICODE_ROUTE_PLANNED && Has(Row("KM-39")->why, "SpongeBall swap"));
    CHECK(strcmp(Row("WA-25")->game, "code:all_macho_moves\ncode:max_health") == 0);
    CHECK(strcmp(Row("WA-45")->game, "extra:tiny_foggers") == 0);
    CHECK(Row("KE-15")->route == ICODE_ROUTE_SETTING && Row("KE-15")->set[0] == '\0' &&
          Has(Row("KE-15")->place, "Fogger size"));
    CHECK(Row("KM-34")->route == ICODE_ROUTE_ENGINE_PLUS && Row("KM-34")->release == ICODE_RELEASE_LATER);
    // Button names are placeholders, not one pad's letters.
    CHECK(Has(Row("WA-29")->name, "{y}") && Has(Row("WA-30")->description, "{lt}"));
    CHECK(Row("WA-53")->changesSave && Row("WA-25")->changesSave && !Row("WA-61")->changesSave);

    CHECK(strcmp(iCodeReleaseText(ICODE_RELEASE_100), "coming in 1.0.0") == 0);
    CHECK(strcmp(iCodeReleaseText(ICODE_RELEASE_LATER), "later") == 0);
}

// --- the recogniser ----------------------------------------------------------------------

static void TestRecognise()
{
    // Every row's own text is that row, or a twin with the same text.
    for (S32 i = 0; i < iCodeListCount(); i++)
    {
        const iCodeListEntry* e = iCodeListAt(i);
        iCodeMatch m;
        CHECK(iCodesRecognise(e->pattern, &m) && m.exact);
        CHECK(m.entry == i || strcmp(iCodeListAt(m.entry)->pattern, e->pattern) == 0);
        if (e->run != NULL && strcmp(e->run, e->pattern) != 0)
        {
            CHECK(iCodesRecognise(e->run, &m) && m.exact && m.entry == i && m.listVersion);
        }
    }

    iCodeMatch m;
    // One value.
    CHECK(iCodesRecognise("044b015c 0000000a", &m) && m.exact && strcmp(iCodeListAt(m.entry)->id, "WA-42") == 0);
    CHECK(m.values.size() == 1 && m.values[0] == 10 && !m.valueUnfilled);
    // The fixed kit version and the broken wiki one are their own rows.
    CHECK(iCodesRecognise("044B015C 0000FFFF", &m) && m.exact && strcmp(iCodeListAt(m.entry)->id, "KM-36") == 0);
    CHECK(iCodesRecognise("044B015C FFFFFFFF", &m) && m.exact && strcmp(iCodeListAt(m.entry)->id, "WG-23") == 0);
    // Left as X.
    CHECK(iCodesRecognise("044b015c 000000XX", &m) && m.exact && m.valueUnfilled);
    // The scene-name value: 8 digits.
    CHECK(iCodesRecognise("043931AC 42423032\n043931B0 8039314C\n043931AC 42423032\n043931B0 8039314C", &m) &&
          m.exact && strcmp(iCodeListAt(m.entry)->id, "WA-62") == 0 && !m.values.empty() &&
          m.values[0] == 0x42423032);
    // The wiki's enemy health, as pasted from the page with its comments: values per line.
    std::string wa63;
    {
        const iCodeListEntry* e = Row("WA-63");
        std::vector<std::string> lines = iCodesLines(e->pattern, NULL, NULL);
        for (size_t i = 0; i < lines.size(); i++)
        {
            std::string l = lines[i];
            char v[3];
            snprintf(v, sizeof(v), "%02X", (unsigned)(i + 1));
            l[9] = v[0];
            l[10] = v[1];
            wa63 += l + " - enemy\n";
        }
    }
    CHECK(iCodesRecognise(wa63.c_str(), &m) && m.exact && strcmp(iCodeListAt(m.entry)->id, "WA-63") == 0 &&
          !m.listVersion);
    CHECK(m.values.size() == 32 && m.values[0] == 1 && m.values[31] == 32);
    // The list's own version, filled.
    const std::string list63 = iCodesFillValue(Row("WA-63")->run, 7);
    CHECK(iCodesRecognise(list63.c_str(), &m) && m.exact && m.listVersion && m.values.size() == 32 &&
          m.values[5] == 7);
    // WA-64's list version has the right Star Spin address, not the wiki's typo.
    CHECK(Has(Row("WA-64")->run, "00361DDB") && !Has(Row("WA-64")->run, "36ADDB") && Has(Row("WA-64")->pattern, "0436ADDB"));
    // A near miss: one line of Poppers Don't Evade You changed.
    CHECK(iCodesRecognise("043626b3 05000000\n04362713 06000001\n04362773 08000000", &m) && !m.exact &&
          strcmp(iCodeListAt(m.entry)->id, "WA-52") == 0 && m.differing.size() == 1 && m.differing[0] == 2);
    // Unknown.
    CHECK(!iCodesRecognise("04123456 00000001", &m) && m.entry == -1);
    CHECK(!iCodesRecognise("", &m) && m.entry == -1);
    // Dolphin INI decoration around a known code is ignored.
    CHECK(iCodesRecognise("[ActionReplay]\n$Normal pickups\n*a note\n04393174 00000000\n04393178 00000000\n"
                          "04393180 00000000\n04393188 00000000\n04393190 00000000\n043931a4 00000000\n"
                          "043931a8 00000000\n",
                          &m) &&
          m.exact && strcmp(iCodeListAt(m.entry)->id, "WA-61") == 0);
}

static void TestText()
{
    CHECK(iCodesFillValue("0036DBF3 000000XX", 5) == "0036DBF3 00000005");
    CHECK(iCodesFillValue("0036dbf3 000000xx", 0x1A) == "0036DBF3 0000001A");
    CHECK(iCodesFillValue("043931AC XXXXXXXX", 0x42423032) == "043931AC 42423032");
    CHECK(iCodesFillValue("04000000 0000XX0X", 0x123) == "04000000 00002303"); // each run takes the low digits
    S32 width = 0;
    CHECK(iCodesValueRuns("04107B1C 3803XXXX\n04115A9C 3803XXXX", &width) == 2 && width == 4);
    CHECK(iCodesValueRuns("04107B1C 38030000", &width) == 0);

    S32 bad = 0;
    bool encrypted = false;
    std::vector<std::string> l = iCodesLines("$name\n*note\n 04aBcDeF   00000001  - comment\nnot a line\n\n"
                                             "ABCD-EF12-34567\n",
                                             &bad, &encrypted);
    CHECK(l.size() == 3 && l[0] == "04ABCDEF 00000001" && bad == 2 && encrypted);

    CHECK(iCodesGuessFormat("C2123456 00000001\n0A000000 00000000") == IGECKO_FORMAT_GECKO); // its data line is not a code
    CHECK(iCodesGuessFormat("0A3A9760 00000800\n844AF834 00000002") == IGECKO_FORMAT_AR);
    CHECK(iCodesGuessFormat("04000000 00000001\n00000000 40000000") == IGECKO_FORMAT_AR);
    CHECK(iCodesGuessFormat("04361D9B 01000000") == IGECKO_FORMAT_UNKNOWN);
    CHECK(iCodesGuessFormat("E0000000 80008000") == IGECKO_FORMAT_GECKO);
    CHECK(iCodesGuessFormat("C2000000 00000001\n0A000000 00000000\n0A3A9760 00000800") == IGECKO_FORMAT_UNKNOWN);

    char key[32], value[32];
    CHECK(iCodeNthPair("a.b=on\nc.d=4:3", 1, key, sizeof(key), value, sizeof(value)) &&
          strcmp(key, "c.d") == 0 && strcmp(value, "4:3") == 0);
    CHECK(iCodeNthPair("code:max_health", 0, key, sizeof(key), value, sizeof(value)) &&
          strcmp(key, "code") == 0 && strcmp(value, "max_health") == 0);
    CHECK(!iCodeNthPair("a=b", 1, key, sizeof(key), value, sizeof(value)));
}

// --- codes.ini -----------------------------------------------------------------------------

static const char kDolphin[] =
    "[Core]\r\n"
    "CPUThread = True\r\n"
    "[OnFrame]\r\n"
    "$Patch\r\n"
    "0x80001234:dword:0x60000000\r\n"
    "[Gecko]\r\n"
    "# a loose line before the first code\r\n"
    "$Moon jump [someone]\r\n"
    "*Hold A and B.\r\n"
    "*Second note.\r\n"
    "C2123456 00000001\r\n"
    "60000000 00000000\r\n"
    "$Plain\r\n"
    "04000000 00000001\r\n"
    "[Gecko_Enabled]\r\n"
    "$Moon jump\r\n"
    "$A code this file does not have\r\n"
    "[ActionReplay]\r\n"
    "$Poppers Don't Evade You\r\n"
    "043626b3 05000000\r\n"
    "04362713 06000000\r\n"
    "04362773 08000000\r\n"
    "$Chests\r\n"
    "0036DBF3 000000XX\r\n"
    "[ActionReplay_Enabled]\r\n"
    "$Chests\r\n"
    "[Video_Settings]\r\n"
    "SafeTextureCacheColorSamples = 512\r\n"
    "[TSSM_Codes]\r\n"
    "value 5 A $Chests\r\n"
    "mod off A \"Some mod\" $A mod code\r\n";

static bool SameCodes(const iCodesIni& a, const iCodesIni& b)
{
    if (a.codes.size() != b.codes.size() || a.modChoices.size() != b.modChoices.size())
    {
        return false;
    }
    for (size_t i = 0; i < a.codes.size(); i++)
    {
        const iCodesIniCode& x = a.codes[i];
        const iCodesIniCode& y = b.codes[i];
        if (x.name != y.name || x.format != y.format || x.notes != y.notes || x.lines != y.lines ||
            x.enabled != y.enabled || x.hasValue != y.hasValue || x.value != y.value)
        {
            return false;
        }
    }
    return true;
}


// Readers: which codes are on, by name and format.
static bool OnByName(const iCodesIni& ini, const char* name)
{
    for (size_t i = 0; i < ini.codes.size(); i++)
    {
        if (ini.codes[i].name == name)
        {
            return ini.codes[i].enabled;
        }
    }
    return false;
}

static const iCodesIniCode* CodeNamed(const iCodesIni& ini, const char* name)
{
    for (size_t i = 0; i < ini.codes.size(); i++)
    {
        if (ini.codes[i].name == name)
        {
            return &ini.codes[i];
        }
    }
    static iCodesIniCode none;
    return &none;
}

static iCodesIniCode MakeCode(const char* name, iGeckoFormat format, const char* line, bool on)
{
    iCodesIniCode c;
    c.name = name;
    c.format = format;
    c.lines.push_back(line);
    c.enabled = on;
    c.hasValue = false;
    c.value = 0;
    return c;
}

static iCodesIni Reread(const iCodesIni& ini)
{
    const std::string w = iCodesIniWrite(ini);
    iCodesIni out;
    iCodesIniParse(w.data(), w.size(), &out);
    return out;
}

// codes.ini as Dolphin reads it: names, ticks for codes the file lacks, _Disabled,
// X codes, a UTF-8 mark, a code after the line limit, the port's own lines.
static void TestIniDolphin()
{
    // Names end at the first '[', trimmed (Dolphin's author part).
    const char names[] = "[Gecko]\n$Moon Jump [L+A] [Ralf]\n04000000 00000001\n$NoSpace[Me]\n"
                         "04000004 00000001\n[Gecko_Enabled]\n$Moon Jump\n$NoSpace\n";
    iCodesIni n;
    iCodesIniParse(names, sizeof(names) - 1, &n);
    CHECK(n.codes.size() == 2 && n.codes[0].enabled && n.codes[1].enabled);
    CHECK(iCodesEnabledName(n.codes[0]) == "Moon Jump" && iCodesEnabledName(n.codes[1]) == "NoSpace");
    CHECK(Has(iCodesIniWrite(n), "[Gecko_Enabled]\n$Moon Jump\n$NoSpace\n"));

    // A tick for a code the file lacks is kept, but a code added later with that name,
    // off, stays off: its own tick decides.
    const char later[] = "[ActionReplay_Enabled]\n$Later\n$Dolphin's own\n";
    iCodesIni l;
    iCodesIniParse(later, sizeof(later) - 1, &l);
    CHECK(l.otherTicks[1].size() == 2 && Has(iCodesIniWrite(l), "$Later\n$Dolphin's own\n"));
    l.codes.push_back(MakeCode("Later", IGECKO_FORMAT_AR, "04000000 00000001", false));
    iCodesIni l2 = Reread(l);
    CHECK(l2.codes.size() == 1 && !l2.codes[0].enabled);
    CHECK(Has(iCodesIniWrite(l2), "[ActionReplay_Enabled]\n$Dolphin's own\n[ActionReplay]\n$Later\n"));
    // Imported "all off" from a file whose ticks are in codes.ini already: off after a restart.
    iCodesIni dolphin;
    const char sys[] = "[ActionReplay]\n$Dolphin's own\n04000008 00000001\n";
    iCodesIniParse(sys, sizeof(sys) - 1, &dolphin);
    S32 refused = 0;
    CHECK(iCodesIniMerge(&l2, dolphin, &refused) == 1);
    CHECK(!OnByName(Reread(l2), "Dolphin's own"));

    // _Disabled wins over _Enabled, as in Dolphin; on in the port, it leaves _Disabled.
    const char off[] = "[ActionReplay]\n$Both\n04000000 00000001\n$Elsewhere off\n04000004 00000001\n"
                       "[ActionReplay_Enabled]\n$Both\n[ActionReplay_Disabled]\n$Both\n$Not here\n"
                       "[Gecko_Disabled]\n$G gone\n";
    iCodesIni o;
    iCodesIniParse(off, sizeof(off) - 1, &o);
    CHECK(o.codes.size() == 2 && !o.codes[0].enabled && !o.codes[1].enabled);
    std::string ow = iCodesIniWrite(o);
    CHECK(Has(ow, "[ActionReplay_Disabled]\n$Both\n$Not here\n") && Has(ow, "[Gecko_Disabled]\n$G gone\n"));
    CHECK(!Has(ow, "[ActionReplay_Enabled]\n$Both"));
    o.codes[0].enabled = true;
    ow = iCodesIniWrite(o);
    CHECK(Has(ow, "[ActionReplay_Enabled]\n$Both\n") && Has(ow, "[ActionReplay_Disabled]\n$Not here\n"));
    CHECK(OnByName(Reread(o), "Both"));

    // X codes: Dolphin's sections never hold an X; the port reads its X back.
    iCodesIni x;
    iCodesIniParse("", 0, &x);
    iCodesIniCode valued = MakeCode("Valued", IGECKO_FORMAT_AR, "003622CB 000000XX", true);
    valued.lines.push_back("04000000 00000001");
    valued.hasValue = true;
    valued.value = 0x1F;
    x.codes.push_back(valued);
    x.codes.push_back(MakeCode("No value", IGECKO_FORMAT_GECKO, "0400000C 0000XXXX", true));
    const std::string xw = iCodesIniWrite(x);
    CHECK(Has(xw, "[ActionReplay]\n$Valued\n003622CB 0000001F\n04000000 00000001\n"));
    CHECK(Has(xw, "[Gecko]\n$No value\n0400000C 00000000\n"));
    CHECK(Has(xw, "[ActionReplay_Enabled]\n$Valued\n") && !Has(xw, "[Gecko_Enabled]")); // no value: no tick
    CHECK(Has(xw, "xline 1 A 003622CB 000000XX $Valued\n") && Has(xw, "xline 1 G 0400000C 0000XXXX $No value\n"));
    {
        // Nothing with an X outside [TSSM_Codes].
        const size_t tssm = xw.find("[TSSM_Codes]");
        CHECK(tssm != std::string::npos && xw.substr(0, tssm).find("XX") == std::string::npos);
    }
    iCodesIni x2 = Reread(x);
    const iCodesIniCode* xv = CodeNamed(x2, "Valued");
    const iCodesIniCode* xn = CodeNamed(x2, "No value");
    CHECK(x2.codes.size() == 2 && xv->lines.size() == 2 && xv->lines[0] == "003622CB 000000XX" &&
          xv->value == 0x1F && xv->enabled && xn->lines.size() == 1 && xn->lines[0] == "0400000C 0000XXXX" &&
          !xn->hasValue);
    // A filled line changed in Dolphin stays as it was changed.
    std::string edited = xw;
    const size_t at = edited.find("003622CB 0000001F");
    edited.replace(at, 17, "003622CB 00000005");
    iCodesIni x3;
    iCodesIniParse(edited.data(), edited.size(), &x3);
    CHECK(CodeNamed(x3, "Valued")->lines.size() == 2 && CodeNamed(x3, "Valued")->lines[0] == "003622CB 00000005" &&
          CodeNamed(x3, "No value")->lines.size() == 1 &&
          CodeNamed(x3, "No value")->lines[0] == "0400000C 0000XXXX");

    // A UTF-8 mark at the start: the first header is still a header.
    const char bom[] = "\xEF\xBB\xBF[Gecko]\n$After a mark\n04000000 00000001\n[Gecko_Enabled]\n$After a mark\n";
    iCodesIni b;
    iCodesIniParse(bom, sizeof(bom) - 1, &b);
    CHECK(b.codes.size() == 1 && b.codes[0].enabled);
    const std::string bw = iCodesIniWrite(b);
    CHECK(bw.compare(0, 8, "[Gecko]\n") == 0 && bw.find("[Gecko]", 1) == std::string::npos);

    // Past the line limit, a later code is not kept empty.
    std::string longer = "[Gecko]\n$Big\n";
    for (S32 i = 0; i < ICODES_MAX_LINES + 1; i++)
    {
        longer += "04000000 00000001\n";
    }
    longer += "$After\n04000000 00000002\n";
    iCodesIni lim;
    iCodesIniParse(longer.data(), longer.size(), &lim);
    CHECK(lim.overLimit && lim.codes.empty());

    // The port's own lines: a mod code's value, a setting's earlier value.
    const char own[] = "[TSSM_Codes]\nmodvalue 7 A \"Some mod\" $Its value\nmod on A \"Some mod\" $Its value\n"
                       "earlier game.patrick_flop_button=r\n";
    iCodesIni p;
    iCodesIniParse(own, sizeof(own) - 1, &p);
    CHECK(p.modChoices.size() == 1 && p.modChoices[0].hasValue && p.modChoices[0].value == 7 &&
          p.modChoices[0].hasOn && p.modChoices[0].on);
    CHECK(p.earlier.size() == 1 && p.earlier[0] == "game.patrick_flop_button=r");
    const std::string pw = iCodesIniWrite(p);
    CHECK(Has(pw, "mod on A \"Some mod\" $Its value\nmodvalue 7 A \"Some mod\" $Its value\n"
                  "earlier game.patrick_flop_button=r\n"));
    CHECK(Reread(p).sections.size() == p.sections.size() && iCodesIniWrite(Reread(p)) == pw);

    // Names for codes.ini and requests: the GameCube's buttons.
    CHECK(iCodesPlainText("Super Jump ({lt}+{a})") == "Super Jump (L+A)");
    CHECK(iCodesPlainText("Noclip ({back}) {nope}") == "Noclip (Z) {nope}");
}

static void TestIni()
{
    iCodesIni ini;
    iCodesIniParse(kDolphin, sizeof(kDolphin) - 1, &ini);
    CHECK(ini.problems.empty() && !ini.overLimit);
    CHECK(ini.codes.size() == 4);
    CHECK(ini.codes[0].name == "Moon jump [someone]" && ini.codes[0].format == IGECKO_FORMAT_GECKO);
    CHECK(ini.codes[0].enabled); // matched on the name without its author
    CHECK(ini.codes[0].notes.size() == 2 && ini.codes[0].notes[0] == "Hold A and B.");
    CHECK(ini.codes[0].lines.size() == 2);
    CHECK(!ini.codes[1].enabled);
    CHECK(ini.codes[2].format == IGECKO_FORMAT_AR && !ini.codes[2].enabled);
    CHECK(ini.codes[3].enabled && ini.codes[3].hasValue && ini.codes[3].value == 5);
    CHECK(ini.modChoices.size() == 1 && ini.modChoices[0].mod == "Some mod" && !ini.modChoices[0].on &&
          ini.modChoices[0].name == "A mod code");
    CHECK(iCodesEnabledName(ini.codes[0]) == "Moon jump");

    const std::string out = iCodesIniWrite(ini);
    // Everything that is not a code is kept, in place.
    CHECK(Has(out, "[Core]\nCPUThread = True\n[OnFrame]\n$Patch\n0x80001234:dword:0x60000000\n[Gecko]\n"
                   "# a loose line before the first code\n$Moon jump [someone]\n*Hold A and B.\n"));
    CHECK(Has(out, "[Gecko_Enabled]\n$Moon jump\n$A code this file does not have\n"));
    CHECK(Has(out, "[ActionReplay_Enabled]\n$Chests\n[Video_Settings]\nSafeTextureCacheColorSamples = 512\n"));
    // The X code: filled in Dolphin's section (Dolphin reads no X), its X version for the port.
    CHECK(Has(out, "$Chests\n0036DBF3 00000005\n[ActionReplay_Enabled]"));
    CHECK(Has(out, "[TSSM_Codes]\nvalue 5 A $Chests\nxline 1 A 0036DBF3 000000XX $Chests\n"
                   "mod off A \"Some mod\" $A mod code\n"));
    iCodesIni again;
    iCodesIniParse(out.data(), out.size(), &again);
    CHECK(SameCodes(ini, again));
    CHECK(iCodesIniWrite(again) == out); // a file the game wrote reads back the same

    // From nothing: only the sections that have something.
    iCodesIni fresh;
    iCodesIniParse("", 0, &fresh);
    CHECK(iCodesIniWrite(fresh).empty());
    iCodesIniCode c;
    c.name = "X";
    c.format = IGECKO_FORMAT_AR;
    c.lines.push_back("04000000 00000001");
    c.enabled = true;
    c.hasValue = false;
    c.value = 0;
    fresh.codes.push_back(c);
    CHECK(iCodesIniWrite(fresh) == "[ActionReplay]\n$X\n04000000 00000001\n[ActionReplay_Enabled]\n$X\n");

    // A broken file: binary rubbish, a section never closed, lines before any section.
    std::string junk = "\x01\x02\xff[Gecko\n$\n\n[Gecko]\n04000000\n$Half\nzz zz\n[ActionReplay_Enabled]\n";
    junk.push_back('\0');
    junk += "more\n";
    iCodesIni broken;
    iCodesIniParse(junk.data(), junk.size(), &broken);
    CHECK(broken.codes.size() == 1 && broken.codes[0].name == "Half" && broken.codes[0].lines.size() == 1);
    iCodesIni broken2;
    const std::string bw = iCodesIniWrite(broken);
    iCodesIniParse(bw.data(), bw.size(), &broken2);
    CHECK(SameCodes(broken, broken2));
    CHECK(Has(bw, "04000000\n")); // a loose line in [Gecko] is kept

    // The limits.
    std::string many = "[ActionReplay]\n";
    for (S32 i = 0; i < ICODES_MAX_CODES + 1; i++)
    {
        char line[64];
        snprintf(line, sizeof(line), "$c%d\n04%06X 00000001\n", (int)i, (unsigned)i);
        many += line;
    }
    iCodesIni big;
    iCodesIniParse(many.data(), many.size(), &big);
    CHECK(big.overLimit && big.codes.size() == ICODES_MAX_CODES && !big.problems.empty());
    std::string longCode = "[Gecko]\n$long\n";
    for (S32 i = 0; i < ICODES_MAX_LINES + 1; i++)
    {
        longCode += "04000000 00000001\n";
    }
    iCodesIni big2;
    iCodesIniParse(longCode.data(), longCode.size(), &big2);
    CHECK(big2.overLimit && big2.codes.empty() && !big2.problems.empty());

    // Import from Dolphin: duplicates skipped, a taken name numbered, all off.
    iCodesIni mine;
    iCodesIniParse(kDolphin, sizeof(kDolphin) - 1, &mine);
    const char other[] = "[Gecko]\n$Plain\n04000000 00000002\n$Same lines\n04000000 00000001\n"
                         "[Gecko_Enabled]\n$Plain\n";
    iCodesIni from;
    iCodesIniParse(other, sizeof(other) - 1, &from);
    S32 refused = -1;
    CHECK(iCodesIniMerge(&mine, from, &refused) == 1 && refused == 0);
    CHECK(mine.codes.size() == 5 && mine.codes[4].name == "Plain (2)" && !mine.codes[4].enabled);
    CHECK(iCodesIniMerge(&big, from, &refused) == 0 && refused == 2);

    TestIniDolphin();
}

// --- the request file ---------------------------------------------------------------------

static void TestRequestText(const char* scratch)
{
    iGeckoLineReport reports[2];
    reports[0].line = 1;
    reports[0].status = IGECKO_LINE_NEEDS_PATCH;
    snprintf(reports[0].text, sizeof(reports[0].text), "PlayerBoundUpdate+0x18 (zEntPlayer.cpp:12173)");
    reports[1].line = 2;
    reports[1].status = IGECKO_LINE_UNKNOWN;
    snprintf(reports[1].text, sizeof(reports[1].text), "@14628+0x4 (.sdata2), an unnamed constant");
    iCodesRequest r;
    r.version = "0.9.9";
    r.build = "0123456789";
    r.platform = iCodesPlatformName();
    r.name = "Patrick Lasso Tongue Length Modifier";
    r.format = IGECKO_FORMAT_AR;
    r.text = "04141a7c c0228aa4\n044b2ee4 3f000000";
    r.reports = reports;
    r.reportCount = 2;
    r.note = "Longer please.";
    const std::string text = iCodesRequestText(r);
    CHECK(Has(text, "TSSM Dehydrated code request\nPort version: 0.9.9 (build 0123456789), platform: "));
    CHECK(Has(text, "Code name: Patrick Lasso Tongue Length Modifier\nFormat: Action Replay\n--- code ---\n"
                    "04141A7C C0228AA4\n044B2EE4 3F000000\n"));
    CHECK(Has(text, "1  needs a port patch: PlayerBoundUpdate+0x18 (zEntPlayer.cpp:12173)\n"));
    CHECK(Has(text, "--- known code ---\nMatches WA-07"));
    CHECK(Has(text, "--- note from the player ---\nLonger please.\n"));
    const std::string name = iCodesRequestFileName(r.text);
    CHECK(name.size() == strlen("code-request-12345678.txt") && name.compare(0, 13, "code-request-") == 0);
    CHECK(name == iCodesRequestFileName("04141A7C C0228AA4\n\n044B2EE4 3F000000 - same code"));
    CHECK(name != iCodesRequestFileName("04141A7C C0228AA5"));

    // Nothing personal: no folder, no user name, no settings.
    const char* user = getenv("USERNAME") != NULL ? getenv("USERNAME") : getenv("USER");
    CHECK(user == NULL || user[0] == '\0' || !Has(text, user));
    CHECK(!Has(text, scratch) && !Has(text, ":\\") && !Has(text, "config.ini") && !Has(text, "/home/") &&
          !Has(text, "Users"));
}

// --- the stand-in -----------------------------------------------------------------------------

static void TestStub()
{
#ifdef TSSM_TEST_ENGINE_STUB
    iGeckoLineReport reports[4];
    memset(reports, 0, sizeof(reports));
    const iGeckoCheckResult r = StubGeckoCheck("04000000 00000001\n\n04000004 00000002\n", IGECKO_FORMAT_AR,
                                               reports, 4);
    CHECK(r.status == IGECKO_CODE_DOES_NOT_RUN && r.lineCount == 2 && r.format == IGECKO_FORMAT_AR);
    CHECK(reports[0].line == 1 && reports[0].status == IGECKO_LINE_UNKNOWN &&
          strcmp(reports[0].text, "the code engine is not in this build yet") == 0 && reports[1].line == 0);
    StubGeckoSetActive(NULL, 0);
    StubGeckoGameTick(1.0f / 60.0f);
    StubGeckoMenuTick(1.0f / 60.0f);
    StubGeckoStartupPass();
    CHECK(StubGeckoCheck(NULL, IGECKO_FORMAT_UNKNOWN, NULL, 0).lineCount == 0);
#endif
}

// --- the running state ---------------------------------------------------------------------

static void Commit(const char* key, const char* value)
{
    iConfigSet(key, value);
}

static S32 FindMine(const char* name)
{
    for (S32 i = 0; i < iCodesMineCount(); i++)
    {
        if (iCodesMineAt(i)->code.name == name)
        {
            return i;
        }
    }
    return -1;
}

static bool ActiveHas(const char* name, const char* text)
{
    for (size_t i = 0; i < sActive.size(); i++)
    {
        if (sActive[i].name == name && (text == NULL || sActive[i].text == text))
        {
            return true;
        }
    }
    return false;
}

static void TestState(const char* scratch)
{
    char path[1024], codes[1024];
    snprintf(path, sizeof(path), "%s/config.ini", scratch);
    snprintf(codes, sizeof(codes), "%s/codes.ini", scratch);
    remove(path);
    remove(codes);
    static char env[1100];
    snprintf(env, sizeof(env), "TSSM_CONFIG=%s", path);
    putenv(env);
    // Request files go in the user folder: here, the scratch folder.
    static char env2[1100];
#ifdef _WIN32
    snprintf(env2, sizeof(env2), "APPDATA=%s", scratch);
#else
    snprintf(env2, sizeof(env2), "XDG_DATA_HOME=%s", scratch);
#endif
    putenv(env2);
    iConfigTestReset();
    iConfigLoad();
    iCodesTestReset();

    // [codes] in the table and a new file: off, codes.ini.
    const iConfigSetting* en = iConfigTableFind("codes.enabled");
    const iConfigSetting* file = iConfigTableFind("codes.file");
    CHECK(en != NULL && en->kind == ICONFIG_BOOL && strcmp(en->value, "off") == 0);
    CHECK(file != NULL && file->kind == ICONFIG_STRING && strcmp(file->value, "codes.ini") == 0);
    const std::string cfg = ReadText(path);
    CHECK(Has(cfg, "[codes]") && Has(cfg, "enabled = off") && Has(cfg, "file = codes.ini"));
    CHECK(!iCodesOn());

    // Off: a codes.ini with a code on is not read, nothing is handed to the engine.
    WriteText(codes, "[ActionReplay]\n$Normal pickups\n04393174 00000000\n04393178 00000000\n"
                     "04393180 00000000\n04393188 00000000\n04393190 00000000\n043931A4 00000000\n"
                     "043931A8 00000000\n[ActionReplay_Enabled]\n$Normal pickups\n[Other]\nkept = yes\n");
    sSetActiveCalls = 0;
    iCodesStartup();
    CHECK(sSetActiveCalls == 0 && sActive.empty()); // off: the engine is not even called
    CHECK(iCodesMineCount() == 0);
    iCodesAdd add;
    CHECK(!iCodesAddText("04000000 00000001", IGECKO_FORMAT_AR, "x", &add));

    // On: read, and the one code that is on is handed over.
    iCodesSetOn(true, Commit);
    CHECK(iCodesOn() && iCodesMineCount() == 1 && iCodesListTicked(iCodeListFind("WA-61")));
    CHECK(sActive.size() == 1 && ActiveHas("Normal pickups", NULL));
    CHECK(iConfigSave() && Has(ReadText(path), "enabled = on"));

    // Adding: one code (off until ticked), named.
    CHECK(iCodesAddText("04000010 00000001", IGECKO_FORMAT_UNKNOWN, "Mine", &add) == false); // which format?
    CHECK(iCodesAddText("04000010 00000001", IGECKO_FORMAT_AR, "Mine", &add) && add.added == 1);
    S32 mine = FindMine("Mine");
    CHECK(mine >= 0 && !iCodesMineAt(mine)->code.enabled && iCodesMineAt(mine)->match.entry == -1);
    iCodesSetEnabled(mine, true);
    CHECK(ActiveHas("Mine", "04000010 00000001"));
    // The same name again is numbered.
    CHECK(iCodesAddText("04000014 00000001", IGECKO_FORMAT_AR, "Mine", &add) && FindMine("Mine (2)") >= 0);
    // An INI block of two, formats from their sections.
    CHECK(iCodesAddText("[Gecko]\n$G one\nC2000000 00000001\n60000000 00000000\n[ActionReplay]\n$A one\n"
                        "0A3A9760 00000800\n",
                        IGECKO_FORMAT_UNKNOWN, NULL, &add) &&
          add.added == 2);
    CHECK(iCodesMineAt(FindMine("G one"))->code.format == IGECKO_FORMAT_GECKO &&
          iCodesMineAt(FindMine("A one"))->code.format == IGECKO_FORMAT_AR);
    // A setting row is that setting, not a code (nothing added).
    const S32 before = iCodesMineCount();
    CHECK(iCodesAddText("044b015c 00000014", IGECKO_FORMAT_UNKNOWN, NULL, &add) && add.settingRow &&
          add.added == 0 && strcmp(iCodeListAt(add.entry)->id, "WA-42") == 0 && iCodesMineCount() == before);
    // Encrypted, and empty.
    CHECK(!iCodesAddText("ABCD-EF12-34567", IGECKO_FORMAT_AR, NULL, &add) && Has(add.message, "encrypted"));
    CHECK(!iCodesAddText("hello", IGECKO_FORMAT_AR, NULL, &add));
    // Past the limit: refused whole.
    std::string tooMany = "[ActionReplay]\n";
    for (S32 i = 0; i < ICODES_MAX_CODES; i++)
    {
        char line[64];
        snprintf(line, sizeof(line), "$t%d\n04%06X 00000002\n", (int)i, (unsigned)i);
        tooMany += line;
    }
    CHECK(!iCodesAddText(tooMany.c_str(), IGECKO_FORMAT_UNKNOWN, NULL, &add) && iCodesMineCount() == before);

    // A value code of the player's own: X kept in the file, the value beside it, filled when run.
    CHECK(iCodesAddText("04000020 000000XX", IGECKO_FORMAT_AR, "My value", &add));
    S32 v = FindMine("My value");
    U32 max = 0;
    CHECK(v >= 0 && iCodesHasValueField(*iCodesMineAt(v), &max) && max == 255);
    iCodesSetEnabled(v, true);
    iCodesSetValue(v, 0x2A);
    CHECK(ActiveHas("My value", "04000020 0000002A"));

    // The list's engine rows: WA-53 into My codes, the list's version, value 3, on.
    const S32 wa53 = iCodeListFind("WA-53");
    CHECK(!iCodesListTicked(wa53));
    iCodesListSetTicked(wa53, true);
    CHECK(iCodesListTicked(wa53));
    const S32 copy = iCodesListCopy(wa53);
    CHECK(copy >= 0 && iCodesMineAt(copy)->code.hasValue && iCodesMineAt(copy)->code.value == 3 &&
          iCodesMineAt(copy)->match.listVersion);
    CHECK(ActiveHas(Row("WA-53")->name, iCodesFillValue(Row("WA-53")->run, 3).c_str()));
    iCodesListSetTicked(wa53, false);
    CHECK(!iCodesListTicked(wa53) && !ActiveHas(Row("WA-53")->name, NULL) && iCodesListCopy(wa53) == copy);

    // codes.ini: what was added is there, the unknown section kept.
    std::string written = ReadText(codes);
    CHECK(Has(written, "[Other]\nkept = yes\n"));
    CHECK(Has(written, "$Mine\n04000010 00000001\n") && Has(written, "$Mine (2)\n"));
    CHECK(Has(written, "$Level Chest Count Modifier\n0036DBF3 00000003\n"));
    CHECK(Has(written, "value 3 A $Level Chest Count Modifier") && Has(written, "value 42 A $My value"));
    CHECK(Has(written, "xline 1 A 0036DBF3 000000XX $Level Chest Count Modifier") &&
          Has(written, "$My value\n04000020 0000002A\n"));
    CHECK(Has(written, "[Gecko]\n$G one\nC2000000 00000001\n"));
    CHECK(Has(written, "[ActionReplay_Enabled]\n$Normal pickups\n$Mine\n$My value\n"));

    // Setting rows through config.ini.
    const iCodeListEntry* wa20 = Row("WA-20");
    CHECK(iCodesSettingTicked(wa20)); // extras.frame_lock is xbox by default
    iCodesSettingApply(wa20, false, -1, Commit);
    CHECK(strcmp(iConfigGetString("extras.frame_lock", ""), "gamecube") == 0 && !iCodesSettingTicked(wa20));
    iCodesSettingApply(wa20, true, -1, Commit);
    CHECK(strcmp(iConfigGetString("extras.frame_lock", ""), "xbox") == 0);
    const iCodeListEntry* ke14 = Row("KE-14");
    iConfigSet("gameplay.dash_button", "lb");
    CHECK(!iCodesSettingTicked(ke14));
    iCodesSettingApply(ke14, true, -1, Commit);
    CHECK(iConfigGetBool("gameplay.hold_dash", FALSE) &&
          strcmp(iConfigGetString("gameplay.dash_button", ""), "back") == 0 && iCodesSettingTicked(ke14));
    iCodesSettingApply(ke14, false, -1, Commit);
    CHECK(!iConfigGetBool("gameplay.hold_dash", TRUE) &&
          strcmp(iConfigGetString("gameplay.dash_button", ""), "lb") == 0); // the player's own is back
    const iCodeListEntry* wa42 = Row("WA-42");
    iCodesSettingApply(wa42, true, 20, Commit);
    CHECK(iConfigGetInt("cheats.nitro_limit", 0) == 20 && iCodesSettingTicked(wa42) &&
          iCodesSettingTicked(Row("KM-36")));
    iCodesSettingApply(wa42, true, 500, Commit);
    CHECK(iConfigGetInt("cheats.nitro_limit", 0) == 99);
    iCodesSettingApply(wa42, true, 0, Commit);
    CHECK(iConfigGetInt("cheats.nitro_limit", 0) == 1);
    iCodesSettingApply(wa42, false, -1, Commit);
    CHECK(iConfigGetInt("cheats.nitro_limit", 5) == 0 && !iCodesSettingTicked(wa42));
    const iCodeListEntry* wa67 = Row("WA-67");
    iCodesSettingApply(wa67, true, -1, Commit);
    CHECK(iConfigGetBool("game.skip_all_movies", FALSE) && iCodesSettingTicked(Row("KM-07")));
    iCodesSettingApply(wa67, false, -1, Commit);
    CHECK(!iConfigGetBool("game.skip_all_movies", TRUE));
    CHECK(!iCodesSettingExists(Row("WA-01")) && !iCodesSettingTicked(Row("WA-01")));
    // Unticking puts back the player's own earlier choice, after a restart too.
    const iCodeListEntry* wg10 = Row("WG-10");
    iConfigSet("game.patrick_flop_button", "r");
    iConfigSet("game.patrick_air_spin", "off");
    iCodesSettingApply(wg10, true, -1, Commit);
    CHECK(iCodesSettingTicked(wg10) && iCodesSettingTicked(Row("KM-06")));
    CHECK(Has(ReadText(codes), "earlier game.patrick_flop_button=r"));
    iCodesSetOn(false, Commit);
    iCodesSetOn(true, Commit);
    iCodesSettingApply(Row("KM-06"), false, -1, Commit);
    CHECK(strcmp(iConfigGetString("game.patrick_flop_button", ""), "r") == 0 &&
          !iConfigGetBool("game.patrick_air_spin", TRUE) && !Has(ReadText(codes), "earlier game.patrick"));
    // No earlier choice kept: the row's off value or the default, as before.
    iCodesSettingApply(wg10, true, -1, Commit);
    {
        iCodesIni raw;
        const std::string now = ReadText(codes);
        iCodesIniParse(now.data(), now.size(), &raw);
        raw.earlier.clear();
        WriteText(codes, iCodesIniWrite(raw));
        iCodesSetOn(false, Commit);
        iCodesSetOn(true, Commit);
    }
    iCodesSettingApply(wg10, false, -1, Commit);
    CHECK(strcmp(iConfigGetString("game.patrick_flop_button", ""), "attack") == 0);

    // A known code pasted with no name is named after its row, with the GameCube's buttons.
    CHECK(iCodesAddText(Row("WA-31")->pattern, IGECKO_FORMAT_UNKNOWN, NULL, &add) && add.added == 1);
    CHECK(FindMine("Ass Smash With X Button") >= 0);

    // A setting row's code in My codes (from Dolphin) never runs as a code.
    char msg[400];
    char dolphin[1024];
    snprintf(dolphin, sizeof(dolphin), "%s/GGVE78.ini", scratch);
    WriteText(dolphin, "[ActionReplay]\n$Disable Hans\n043953DC 00000000\n$Imported\n04000030 00000001\n"
                       "[ActionReplay_Enabled]\n$Disable Hans\n$Imported\n");
    CHECK(iCodesImport(dolphin, msg, sizeof(msg)) == 2 && Has(msg, "Added 2"));
    const S32 hans = FindMine("Disable Hans");
    CHECK(hans >= 0 && !iCodesMineAt(hans)->code.enabled && iCodesMineAt(hans)->match.exact);
    iCodesSetEnabled(hans, true);
    CHECK(!ActiveHas("Disable Hans", NULL));
    CHECK(iCodesImport(dolphin, msg, sizeof(msg)) == 0); // all there already
    CHECK(iCodesImport("no such file", msg, sizeof(msg)) == -1);

    // A code left at X with no value is never run.
    {
        iCodesIni raw;
        const std::string now = ReadText(codes);
        iCodesIniParse(now.data(), now.size(), &raw);
        iCodesIniCode c;
        c.name = "Unfilled";
        c.format = IGECKO_FORMAT_AR;
        c.lines.push_back("04000040 000000XX");
        c.enabled = true;
        c.hasValue = false;
        c.value = 0;
        raw.codes.push_back(c);
        WriteText(codes, iCodesIniWrite(raw));
        iCodesSetOn(false, Commit);
        iCodesSetOn(true, Commit);
        CHECK(FindMine("Unfilled") >= 0 && !ActiveHas("Unfilled", NULL) && ActiveHas("Mine", NULL));
    }

    // Mods: one with codes (on), one switched off, one pointing outside its folder.
    char modDir[1024];
    snprintf(modDir, sizeof(modDir), "%s/mods", scratch);
    MakeDir(modDir);
    const char* names[3] = { "withcodes", "offmod", "badpath" };
    for (S32 i = 0; i < 3; i++)
    {
        char dir[1100];
        snprintf(dir, sizeof(dir), "%s/%s", modDir, names[i]);
        MakeDir(dir);
        char f[1200];
        snprintf(f, sizeof(f), "%s/mod.ini", dir);
        WriteText(f, i == 2 ? "[mod]\nname = Bad\n[codes]\nfile = ../codes.ini\n" :
                              "[mod]\nname = A mod\n[codes]\nfile = codes.ini\n");
        snprintf(f, sizeof(f), "%s/codes.ini", dir);
        char body[256];
        snprintf(body, sizeof(body), "[ActionReplay]\n$Mod code %d\n04000050 00000001\n$Mod spare %d\n"
                                     "04000054 00000001\n$Mod value %d\n04000058 000000XX\n"
                                     "[ActionReplay_Enabled]\n$Mod code %d\n",
                 (int)i, (int)i, (int)i, (int)i);
        WriteText(f, body);
        iModInfo info;
        memset(&info, 0, sizeof(info));
        snprintf(info.folder, sizeof(info.folder), "%s", names[i]);
        snprintf(info.path, sizeof(info.path), "%s/", dir);
        snprintf(info.name, sizeof(info.name), "%s", names[i]);
        info.enabled = i != 1;
        sMods.push_back(info);
    }
    iCodesSetOn(false, Commit);
    iCodesSetOn(true, Commit);
    const S32 m0 = FindMine("Mod code 0");
    const S32 m1 = FindMine("Mod code 1");
    CHECK(m0 >= 0 && iCodesMineAt(m0)->mod == "withcodes" && iCodesMineAt(m0)->modOn &&
          iCodesMineAt(m0)->code.enabled);
    CHECK(m1 >= 0 && !iCodesMineAt(m1)->modOn);
    CHECK(ActiveHas("Mod code 0", NULL) && !ActiveHas("Mod code 1", NULL) && !ActiveHas("Mod spare 0", NULL));
    CHECK(FindMine("Mod code 2") < 0);
    bool badReported = false;
    for (size_t i = 0; i < iCodesProblems().size(); i++)
    {
        badReported = badReported || Has(iCodesProblems()[i], "inside the mod's folder");
    }
    CHECK(badReported);
    // The player turns a mod's code off: remembered, and not written as a code of theirs.
    iCodesSetEnabled(m0, false);
    CHECK(!ActiveHas("Mod code 0", NULL) && iCodesIsModChoice(m0));
    written = ReadText(codes);
    CHECK(Has(written, "mod off A \"withcodes\" $Mod code 0") && !Has(written, "$Mod code 0\n04"));
    iCodesSetOn(false, Commit);
    iCodesSetOn(true, Commit);
    CHECK(!iCodesMineAt(FindMine("Mod code 0"))->code.enabled);
    iCodesRemove(FindMine("Mod code 0")); // a mod's code cannot be removed
    CHECK(FindMine("Mod code 0") >= 0);
    // A mod code's value is kept as the player's choice, across a restart.
    const S32 mv = FindMine("Mod value 0");
    CHECK(mv >= 0 && iCodesHasValueField(*iCodesMineAt(mv), NULL));
    iCodesSetValue(mv, 7);
    iCodesSetEnabled(mv, true);
    CHECK(ActiveHas("Mod value 0", "04000058 00000007"));
    CHECK(Has(ReadText(codes), "modvalue 7 A \"withcodes\" $Mod value 0"));
    iCodesSetOn(false, Commit);
    iCodesSetOn(true, Commit);
    CHECK(iCodesMineAt(FindMine("Mod value 0"))->code.value == 7 &&
          iCodesMineAt(FindMine("Mod value 0"))->code.hasValue && ActiveHas("Mod value 0", "04000058 00000007"));

    // A co-op guest runs none of its codes, and they are back when the session ends.
    CHECK(!sActive.empty());
    iCheatsShared host;
    memset(&host, 0, sizeof(host));
    host.version = ICHEATS_SHARED_VERSION;
    iCheatsSharedSet(&host);
    CHECK(sActive.empty());
    iCodesSetEnabled(FindMine("Mine"), true);
    CHECK(sActive.empty());
    iCheatsSharedRelease();
    CHECK(ActiveHas("Mine", NULL) && ActiveHas("Mod value 0", NULL));

    // The request file, in the user folder's requests/.
    char shown[256], why[256];
    const S32 req = FindMine("A one");
    CHECK(iCodesSaveRequest(req, "please", shown, sizeof(shown), why, sizeof(why)));
    CHECK(Has(shown, "requests/code-request-") && !Has(shown, scratch));
    char reqPath[1200];
    snprintf(reqPath, sizeof(reqPath), "%s/tssm/%s", scratch,
             iCodesRequestFileName(iCodesRunText(*iCodesMineAt(req)).c_str()).insert(0, "requests/").c_str());
    const std::string body = ReadText(reqPath);
    CHECK(Has(body, "Code name: A one\nFormat: Action Replay\n--- code ---\n0A3A9760 00000800\n"));
    CHECK(Has(body, "Port version: 0.9.9 (build 0123456789)") && Has(body, "please"));
    CHECK(!Has(body, scratch) && !Has(body, "Mine") && !Has(body, "config"));

    // Removing a code of the player's own.
    iCodesRemove(FindMine("Mine (2)"));
    CHECK(FindMine("Mine (2)") < 0 && !Has(ReadText(codes), "$Mine (2)"));

    // The switch off: nothing runs, nothing is held.
    iCodesSetOn(false, Commit);
    CHECK(sActive.empty() && iCodesMineCount() == 0 && !iCodesOn());

    // A broken codes.ini never stops anything; one over a limit is not written back.
    WriteText(codes, std::string("\xff\xfe\n[Gecko]\n$a\n\x01\x02\n04000070 00000001\n"));
    iCodesSetOn(true, Commit);
    CHECK(FindMine("a") >= 0 && iCodesMineAt(FindMine("a"))->code.lines.size() == 2);
    std::string over = "[ActionReplay]\n";
    for (S32 i = 0; i < ICODES_MAX_CODES + 3; i++)
    {
        char line[64];
        snprintf(line, sizeof(line), "$o%d\n04%06X 00000001\n", (int)i, (unsigned)i);
        over += line;
    }
    WriteText(codes, over);
    iCodesSetOn(false, Commit);
    iCodesSetOn(true, Commit);
    CHECK(!iCodesWritable() && !iCodesProblems().empty());
    CHECK(!iCodesAddText("04000060 00000001", IGECKO_FORMAT_AR, "late", &add));
    iCodesSetEnabled(0, true);
    CHECK(ReadText(codes) == over); // untouched
    iCodesSetOn(false, Commit);
    sMods.clear();
}

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        printf("usage: tssm_codestest <scratch folder>\n");
        return 2;
    }
    MakeDir(argv[1]);

    TestList();
    TestRecognise();
    TestText();
    TestIni();
    TestRequestText(argv[1]);
    TestStub();
    TestState(argv[1]);

    if (sFailures != 0)
    {
        printf("tssm_codestest: %d of %d checks failed\n", sFailures, sChecks);
        return 1;
    }
    printf("tssm_codestest: all %d checks passed\n", sChecks);
    return 0;
}
