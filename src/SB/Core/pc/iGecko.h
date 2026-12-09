#ifndef IGECKO_H
#define IGECKO_H

#include <types.h>

// PC-only: the Gecko / Action Replay engine for DATA codes (design:
// plans/reports/gecko-engine-design.md). It never writes raw memory: each
// retail address is translated to a named port object and field, or the line
// is refused with a reason. The GameCube build has none of this.
//
// This header is the contract between the engine (iGecko*.cpp) and the
// Codes tab (gui/iGuiCodes.cpp, iCodes*.cpp: the list, "My codes",
// codes.ini, request files). Keep it stable; add new calls rather than
// changing these.
//
// The Codes tab handles: the master switch (config [codes] enabled), the
// 158-row list and its known-code recogniser, codes.ini (Dolphin game-INI
// format), value placeholders (XX digits are replaced by the player's value
// before the text reaches the engine), and the request file. The engine
// handles: format detection, parsing, translation, the per-line report, the
// 60 Hz tick, tables restored when a code is turned off, save-field flags.

enum iGeckoFormat
{
    IGECKO_FORMAT_UNKNOWN = 0, // iGeckoCheck: detect it (design 1.1)
    IGECKO_FORMAT_GECKO,
    IGECKO_FORMAT_AR, // decrypted Action Replay only
};

enum iGeckoLineStatus
{
    IGECKO_LINE_RUNS,             // text names the port field
    IGECKO_LINE_RUNS_SIDE_EFFECT, // text names every other field it changes
    IGECKO_LINE_NEEDS_PATCH,      // .text or unmapped: text names function+offset, source line
    IGECKO_LINE_NOT_NEEDED,       // Dolphin-only fix
    IGECKO_LINE_UNKNOWN,          // cannot be mapped: text is the reason (design 2.8)
    IGECKO_LINE_SYNTAX,           // not a valid code line / unsupported code type
};

enum iGeckoCodeStatus
{
    IGECKO_CODE_RUNS,
    IGECKO_CODE_RUNS_AFTER_RESTART, // start-up-only data
    IGECKO_CODE_PARTLY,             // some lines run; the code does not run (design 8.2)
    IGECKO_CODE_DOES_NOT_RUN,
};

struct iGeckoLineReport
{
    S32 line; // 1-based line within the code text
    iGeckoLineStatus status;
    char text[192]; // plain words, no trailing newline
};

struct iGeckoCheckResult
{
    iGeckoCodeStatus status;
    iGeckoFormat format; // as given, or detected
    bool changesSave;    // a written field is saved by the game
    bool appliesNextLoad; // a written field is read once per level load
    S32 lineCount;       // lines in the code; reports past maxReports are dropped
};

// Check one code without running it. text: the code's lines, one
// "XXXXXXXX YYYYYYYY" pair per line, '\n'-separated, placeholders already
// replaced. Safe to call from the GUI at any time, before the game too.
iGeckoCheckResult iGeckoCheck(const char* text, iGeckoFormat format, iGeckoLineReport* reports,
                              S32 maxReports);

struct iGeckoActiveCode
{
    const char* name;
    const char* text; // as for iGeckoCheck
    iGeckoFormat format;
};

// Replace the set of codes that run (the engine copies what it needs).
// n == 0 turns everything off and restores changed tables (design 4.4).
// Codes whose check is not RUNS / RUNS_AFTER_RESTART are ignored.
void iGeckoSetActive(const iGeckoActiveCode* codes, S32 n);

// Engine-side hooks (called from zGameLoop's PLATFORM_PC block, the menu loop
// and start-up; the Codes tab never calls them).
void iGeckoGameTick(F32 dt);
void iGeckoMenuTick(F32 dt);
void iGeckoStartupPass();

#endif
