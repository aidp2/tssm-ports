#ifndef IGHOST_H
#define IGHOST_H

#include <types.h>

#include <stddef.h>

// PC-only: the time trial ghost (docs/GHOST.md). Enhancements > Time trials >
// "Time trial ghost" ([ghost] time_trial, off by default). While one of the
// Mindy challenges runs (the Patty Wagon levels BB01, GG02, PT02, TT02 and the
// sliding levels DE02, SC02, TR01; tasks 1 to 5), the player's run is
// recorded on a fixed clock; a finish faster than the best so far becomes the
// new best, in a file beside the save slot; the next attempts draw the best
// run as a see-through copy of the same model. The ghost has no collision,
// makes no sound and changes nothing in the game.
//
// Compiled with the game units. Each hook returns on its first line while the
// setting is off (and records nothing while no challenge runs).

// zScriptEventCB, eEventRun: a script of the level starts (`fresh`: from its
// beginning). The challenges' start, finish and failure scripts are found by
// name (MINDY_n_START_SCRIPT, RACE_n_END_SCRIPT and the like).
void iGhostScriptRun(U32 scriptId, bool fresh);

// zGameLoop, right after the player's update, only while the game is not
// paused: the challenge's clock moves on and the player is sampled.
void iGhostFrame(F32 dt);

// zSceneRender, with the last of the see-through models: draws the ghost.
void iGhostRender();

// zSceneExit: a challenge that was running is dropped.
void iGhostSceneExit();

// Enhancements > Time trials: deletes the ghosts saved beside the save the
// game uses now, and forgets them. The count deleted, -1 when the game has
// no save yet (then only this session's are forgotten).
S32 iGhostClearSaved();

// For the Enhancements tab: how many ghosts the current save has beside it
// (-1: no save yet).
S32 iGhostSavedCount();

// --- co-op (docs/GHOST.md, "Co-op") -----------------------------------------------------
//
// The exchange of best times and ghosts (iGhostNet.h). A build with co-op
// (iCoop.h) asks co-op itself whether a session is up and who hosts; co-op's
// integration step only has to carry the messages: give a function that
// queues one message for the partner, and pass every message from the partner
// to iGhostCoopReceive. Without it, each player sees their own ghost.
typedef bool (*iGhostCoopSendFn)(const U8* data, size_t n, void* ctx);
void iGhostCoopSetTransport(iGhostCoopSendFn send, void* ctx);
void iGhostCoopReceive(const U8* data, size_t n);

// For a build whose co-op is not iCoop.h's: the session's state, by hand.
void iGhostCoopSession(bool connected, bool isHost);

#endif
