#ifndef ICODES_H
#define ICODES_H

#include <types.h>

#include <stddef.h>

#include <string>
#include <vector>

#include "iGecko.h"

// PC-only: the Codes tab's data, with no game, GUI or file system in it (so
// tests/codestest.cpp links it alone): the 158-row list of known codes, the
// known-code recogniser, codes.ini in Dolphin's game-INI format, value
// placeholders and the request file's text. docs/CODES.md is the player's side;
// plans: gecko-engine-design.md section 5.
//
// iCodesState.h is the running state on top of this (the master switch, the
// player's codes, the engine fed through iGecko.h); gui/iGuiCodes.cpp draws it.

// --- the list ---------------------------------------------------------------------------

// Where a row's port version lives (docs/CODES.md, "The list"). One per id.
enum iCodeRoute
{
    ICODE_ROUTE_SETTING,         // a setting or game cheat the port has: the tick is that
    ICODE_ROUTE_PLANNED_SETTING, // a hand-made 0.9.9 setting: the tick is that, once it exists
    ICODE_ROUTE_ENGINE,          // a built-in code the engine runs as published
    ICODE_ROUTE_ENGINE_PLUS,     // the same, in the list's own corrected version
    ICODE_ROUTE_PLANNED,         // later work: no tick
    ICODE_ROUTE_NOT_NEEDED,      // no tick, says why
    ICODE_ROUTE_COOP,            // the kit's two-player patches: no tick
    ICODE_ROUTE_COUNT
};

enum iCodeSource
{
    ICODE_SOURCE_WIKI_AR,
    ICODE_SOURCE_WIKI_GECKO,
    ICODE_SOURCE_KIT,
};

enum iCodeRelease
{
    ICODE_RELEASE_099,
    ICODE_RELEASE_100,
    ICODE_RELEASE_LATER,
    ICODE_RELEASE_NONE,
};

// One row (tools/gecko/list.py writes them into gecko/list.inc). Text may name
// buttons as {a}, {lt} ... (iCheatsButtonText); "" where a field does not apply.
struct iCodeListEntry
{
    const char* id; // "WA-01"
    const char* name; // the wiki's or the kit's name
    const char* shortLabel; // at most 18 characters, for the 3DS, Switch and Android
    const char* description;
    iCodeSource source;
    iCodeRoute route;
    iCodeRelease release;
    const char* place; // where its setting is in the overlay: "Cheats > Movement"
    const char* set; // "key=value" lines: what the tick turns on
    const char* off; // "key=value" lines: what unticking puts back besides the defaults
    const char* game; // "code:<id>" / "extra:<word>" lines: the game's own cheats
    const char* valueSet; // a number setting a pasted code's value goes into
    iGeckoFormat format;
    const char* pattern; // the code as published; X = a digit the player chooses
    const char* run; // engine rows: what the list runs (NULL otherwise)
    S32 valueDefault, valueMin, valueMax; // engine rows with a value field
    const char* valueLabel; // "" = no value field
    bool changesSave;
    const char* why; // planned / not-needed / co-op rows: the reason, "" for the default
    const char* twins; // ids of byte-identical or same-feature codes, ';'-separated
};

S32 iCodeListCount();
const iCodeListEntry* iCodeListAt(S32 index);
S32 iCodeListFind(const char* id);

// "Port settings", "Built-in codes" ... the group headers, in the tab's words.
const char* iCodeRouteTitle(iCodeRoute route);
// "the Heavy Iron Modding wiki (Action Replay)", "Proboscis-2's Better Movie Engine kit".
const char* iCodeSourceCredit(iCodeSource source);
// "coming in 1.0.0", "later", "" (0.9.9), "none".
const char* iCodeReleaseText(iCodeRelease release);

// The n-th "key=value" line of a set/off/game field into key and value; false past the end.
bool iCodeNthPair(const char* field, S32 n, char* key, size_t keySize, char* value,
                  size_t valueSize);

// --- code text --------------------------------------------------------------------------

// The code lines of `text`, normalised "AAAAAAAA BBBBBBBB" (upper case, X kept),
// one per line. Ignored: blank lines, `$name`, `*note` and `[section]` lines,
// anything after the two words of a line (" - Fogger v1"). Other lines are kept
// as they were (trimmed), and *bad counts them: the engine reports them.
// *encrypted: a line looks like an encrypted Action Replay code (XXXX-XXXX-XXXXX).
std::vector<std::string> iCodesLines(const char* text, S32* bad, bool* encrypted);
std::string iCodesJoin(const std::vector<std::string>& lines);

// The runs of X digits in a code (value placeholders): their count and the
// width of the first. A run is a value: every run gets the same value.
S32 iCodesValueRuns(const char* text, S32* width);
// `text` with every run of X replaced by `value` in hex, as wide as the run
// (the low digits when the value is wider).
std::string iCodesFillValue(const char* text, U32 value);

// A guess at the format from line types valid in one format only (design 1.1):
// Gecko C0/C2/C6/E0/E2/F0/F2/F4/F6/46/4E, Action Replay's zero codes
// (00000000 40000000) and lead bytes 0A, 52, 89 and the like. UNKNOWN when
// both still fit (all-04 codes mean the same in both).
iGeckoFormat iCodesGuessFormat(const char* text);
const char* iCodesFormatName(iGeckoFormat format); // "Gecko", "Action Replay"

// --- the known-code recogniser (design 1.5) ----------------------------------------------

struct iCodeMatch
{
    S32 entry; // the list row, or -1
    bool exact; // every line matches (X digits match any digit)
    bool listVersion; // matched the list's own corrected version
    S32 matchingLines; // of the pasted code's lines
    S32 lines;
    std::vector<S32> differing; // 1-based pasted lines that do not match (partial)
    // The digits in the row's X places, one value per run of X, when exact. A
    // pasted code may keep its X (unfilled): then valueUnfilled.
    std::vector<U32> values;
    bool valueUnfilled;
};

// The list row `text` is, or the closest one when at least half its lines match
// one (partial). False and entry -1 when nothing does.
bool iCodesRecognise(const char* text, iCodeMatch* out);

// --- codes.ini: Dolphin's game-INI format ------------------------------------------------

// The limits (design 5.3): a file or a paste past them is refused, not cut.
#ifdef __3DS__
#define ICODES_MAX_CODES 64
#define ICODES_MAX_LINES 1024
#else
#define ICODES_MAX_CODES 512
#define ICODES_MAX_LINES 8192
#endif

struct iCodesIniCode
{
    std::string name; // after the '$', as written: a Gecko name may end in " [author]"
    iGeckoFormat format;
    std::vector<std::string> notes; // '*' lines, without the '*'
    std::vector<std::string> lines; // the code's lines, as written (trimmed)
    bool enabled;
    // The port's own [TSSM_Codes] section: the value of an X code (hasValue).
    bool hasValue;
    U32 value;
};

// A player's choice about a mod's code: on or off, and its value, kept until they
// change it again.
struct iCodesModChoice
{
    std::string mod; // the mod's folder
    iGeckoFormat format;
    std::string name;
    bool hasOn; // the player switched it
    bool on;
    bool hasValue; // the player chose its value (a code with X digits)
    U32 value;
};

struct iCodesIni
{
    std::vector<iCodesIniCode> codes;
    std::vector<iCodesModChoice> modChoices;
    // Everything else, kept as it was: each section's header and lines in file
    // order. A known section keeps its own place here with its body regenerated
    // (the loose lines before its first code stay at its top).
    struct Section
    {
        std::string header; // "[Gecko]"; "" for the lines before the first header
        std::vector<std::string> lines; // unknown sections: every line; known: loose lines
        S32 known; // -1 unknown, else which (Gecko, Gecko_Enabled, ActionReplay, ...)
    };
    std::vector<Section> sections;
    // Dolphin's ticks for codes this file does not have (codes from Dolphin's own list
    // of the game's codes), kept as they were. [0] Gecko, [1] Action Replay. When the
    // file is written, a name that is now one of its codes' is left out: that code's
    // own tick decides.
    std::vector<std::string> otherTicks[2];
    // The names in Dolphin's [Gecko_Disabled] and [ActionReplay_Disabled]: Dolphin reads
    // a code named there as off, whatever _Enabled says, and so does the port. Written
    // back as they were, except for codes that are on now.
    std::vector<std::string> offNames[2];
    // "key=value": what a setting was before a list tick changed it, so unticking puts
    // the player's own choice back ([TSSM_Codes] "earlier" lines).
    std::vector<std::string> earlier;
    // What was wrong, in plain words (a line per problem), and whether the file
    // was over a limit: then it is not written back, so nothing in it is lost.
    std::vector<std::string> problems;
    bool overLimit;
};

// Never fails: a broken file gives what could be read and its problems.
void iCodesIniParse(const char* text, size_t len, iCodesIni* out);
std::string iCodesIniWrite(const iCodesIni& ini);

// The name Dolphin matches [Gecko_Enabled] lines on: a Gecko name up to its first
// '[' (Dolphin reads the rest as the author), trimmed; an Action Replay name as it is.
std::string iCodesEnabledName(const iCodesIniCode& code);

// codes.ini keeps a code with X digits (a value the player chooses) in Dolphin's
// sections with the X filled in (its value, or 0 when it has none), so Dolphin can
// read the file, and the X version in [TSSM_Codes] ("xline" lines) for the port; it
// is ticked in _Enabled only when it has a value. A filled line changed outside the
// port stays as it was changed.

// `text` with its {row} buttons as the GameCube's own names ({a} A, {lt} L, {back} Z
// ...): for names kept in codes.ini and request files, which do not follow the
// player's glyphs.
std::string iCodesPlainText(const char* text);

// Merges another game INI's codes into `into`, all off (Import from Dolphin).
// A code already there (same format and lines) is skipped; a new one with a
// name already taken gets " (2)" and so on. Returns how many were added; *refused
// how many would have gone past the limits.
S32 iCodesIniMerge(iCodesIni* into, const iCodesIni& from, S32* refused);

// --- the request file (design 5.4) ---------------------------------------------------------

// What goes into a request file. Never: paths, user names, config.ini, saves,
// the player's other codes.
struct iCodesRequest
{
    const char* version; // "0.9.9"
    const char* build; // the commit, "3f2a9c01de"
    const char* platform; // "Windows x64"
    const char* name;
    iGeckoFormat format;
    const char* text; // the code, as the player has it (X digits filled)
    const iGeckoLineReport* reports;
    S32 reportCount;
    const char* note; // the player's own words, or "" / NULL
};

// "code-request-<8 hex>.txt", from the code's text.
std::string iCodesRequestFileName(const char* text);
std::string iCodesRequestText(const iCodesRequest& request);
// "Windows x64" and so on, for this build.
const char* iCodesPlatformName();

// Where players send a request file (the owner, 2026-12-04: a GitHub issue).
#define ICODES_ISSUES_ADDRESS "https://github.com/aidp2/tssm-decomp-fork/issues"

#endif
