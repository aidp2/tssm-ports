#ifndef I3DSBANNER_H
#define I3DSBANNER_H

// The 3DS banner maker's console side (docs/3DS.md, "HOME Menu banner"; the plain C++ core is
// 3ds/banner/). Like the updater, two halves that i3DS.h's rule keeps apart:
//   i3DSBanner.cpp     game side (int enums): the settings file, the start-up run, the
//                      overlay's calls, what bmRun.cpp's MakerHost needs.
//   i3DSBannerSys.cpp  libctru side (short enums): the two text screens, the buttons, the
//                      software keyboard, AM's install of the new title.
// So this header has only the C library's types and no enum.
//
// Why a run of its own at start-up: the game holds its memory from xMemInit on, and the model
// steps of the banner (the car, its skin and 60 posed frames) hold about 26 MB at their peak.
// "Make my banner" in the overlay saves the settings, leaves a flag file and restarts the game;
// iSystemInit (before xMemInit and before any window) sees the flag, runs the maker on the
// console's own text screens, and restarts the console (the game, when it did not work). Only an
// installed .cia has a HOME Menu title to change.

#include <stddef.h>
#include <stdint.h>

// ---- libctru side (i3DSBannerSys.cpp) -----------------------------------------------------

// The two text screens (top: what is being done and a bar; bottom: the log). Opens gfx if the
// program has not; i3DSMakerClose gives back what Open took.
void i3DSMakerOpen(const char* heading);
void i3DSMakerClose(void);
// A line on the bottom screen.
void i3DSMakerLog(const char* line);
// The top screen's two status lines: `what` and a bar from done/total (total 0: no bar).
void i3DSMakerStatus(const char* what, uint64_t done, uint64_t total);
// A message on the top screen, below the status (cleared each time), wrapped.
void i3DSMakerMessage(const char* text);
// Waits for a button: returns 1 for A, 2 for B, 3 for START, or 0 when `timeoutMs` (0: never)
// passes first; 4 at once when the system is closing the program (the caller then exits).
int i3DSMakerWait(int timeoutMs);

// The system's software keyboard for a name, UTF-8 in and out (at most outSize-1 bytes).
// Nonzero when the player confirmed.
int i3DSMakerKeyboard(const char* initial, char* out, size_t outSize);

// The installer. Begin checks the SD card's room for `needBytes`, then every byte of the new
// .cia goes through Write in order (`off` is its place in the file); Finish commits it, Cancel
// leaves the installed title as it was. Nonzero when it worked; plain words in `why` if not.
int i3DSMakerAmBegin(uint64_t needBytes, char* why, size_t whySize);
int i3DSMakerAmWrite(const void* data, size_t n, uint64_t off);
// The last refused AM write (offset, size, result), or "".
const char* i3DSMakerAmLastError(void);
int i3DSMakerAmFinish(char* why, size_t whySize);
void i3DSMakerAmCancel(void);
// The installed title's version as AM has it; 0 when it could not be asked.
uint16_t i3DSMakerInstalledVersion(uint64_t titleId);

// After i3DSMakerClose: the game starts again when this program ends (the way the updater's
// restart does it).
int i3DSMakerRestartAfterQuit(void);
// Restarts the whole console (APT): 1 when the system is going down (quit now), 0 when it
// did not restart.
int i3DSMakerRebootSystem(void);
// The updater: installs the .cia at `path` as title version `version` (one above an installed
// version the banner maker counted up). 0 and a sentence in `why` on failure.
int i3DSBannerInstallCiaAs(const char* path, uint16_t version, char* why, size_t whySize);

// ---- game side (i3DSBanner.cpp) -------------------------------------------------------------

// Nonzero in the installed title (the .cia), where a HOME Menu banner can be made.
int i3DSBannerAvailable(void);

// The settings the overlay shows and changes (kept in sdmc:/3ds/tssm/banner-maker.ini).
struct i3DSBannerState
{
    int nameKind;       // 0 the build's name, 1 the full name, 2 nameText
    char nameText[160]; // UTF-8
    int iconSource;     // 0 automatic, 1 Xbox life ring, 2 GameCube save icon, 3 GameCube disc banner
    int sound;          // the banner's sound: 0 Patrick ("How much of a man..."), 1 SpongeBob ("We're meeen!")
    int made;           // the settings file exists: a banner was made
    char builtFor[32];  // the version it was made for
    int behind;         // made for another version, so the HOME Menu shows the standard look:
                        // 1 an older one (an update put it back), 2 a newer one
    int autoTried;      // behind, and the automatic run for this version was tried and did not finish
};
void i3DSBannerGetState(struct i3DSBannerState* st);
void i3DSBannerSetState(const struct i3DSBannerState* st);
// Whether the game's own .cia is already on the SD card for this installed version (looked at each
// time it is asked). A manual run can fetch it from the release, with progress on the maker's
// screens, and after an update the quiet download does. It is kept as 3ds/tssm/game.cia after
// signature, hash, title and version checks.
int i3DSBannerSourceReady(void);
// The file the game keeps for this (3ds/tssm/game.cia): nonzero when it is there. Delete removes
// only that file (never a .cia the player put elsewhere); a manual run can fetch it again.
int i3DSBannerKeptFile(void);
int i3DSBannerDeleteKept(void);
// Leaves the flag file for the next start: mode 0 make, 1 put back the standard look. Writes the
// settings first. Nonzero when it is set (the caller then closes the game and restarts it).
int i3DSBannerRequestRun(int mode);

// From iSystemInit, before the game's memory and any window. Runs the maker on request, or after
// an update when the matching .cia is already on the SD card (a 3-second notice first, B: later).
// A run that got past checking the .cia ends in a restart (the console's, when it worked; the
// game's, when not); an early stop or B comes back here and the game starts. With a made banner
// from an older version and no .cia, it leaves the .cia to the quiet download below.
void i3DSBannerStartup(void);

// Each frame of the game's (the overlay's BannerFrame), with the overlay open or not: the quiet
// download. Once the game's frames have come steadily for a while (after the updater's own
// start-up check), this version's .cia is fetched in the background on the updater's
// lowest-priority worker, checked as an update is (the signed SHA256SUMS, the file's SHA-256) and
// then for this title and version, and kept as 3ds/tssm/game.cia; the next start makes the banner
// again from it. Opening the overlay or a sleep stops it and it starts over later (3 times at
// most); a failure waits for the next start. Nothing is held: HOME and sleep work as always.
void i3DSBannerQuietFrame(int overlayOpen);
// 0 not wanted this start, 1 waiting for the game to run, 2 downloading, 3 the file is there,
// 4 it failed this start.
int i3DSBannerQuietState(void);

// The updater's: nonzero when the installed title's icon and banner are the ones the maker
// recorded (settings file there, hashes equal to the SHA-256 hex of the installed ones).
int i3DSBannerArtIsMakers(const char* iconHex, const char* bannerHex);
// After the updater installed `ciaPath` (the new version's public .cia): keeps it as the game's
// .cia for the maker, when the maker is in use. Nothing otherwise.
void i3DSBannerKeepUpdate(const char* ciaPath);

#endif
