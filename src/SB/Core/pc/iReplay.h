#ifndef IREPLAY_H
#define IREPLAY_H

#include <types.h>

// Replaying finished tasks: config.ini's replay.tasks, off by default (docs/REPLAY.md).
//
// The pause menu's task select only names a scene and a spawn marker; which task runs is
// decided by the level's saved block (one 400-byte serializer client per scene). With the
// setting on, choosing a task whose counter is 3 (token collected) in a level this module
// knows starts the level as on a first visit (the block is emptied before zSceneLoad) and,
// for Mindy's challenge levels, completes the task boxes before the chosen one, so her
// conversation for that task comes up. The replay is a sandbox: the scene's real block is
// held aside and is what every save and the scene's exit keep, so after a replay the level
// is as the player left it. Only progress carries over, and only upwards: task counters
// (never lowered while a replay runs), a token for a task newly finished in the replay,
// a Mindy task newly finished (her chain as the replay left it), and the race timers' best
// times. Shinies and treasure chests collected in a replay give nothing; a token already
// owned is not given again. Other tasks, story levels among them, keep the original
// behaviour. In co-op the host decides: a joined game starts no replay of its own and is
// sent the replay's empty block; Mindy's challenges are not replayed while co-op runs.

struct xBase;
struct xSerial;

// --- the parts without the game (iReplayRules.cpp; tssm_tweaktest checks them) -----------

// replay.tasks.
bool iReplayTasksOn();

enum iReplayKind
{
    iREPLAY_NONE, // not replayed: the original behaviour (story levels for now)
    iREPLAY_MINDY, // a challenge level: the box chain is set to the chosen task
    iREPLAY_EMPTY // a boss or a one-task sub-scene: the first-visit level is the task's start
};

// How a task is replayed: by its scene (four characters, as in sb04.ini's Menu lines) and
// its 1-based number in that world's Menu line.
iReplayKind iReplayKindOf(const char* scene, S32 task);

// The Mindy task box of chain step 1..5, by name ("MINDY_2_TIMERACE_TASKBOX"), or NULL.
const char* iReplayMindyBox(S32 step);

// Whether a race timer's best time `now` beats `before` (counting down: more time left is
// better; counting up: less time taken).
bool iReplayBestTimeBetter(bool countDown, F32 now, F32 before);

// The token ledger of a replay. A token pickup only counts when a task counter rises to 3
// (token collected) in the same replay, so a task finished before gives nothing again and
// one finished for the first time in the replay gives its token. The levels' end scripts
// do the two within a few seconds, in either order: each waits iREPLAY_PICKUP_WAIT seconds
// for the other, then is dropped. `now` is in seconds.
#define iREPLAY_PICKUP_WAIT 30.0f
struct iReplayLedger
{
    S32 pickups; // token pickups held back, waiting for a rise
    F32 pickupAt; // when the last of them was
    S32 rises; // rises to 3 waiting for a pickup
    F32 riseAt; // when the last of them was
    S32 granted; // tokens given in this replay
};
void iReplayLedgerReset(iReplayLedger* l);
// A token pickup: returns whether the game gives the token now.
bool iReplayLedgerPickup(iReplayLedger* l, F32 now);
// A task counter rising to 3: returns whether a token held back is given now.
bool iReplayLedgerRise(iReplayLedger* l, F32 now);

// --- the hooks (iReplay.cpp) -------------------------------------------------------------

// zDispatcher's Warp Go, before zSceneSwitch: the world and task chosen (0-based), the
// target scene, and the world's name in sb04.ini (its task counters' suffix).
void iReplayOnWarpGo(S32 world, S32 task, U32 sceneID, const char* worldName);

// zGameSetup, around zSceneLoad: the replay starts (its scene's block emptied once more),
// or, when another scene was loaded, the real block goes back; after the load, the level's
// recipe and where each persistent object sits in the block.
void iReplayBeforeSceneLoad(U32 sceneID);
void iReplayAfterSceneLoad();

// zSceneSave, for every persistent object of the scene block before it is written: where
// it starts in the block, during a replay's one save of the fresh level.
void iReplayNoteSaved(xBase* b, const xSerial* s);

// zSceneExit, after its zSceneSave: a replay's scene puts its real block back (with the
// progress merged in); a task just chosen for a replay has its scene's real block set aside
// and emptied, before the next scene's load (and co-op's level-start barrier).
void iReplaySceneExit();

// The serializer's save to a slot (xSER_xsgclt_svproc_clt): what to write for a client.
// The replay's scene gets its real block with the progress merged in; any other client
// gets `data` back.
const char* iReplaySaveData(U32 idtag, const char* data, S32 size);

// xCounterEventCB, before the event: true to drop it (a task counter going down while a
// replay runs). Also notes a task counter rising to 3 for the token ledger.
bool iReplayCounterEvent(xBase* counter, U32 toEvent, const F32* toParam, xBase* toParamWidget);

// zEntPickup_GivePickup: whether a token or a treasure chest counts. iReplayGiveChest also
// answers zEntPlayer's events that give or set the current level's chests and pickups.
bool iReplayGiveToken();
bool iReplayGiveChest();

// zRewardsMgr::IncManlinessPoints: whether points added (not set) count.
bool iReplayGiveManliness(U32 points);

// Whether a replay is running (its scene loaded for it).
bool iReplayActive();

// iTestEvents' frame hook: TSSM_TEST_REPLAY (iTestEvents.h).
void iReplayTestFrame(S32 frame);

#endif
