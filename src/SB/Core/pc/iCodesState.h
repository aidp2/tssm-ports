#ifndef ICODESSTATE_H
#define ICODESSTATE_H

#include <types.h>

#include <stddef.h>

#include <string>
#include <vector>

#include "iCodes.h"
#include "iGecko.h"

// PC-only: the Codes tab's running state (docs/CODES.md): the master switch
// ([codes] enabled), the player's codes ("My codes", from codes.ini), the
// codes mods bring, and the engine fed with the codes that are on
// (iGeckoSetActive). gui/iGuiCodes.cpp draws it; iCodes.h is the data under it.
//
// With the master switch off nothing is read, nothing runs and the engine is
// handed no codes: the game is exactly as without this. A codes.ini that cannot
// be read, or reads badly, never stops the game: what could be read is used and
// the problems are listed in the tab and the log.

// One code in "My codes".
struct iCodesMine
{
    iCodesIniCode code; // name, format, notes, lines (X digits kept), tick, value
    std::string mod; // "" the player's own; else the folder of the mod it came with
    std::string modName;
    bool modOn; // that mod is switched on (always true for the player's own)
    iCodeMatch match; // the list row it is, if any
    iGeckoCheckResult check; // the engine's verdict, X digits filled
    std::vector<iGeckoLineReport> reports;
};

// At start-up, once the mods are known (iSystemInit): reads codes.ini when the
// master switch is on and hands the engine what is on; with it off the engine is not
// called. A co-op guest hands the engine nothing while joined (iCheatsFollowing), and
// its codes again when the session ends.
void iCodesStartup();

// The master switch, [codes] enabled. Turning it on reads the files; off forgets
// them and stops every code. Saves config.ini through `commit` when given (the
// overlay's iGui::Commit), else iConfigSet.
bool iCodesOn();
void iCodesSetOn(bool on, void (*commit)(const char* key, const char* value));

// codes.ini's full path ([codes] file, beside config.ini unless absolute).
const char* iCodesFilePath();

S32 iCodesMineCount();
const iCodesMine* iCodesMineAt(S32 index);
// What was wrong with codes.ini or a mod's codes, one sentence each.
const std::vector<std::string>& iCodesProblems();
// Whether codes.ini can be written (false when it was over a limit, so nothing in
// it is lost).
bool iCodesWritable();

// --- changes (each one saves codes.ini and hands the engine the new set) ----------------

struct iCodesAdd
{
    S32 added; // codes added to My codes
    S32 first; // the index of the first, or -1
    S32 entry; // a list row the text is (setting rows: added = 0)
    bool settingRow; // it is a port setting: turn that on instead (design 8.1)
    char message[320]; // one sentence for the tab
};

// Adds pasted text: one code, or a Dolphin INI block ([Gecko] / [ActionReplay]
// with $names). `format` is the player's choice, or UNKNOWN to detect it (an
// INI block's section decides). `name` for a single code without a $name.
// Refused past the limits, or when the format cannot be told (message says so).
bool iCodesAddText(const char* text, iGeckoFormat format, const char* name, iCodesAdd* out);

void iCodesSetEnabled(S32 index, bool on);
void iCodesSetValue(S32 index, U32 value);
void iCodesRemove(S32 index); // the player's own only
// A mod's code switched by the player: remembered in codes.ini ([TSSM_Codes]).
bool iCodesIsModChoice(S32 index);

// Import from Dolphin: a GGVE78.ini's codes, merged in, all off. Returns how many
// were added, -1 when the file could not be read; `message` says what happened.
S32 iCodesImport(const char* path, char* message, size_t size);

// The text a code runs as: its lines with the X digits filled with its value.
std::string iCodesRunText(const iCodesMine& code);
// A code whose X digits have a value field, and that field's widest value.
bool iCodesHasValueField(const iCodesMine& code, U32* max);

// --- the list's ticks ------------------------------------------------------------------------

// Engine rows: ticked when My codes has the player's own copy of the row, on.
bool iCodesListTicked(S32 entry);
// Engine rows: adds the row's code to My codes (its own corrected version, the
// value at its default) and turns it on, or turns the copy there on or off.
void iCodesListSetTicked(S32 entry, bool on);
// The My codes index of the row's copy, or -1.
S32 iCodesListCopy(S32 entry);

// Setting rows: whether every setting the row turns on is on now.
bool iCodesSettingTicked(const iCodeListEntry* e);
// Whether the row has settings to tick in this build (set lines).
bool iCodesSettingExists(const iCodeListEntry* e);
// Turns the row's settings on (with a pasted value for its number setting when
// value >= 0) or puts them back, through `commit` (iGui::Commit in the overlay).
// Unticking puts back what the player had before the tick (kept in codes.ini), else
// the row's "off" value, else the setting's default.
void iCodesSettingApply(const iCodeListEntry* e, bool on, S32 value,
                        void (*commit)(const char* key, const char* value));

// --- the request file -------------------------------------------------------------------------

// Writes requests/code-request-<hash>.txt in the user's folder for My codes'
// `index` (design 5.4). `shown` gets the place in words ("requests/... in your user
// folder"), never a full path; `why` a sentence on failure.
bool iCodesSaveRequest(S32 index, const char* note, char* shown, size_t shownSize, char* why,
                       size_t whySize);
// The folder request files go in (full path), for the tab's "open the folder".
bool iCodesRequestFolder(char* out, size_t size);

// Tests: forget everything, as at start-up.
void iCodesTestReset();

#endif
