#ifndef IHOST_H
#define IHOST_H

#include <types.h>

#include <stddef.h>
#include <stdio.h>

// PC-only. There is no GameCube counterpart to this file, for the same reason
// there is none for iPadHost.h: the console has exactly one implementation of
// each of these and calls it directly, while a host has several and none of
// them is guaranteed to exist.
//
// This is the seam between the platform layer and the operating system. The
// i* files above it -- iTime, iMemMgr, iFile, iSystem, isavegame -- hold the
// mapping onto the game's semantics, which is the part worth reading and the
// part that is the same everywhere. Everything below it is one OS's spelling.
//
// The layer was originally written against POSIX directly, with sys/mman.h,
// CLOCK_MONOTONIC, localtime_r and opendir at 26 call sites across five files.
// That is what this replaces. The rule that keeps it from growing back: an
// #ifdef for the host OS belongs in an iHost*.cpp, never above this line.

// ---------------------------------------------------------------------------
// Time

// A monotonic clock: unaffected by NTP, DST, or the user editing the wall
// clock. Retail reads the GameCube timebase, which no user action can move,
// and a wall-clock jump would otherwise surface as one enormous frame delta.
// The epoch is arbitrary and means nothing except relative to itself.
U64 iHostMonotonicNs();

// Sleeps until iHostMonotonicNs() reaches targetNs. Returns immediately if
// that moment has passed. Absolute rather than a duration so that pacing
// cannot drift by the cost of computing the interval.
void iHostSleepUntilNs(U64 targetNs);

// Fields carry the same meaning as struct tm, deliberately: mon is 0-11 and
// year counts from 1900, so the call sites read the same as they did against
// localtime_r and the retail-behaviour comments around them still apply.
struct iHostCalendar
{
    S32 sec;
    S32 min;
    S32 hour;
    S32 mday;
    S32 mon;
    S32 year;
    S32 wday;
};

// Local civil time for a Unix timestamp. Thread-safe: the host-specific
// reentrant call, because localtime() returns a shared buffer.
void iHostLocalTimeOf(S64 unixSeconds, iHostCalendar* out);

// Local civil time, now.
void iHostLocalTime(iHostCalendar* out);

// ---------------------------------------------------------------------------
// Virtual memory

// Reserves `size` bytes of read/write memory, preferring an address that fits
// in 32 bits. gMemInfo.DRAM.addr is a U32 and xMemInitHeap does pointer
// arithmetic on it as an integer, so every address the game allocator hands
// out has to survive the round trip back to a pointer. malloc on a 64-bit host
// does not guarantee that; this does its best to, and iMemInit refuses to
// start above 4 GB rather than truncate silently.
//
// Returns NULL on failure. Pair with iHostRelease, passing the same size.
void* iHostReserveLow(U32 size);
void iHostRelease(void* p, U32 size);

// The C heap: the bytes malloc has handed out and not had back (`inUse`), and
// what it holds from the system (`obtained`). False, both 0, where the host
// does not say. For TSSM_TEST_CHAIN's figures (iTestEvents.h). It walks the
// heap on some hosts: the chain reads it only every 30th frame while a level
// is timed (iTestEvents.cpp, ChainFrame).
bool iHostHeapStats(U64* inUse, U64* obtained);

// ---------------------------------------------------------------------------
// Filesystem
//
// Paths are '/'-separated everywhere above this seam, including on Windows,
// because that is what the game's own asset names use. A backend that needs a
// different separator converts on the way through.

bool iHostPathExists(const char* path);

struct iHostFileInfo
{
    bool is_dir;
    bool is_file;
    U64 size;

    // Last modification, as a Unix timestamp, for iHostLocalTimeOf.
    S64 mtime;
};

bool iHostStat(const char* path, iHostFileInfo* out);

// Creates one directory. Succeeds if it already exists, so a caller walking a
// path does not have to distinguish the two.
bool iHostMakeDir(const char* path);

bool iHostRemoveFile(const char* path);

// Opens `path` for writing and FAILS if anything is already there, rather than
// truncating it. NULL if the file exists or could not be made.
//
// fopen's "wx" mode is the same thing and is not usable here: it is C11, and
// the msvcrt.dll that a MinGW build links has no such mode -- fopen returns
// NULL for every path, so the port silently could not write its first
// config.ini. Creating the file is the exclusivity test, so a caller cannot
// substitute a check that it exists first: two launches at once would both
// pass that and the second would erase the first's file.
FILE* iHostCreateNewFile(const char* path);

// Removes an empty directory.
bool iHostRemoveDir(const char* path);

// Renames `from` over `to`, replacing `to` if it exists. NOT plain rename():
// POSIX rename() replaces silently, but the Windows CRT's fails outright when
// the destination exists, which would break every save after the first --
// isavegame writes to a temporary and renames it over the real file precisely
// so that a crash mid-write cannot destroy the previous save. A destination
// another program holds open for a moment (a virus scan, the indexer, a sync
// client) is waited for, up to about two seconds, before this gives up.
bool iHostRenameReplace(const char* from, const char* to);

// Pushes what has been written to `f` out of the operating system's cache and
// onto the disk (FlushFileBuffers, fsync). fflush only hands the bytes to the
// OS: a file renamed into place after nothing but fflush can come back after a
// power cut or a system crash at its new name with nothing in it. FALSE if the
// host would not say it was done.
bool iHostFlushFile(FILE* f);

// The same for a directory's entries, so that a rename into it survives a
// system crash. Windows makes a rename durable itself (iHostRenameReplace
// writes through) and this does nothing there.
bool iHostFlushDir(const char* path);

// Bytes available to this user on the volume holding `path`. False if the host
// cannot say.
bool iHostFreeBytes(const char* path, U64* out);

// Sets a file's modification time, as a Unix timestamp. A save imported from a
// memory card keeps the date the console saved it on (iSaveStore.cpp).
bool iHostSetFileTime(const char* path, S64 unixSeconds);

// Directory iteration. iHostDirNext returns NULL at the end; the string it
// returns is valid until the next call on the same handle. "." and ".." are
// not reported -- no caller wants them, and every caller would have to filter.
struct iHostDir;

iHostDir* iHostDirOpen(const char* path);
const char* iHostDirNext(iHostDir* d);
void iHostDirClose(iHostDir* d);

// The platform's per-user data directory, with no game-specific suffix --
// $XDG_DATA_HOME or ~/.local/share on Linux, ~/Library/Application Support on
// macOS, %APPDATA% on Windows. Where the saves go *within* that is the game's
// policy and lives in isavegame.cpp.
// False if the host has no such concept, in which case the caller falls back
// to a relative path.
bool iHostUserDataDir(char* out, size_t outsize);

// The game's own folder inside iHostUserDataDir. On macOS an application's
// folder in Application Support carries the application's name; elsewhere it
// is "tssm". Saves, mods, logs (and on macOS config.ini) go under it.
#ifdef __APPLE__
#define TSSM_USER_DATA_NAME "TSSM Dehydrated"
#else
#define TSSM_USER_DATA_NAME "tssm"
#endif

// The system's scratch directory -- $TMPDIR or /tmp on POSIX, GetTempPath on
// Windows. No trailing separator. Used by the selftest; nothing in the game
// depends on it.
bool iHostTempDir(char* out, size_t outsize);

// The directory the running executable is in, with no trailing separator.
//
// NOT the working directory, and the difference is the point: the port is run
// as `build-pc/tssm.exe` from wherever, so the two are usually not the same
// place, and a file that ships beside the binary can only be found by asking.
// config.ini is the caller. False if the host cannot say, in which case the
// caller falls back to a relative path.
bool iHostExeDir(char* out, size_t outsize);

// Sets an environment variable for this process, overwriting any existing
// value; a NULL value removes it. POSIX spells these setenv/unsetenv and
// Windows spells both _putenv_s.
bool iHostSetEnv(const char* name, const char* value);

// Sets an environment variable that a process started by iHostRunDetached
// inherits.
//
// Not iHostSetEnv. Windows keeps two environments -- the CRT's, which
// _putenv_s behind iHostSetEnv writes, and the Win32 block, which is the one a
// child is given -- and writing the wrong one is silent. POSIX has only the
// one and both calls do the same thing there.
bool iHostSetChildEnv(const char* name, const char* value);

// Start `exe` with `workingDir` as its working directory and return without
// waiting for it. The child outlives this process.
//
// False means the child could not be started AT ALL. A child that starts and
// then fails to run is not reported, because nothing here waits around to hear
// about it -- the caller checks that `exe` exists first and that is the whole
// of the check.
bool iHostRunDetached(const char* exe, const char* workingDir);

// ---------------------------------------------------------------------------
// A child process with a pipe to it (local co-op's Player 2, iCoopLocal.cpp)
//
// Windows only: elsewhere iHostChildCreate returns NULL and the rest do
// nothing (iHostChildNull.cpp). The pipe runs one way, this process to the
// child, and is the only handle the child inherits; when this process ends,
// however it ends, the child reads the end of it. The child is also in a job
// that ends it with this process, so even a hung child cannot stay behind.

struct iHostChild;

// Makes the pipe. NULL when the host cannot start a child.
iHostChild* iHostChildCreate();

// The pipe's end the child reads, as decimal text for the child's environment.
const char* iHostChildPipeValue(const iHostChild* c);

// Writes `n` bytes into the pipe, before or after the start. It waits while
// the pipe (4 KB) is full: fine for a few short lines, not for a steady
// stream to a child that may hang. FALSE: the child is gone.
bool iHostChildSend(iHostChild* c, const char* data, size_t n);

// Starts `exe` with `envBlock` (NAME=VALUE entries, sorted, NUL after each and
// one more at the end) as its whole environment, in this process's working
// directory, with no console and no standard handles of this process's.
bool iHostChildStart(iHostChild* c, const char* exe, const char* envBlock);

U32 iHostChildId(const iHostChild* c);

// 1 running, 0 ended (`exitCode` set), -1 cannot say. Does not wait.
S32 iHostChildState(iHostChild* c, U32* exitCode);

// Waits up to `waitMs` for the child to end. TRUE: it has.
bool iHostChildWait(iHostChild* c, U32 waitMs);

// Closes this end of the pipe: the child reads its end.
void iHostChildClosePipe(iHostChild* c);

// Ends the child now (only ever this process's own child).
void iHostChildKill(iHostChild* c);

// Lets go of `c` (the pipe and the process handle) without ending the child.
void iHostChildFree(iHostChild* c);

// The full path of this executable, '/'-separated.
bool iHostExePath(char* out, size_t outsize);

// This process's environment, NAME=VALUE each. FALSE when it cannot be read.
bool iHostEnvironment(void (*each)(void* ctx, const char* nameValue), void* ctx);

// In the child: takes the pipe its parent passed (`value`, from the
// environment). FALSE when `value` does not name a pipe this process holds.
bool iHostParentPipeOpen(const char* value);

// Reads what has arrived: > 0 bytes, 0 nothing yet, -1 the parent closed its
// end or is gone. Waits up to `waitMs` for the first byte (0: not at all).
S32 iHostParentRead(char* buf, size_t cap, U32 waitMs);

// Claims `key` (letters, digits and '-') for this process for as long as it
// runs. 1: claimed. 0: another running process holds it, and `holder` (if not
// NULL) gets that process's id, or 0 when it cannot be read. -1: the host cannot
// say, and the caller should carry on as if claimed. The claim ends with the
// process however it ends -- exit, crash or kill -- so a crash never leaves it
// held; only a process that is still alive (hung included) does.
S32 iHostClaimInstance(const char* key, U32* holder);

// Whether another running process holds `key` (iHostClaimInstance), without
// claiming it: `holder` (if not NULL) gets that process's id, or 0. False when
// nobody holds it, when this process does, or when the host cannot say.
bool iHostInstanceHeld(const char* key, U32* holder);

// Brings process `pid`'s main window to the front. 1: brought forward. 2: found,
// but it is not responding. 0: none found, or the host cannot look.
S32 iHostRaiseProcessWindow(U32 pid);

// Whether the window in front belongs to another running copy of this same
// executable (by file name). The controller reaches a window that is not in
// front (iPadHostSDL.cpp asks SDL for that, so a pad keeps working across
// alt-tab), and a second copy behind the one being played would otherwise
// take every press too. False when the host cannot tell.
bool iHostOtherCopyInFront();

// `path` made absolute, without requiring it to exist -- it names a file that
// is about to be written as often as one that is there. Separators in `out`
// are '/', as iHostExeDir gives them.
//
// A relative path is resolved against the working directory. False leaves
// `out` alone and means the caller should carry on with what it had.
bool iHostAbsolutePath(const char* path, char* out, size_t outsize);

// Print the calling stack, symbolised, prefixed with `why`.
//
// For DIAGNOSTICS, not for errors: the question it answers is "which game code
// leads here", which comes up constantly in a port because the platform layer
// sees a call with no context and the code that made it is 200 files away.
// The alternative is guessing from the arguments, which is slow and often
// wrong. A host that cannot symbolise its own stack prints nothing.
void iHostPrintCallers(const char* why, S32 maxFrames);

// The process's arguments, as main() was given them, for the platform layer:
// main() is the game's own (zMain.cpp) and passes them nowhere, and the
// command-line tools (iSaveCLI.cpp) run from iSystemInit. The C runtime's argv
// on Windows, /proc/self/cmdline on Linux, _NSGetArgv on macOS. False where a
// process has none to speak of (Android). The strings last as long as the
// process.
bool iHostCommandLine(S32* argc, char*** argv);

// Text typed into a file in the system's own code page, as UTF-8, in place.
// Windows only, and only while the program's code page is UTF-8 (tssm.exe's
// manifest): a config.ini path saved as ANSI by hand, or a mods.ini written
// from the folder listing, from before the manifest, still names the same folder. False, and `s` as it was, when it is already
// UTF-8, will not fit in `size`, or there is nothing to do (every other host).
bool iHostFromSystemCodePage(char* s, size_t size);

// Case-insensitive compare, for the disc filesystem's benefit. POSIX spells it
// strcasecmp and Windows spells it _stricmp.
S32 iHostStrCaseCmp(const char* a, const char* b);

// Names the backend that was linked in, for the startup log.
const char* iHostName();

// A fatal message somewhere the player will actually see it.
//
// stdout is not that place any more. The port defaults to fullscreen and is
// started from a shortcut as often as from a prompt, so a startup failure
// printed to a console nobody is looking at is a game that appears to do
// nothing at all. This is for the handful of errors that stop the game before
// it can draw its own -- and only those, because a dialog box in a frame loop
// would be worse than useless.
//
// Blocks until dismissed. Returns having done nothing on a host with no way to
// show one, so a caller must still print the same text and must not rely on
// this to have reached anyone.
void iHostErrorBox(const char* title, const char* message);

// The program's build-time name: message boxes, config.ini's first line, the
// save tools' help, tssm.exe's version information. The platform layer gets it
// from CMake's TSSM_PC_TITLE (CMakeLists.txt, "the program's name and
// version"), which a build can set to a name of its own.
#define TSSM_DEFAULT_TITLE "TSSM Dehydrated"
#ifndef TSSM_GAME_TITLE
#define TSSM_GAME_TITLE TSSM_DEFAULT_TITLE
#endif

// The long name, shown only once the player's own game files are there: what
// the program ships with never carries the game's title (iHostTitle.cpp).
#define TSSM_LONG_TITLE "The SpongeBob SquarePants Movie: Dehydrated"

// The name the windows, the overlay's title bar and the About tab's heading
// show: TSSM_GAME_TITLE until the game files are accepted, then the long name
// -- for the default name only; a builder's own name is shown as given.
const char* iHostDisplayTitle();

// iHostDisplayTitle's answer for a build called buildName, with the game files
// accepted or not.
const char* iHostTitleFor(const char* buildName, bool accepted);

// Where the port accepts (or, in the launcher, stops accepting) the game files:
// the launcher's check of the folder Play would use, and the game's start-up
// check (iSystem.cpp's CheckAssets). True when the display name changed, so a
// window already open can be retitled.
bool iHostSetGameFilesAccepted(bool accepted);
bool iHostGameFilesAccepted();

// The About tab's notice that the game belongs to its owners: it names the
// game only once the game files are accepted, as the titles do.
const char* iHostDisclaimerFor(bool accepted);
const char* iHostDisclaimer();

#endif
