#ifndef IRECOMPLAUNCHER_H
#define IRECOMPLAUNCHER_H

#include <stddef.h>

// PC-only: the one-time copy for players RecompLauncher installed before 0.9.9.
//
// From 0.9.9 the release carries recomplauncher.json (the repository root), and
// under RecompLauncher the game is started with RECOMPLAUNCHER=1 and with
// TSSM_SAVE_DIR, TSSM_CONFIG and TSSM_MODS_DIR inside the launcher's data folder
// ({install}/recompdata). The launcher installed the game before that file
// existed, so those players' saves, config.ini and mods are in the usual places,
// and without a copy the update would look as if it had lost them.
//
// TEMPORARY. The launcher's guide advises against copy code like this (it goes
// stale); the owner chose it for the 0.9.9 update. To remove it: delete this
// file, iRecompLauncher.cpp, tests/launchercopytest.cpp, their CMake lines and
// the one call at the top of iSystemInit. Nothing else depends on it.

// Where each thing was and where it goes now. A NULL or empty member skips it.
struct iRecompLauncherPlaces
{
    const char* oldSaves;  // folders
    const char* newSaves;
    const char* oldLocal2; // local co-op Player 2's folder, beside the saves
    const char* newLocal2;
    const char* oldConfig; // config.ini
    const char* newConfig;
    const char* oldCodes;  // codes.ini, beside config.ini
    const char* newCodes;
    const char* oldMods;   // folders
    const char* newMods;
    const char* oldModSaves;  // the mod in use's saves and Player 2's folder, inside newSaves
    const char* newModSaves;  // (iSaveStore.cpp, iSaveStoreRoot); copied after the saves, and
    const char* oldModLocal2; // not when their copy failed
    const char* newModLocal2;
};

// Copies (never moves) each old place that has data to its new place when the
// new place is missing or empty; config.ini also when the launcher wrote it with
// only its own settings (no [assets] section). One log line per thing copied or
// failed. Each copy goes to "<new>.copying" and is renamed into place only when
// complete, so a failure leaves the new place as it was and the next start
// tries again. Returns how many were copied.
int iRecompLauncherCopy(const iRecompLauncherPlaces* places);

// The mod an old config.ini had in use ([assets] mod, unless [assets] mods was
// off), by folder name as iSaveStore.cpp names its saves. False: none.
bool iRecompLauncherModName(const char* config, char* out, size_t size);

// Under RecompLauncher only (RECOMPLAUNCHER set, not local co-op's Player 2):
// works out the old and new places and calls iRecompLauncherCopy. Does nothing
// at all otherwise. First thing in iSystemInit, before config.ini is read.
void iRecompLauncherCopyOld();

#endif
