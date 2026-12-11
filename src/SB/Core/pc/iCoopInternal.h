#ifndef ICOOPINTERNAL_H
#define ICOOPINTERNAL_H

// PC-only: what the three halves of co-op (iCoop.h) share, and nothing else
// includes. No game types: iCoopPuppet.cpp is a game unit and iCoop.cpp is
// not, and this is the seam between them.

#include <types.h>

#include "iNetProto.h"

#include <stddef.h>
#include <stdint.h>

#include <string>
#include <vector>

// --- the service, for the puppet (game thread) -------------------------------------

// TRUE while hosting or joining (set and cleared on the game thread).
bool iCoopRunning();

// TRUE while a partner is in the session.
bool iCoopConnected();
// A guest whose session was lost and that is joining again by itself (M5): out
// of the session for the wire, still in it for its save.
bool iCoopJoiningAgain();
// The Co-op tab's Rejoin (docs/MULTIPLAYER.md 21.2): TRUE once, on the game
// thread, when a Rejoin's new session is up.
bool iCoopTakeRejoined();
// Protocol 16 (docs/MULTIPLAYER.md 21.4): the host's newest story movie, as the
// I/O thread heard it (any thread): its number, how many the host started
// this session (its start event's `bits` on the game thread), and whether it
// still plays there.
void iCoopHostMovie(U32* id, U32* seq, bool* playing);
// Protocol 20 (docs/MULTIPLAYER.md 29): how many talk starts the host sent
// this game (any thread): the guest's own movie ends when one comes.
U32 iCoopHostTalkStarts();
// The host's talk start number `n` (0: the first this session), while it is
// among the newest 16 (any thread); FALSE when it has not come or is older.
bool iCoopHostTalkStart(U32 n, iNet::GameEvent* e);

// 0 hosting, 1 joining: the slot this side's PLAYER_STATE carries.
U8 iCoopLocalSlot();

// The level this game is in (its scene ID, 0 between levels), for a host's
// answer to the home network's questions (iNetDisc.h).
void iCoopNoteScene(U32 scene);

// Hands this player's newest state to the I/O thread, which sends it at once,
// in one datagram with `snap` (the host's snapshot, or NULL), `snapAck` (the
// guest's newest applied snapshot, or 0), `pick` (the host's PICKUPS, or
// NULL), `prog` (the host's PROGRESS, or NULL), `cnt` (the host's
// COUNTERS, or NULL) and `bowls` (protocol 18: this player's SpongeBowl balls,
// or NULL for none; dropped unless bowls_valid), and the events not
// acknowledged yet.
void iCoopPostLocal(const iNet::PlayerState& s, const iNet::Snapshot* snap, U32 snapAck,
                    const iNet::Pickups* pick = NULL, const iNet::Progress* prog = NULL,
                    const iNet::Counters* cnt = NULL, const iNet::Bowls* bowls = NULL);

// M3: queues a reliable event for the partner (sent with every datagram until
// it is acknowledged). FALSE when no partner is connected or 64 are waiting.
bool iCoopPushEvent(const iNet::GameEvent& e);

// M3: the partner's oldest event not taken yet (each once, in order).
bool iCoopTakeEvent(iNet::GameEvent* out);

// M4: TRUE when the partner's newest EV_READY (type EV_READY) or EV_GO (EV_GO)
// names `scene`; these two are kept apart from the inbox, so a game between
// levels can wait for them. Clear forgets the newest of that type.
bool iCoopPeerLevelSignal(U8 type, U32 scene);
U32 iCoopPeerLevelScene(U8 type); // the newest one's scene, or 0
void iCoopClearLevelSignal(U8 type);

// M3: the bytes the events waiting to go out take in the next datagram (the
// host's snapshot leaves that much room), 0 for none.
size_t iCoopEventBytes();

// M3, guest: the newest PICKUPS from the host since the last call.
bool iCoopTakePickups(iNet::Pickups* out);
// Protocol 7, guest: the newest PROGRESS from the host since the last call.
bool iCoopTakeProgress(iNet::Progress* out);
// Protocol 7, guest: the host's COUNTERS since the last call (merged).
bool iCoopTakeCounters(iNet::Counters* out);

// Host: the newest SNAP_ACK from the guest since the last call (FALSE: none).
bool iCoopTakeSnapAck(U32* seq);

// Protocol 9 (iCoopState.cpp, docs/MULTIPLAYER.md 15.2): a level's save block.
// Host: the guest's newest EV_LEVEL_STATE_REQ since the last call (each once).
bool iCoopTakeBlockRequest(U32* scene, U16* req);
// Host: sends `b` (dropped unless level_block_valid) to the guest at once and
// every 100 ms until its EV_LEVEL_STATE_ACK for it, for 5 s at most; a newer
// one replaces it.
void iCoopPostLevelBlock(const iNet::LevelBlock& b);
// Guest: the request this game waits on (scene 0: none); a LEVEL_BLOCK for
// anything else is dropped by the I/O thread. Forgets one not taken yet.
void iCoopExpectLevelBlock(U32 scene, U16 req);
// Guest: the block that came for that request (once; the request is then
// done).
bool iCoopTakeLevelBlock(iNet::LevelBlock* out);
// Protocol 9 (docs/MULTIPLAYER.md 15.4): the level's state table. Host: sends
// one part (dropped unless level_state_valid) in a datagram of its own at
// once; a newer one of the same part posted before it went replaces it.
void iCoopPostLevelState(const iNet::LevelState& s);
// Guest: the newest of a part that came since the last call (one part a call,
// each once; an older one that came after a newer one is never seen).
bool iCoopTakeLevelState(iNet::LevelState* out);
// Protocol 14 (docs/MULTIPLAYER.md 19): the time trial ghost's exchange
// (iGhost.h), either side. Queues one iGhostNet message for the partner, sent
// in a datagram of its own until the partner says it came, in order and once;
// FALSE (nothing queued) with no session, a full window (kGhostWindow), or a
// message GHOST does not allow.
bool iCoopGhostSend(const U8* data, size_t n);
// The partner's next ghost message, in order and once each; FALSE when none
// waits. `cap` at least iNet::kGhostMsgMax.
bool iCoopGhostTake(U8* out, size_t cap, size_t* n);
// Protocol 9, Join level from the title (iCoopJoin.cpp, docs/MULTIPLAYER.md
// 15.6). Host: the guest's newest EV_JOIN_REQ since the last call (each once),
// and when it came (iCoopNowNs).
bool iCoopTakeJoinRequest(U32* scene, U16* req, U64* at);
// Host: sends the two parts (dropped unless both pass save_part_valid and are
// of one request) to the guest at once, each in a datagram of its own, and
// again every 100 ms until its EV_JOIN_ACK for their request, for 5 s at
// most; a newer pair replaces them.
void iCoopPostSaveParts(const iNet::SavePart& plyr, const iNet::SavePart& cntr);
// Guest: the request this game waits on (0: none); a SAVE_PART for anything
// else is dropped by the I/O thread. Forgets parts not taken yet.
void iCoopExpectSaveParts(U16 req);
// Guest: both parts of that request, once both have come (once; the request
// is then done).
bool iCoopTakeSaveParts(iNet::SavePart* plyr, iNet::SavePart* cntr);
// The partner's newest PLAYER_STATE and its arrival, without taking it (the
// game thread between levels, which runs no puppet).
bool iCoopPeekPartner(iNet::PlayerState* out, U64* at);

// Guest: the oldest snapshot that arrived and was not taken yet, and when
// (iCoopNowNs). At most 8 wait; the oldest go first when more arrive.
bool iCoopTakeSnapshot(iNet::Snapshot* out, U64* at);

// The shared world's line in the Co-op tab.
void iCoopSetWorldView(bool shared, S32 things, S32 mismatch, bool following);

// Joining: "go to the host's level" was pressed since the last call.
bool iCoopTakeGoToHost();

// --- the shared world, for the puppet (iCoopWorld.cpp; game thread) ---------------------

// Once a frame from iCoopFrame, after the partner's states are in:
// `partner` is the newest one (NULL when there is none), `partnerAt` its
// arrival time.
void iCoopWorldFrame(U64 now, const iNet::PlayerState* partner, U64 partnerAt);

// When this player's state is about to go out: the host's snapshot to send
// with it (or NULL), the guest's acknowledgement (or 0), and the host's
// PICKUPS, PROGRESS and COUNTERS (or NULL; M3, protocol 7).
void iCoopWorldOutgoing(U64 now, const iNet::Snapshot** snap, U32* ack, const iNet::Pickups** pick,
                        const iNet::Progress** prog, const iNet::Counters** cnt);

// A new session or the end of one: forget everything about the last.
void iCoopWorldReset();

// M3 (iCoopCombat.cpp): this guest's defeat is over and it comes back beside
// the host at the end of this frame; its state still says defeated.
bool iCoopCombatRespawning();

// Protocol 21 (iCoopPuppet.cpp, docs/MULTIPLAYER.md 35): this game's player is
// not on foot: it drives, slides, rolls as the ball, or is in a bungee, a cruise
// bubble or out of bounds.
bool iCoopLocalNotOnFoot();

// Protocol 21 (iCoopPuppet.cpp, docs/MULTIPLAYER.md 35): this game's player is
// in a race: it drives the Patty Wagon or slides.
bool iCoopLocalRaces();

// This game ran no frame for `gap` ns until `now` (a held window, a hitch, a
// load): what arrived meanwhile is the partner's newest, not stale (5.11).
void iCoopWorldLocalStall(U64 now, U64 gap);

// One PLAYER_STATE as it arrived: when (iCoopNowNs) and its order of arrival.
struct iCoopSample
{
    iNet::PlayerState s;
    U64 at;
    U32 seq;
};

// Protocol 18 (docs/MULTIPLAYER.md 22): the partner's SpongeBowl balls as they
// came with each of its newest PLAYER_STATEs (`b.count` 0: it had none), with
// that state's frame and arrival.
struct iCoopBowlsSample
{
    iNet::Bowls b;
    U32 frame;
    U64 at;
    U32 seq;
};
// As iCoopTakeSamples: those that came after `*sinceSeq`, oldest first, at
// most `max` (the newest kept); emptied when a session starts or ends.
S32 iCoopTakeBowls(iCoopBowlsSample* out, S32 max, U32* sinceSeq);

// Copies the partner's states that arrived after `*sinceSeq` (oldest first, at
// most `max`, the newest kept when there are more) and moves `*sinceSeq` on.
// Only states newer than every earlier one by the sender's frame counter are
// ever queued (newest wins), and the queue is emptied when a session starts.
S32 iCoopTakeSamples(iCoopSample* out, S32 max, U32* sinceSeq);

// TRUE while the partner's game reports a stall (its thread has run no frame
// for a while; its I/O thread says so 4 times a second), with how long so far.
bool iCoopPartnerStalled(U32* ms);

// A number that changes whenever a session starts or ends, so the puppet can
// forget the last partner.
U32 iCoopSessionEpoch();

// The clock the arrival times are on.
U64 iCoopNowNs();

// How long ago `at` was at `now`, both on iCoopNowNs. The I/O thread stamps
// an arrival after the game's frame read `now`, so `at` can be a little later
// than `now`: that is 0 (just arrived), never a wrapped-around huge age.
inline U64 iCoopAge(U64 now, U64 at)
{
    return at > now ? 0 : now - at;
}

// TSSM_COOP_LOG: log this player's sent state and the partner's received ones
// every this many frames (0: off).
S32 iCoopLogEvery();

// What the puppet worked out about the partner, for the Co-op tab, and where
// the name tag goes this frame.
void iCoopSetPartnerView(bool fresh, U32 scene, U8 character, bool inMyLevel, const char* levelName,
                         U8 model = iNet::kModelUnknown, bool atTitle = false);
void iCoopSetNameTag(bool valid, F32 x, F32 y, bool inFront);

// A notice for the HUD layer: constant text only.
void iCoopAddNotice(const char* text);

// --- the game-files hash (iCoopAssets.cpp; I/O thread) ----------------------------------

struct iCoopAssetJob
{
    std::string assetRoot;          // iFileAssetRoot()
    std::string modRoot;            // iFileModRoot(), or ""
    std::vector<std::string> mods;  // the enabled mods' folders, in load order
    std::string cachePath;          // the cache file, or "" for none
};

// SHA-256 over the sorted list of (lower-case relative path, size, SHA-256 of
// the content) of every .HIP, .HOP and .INI under the asset folder, then every
// file of the mod folder and of each enabled mod. The per-file hashes are
// cached in `cachePath` by (path, size, modification time). FALSE, with a
// sentence in `why`, when the asset folder cannot be read. `files` gets how
// many files were hashed.
bool iCoopHashAssets(const iCoopAssetJob& job, uint8_t out[iNet::kHashSize], char* why,
                     size_t whySize, size_t* files);

// The cache is only ever written to coop_files.cache in iSaveStoreRoot()'s
// folder: a job with any other `cachePath` writes none.
//
// The game is quitting (iCoopShutdown): a check under way stops early, FALSE,
// with its cache not written, as does any after it until iCoopHashStop(false).
void iCoopHashStop(bool stop);
bool iCoopHashStopped();

#endif
