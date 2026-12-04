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

// zSceneReset (a life lost), at its start (`done` FALSE) and its end (TRUE): a
// run goes on only when the reset ran its challenge's continue or start script
// (MINDY_n_ON_DEATH_DISP); otherwise it is dropped.
void iGhostSceneReset(bool done);

// Enhancements > Time trials: deletes the ghosts saved beside the save the
// game uses now, and forgets them. The count deleted, -1 when the game has
// no save yet (then only this session's are forgotten).
S32 iGhostClearSaved();

// For the Enhancements tab: how many ghosts the current save has beside it
// (-1: no save yet).
S32 iGhostSavedCount();

// --- co-op (docs/GHOST.md, "Co-op") -----------------------------------------------------
//
// IGHOST_COOP: the build has co-op (v099-coop's iCoop.h, and not a build made
// without it, TSSM_COOP=OFF, which defines TSSM_NO_COOP and links iCoopNull.cpp).
// Only then does the ghost ask co-op for the session and show "Co-op ghost".
#if defined(__has_include)
#if __has_include("iCoop.h") && !defined(TSSM_NO_COOP)
#define IGHOST_COOP 1
#endif
#endif
//
// The exchange of best times and ghosts (iGhostNet.h). A build with co-op
// (iCoop.h) asks co-op itself whether a session is up and who hosts; co-op's
// integration step only has to carry the messages: give a function that
// queues one message for the partner, and pass every message from the partner
// to iGhostCoopReceive. Without it, each player sees their own ghost.
typedef bool (*iGhostCoopSendFn)(const U8* data, size_t n, void* ctx);
void iGhostCoopSetTransport(iGhostCoopSendFn send, void* ctx);
void iGhostCoopReceive(const U8* data, size_t n);
// Co-op's every frame, the title's included (where the ghost's own frame does
// not run): a host says its "Co-op ghost" (MODE) when it is due.
void iGhostCoopIdle();

// For the Enhancements tab: TRUE while this game is a co-op guest, whose
// "Co-op ghost" is then the host's: `known` once the host's has come (MODE, at
// the session's start), `mine` its My own.
bool iGhostCoopHostChoice(bool* mine, bool* known);

// For a build whose co-op is not iCoop.h's: the session's state, by hand.
void iGhostCoopSession(bool connected, bool isHost);

#endif
