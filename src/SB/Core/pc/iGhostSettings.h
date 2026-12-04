#ifndef IGHOSTSETTINGS_H
#define IGHOSTSETTINGS_H

#include <types.h>

#include <stddef.h>

#include <vector>

#include "iGhostData.h"

// PC-only: the time trial ghost's settings ([ghost] in config.ini) and its
// files beside the save (docs/GHOST.md). Platform code, no game headers; the
// game side is iGhost.cpp.

// ghost.time_trial: record the timed challenges and draw the best run as a
// see-through ghost. Off by default; off, nothing is recorded, read, written
// or drawn.
bool iGhostEnabled();

// ghost.coop: in a co-op session, whose ghost both players see: the faster
// player's ("fastest", the default) or each their own ("mine"). The host's
// choice is the session's.
iGhost::CoopMode iGhostCoopSetting();

// --- the files ---------------------------------------------------------------------------
//
// One file per challenge beside the save slot the game autosaves to:
//   <folder>/SpongeBobMovie01-BB01-2.ghost   (BB01's task 2, for slot A1)
// The save file itself never changes.

// The challenges' levels: the four Patty Wagon levels, then the three sliding
// levels (xScene::sceneID).
enum
{
    IGHOST_SCENES = 7,
    IGHOST_TASKS = 5
};
extern const U32 kGhostScenes[IGHOST_SCENES];

// The slot the game saves to now (iSaveStoreAutoSaveSlot). FALSE before the
// first save or load: ghosts are then kept for the session only.
bool iGhostSlot(S32* target, S32* game);

// "BB01" for a scene ID (`out` at least 5).
void iGhostSceneName(U32 scene, char* out);

void iGhostFilePath(S32 target, S32 game, U32 scene, U8 task, char* out, size_t outsize);
bool iGhostReadFile(S32 target, S32 game, U32 scene, U8 task, std::vector<U8>& out);
bool iGhostWriteFile(S32 target, S32 game, U32 scene, U8 task, const std::vector<U8>& blob,
                     char* err, size_t errsize);

// How many ghosts the slot has, and deleting them all (the count deleted).
S32 iGhostCountFiles(S32 target, S32 game);
S32 iGhostClearFiles(S32 target, S32 game);

// Goes up with every iGhostClearFiles, so the game drops what it read before.
U32 iGhostClearGeneration();

#endif
