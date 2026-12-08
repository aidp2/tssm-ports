#ifndef ICOOPWORLDINTERNAL_H
#define ICOOPWORLDINTERNAL_H

// PC-only: the seam between the two game-side halves of co-op's shared world,
// and nothing else includes it. iCoopWorld.cpp (M2: the level's table of
// shared things, snapshots, the stand-in, the guest's puppets, following the
// host) and iCoopCombat.cpp (M3: the guest's hits, damage to the guest, the
// guest's respawn, pickups; docs/MULTIPLAYER.md 6). Game thread only.

#include <types.h>

#include "iNetProto.h"

#include <stddef.h>

struct xBase;
struct xEnt;
struct xModelInstance;

// --- iCoopWorld.cpp -------------------------------------------------------------------------

// The net ID of a shared thing, or -1.
S32 iCoopWorldLookup(const xBase* b);

// The shared enemy with net ID `id` (checked against the table), or NULL.
xEnt* iCoopWorldEnemy(S32 id);
// Net ID `id` as a breakable (a static or a platform with a destructible), or NULL.
struct zDestructible;
xEnt* iCoopWorldBreakable(S32 id, zDestructible** dest);
// Net ID `id` as a mover with no destructible (protocol 15's hits), or NULL.
xEnt* iCoopWorldMover(S32 id);

// This level's table: its scene, hash and length. FALSE when this level has
// none (or the game is between levels).
bool iCoopWorldTable(U32* scene, U32* hash, S32* count);

// Guest: the host's things are posed from its snapshots this frame.
bool iCoopWorldGuestSynced();

// Guest, zEntEvent (through iCoopGuestThingHit), for every event this game
// sends: one to a thing the host's game runs is noted, so a move it makes at
// once is undone before the frame is drawn (docs/MULTIPLAYER.md 33).
void iCoopWorldGuestEventTo(xBase* from, xBase* to, U32 event);

// Guest (protocol 19, docs/MULTIPLAYER.md 24): this player's slide hit
// crate `id` and the claim went to the host: the copy lets this player
// through until the host's answer.
void iCoopWorldPassStart(S32 id);
// Guest (protocol 19): the host's answer for crate `id`: broken (the slide
// goes on), or whole (this player goes back where its slide hit it).
void iCoopWorldPassAnswer(S32 id, bool broken);

// Host: the guest is in this level and its newest position is believable (the
// speed check of 5.4); `pos` gets it.
bool iCoopWorldPartnerHere(F32 pos[3]);
// Host: how near `pos` is to the nearest place of the guest's this game
// believed in the last kPressSaidForMs (a press's place, 15.5). FALSE when
// there is none, or while the guest's place is ignored (5.4).
bool iCoopWorldPartnerSaid(const F32 pos[3], U64 now, F32* nearest);
// Host: the guest's centre (as the game takes a player's for a hit), while
// it may be a target (in this level, believable, playing).
bool iCoopWorldPartnerTarget(F32 pos[3]);

// Host: the stand-in (5.4) at the guest's place, for applying one of its hits
// (iCoopStandInEnd puts the player back). FALSE when it cannot be done now.
bool iCoopStandInGuest();

// Guest: puts this player beside the host (its newest state `host`): a step
// to its side with floor under it, the camera behind (5.6). `why` is constant
// text for the log.
void iCoopWorldPlaceBeside(const iNet::PlayerState& host, const char* why);

// Guest: the same, once this game has been in plain play for a second (after
// the host's level reset, a fade or a cutscene).
void iCoopWorldPlaceSoon(const char* why);

// Guest: this level is one it followed the host to (its save keeps nothing
// of it, 5.7).
bool iCoopWorldFollowedHere();

// Guest (protocol 9): `scene` is being loaded from the host's level block: its
// save keeps nothing of it, as of a level followed to (5.7, 15.2).
void iCoopWorldHostBlockLoaded(U32 scene);

// Guest (15.6): this game leaves the title for `scene`, the host's level, by
// Join level: the arrival is a follow's (put beside the host, nothing of it
// saved), and the level-start barrier takes the host's level block.
void iCoopWorldArriveFromTitle(U32 scene);

// Guest (protocol 9): this level loads again through a portal of co-op's own
// (its level-start barrier then takes the host's block), and this player is
// put beside the host after it; `why` is constant text for the log. FALSE
// when not now (a cutscene, a pause, a defeat, a portal on its way).
bool iCoopWorldReloadLevel(const char* why);

// --- iCoopState.cpp (protocol 9: one world; docs/MULTIPLAYER.md 15) ---------------------------

// Host, once a frame (connected; `partner` the guest's newest state, or
// NULL): the guest's request for this level's block, answered with the level
// as it is now; the level's state table, sent while the guest is in it (15.4).
void iCoopStateHostFrame(U64 now, const iNet::PlayerState* partner, U64 partnerAt);
// Host, while its level-start barrier waits for the guest (`scene` loaded, not
// started): a request for it answered with the block its own load reads.
void iCoopStateHostBarrier(U32 scene);
// Guest, at its level-start barrier: a level the host is in or goes to
// (`hostThere`) loads from the host's block (waits up to 5 s for it; `lead`:
// the host's level change); otherwise only a new visit begins.
void iCoopStateGuestLoad(U32 scene, bool hostThere, bool lead);
// Guest, once a frame (connected): the host's state table messages taken and
// set (15.4); a level not loaded from the host's block is checked against the
// first of them, and loaded again once to match.
void iCoopStateGuestFrame(U64 now, const iNet::PlayerState* partner, U64 partnerAt);
// Leaving a level; this game's own level reset (zSceneReset); a new session or
// the end of one.
void iCoopStateSceneExit();
void iCoopStateSceneReset();
void iCoopStateReset();
// Guest (15.5): the host's next state table message is applied in full
// (every field as the host has it, this game's own changes too); `why` for
// the log.
void iCoopStateGuestResync(const char* why);
// Guest: state table messages ignored for another table this session (the
// Co-op tab's "level differs" line).
S32 iCoopStateMismatches();
// Guest (15.5): button `b`'s place in this level's state table and the
// table's hash, when it is a button whose presses the table takes (not a
// pressure plate) and the host's state for this table came this visit.
bool iCoopStateGuestButton(const xBase* b, U16* index, U32* hash);
// Host (15.5): thing `index` of this level's state table, when `scene` and
// `hash` are this game's own: 1, with `*out` and whether it is a button
// whose presses the table takes; 0 for an index past the table; -1 for
// another level or table.
S32 iCoopStateHostThing(U32 scene, U32 hash, U32 index, xBase** out, bool* button);
// Guest: `b`'s place in the state table and the table's hash, when it is a
// plain object or a platform of it (protocol 15's hits) and the host's state
// for the table has come.
bool iCoopStateGuestThing(const xBase* b, U16* index, U32* hash);
// Join level (15.6). The menu's task counters (zMenuSB's TASK COUNTER GROUP)
// as both games list them: how many, and layout_hash of their IDs in order.
// FALSE when the scene has no such group.
bool iCoopStateTaskCounters(size_t* count, U32* hash);
// Host: this game's progress and menu counters as they are now, by the
// game's own save (its buffer put back as it was), with this level as their
// scene and the task counters' hash. FALSE when its buffer has no room.
bool iCoopStateLiveParts(iNet::SavePart* plyr, iNet::SavePart* cntr);
// Guest: the host's progress (kPlyrWords) and menu counters (kCntrWords, or
// NULL: this game's own stay) into this game's buffer, checked already.
// FALSE when its buffer has no room.
bool iCoopStatePutParts(const U32* plyr, const U32* cntr);

// --- iCoopJoin.cpp (protocol 9: Join level from the title; 15.6) ------------------------------

// The run joined from the title: from leaving the title for the host's
// level until the game is back at the title, whatever the session does. It
// never saves or autosaves meanwhile.
bool iCoopJoinFromTitle();
// Host, once a frame in a level (connected; `partner` the guest's newest
// state, or NULL): a guest's request for this game's save parts, answered
// while that state says the guest is at its title.
void iCoopJoinHostFrame(U64 now, const iNet::PlayerState* partner, U64 partnerAt);
// A new session, or the end of one: Join level's log counts.
void iCoopJoinReset();
// The title's co-op frame (iCoopMenuFrame), first, co-op on or off: the game
// is back at the title, and a run that joined from it ends there.
void iCoopJoinAtTitle();
// The title's co-op frame, after the partner's states are in: the Join
// level button's work. `partner`: the newest state, or NULL.
void iCoopJoinMenuFrame(U64 now, const iNet::PlayerState* partner, U64 partnerAt);
// Every frame of the game loop, co-op on or off (one test when the run did
// not join from the title): a run that joined from the title goes back to
// it once its session is over.
void iCoopJoinGameFrame();

// --- iCoopPress.cpp (protocol 9: the guest's button presses; 15.5) --------------------------

// Host, from iCoopCombatFrame's event loop: the guest's EV_PRESS, checked
// and, when it passes, its button pressed here in the partner's scope;
// answered with EV_PRESS_ACK. Guest: the host's answer, logged.
void iCoopPressHostEvent(const iNet::GameEvent& e, const iNet::PlayerState* partner, U64 now);
// Host: the guest's EV_THING_HIT (protocol 15, 15.12).
void iCoopPressHostThingHit(const iNet::GameEvent& e, const iNet::PlayerState* partner, U64 now);
void iCoopPressGuestAnswer(const iNet::GameEvent& e);
// Leaving a level; the level reset (zSceneReset): the scripts and timers
// the partner's presses started are forgotten. A new session or the end of
// one: the counts and the log's limits too.
void iCoopPressSceneExit();
void iCoopPressReset();

// iCoopWorld.cpp: a thing's own handler for `event`, quietly: what zEntEvent
// does for it, without its links, enabled or not.
void iCoopWorldQuietEvent(xBase* to, U32 event);

// --- iCoopCombat.cpp ------------------------------------------------------------------------

// Once a frame from iCoopWorldFrame, connected: `partner` is the newest state
// (NULL for none), `partnerAt` its arrival.
void iCoopCombatFrame(U64 now, const iNet::PlayerState* partner, U64 partnerAt);

// Host: the PICKUPS to send with this state (NULL: none due, or the guest is
// not in this level), and the bytes the host's snapshot must leave for it and
// for the events waiting.
const iNet::Pickups* iCoopCombatOutgoing(U64 now, bool partnerHere, size_t* reserve,
                                         const iNet::Progress** prog);

// A new session or the end of one; leaving a level.
void iCoopCombatReset();
// Not connected this frame: a guest respawn that was due falls back to the
// game's own lost chance (iCoopGuestRespawn's caller does not ask again).
void iCoopCombatOffline();
void iCoopCombatSceneExit();
// The level was reset without leaving it (zSceneReset).
void iCoopCombatSceneReset();
// The same, also with no session running: the reset ended every pickup's
// flight without its reward (zEntPickup_Reset), so none the host gave is
// still on its way.
void iCoopCombatSceneResetAlways();
// Guest: this player's own progress back once the session is over (no
// session, and not joining again); `why` is constant text for the log.
void iCoopCombatProgressDone(const char* why);
// Guest: the host's world reached this level here (its own save must not
// keep that).
bool iCoopCombatHostChangedLevel();
// Guest: the host is in this level (each frame, before anything of its world
// is shown here): the first time, this level's own state is kept aside.
void iCoopCombatHostHere(U32 scene);
// Guest, saving a level whose block is kept: that block as it was before the
// host's world came (a level reset may have written it since). FALSE: none.
bool iCoopCombatPutOwnBlock(U32 scene);
// Guest (protocol 9), at the level-start barrier before the host's level
// block goes in: this level's block as this game's save has it, kept aside
// for iCoopCombatPutOwnBlock (KeepOwnLevel then leaves it).
bool iCoopCombatKeepOwnBlock(U32 scene);
// Guest: the session is over and this level, shared with the host's world
// while this player stayed in it, is still due to go back to this player's
// own (a reset to the block kept aside): no save until then.
bool iCoopCombatEndPending();
// The level's save into memory (iCoopKeepSceneSave): TRUE, once, when it is
// the game's own reset of a level due to go back to this player's own (the
// kept block goes in).
bool iCoopCombatEndKeep(U32 scene);

// Host, during a stand-in: how long the guest is still safe from another hit
// after the last one sent to it (as the game's own DamageTimer), in seconds.
F32 iCoopCombatGuestDamageTimer();

// --- iCoopHud.cpp (the counters a level's texts show, and their texts) ----------------------

// Once a frame from iCoopWorldFrame, connected: `partner` is the newest state
// (NULL for none).
void iCoopHudFrame(U64 now, const iNet::PlayerState* partner);
// Host: the COUNTERS to send with this state (NULL: none due, or the guest
// is not in this level); `reserve` grows by the bytes it takes.
const iNet::Counters* iCoopHudOutgoing(U64 now, bool partnerHere, size_t* reserve);
// A new session or the end of one; leaving a level (before its save).
void iCoopHudReset();
void iCoopHudSceneExit();

// --- iCoopLook.cpp (M4: characters, costumes, the partner's models) -----------------------

// The model this player is drawn with now (the game's ePlayerEnum), or
// iNet::kModelUnknown: PLAYER_STATE's `model`.
U8 iCoopLookLocalModel();

// The partner's model for this level: this game's own copy of `model` (built
// once per level), or of the same character in an outfit this level has when
// `model` is not loaded here (`drawnAs`: which); NULL when there is none (only
// the name tag).
xModelInstance* iCoopLookPuppetModel(U8 model, U8 character, S32* drawnAs);
// The partner's visible parts (its state's, places in the chain of the model
// it wears) as places in the chain of the model it is drawn with.
U16 iCoopLookPartsFor(U16 parts, U8 sentModel, S32 drawnModel);

// Once a frame from iCoopFrame while co-op runs (in a level): the character
// switches asked for, the level's start, LB, and EV_LOOK when it changed.
// `partner`: the newest state, or NULL.
void iCoopLookFrame(U64 now, const iNet::PlayerState* partner);

// The partner's EV_LOOK.
void iCoopLookEvent(const iNet::GameEvent& e);

// A new session; leaving a level (the models go with it).
void iCoopLookReset();
void iCoopLookSceneExit();

// --- iCoopExtras.cpp (protocol 10: the host's Xbox extras for both games) -------------------

// Once a frame while co-op may run, in a level and at the title: the host
// tells the guest its extras; the guest loads its level again once when it
// was loaded with others; with co-op off, the player's own are given back.
void iCoopExtrasFrame(U64 now);
// The host's EV_EXTRAS, on the guest.
void iCoopExtrasEvent(const iNet::GameEvent& e);
// Guest: the host's extras came this session (TRUE on a host). A guest goes
// to no level of the host's before.
bool iCoopExtrasHeard();
// A new session or the end of one.
void iCoopExtrasReset();
// No session and not joining again (joining again gave up, say): the
// player's own cheats and settings are back if the host's were still in
// force. Every frame without a session, and before this game saves.
void iCoopExtrasSessionOver();

// --- iCoopBowl.cpp (protocol 18: the SpongeBowl balls on the other screen, MULTIPLAYER.md 22) --

// When this player's state is about to go out (iCoopFrame, connected): this
// player's balls to go with it, NULL for none. `frame` is the state's, logged
// with them when `log` (TSSM_COOP_LOG on: every one sent).
const iNet::Bowls* iCoopBowlOutgoing(U64 now, U32 frame, bool log);
// The bytes the BOWLS of the last iCoopBowlOutgoing takes in its datagram (0
// for none): the host's snapshot leaves that much room (iCoopWorldOutgoing).
size_t iCoopBowlOutBytes();
// Once a frame from iCoopFrame in a level: this player's pops taken, and the
// partner's balls placed (`show`: the partner is drawn in this level, no
// cutscene on either side; `stalled`: its game is stalled, its newest shown).
void iCoopBowlFrame(U64 now, F32 dt, bool show, bool stalled, bool logFrame);
// Leaving a level (the copies are of its balls), and a new session or the end of one.
void iCoopBowlSceneExit();
void iCoopBowlReset();

// --- iCoopPuppet.cpp -------------------------------------------------------------------------

// Leaving a level: the partner's model (built from the level's memory) is
// dropped, so nothing draws it before the next iCoopFrame picks a new one.
void iCoopPuppetSceneExit();

// --- iCoopFlow.cpp (M4: level changes, cutscenes, fly-throughs, saving) ----------------------

// Once a frame from iCoopWorldFrame, connected: `partner` the newest state.
void iCoopFlowFrame(U64 now, const iNet::PlayerState* partner, U64 partnerAt);

// The host's EV_LEVEL and EV_SHOW, on the guest.
void iCoopFlowEvent(const iNet::GameEvent& e, U64 now);

// Leaving a level (zSceneExit): the host tells the guest where it goes.
void iCoopFlowSceneExit();

// A new session or the end of one.
void iCoopFlowReset();
// Once a frame from iCoopWorldFrame while there is no session (it may come
// back): protocol 20 (29), the host's talk shown here ends.
void iCoopFlowOffline();
// Protocol 20 (29): the host, TRUE while its talk that the guest sees runs
// (its state's PS_TALK).
bool iCoopFlowHostTalkShown();

// Guest: the level the host is going to (its EV_LEVEL) while that is fresh, or
// 0. iCoopWorld.cpp's following goes there at once.
U32 iCoopFlowHostLeftTo(U64 now);
// Guest: the level this game is in, when the host has loaded it again since
// this game loaded it (a task's transport to the same level, a replay): its
// EV_LEVEL named this level. 0 otherwise.
U32 iCoopFlowHostReloads(U64 now);

// Guest: this game is going to `scene` to follow the host; `lead`: because
// the host just went there (EV_LEVEL), so the level's start waits for it.
void iCoopFlowFollowIssued(U32 scene, bool lead);

// Protocol 16 (docs/MULTIPLAYER.md 21.3): TRUE while a talk box runs here, or
// (a guest) while the host's talk runs there: placing a guest beside the host,
// a reload to match its level and the automatic character switch wait.
bool iCoopFlowTalkBusy(U64 now);

// --- iCoopPuppet.cpp: co-op's own cost (M5) --------------------------------------------------

// How long co-op's own code takes each frame, for TSSM_COOP_LOG's "cost" line
// every 5 s (docs/MULTIPLAYER.md 8.7): the frame's work (iCoopFrame), drawing
// the partner, the guest's posing of the host's things, the host's stand-ins.
// A scope is only ever opened after a hook's own "co-op is off" return.
enum
{
    ICOOP_COST_FRAME,
    ICOOP_COST_DRAW,
    ICOOP_COST_POSE,
    ICOOP_COST_STANDIN,
    ICOOP_COST_KINDS
};
void iCoopCostAdd(S32 kind, U64 ns);
U64 iCoopNowNs();
struct iCoopCostScope
{
    S32 kind;
    U64 t0;
    explicit iCoopCostScope(S32 k) : kind(k), t0(iCoopNowNs()) {}
    ~iCoopCostScope() { iCoopCostAdd(kind, iCoopNowNs() - t0); }
};

#endif
