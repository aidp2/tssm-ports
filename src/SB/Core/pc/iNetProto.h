// PC-only, co-op (docs/MULTIPLAYER.md, 4.4): the wire protocol.
//
// Pure functions from bytes to validated structs and back. No sockets, no
// clocks, no allocation, no game headers, so all of it can be fuzzed in-process
// (tests/nettest.cpp, tests/netfuzz.cpp).
//
// Parsing is strict and canonical: a datagram is accepted only if it is
// exactly what encode_* would produce for the struct it decodes to. Every
// length is bounded by a constant before anything is read against it, every
// enum and index is range-checked, floats must be finite and inside their
// limit, reserved bits and padding must be zero, and trailing bytes are an
// error. The fuzz invariant is therefore: accepted => re-encode is identical.
//
// A message type is accepted only from the milestone that uses it, and only
// from the side that sends it. M1 accepts PLAYER_STATE, PING, PONG and
// DISCONNECT from either side; M2 adds SNAPSHOT (host to guest), SNAP_ACK
// (guest to host) and STALL (either side); M3 adds EVENT and REL_ACK (either
// side, each kind of event only from the side that sends it) and PICKUPS (host
// to guest). M4 adds event kinds (level changes, cutscenes, the players'
// looks) and the model a PLAYER_STATE's player is drawn with; protocol 7 adds
// PROGRESS and COUNTERS (host to guest) and the upgrade events; protocol 9
// adds LEVEL_BLOCK and LEVEL_STATE (host to guest), the level-block events,
// the button press events (EV_PRESS from the guest, EV_PRESS_ACK from the
// host), and Join level's SAVE_PART (host to guest), EV_JOIN_REQ and
// EV_JOIN_ACK (from the guest) and PS_TITLE; protocol 10 adds EV_EXTRAS (from
// the host); protocol 14 adds GHOST (either side); protocol 18 adds BOWLS (either side); protocol 19
// adds EV_HIT_ANSWER (from the host) and PLAYER_STATE's rot and lean; protocol 20 adds PLAYER_STATE's
// PS_TALK (from the host) and EV_TALK's text on a start; protocol 21 adds EV_TALK's TALK_ASK (from the
// guest). INPUT, reserved for later, is a
// protocol violation until its parser, tests and fuzz targets exist.
#ifndef INETPROTO_H
#define INETPROTO_H

#include <stddef.h>
#include <stdint.h>

namespace iNet {

// ---------------------------------------------------------------------------
// Constants

// 2: M2's SNAPSHOT and SNAP_ACK; 3: STALL, DC_STALLED; 4: M3's EVENT, REL_ACK, PICKUPS; 5: M4's events and
// PLAYER_STATE's model; 6: the same messages on the 0.9 port, whose game differs from 0.8's (the Neptune
// cutscene's disc seek among others), so a 0.8 co-op copy and this one refuse each other by version; 7: one
// shared progress (PROGRESS, EV_UPGRADE), the car's and the lightning's hits, hits on breakables, PICKUPS'
// second bit array, EV_PICKUP's way, and COUNTERS (the challenges' counts and texts); 8: the build ID from
// the shared code instead of the commit (tools/coop_id.cmake), one for every platform, and O, I and L read
// as 0 and 1 in a join code; 9: one world for both games (docs/MULTIPLAYER.md 15): the host's save block of
// a level at every load of it by the guest (LEVEL_BLOCK, EV_LEVEL_STATE_REQ, EV_LEVEL_STATE_ACK), shared
// platforms' collision (WF_SOLID), the level's state table (LEVEL_STATE), the guest's button presses
// (EV_PRESS, EV_PRESS_ACK), and Join level from the title (SAVE_PART, EV_JOIN_REQ, EV_JOIN_ACK, PS_TITLE);
// 10: the port's 0.9.4 game (the Xbox extras, GameCube files), and the host's choices for the extras that
// change what a level does or when, which the guest takes for the session (EV_EXTRAS); 11: EV_EXTRAS
// carries the host's cheats (iCheatsShared), which the guest gives back when the session ends; 12: the
// 0.9.9 game, and the record's port word carries the Developer tab's two switches and Enhancements >
// Gameplay changes (kCheatsPortBits); 13: the record's version 2, four bytes longer, whose last word
// carries Enhancements > Challenges (kCheatsChallengeBits), and the 0.9.9 game with the challenge and
// replay options; 14: the bash momentum's, the smash cancel's and the air bash's bits in the record's
// port word (kCheatsPortGameplay, kCheatsPortAirBash), the time trial ghost's bests and ghosts
// (GHOST, docs/GHOST.md), the record's version 3, eight bytes longer: the 0.9.9 port cheats (kCheatsSwitchBits, kCheatsValueBits), and EV_EXTRAS's player options
// word (kPlayerOpts*, docs/MULTIPLAYER.md 20). 14 was never published, so it changed in place; the
// build ID (tools/coop_id.cmake) tells the builds apart; 15: the guest's hits on the host's movers and
// on the state table's plain objects and platforms that do something when hit (EV_THING_HIT,
// docs/MULTIPLAYER.md 15.12), answered for the state table's with EV_PRESS_ACK; 16: the host's talk
// boxes (EV_TALK: start, each step with its answer, end) and story movies (EV_MOVIE: start, end) for
// the guest to follow (docs/MULTIPLAYER.md 21.3, 21.4); 17: the SpongeBowl's instant bowling and
// multiple balls in the record's port word (kCheatsPortBowl, bits 13 and 14; docs/MULTIPLAYER.md 19);
// 18: each player's SpongeBowl balls for the other's screen (BOWLS, docs/MULTIPLAYER.md 22); 19: 18's
// messages and PLAYER_STATE's `rot` and `lean`, the sender's model's whole orientation and its root
// animation's two blend weights, so the partner's Patty Wagon (and sled) is drawn tilted and leaning
// as its own player sees it (docs/MULTIPLAYER.md 23), and the host's answer to the guest's hit on a
// crate (EV_HIT_ANSWER), so the guest's slide goes on through a crate the host breaks and stops at one
// it keeps (docs/MULTIPLAYER.md 24). Those two were built apart, each calling itself 17, which 17
// and 18 already name; 19 is the first number with all of them (docs/MULTIPLAYER.md 25). v099-c3-talks,
// built apart from 16 as well, called its format 17 too: only a host's talk that does something goes to
// the guest, whatever the distance, and EV_TALK's start carries its text (the text asset's ID in `bits`);
// the host's PLAYER_STATE says while that talk runs (PS_TALK) (docs/MULTIPLAYER.md 29). 20: 19's format
// with those two talk changes, the 0.9.9 release format; 17 and 19 already name others, so the merged
// format takes the next free number (docs/MULTIPLAYER.md 31). 21: 20's format and EV_TALK's TALK_ASK,
// the guest's word that its game started a task's reminder talk, which the host leads on both
// (the owner's answer of 2026-12-08, docs/MULTIPLAYER.md 35); 21 is now the 0.9.9 release format.
enum : uint16_t
{
    kProtoVersion = 21
};
extern const uint8_t kMagic[4]; // "TSCP"

enum : uint16_t { kDefaultPort = 2171 };

enum : size_t
{
    kMaxDatagram = 1200,  // never sent larger; anything larger received is dropped unread
    kRecvBuffer = 2048,   // what a receive reads into, so an oversized datagram is seen as such
    kPreHeader = 7,       // magic[4] version u16 type u8
    kHelloSize = 1200,    // HELLO is padded to the maximum: replies are never larger than requests
    kTagSize = 16,        // truncated HMAC-SHA256 on every session packet
    kDataHeader = 17,     // type u8, session u32, seq u32, ack u32, ack_bits u32
    kMaxPayload = kMaxDatagram - kDataHeader - kTagSize,
    kBuildIdSize = 16,
    kHashSize = 32,
    kNonceSize = 16,
    kSaltSize = 16,
    kCookieSize = 32,
    kProofSize = 32,
    kMaxName = 16,
    kMaxPassword = 63,
    kMaxPlayers = 2,
    kPlayerStateSize = 53,  // protocol 19: 43 + rot (8) + lean (2)
    // M2 (docs/MULTIPLAYER.md 5.3)
    kMaxNetIds = 1024,       // things in one level's shared table
    kMaxSnapEntries = 96,    // entries in one SNAPSHOT
    kSnapHeaderSize = 24,    // SNAPSHOT before its entries
    kSnapBaseWindow = 64,    // a base at most this many snapshots back
    kSnapAckSize = 4,
    // The most a SNAPSHOT body is made of: with its own 3-byte message header,
    // a PLAYER_STATE (56), a PING and a PONG (7 each), a STALL (5) and a
    // REL_ACK (5) it stays under kMaxPayload. The host's builder takes less
    // when EVENTs or PICKUPS go in the same datagram (iCoopWorld.cpp).
    // Protocol 19 took 10 bytes off it for PLAYER_STATE's rot and lean.
    kSnapBodyMax = 1084,
    // M3 (docs/MULTIPLAYER.md 6.3)
    kMaxEventsPerMsg = 8,    // events in one EVENT
    kEventHeaderSize = 3,    // EVENT before its events: first u16, count u8
    kMaxPickups = 1024,      // pickups in one level's pickup table
    kPickupsHeaderSize = 10, // PICKUPS before its bits: scene u32, table u32, count u16
    kProgressSize = 20, // PROGRESS (protocol 7)
    kCountersHeaderSize = 11, // COUNTERS before its entries: scene, table, three counts
    kCounterEntrySize = 3, // index u8, value i16
    // M4 (docs/MULTIPLAYER.md 7)
    kMaxShows = 256,         // cutscenes and camera fly-throughs in one level's show table
    // Protocol 16 (docs/MULTIPLAYER.md 21.3, 21.4)
    kMaxTalks = 256,         // talk boxes in one level's talk table
    kMaxTalkSteps = 4096,    // EV_TALK's step number, at most
    kMaxMovies = 256,        // EV_MOVIE's movie number (the game's eFMVFile), below this
};

enum : uint16_t { kNoThing = 0xFFFF }; // EV_DAMAGE: no shared enemy behind the hit

enum : uint32_t { kMinIters = 10000, kMaxIters = 1000000, kDefaultIters = 100000 };

static const float kWorldLimit = 100000.0f;
static const float kAnimTimeLimit = 600.0f;
static const float kPushLimit = 200.0f; // EV_DAMAGE DK_PUSH: a knockback velocity, units a second, per axis

enum PktType : uint8_t
{
    PKT_HELLO = 1,     // guest to host
    PKT_CHALLENGE = 2, // host to guest
    PKT_AUTH = 3,      // guest to host
    PKT_WELCOME = 4,   // host to guest
    PKT_REJECT = 5,    // host to guest
    PKT_DATA = 0x80,   // both, after the handshake
};

enum RejectReason : uint8_t
{
    REJ_VERSION = 1,
    REJ_BUILD = 2,
    REJ_ASSETS = 3,
    REJ_FULL = 4,
    REJ_PASSWORD = 5,
    REJ_BLOCKED = 6,
    REJ_BUSY = 7,
    REJ_END
};

// The refusal in plain words, for the Co-op tab. Constant strings only.
const char* reject_text(uint8_t reason);

// The build ID both games compare: the first 16 bytes of SHA-256 over the
// shared code's fingerprint (tools/coop_id.cmake, "unknown" without git) and
// kProtoVersion. test_salt gives a different one (TSSM_TEST_COOP_BUILD_SALT).
void build_id(const char* coop_id, bool test_salt, uint8_t out[kBuildIdSize]);
// The co-op version code the Co-op tab and the log show: the ID's first 4
// bytes in lower-case hex.
void version_code(const uint8_t id[kBuildIdSize], char out[9]);

// A join code or password as both sides hash it: spaces, tabs and dashes
// dropped, letters upper case, and O read as 0, I and L as 1 (the codes'
// alphabet has none of the three). FALSE when empty or over kMaxPassword.
bool normalize_code(const char* in, char* out, size_t out_size);

enum MsgType : uint8_t
{
    MSG_INPUT = 1,        // reserved (later milestones): rejected
    MSG_PLAYER_STATE = 2, // both
    MSG_SNAPSHOT = 3,     // host to guest (M2)
    MSG_EVENT = 4,        // both (M3): reliable, ordered game events (EV_*)
    MSG_REL_ACK = 5,      // both (M3): the next event id the sender expects
    MSG_SNAP_ACK = 6,     // guest to host (M2)
    MSG_PING = 7,         // both
    MSG_PONG = 8,         // both
    MSG_DISCONNECT = 9,   // both
    MSG_STALL = 10,       // both (M2): the sender's game has not run a frame for this long
    MSG_PICKUPS = 11,     // host to guest (M3): which of the level's pickups are taken on the host
    MSG_PROGRESS =
        12, // host to guest (protocol 7): the shared progress (tokens, shiny objects, moves)
    MSG_COUNTERS = 13, // host to guest (protocol 7): counters a text shows, and texts
    MSG_LEVEL_BLOCK = 14, // host to guest (protocol 9): the host's save block of a level the guest asked for
    MSG_LEVEL_STATE = 15, // host to guest (protocol 9): one part of the level's state table as the host has it
    MSG_SAVE_PART = 16, // host to guest (protocol 9, Join level): a part of the host's save the guest asked for
    MSG_GHOST = 17, // both (protocol 14): one message of the time trial ghost's exchange, and how far the partner's came
    MSG_BOWLS = 18, // both (protocol 18): the sender's SpongeBowl balls, with its PLAYER_STATE
    MSG_END
};

enum DisconnectReason : uint8_t
{
    DC_QUIT = 1,
    DC_KICKED = 2,
    DC_TIMEOUT = 3,
    DC_PROTOCOL = 4,
    DC_STALLED = 5, // the sender's game stopped running frames for longer than kStallLimit
    DC_END
};

enum class Role { Host, Client }; // who SENT the payload being parsed

// ---------------------------------------------------------------------------
// Handshake messages

struct Hello
{
    uint16_t version;
    uint8_t client_nonce[kNonceSize]; // frozen prefix: offsets 7..22 in every version
    uint8_t build_id[kBuildIdSize];
    uint8_t asset_hash[kHashSize];
};

struct Challenge
{
    uint8_t client_nonce[kNonceSize]; // echo: an off-path spoofer does not know it
    uint8_t cookie[kCookieSize];
    uint32_t cookie_time;
    uint8_t salt[kSaltSize];
    uint32_t iters;
    uint8_t host_nonce[kNonceSize];
};

struct Auth
{
    uint8_t client_nonce[kNonceSize];
    uint8_t host_nonce[kNonceSize];
    uint8_t cookie[kCookieSize];
    uint32_t cookie_time;
    uint8_t build_id[kBuildIdSize];
    uint8_t asset_hash[kHashSize];
    uint8_t name_len;
    char name[kMaxName + 1];
    uint8_t proof[kProofSize];
};

struct Welcome
{
    uint32_t session_id;
    uint8_t slot;
    uint8_t name_len;
    char name[kMaxName + 1];
    uint8_t proof[kProofSize];
};

struct Reject
{
    uint16_t version; // the host's, so "update your game" can say which
    uint8_t client_nonce[kNonceSize];
    uint8_t reason;
};

// Names: 1..16 of [A-Za-z0-9 _.-], no leading/trailing space. Shown as text,
// never used as a path, a format string, or a key.
bool name_valid(const char* s, size_t n);

size_t encode_hello(uint8_t* out, size_t cap, const Hello& m);
size_t encode_challenge(uint8_t* out, size_t cap, const Challenge& m);
size_t encode_auth(uint8_t* out, size_t cap, const Auth& m);
size_t encode_welcome(uint8_t* out, size_t cap, const Welcome& m);
size_t encode_reject(uint8_t* out, size_t cap, const Reject& m);

// Header only: magic, version, type. False if not ours.
bool peek_pre(const uint8_t* d, size_t n, uint16_t* version, uint8_t* type);
// The version-independent HELLO prefix, for replying REJECT_VERSION.
bool peek_hello_nonce(const uint8_t* d, size_t n, uint8_t nonce[kNonceSize]);

bool parse_hello(const uint8_t* d, size_t n, Hello* m);
bool parse_challenge(const uint8_t* d, size_t n, Challenge* m);
bool parse_auth(const uint8_t* d, size_t n, Auth* m);
bool parse_welcome(const uint8_t* d, size_t n, Welcome* m);
bool parse_reject(const uint8_t* d, size_t n, Reject* m);

// ---------------------------------------------------------------------------
// Session payload messages

enum : uint8_t
{
    PS_VISIBLE = 1 << 0,
    PS_SPECIAL = 1 << 1,  // bungee, cruise bubble, out of bounds, slide, car, Spongeball, boulder
    PS_PAUSED = 1 << 2,
    PS_CUTSCENE = 1 << 3,
    PS_DEAD = 1 << 4,     // dead or respawning
    // Protocol 9: the sender's game is at the title screen, in no level: the
    // scene is 0 and no other flag is set; the rest of the state means nothing.
    PS_TITLE = 1 << 5,
    // Protocol 20: the host's talk that the guest sees runs (EV_TALK); from
    // the host only.
    PS_TALK = 1 << 6,
    PS_FLAG_MASK = 0x7F,  // bit 7 reserved, zero
};

enum : uint8_t
{
    CHAR_SPONGEBOB = 0,
    CHAR_PATRICK = 1,
    CHAR_END
};

enum : uint8_t { kPlayerHealthMax = 32 };

// PLAYER_STATE's `model` (M4): which of the game's 27 player models (the
// game's ePlayerEnum: SpongeBob's eleven outfits, Patrick's eleven, the three
// SpongeBob-and-Patrick slide models, the Patty Wagon, the Spongeball) the
// sender's player is drawn with, or kModelUnknown. The receiver draws the
// partner with its own copy of that model when its level has it loaded.
enum : uint8_t
{
    kModelEnd = 27,
    kModelUnknown = 0xFF,
};

// EV_LOOK's costumes: 0 is the game's own outfit (the level's), 1..4 the
// extras costumes of that character, in the order of the game's own list
// (docs/MULTIPLAYER.md 7.4).
enum : uint8_t { kCostumeChoices = 5 };

// PLAYER_STATE: the sender's own player, 30 times a second (4.4).
struct PlayerState
{
    uint8_t slot;       // 0 host, 1 guest; the session layer checks it is the sender's
    uint32_t frame;     // the sender's frame counter: newest wins (frame_newer)
    uint32_t scene;     // the 4-character scene ID, each byte A-Z or 0-9; 0 with PS_TITLE
    uint8_t character;  // CHAR_*
    uint8_t flags;      // PS_*
    float pos[3];       // finite, |v| <= kWorldLimit
    uint16_t yaw;       // 65536 = full turn
    int16_t vel[3];     // hundredths of a unit per second
    uint32_t anim;      // xAnimState::ID, or the SpongeBall's packed pitch and roll (model 26)
    float anim_time;    // finite, 0..kAnimTimeLimit
    uint8_t health;     // <= kPlayerHealthMax
    uint16_t parts;     // bit i: model i of the character's chain is visible
    uint8_t model;      // M4: below kModelEnd, or kModelUnknown
    // Protocol 19 (docs/MULTIPLAYER.md 23): the model's orientation, a
    // quaternion (x, y, z, w) scaled to 32767 as SE_ROT's, no -32768; or all
    // zero: none (drawn upright, turned by `yaw`, as before).
    int16_t rot[4];
    // Protocol 19: the root animation's two blend weights
    // (xAnimSingle::BilinearLerp, 0..3.98) in 64ths: the Patty Wagon's lean
    // into a turn and its jump, the sled's lean, a character's run.
    uint8_t lean[2];
};

static const float kLeanScale = 64.0f; // PLAYER_STATE's lean: steps per unit

bool scene_valid(uint32_t scene);

// Serial-number comparison (RFC 1982 style) of two frame counters: true when
// `a` is after `b`, across a wrap.
inline bool frame_newer(uint32_t a, uint32_t b) { return (int32_t)(a - b) > 0; }

// --- SNAPSHOT (M2, docs/MULTIPLAYER.md 5.3) -----------------------------------

enum : uint8_t
{
    SE_POS = 1 << 0,   // f32 x 3
    SE_ROT = 1 << 1,   // i16 x 4: a quaternion scaled to 32767
    SE_ANIM = 1 << 2,  // u32 state ID + f32 time
    SE_FLAGS = 1 << 3, // u8 WF_*
    SE_ALPHA = 1 << 4, // u8
    SE_MASK = 0x1F,    // bits 5-7 reserved, zero
};

enum : uint8_t
{
    WF_SHOWN = 1 << 0,
    WF_ENABLED = 1 << 1,
    WF_BROKEN = 1 << 2,
    WF_STILL = 1 << 3,   // its animation is not running on the host (not updated, or stopped)
    WF_DEATHS = 3 << 4,  // how many death effects it has played, modulo 4
    WF_DEATHS_SHIFT = 4,
    WF_SOLID = 1 << 6,   // protocol 9: players collide with it (platforms, pendulums, breakables, enemies)
    WF_MASK = 0x7F,      // bit 7 reserved, zero
};

enum : uint8_t
{
    SNAP_COMPLETE = 1 << 0, // nothing that changed was left out for room
    SNAP_FLAG_MASK = 0x01,
};

struct SnapEntry
{
    uint16_t id;   // net ID: < Snapshot::things, ascending within a snapshot
    uint8_t mask;  // SE_*, not 0
    float pos[3];  // SE_POS: finite, |v| <= kWorldLimit
    int16_t rot[4]; // SE_ROT: x y z w, each in [-32767, 32767], not all zero
    uint32_t anim; // SE_ANIM: an xAnimState::ID, looked up by the receiver
    float anim_time; // SE_ANIM: finite, 0..kAnimTimeLimit
    uint8_t flags; // SE_FLAGS: WF_*
    uint8_t alpha; // SE_ALPHA
};

struct Snapshot
{
    uint32_t scene;   // scene_valid
    uint32_t table;   // the hash of the level's shared table
    uint16_t things;  // the table's length: 1..kMaxNetIds
    uint32_t seq;     // not 0
    uint32_t base;    // 0, or before seq by 1..kSnapBaseWindow (serial order)
    uint32_t host_ms; // the host's clock
    uint8_t flags;    // SNAP_*
    uint8_t count;    // 0..kMaxSnapEntries
    SnapEntry e[kMaxSnapEntries];
};

// The bytes one entry takes on the wire (2 + 1 + its fields).
size_t snap_entry_size(uint8_t mask);

// --- EVENT, REL_ACK, PICKUPS (M3, docs/MULTIPLAYER.md 6.3) ---------------------

enum EventType : uint8_t
{
    EV_HIT = 1,    // guest to host: the guest's attack hit a shared enemy (a claim the host checks)
    EV_DAMAGE = 2, // host to guest: an enemy's attack hit the guest (the guest's game applies it)
    EV_PICKUP = 3, // guest to host: the guest touched a shared pickup (a claim the host checks)
    EV_GRANT = 4,  // host to guest: the answer to an EV_PICKUP
    // M4 (docs/MULTIPLAYER.md 7)
    EV_LEVEL = 5,  // host to guest: the host is going to the level `scene`
    EV_READY = 6,  // guest to host: the guest has loaded `scene` and waits to start it
    EV_GO = 7,     // host to guest: the host starts `scene` now
    EV_SHOW = 8,   // host to guest: a cutscene or fly-through of `scene` started or ended on the host
    EV_LOOK = 9,   // either side: the sender's character and costumes
    // Protocol 7
    EV_UPGRADE =
        10, // guest to host: the guest's game would give its player a move (a claim the host checks)
    EV_UPGRADE_ACK = 11, // host to guest: the answer to an EV_UPGRADE
    // Protocol 9 (docs/MULTIPLAYER.md 15)
    EV_LEVEL_STATE_REQ = 12, // guest to host: send the save block of `scene` (`id`: the request's number, not 0)
    EV_LEVEL_STATE_ACK = 13, // guest to host: the LEVEL_BLOCK `id` of `scene` came (`kind`: LBA_*)
    EV_PRESS = 14, // guest to host: the guest's player pressed button `id` of the state table `table` (a claim
                   // the host checks)
    EV_PRESS_ACK = 15, // host to guest: the answer to an EV_PRESS (`kind`: PRA_*)
    EV_JOIN_REQ = 16, // guest to host, at its title: send this game your save's parts, to join you (`scene`: your
                      // level as this game saw it; `id`: the request's number, not 0)
    EV_JOIN_ACK = 17, // guest to host: the SAVE_PARTs of request `id` came (`scene`: theirs; `kind`: LBA_*)
    // Protocol 10
    EV_EXTRAS = 18, // host to guest: the host's Xbox extras that change what a level does or when (`kind`: its
                    // settings now, XB_*; `level`: the ones its level `scene` loaded with; `scene` 0 at its title)
    // Protocol 15
    EV_THING_HIT = 19, // guest to host: the guest's attack hit thing `id` of the table `level` says (THT_*),
                       // whose hash is `table`, with the game's hit event `kind` (HE_*): a claim the host checks
    // Protocol 16
    EV_TALK = 20,  // host to guest: talk box `id` of the level's talk table (hash `table`) started, moved on
                   // (`bits`: the step's number from 1, `level`: TALKF_*) or stopped (`kind`: TALK_*)
                   // (protocol 20: a start's `bits` is its text's asset ID); guest to host, protocol 21:
                   // only TALK_ASK
    EV_MOVIE = 21, // host to guest: story movie `id` (the game's movie number) started or ended (`kind`: MOVIE_*)
    // Protocol 19
    EV_HIT_ANSWER = 22, // host to guest: after the guest's EV_HIT on crate `id` of the table `table`, whether the
                        // crate is broken or whole on the host now (`kind`: HA_*)
    EV_END
};

// EV_EXTRAS's `kind` and `level`: a bit set is the Xbox version, clear the
// GameCube one (the port's [extras] settings, iExtras.h). The glow and the
// water are only drawn and are not sent.
enum : uint8_t
{
    XB_FRAME_LOCK = 1 << 0, // set: no 30 fps hold in the GameCube's held levels
    XB_SPOTLIGHTS = 1 << 1, // set: the lights the GameCube release keeps off are on
    XB_CROWDS = 1 << 2,     // set: the crowds move
    XB_MASK = 0x07,
};

// EV_EXTRAS's `cheats`: iCheats.h's iCheatsShared record (version 4), whose port
// word may have only these bits (ICHEATS_SHARED_PORT_BITS; iCoopExtras.cpp holds
// the two equal): the port's three cheats, the Developer tab's two switches
// (bits 16, 17), Enhancements > Gameplay changes' four (bits 18 to 21, protocol 12)
// and the bash momentum and Patrick's smash cancel (bits 22 and 23, protocol 14), the
// springboard bounce's percent from bit 24, 0 or 5 to 50, SpongeBob's air bash
// (bit 30, protocol 14) and the SpongeBowl's instant bowling and multiple balls (bits
// 13 and 14, protocol 17: bit 31 is left free; the port's cheats use 0 to 2). Its last word
// (protocol 13) has only kCheatsChallengeBits: Enhancements > Challenges' rings
// shown at once less one (0 to 4) in the low three bits, and four switches. Version 3
// adds two words: the 0.9.9 port cheats' switches (kCheatsSwitchBits) and their
// values: three choices in bits 0-1, 2-3 and 4-5 (No Hans and spin stall 0 to 2, player
// speed 0 or 1), and the nitro limit, 0 to 99, in bits 8-14. Version 4 adds the
// SpongeBall switch in bit 19 of the switches word.
enum : uint32_t
{
    kCheatsVersion = 4,
    kCheatsPortCheats = 0x7u,
    kCheatsPortDev = 0x3u << 16,
    kCheatsPortGameplay = 0x3Fu << 18,
    kCheatsSpringShift = 24,
    kCheatsSpringMask = 0x3Fu << 24,
    kCheatsSpringMax = 50,
    kCheatsPortAirBash = 1u << 30,
    kCheatsPortBowl = 0x3u << 13,
    kCheatsPortBits = kCheatsPortCheats | kCheatsPortDev | kCheatsPortGameplay | kCheatsSpringMask |
                      kCheatsPortAirBash | kCheatsPortBowl,
    kCheatsMultiplierMax = 2,
    kCheatsChallengeBits = 0x7Fu,
    kCheatsRingsMask = 0x7u,
    kCheatsRingsMax = 4,
    kCheatsSwitchBits = 0xFFFFFu,
    kCheatsValueBits = 0x7F3Fu,
    kCheatsChoiceMax = 2,
    kCheatsSpeedMax = 1,
    kCheatsNitroShift = 8,
    kCheatsNitroMask = 0x7Fu,
    kCheatsNitroMax = 99,
};
// TRUE for a record's port word within those bits and percents.
bool cheats_port_valid(uint32_t port);
// TRUE for a record's switches and values within those bits and ranges.
bool cheats_values_valid(uint32_t switches, uint32_t values);

// EV_EXTRAS's `bits` (protocol 14): Enhancements > Player options, iGameplayShared.h's
// word (iCoopExtras.cpp holds the two equal): the moves whose bought upgrade is turned
// off (bits 0 to 7), hold to dash (bit 8) and the Fogger size in percent (bits 16 to 24:
// 0, or 25 to 400 but not 100).
enum : uint32_t
{
    kPlayerOptsUpgradesOff = 0xFFu,
    kPlayerOptsDash = 1u << 8,
    kPlayerOptsFoggerShift = 16,
    kPlayerOptsFoggerMask = 0x1FFu << 16,
    kPlayerOptsFoggerMin = 25,
    kPlayerOptsFoggerMax = 400,
    kPlayerOptsBits = kPlayerOptsUpgradesOff | kPlayerOptsDash | kPlayerOptsFoggerMask,
};
bool player_opts_valid(uint32_t word);

// EV_PRESS's `bits`: the attacks a button is pressed with, as the game's own
// masks (zEntButton_Press's, which a button's buttonActFlags take). Nothing
// else is accepted: a pressure plate's (pressed by standing on it) is each
// game's own.
enum : uint32_t
{
    PB_MELEE = 0x1,          // SpongeBob's Karate Spin; either character's slide
    PB_BOUNCE = 0x2,         // SpongeBob landing on it (the Bubble Bounce)
    PB_BASH = 0x4,           // SpongeBob's Bash
    PB_BOWL = 0x8,           // SpongeBob's SpongeBowl
    PB_CRUISE = 0x10,        // SpongeBob's cruise bubble
    PB_BUNGEE = 0x20,        // a bungee drop onto it
    PB_THROW = 0x40,         // something Patrick threw
    PB_THROW_FRUIT = 0x80,   // a fruit Patrick threw
    PB_SLAM = 0x100,         // Patrick's Smash, or Patrick landing on it
    PB_BELLY = 0x8000,       // Patrick's belly attack
    PB_CARTWHEEL = 0x20000,  // Patrick's Cartwheel
    kPressBits = 0x281FF,
    kPressBitsSpongeBob = PB_MELEE | PB_BOUNCE | PB_BASH | PB_BOWL | PB_CRUISE | PB_BUNGEE,
    kPressBitsPatrick = PB_MELEE | PB_BUNGEE | PB_THROW | PB_THROW_FRUIT | PB_SLAM | PB_BELLY | PB_CARTWHEEL,
};

// EV_PRESS_ACK's `kind`: the host's answer.
enum PressAnswer : uint8_t
{
    PRA_DONE = 1,       // pressed on the host: its button's own links ran there
    PRA_PRESSED = 2,    // pressed already (or on its way back up)
    PRA_LEVEL = 3,      // not the host's level, or not its state table
    PRA_NOT_BUTTON = 4, // not a button of the table, or a pressure plate
    PRA_ATTACK = 5,     // not an attack of the guest's character, or not one the button takes
    PRA_OFF = 6,        // switched off, hidden or not solid on the host
    PRA_REACH = 7,      // out of the attack's reach of the button
    PRA_RATE = 8,       // more than kPressesPerSecond
    PRA_PLACE = 9,      // the press's place is not one the guest was believed at in the last few seconds
    PRA_END
};

// EV_THING_HIT's `kind` (protocol 15): the game's hit event the thing got,
// one of those its links can start on. Paddles take their own hits (not in
// either table).
enum HitEvent : uint8_t
{
    HE_HIT = 1,       // eEventHit, any attack's (zEntPlayer sends it with { 1, 9 } before the attack's own)
    HE_MELEE = 2,     // eEventHit_Melee: SpongeBob's Karate Spin, Patrick's belly, a slide
    HE_BOUNCE = 3,    // eEventHit_BubbleBounce
    HE_BASH = 4,      // eEventHit_BubbleBash
    HE_BOWL = 5,      // eEventHit_BubbleBowl
    HE_SLAM = 6,      // eEventHit_PatrickSlam
    HE_THROW = 7,     // eEventHit_Throw
    HE_CRUISE = 8,    // eEventHit_Cruise
    HE_CARTWHEEL = 9, // eEventHit_Cartwheel
    HE_END
};

// EV_THING_HIT's `level`: which of the level's tables `id` is a place in.
enum : uint8_t
{
    THT_WORLD = 0, // the shared table (a mover the host owns; < kMaxNetIds)
    THT_STATE = 1, // the state table (a plain object or platform of each game's own; < kMaxStateThings)
    THT_END
};

// EV_LEVEL_STATE_ACK's `kind`: what the guest's game did with the block (and
// EV_JOIN_ACK's: with the save parts).
enum : uint8_t
{
    LBA_TAKEN = 1,   // checked and loaded
    LBA_REFUSED = 2, // failed a check (another level layout, a value out of range): this game's own was used
    LBA_END
};

// EV_SHOW: what happened to show `id` of the level's show table.
enum ShowKind : uint8_t
{
    SHOW_CUTSCENE_START = 1,
    SHOW_CUTSCENE_END = 2,
    SHOW_FLY_START = 3,
    SHOW_FLY_END = 4,
    SHOW_END
};

// EV_TALK (protocol 16): what happened to talk box `id` of the level's talk table.
enum TalkKind : uint8_t
{
    TALK_START = 1, // `bits` the text's asset ID (0: the box's own text), `level` 0 (protocol 20)
    TALK_STEP = 2,  // the box's wait moved on: `bits` the step's number (1..kMaxTalkSteps), `level` TALKF_*
    TALK_STOP = 3,  // `bits` the steps it took, `level` 0
    // Protocol 21 (docs/MULTIPLAYER.md 35), the only kind from the guest: the guest's game
    // started a task's talk that only repeats the task (a reminder) on box `id`, with the text
    // asset `bits` (not 0), `level` 0; the host may lead it, and then sends its own TALK_START.
    TALK_ASK = 4,
    TALK_END
};

// EV_TALK's `level` for TALK_STEP: how the host's wait moved on.
enum : uint8_t
{
    TALKF_YES = 1 << 0,  // a yes-or-no question answered yes
    TALKF_QUIT = 1 << 1, // the player quit the talk
    TALKF_MASK = 0x03,
};

// EV_MOVIE (protocol 16): what happened to the host's story movie `id`.
enum MovieKind : uint8_t
{
    MOVIE_START = 1,
    MOVIE_STOP = 2, // played out or skipped
    MOVIE_END
};

// EV_SHOW's `level` for SHOW_CUTSCENE_START: how the host's game started it.
enum : uint8_t
{
    SHOWF_PAUSE_MUSIC = 1 << 0, // the music pauses while it plays
    SHOWF_LOAD_NOW = 1 << 1,    // loaded at once (the game waits for it)
    SHOWF_MASK = 0x03,
};

// EV_HIT: which of the player's attacks. The game's own damage types are
// mapped to these on each side (iCoopWorld.cpp); nothing else is accepted.
enum AttackKind : uint8_t
{
    ATK_SIDE = 1,      // SpongeBob's Karate Spin; Patrick's Star Spin and belly
    ATK_BELOW = 2,     // SpongeBob's Bash
    ATK_ABOVE = 3,     // Patrick's Smash (from above)
    ATK_TOSS = 4,      // something Patrick threw
    ATK_BOWL = 5,      // SpongeBob's SpongeBowl
    ATK_CRUISE = 6,    // SpongeBob's cruise bubble
    ATK_CARTWHEEL = 7, // Patrick's Cartwheel
    ATK_SLIDE = 8,     // sliding into it
    ATK_CAR = 9, // the Patty Wagon running into it (protocol 7)
    ATK_ZAP = 10, // the upgraded SpongeBowl's lightning (protocol 7)
    ATK_END
};

// EV_DAMAGE: how the guest's game applies the hit.
enum DamageKind : uint8_t
{
    DK_PLAIN = 0, // no knockback (zEntPlayer_Damage)
    DK_FROM = 1,  // knocked back away from `pos` (zEntPlayer_DamageNPCKnockBack; `sub` its kind)
    DK_PUSH = 2,  // knocked back with the velocity `pos` (zEntPlayer_Damage with a knockback)
    DK_END
};

enum : uint8_t
{
    kDamageSubEnd = 4, // DK_FROM: the game's ePlayerNMEDamage (default, laser, projectile, particle)
    kPowerupMin = 1,   // EV_HIT: the attack's power-up level, as the game's damage table has them
    kPowerupMax = 3,
};

// EV_GRANT: the host's answer to the guest's EV_PICKUP.
enum GrantResult : uint8_t
{
    GR_YOURS = 1, // the guest took it: its game plays the pickup (and gets the health)
    GR_NO = 2,    // not taken (gone already, too far, too fast, another level)
    GR_END
};

// EV_HIT_ANSWER (protocol 19): the host's crate after the guest's hit on it.
enum HitAnswer : uint8_t
{
    HA_BROKEN = 1, // broken by this hit or before it, or breaking (no longer in the players' way)
    HA_WHOLE = 2,  // whole: the hit was refused or did not break it
    HA_END
};

// EV_PICKUP's `kind`: how the guest's game came to take it (protocol 7).
enum PickupWay : uint8_t
{
    PW_TOUCHED = 0, // its player touched one the host's game also has there
    PW_REVEALED = 1, // touched, and the guest's own game showed it (a task or challenge of its own)
    PW_GIVEN = 2, // the guest's own game gave it (a script, a race's end)
    PW_END
};

// EV_UPGRADE's `kind` and `sub` (protocol 7): a move a talk teaches (sub
// 0..7, the game's PowerUp index), or an upgrade bought in the pause menu
// (sub 0..9; 8 and 9 are SpongeBob's and Patrick's health).
enum UpgradeKind : uint8_t
{
    UPG_TAUGHT = 1,
    UPG_BOUGHT = 2,
    UPG_END
};
enum : uint8_t
{
    kPowerUps = 10,
    kMoves = 8
};

// One game event. Only the fields its type uses are on the wire; the rest are
// zero after parsing and ignored when encoding.
struct GameEvent
{
    uint16_t rel_id;  // the reliable layer's: EVENT's first id plus its place in the message
    uint8_t type;     // EV_*
    uint32_t scene;   // every type: the level it is about (scene_valid); LOOK: the sender's, or 0
    uint32_t table;   // HIT: the shared-thing table's hash; PICKUP, GRANT: the pickup table's; SHOW: the
                      // show table's; PRESS, PRESS_ACK: the state table's
    uint16_t id; // HIT: a net ID (< kMaxNetIds: an enemy, or a breakable); DAMAGE: one, or kNoThing;
    // PICKUP, GRANT: < kMaxPickups; SHOW: < kMaxShows; LEVEL_STATE_REQ, LEVEL_STATE_ACK, JOIN_REQ, JOIN_ACK:
    // the request's number, not 0; PRESS, PRESS_ACK: a thing of the state table, < kMaxStateThings
    uint8_t
        kind; // HIT: ATK_*; DAMAGE: DK_*; PICKUP: PW_*; GRANT: GR_*; SHOW: SHOW_*; LOOK: the character,
    // CHAR_*; UPGRADE, UPGRADE_ACK: UPG_*; LEVEL_STATE_ACK, JOIN_ACK: LBA_*; PRESS_ACK: PRA_*; THING_HIT: HE_*
    uint8_t level;    // HIT: kPowerupMin..kPowerupMax; THING_HIT: THT_*; DAMAGE: health taken, 1..kPlayerHealthMax; SHOW:
                      // SHOWF_* (SHOW_CUTSCENE_START only, 0 otherwise); LOOK: SpongeBob's costume,
    // < kCostumeChoices; UPGRADE_ACK: GR_YOURS (given) or GR_NO
    uint8_t sub; // DAMAGE: below kDamageSubEnd with DK_FROM, 0 otherwise; LOOK: Patrick's costume;
    // UPGRADE, UPGRADE_ACK: the PowerUp index (below kMoves for UPG_TAUGHT, kPowerUps for
    // UPG_BOUGHT)
    int16_t dir[3];   // HIT: the hit's direction scaled to 32767 (no -32768), or all zero
    float pos[3];     // HIT: where the guest drew the target; DAMAGE: DK_FROM the point, DK_PUSH the
                      // velocity (each within kPushLimit), DK_PLAIN all zero; PRESS, THING_HIT: where the
                      // guest's player was
    uint32_t bits;    // PRESS: the attack bits it pressed with, PB_* (within kPressBits, not 0);
                      // EXTRAS: the host's player options (kPlayerOptsBits, player_opts_valid)
    uint8_t cheats[36]; // EV_EXTRAS: iCheatsSharedPack's little-endian record
};

// The bytes one event of this type takes on the wire (0: not a type).
size_t event_size(uint8_t type);

// The host's checks of an EV_PRESS, pure (docs/MULTIPLAYER.md 15.5): what
// the host's game found, and the rule. `placed`: the host believed the
// guest's place at some time in the last few seconds (kPressSaidFor) and
// does now; `said` is how far the place the event gives is from the nearest
// of those places (the press's own frame may have moved the guest at once: a
// button whose links teleport the presser), `reach` how far that place is
// from the host's button.
enum : int32_t { kPressesPerSecond = 4 };
static const float kPressSaidSlack = 10.0f; // between two of the guest's states, lag
static const float kPressSlack = 3.0f;      // the button on a moving platform, lag
enum : uint32_t { kPressSaidForMs = 3000 }; // the guest's places a press is compared with
struct PressFacts
{
    bool level;     // the event's scene is the host's level, and its table the host's
    bool in_table;  // the event's id is a thing of that table
    bool button;    // a button, not a pressure plate
    uint32_t takes; // the button's buttonActFlags
    uint8_t character; // the guest's, by its newest state (CHAR_*)
    bool on, shown, solid;
    uint32_t state; // the button's state (0: ready)
    bool placed;
    float said, reach;
    bool rate; // within kPressesPerSecond (asked last, only of a press that passed the rest)
};
// The attack bits a character's attacks make.
bool press_bits_ok(uint32_t bits, uint8_t character);
// How far from a button the attacks in `bits` press it from (the farthest).
float press_reach(uint32_t bits);
// The answer, in this order: PRA_LEVEL, PRA_NOT_BUTTON, PRA_ATTACK, PRA_OFF,
// PRA_PRESSED, PRA_PLACE, PRA_REACH, PRA_RATE, PRA_DONE. `e` is an EV_PRESS
// that passed event_valid.
uint8_t press_answer(const GameEvent& e, const PressFacts& f);
const char* press_answer_text(uint8_t answer); // constant text, for the log

// The host's checks of an EV_THING_HIT, pure (protocol 15, docs/MULTIPLAYER.md
// 15.12), with PRA_* answers. `placed` and `said` as for a press (the event's
// `pos` is where the guest's player was); `reach`: how far that place is from
// the host's thing's bound.
struct ThingHitFacts
{
    bool level;    // the event's scene is the host's level, and its table the host's
    bool in_table; // the event's id is a thing of that table
    bool hittable; // a mover the host owns (THT_WORLD), or a plain object or platform (THT_STATE)
    bool linked;   // one of its links starts on that hit event
    bool on, shown;
    bool solid; // the player's attacks find it (moreFlags 0x10, or a plain object: zEntPlayer's own test)
    bool placed;
    float said, reach;
    bool rate; // within kPressesPerSecond (asked last, only of a hit that passed the rest)
};
// How far from a thing's bound the attacks behind hit event `kind` reach it
// (the farthest), as press_reach.
float thing_hit_reach(uint8_t kind);
// The answer, in this order: PRA_LEVEL, PRA_NOT_BUTTON (not a thing that
// takes hits), PRA_ATTACK (nothing of its starts on this hit), PRA_OFF,
// PRA_PLACE, PRA_REACH, PRA_RATE, PRA_DONE. `e` is an EV_THING_HIT that
// passed event_valid.
uint8_t thing_hit_answer(const GameEvent& e, const ThingHitFacts& f);
const char* thing_hit_answer_text(uint8_t answer); // constant text, for the log

// PICKUPS: bit i of `bits` set while the host's pickup i is taken (on its
// way to a player, or collected); bit i of `avail` (protocol 7) while it is
// there to be taken on the host (shown, its collision on). Never both.
struct Pickups
{
    uint32_t scene;  // scene_valid
    uint32_t table;  // the pickup table's hash
    uint16_t count;  // the table's length, 1..kMaxPickups
    uint8_t bits[kMaxPickups / 8]; // (count + 7) / 8 on the wire; the bits past count zero
    uint8_t avail[kMaxPickups / 8]; // as many again, after `bits`
};

// PROGRESS (protocol 7, host to guest): the host's save's progress, which the
// guest's game shows and plays by while it is in the session (one shared
// progress, docs/MULTIPLAYER.md 13). Fixed length, each field in its range.
struct Progress
{
    uint16_t tokens; // Goofy Goober tokens, <= kMaxTokens
    uint32_t shiny; // shiny objects (Manliness Points), any: see kMaxShiny
    uint8_t range; // upgrade points earned so far (the shiny objects' range), <= kMaxRangeIdx
    uint8_t unused; // upgrade points not spent, <= kMaxRange
    int8_t
        spent; // upgrade points spent, -kMaxRange..kMaxRange (a save can start with points to spend)
    uint8_t powerup[kPowerUps]; // moves 0..7: <= 2; 8, 9 (health): <= 3
    uint8_t chests; // this level's treasure chests found, <= kMaxChests
};
enum : uint32_t
{
    kMaxTokens = 999,
    // The game's 99,999, or the counter's limit with gameplay.manliness_max on (the
    // host's setting, which a joiner follows): a host's count and save can be past
    // 99,999, so neither PROGRESS nor PLYR refuses any value (protocol 14).
    kMaxShiny = 0xFFFFFFFFu,
    kMaxRange = 15,
    kMaxRangeIdx = 14, // the game's own cap: zRewardsMgr's table has 14 entries
    kMaxChests = 99
};
bool progress_valid(const Progress& g);

// COUNTERS (protocol 7, host to guest): the level's counters a text shows
// ("{counter:NAME}", the arenas' "N left") and the text boxes the level's
// logic for them writes ("Wave 1 Complete!"), which the guest's game shows
// as the host has them (docs/MULTIPLAYER.md 13). Both games make the same
// table of them from the level; the guest checks each value against its own
// copy's range and each text against its own list.
enum : uint32_t
{
    kMaxCounters = 32, // counters in one level's table
    kMaxTextBoxes = 8, // text boxes in it
    kMaxBoxTexts = 16, // texts one box may show
    kCounterLimit = 9999 // |value|, and the top of a counter something counts up
};
struct CounterEntry
{
    uint8_t index; // < Counters::counters, ascending within a message
    int16_t value; // -kCounterLimit..kCounterLimit
};
struct Counters
{
    uint32_t scene; // scene_valid
    uint32_t table; // the counter table's hash
    uint8_t counters; // the table's counters, 0..kMaxCounters
    uint8_t boxes; // its text boxes, 0..kMaxTextBoxes; not both 0
    uint8_t count; // entries: those that changed lately, or all; 0..counters
    CounterEntry e[kMaxCounters];
    uint8_t text[kMaxTextBoxes]; // per box: 0 not shown, k (1..kMaxBoxTexts) its list's text k
};
bool counters_valid(const Counters& c);
// The bytes a COUNTERS message (with its 3-byte message header) takes.
inline size_t counters_msg_size(unsigned count, unsigned boxes)
{
    return 3 + kCountersHeaderSize + kCounterEntrySize * count + boxes;
}
// A newer COUNTERS on top of one not taken yet: the same table's entries
// together (the newer's value where both have one) and the newer's texts;
// another table's replaces it.
void counters_merge(Counters* into, const Counters& newer);

// LEVEL_BLOCK (protocol 9, host to guest; docs/MULTIPLAYER.md 15.2): the
// host's save block of a level, which the guest's game loads the level from
// so the level starts as it is on the host. Sent only for a request of the
// guest's (EV_LEVEL_STATE_REQ, whose number it carries), and taken only for
// the newest one. The block is the game's own 400-byte save client for the
// level (xserializer.cpp), as 100 words, each little-endian on the wire.
enum : size_t
{
    kBlockWords = 100,
    kBlockBits = 32 * kBlockWords, // the game's reads stop here (xSerial::rdbit)
    kLevelBlockSize = 4 + 2 + 4 + 1 + 4 * kBlockWords,
};
enum : uint8_t
{
    LB_HAS = 1 << 0, // the host's save has a block for the level (none on a first visit)
    LB_FLAG_MASK = 0x01,
};
struct LevelBlock
{
    uint32_t scene; // scene_valid
    uint16_t req; // the guest's request number, not 0
    uint32_t layout; // layout_hash of the level's persistent things on the host's game
    uint8_t flags; // LB_*
    uint32_t w[kBlockWords]; // LB_HAS: the block, its first bit (the block's own "there is one") set;
                             // without it all zero
};
bool level_block_valid(const LevelBlock& b);
inline size_t level_block_msg_size()
{
    return 3 + kLevelBlockSize;
}

// What a level's save block holds, thing by thing, as zSceneLoad reads it
// (docs/MULTIPLAYER.md 15.2): both games list the level's persistent things in
// the level's own order with the kind of each, and the guest walks the host's
// block with its own list before its game reads a bit of it. Pure: no game
// types, so tssm_nettest checks every rule.
enum PersistKind : uint8_t
{
    PK_NONE = 0, // persistent, but zSceneLoad reads nothing for its type
    PK_BASE, // 1 bit: enabled
    PK_DISPATCHER, // 1 bit: enabled (reported: a dispatcher decides how the level starts)
    PK_ENT, // 2 bits: enabled, shown
    PK_PICKUP, // PK_ENT, its state (8 bits), a flag bit
    PK_TIMER, // 1 bit, its state (u8), the seconds left (f32)
    PK_COUNTER, // 1 bit, its state (u8), its count (s16)
    PK_BUTTON, // PK_ENT, pressed, pushing
    PK_TASKBOX, // its state (u8)
    PK_TELEBOX, // PK_ENT, open, the player's state (u32: the host's own player's; set to 0, outside)
    PK_RACETIMER, // the best time (f32)
    PK_END
};
struct PersistThing
{
    uint8_t kind; // PK_*
    uint8_t type; // the game's base type (for the hash only)
    uint32_t id; // the asset ID (for the hash only)
    float most; // PK_TIMER: the longest time the timer's asset gives (seconds plus its random range)
};
// FNV-1a over each thing's type and ID, in order.
uint32_t layout_hash(const PersistThing* t, size_t n);
enum BlockFault : uint8_t
{
    BF_OK = 0,
    BF_EXISTS, // its first bit says there is no block
    BF_OFFSET, // the screen offsets: not finite, or past 0.2 either way
    BF_PICKUP, // a pickup's state is not one state (its low 7 bits: none, or one of them)
    BF_TIMER, // a timer's state is not 0 or 1, or its time is not finite or out of its asset's range
    BF_COUNTER, // a counter's state is not 0 or 1, or its count is past kCounterLimit
    BF_TASKBOX, // a task box's state is not one of the game's (0..5, or 255: none)
    BF_TELEBOX, // a teleport box's player state is not one of the game's (0..4)
    BF_RACETIMER, // a race timer's best time is not finite or past 100000 s
    BF_KIND, // a thing of no known kind in the list
    BF_END
};
const char* block_fault_text(uint8_t fault); // constant text, for the log
// Walks `w` as zSceneLoad would read it with the things `t` (n of them) and
// checks every value field; bits past kBlockBits read as 0, as the game's
// own reads do. Returns BF_OK, or the first fault with `*at` the thing's
// index (n: before the first thing). On BF_OK: `on` (NULL, or n bytes) gets
// each PK_DISPATCHER's enabled bit (0 for the others), `bits` (may be NULL)
// how many bits the level reads (past kBlockBits: the game's own truncation),
// and a teleport box's player state is set to 0 (outside) in `w`.
uint8_t block_check(uint32_t w[kBlockWords], const PersistThing* t, size_t n, uint8_t* on, size_t* at,
                    size_t* bits);

// LEVEL_STATE (protocol 9, host to guest; docs/MULTIPLAYER.md 15.4): the
// level's state table as the host has it. Both games make the same table at
// the level's start: the things of a few kinds (buttons, triggers,
// dispatchers, scripts, timers, counters, conditionals, generators, vents,
// and the platforms and plain objects the shared table does not take) that a
// link or a script of the level points at, or that are persistent, by asset
// ID, and hash its (type, ID) list. Each thing has five on/off fields (SF_*);
// a message carries one part of the table (up to kStatePartThings things),
// each field as a bit array. Every message is the whole state of its part,
// so none is acknowledged: the host sends a part when it changed and again
// every half second, and the guest takes only the newest of each part (by
// `seq`). Nothing of it is a pointer, a size or an index into anything but
// the guest's own copy of the table, which it checks by the scene, the hash
// and the length first.
enum : size_t
{
    kMaxStateThings = 2048,  // things in one level's state table (the rest stay each game's own)
    kStatePartThings = 1024, // things in one LEVEL_STATE
    kStateParts = kMaxStateThings / kStatePartThings,
    kStateHeaderSize = 15,   // LEVEL_STATE before its bits: scene u32, table u32, things u16, part u8, seq u32
};
enum StateField : uint8_t
{
    SF_ON = 0,       // enabled (the base flag): a dispatcher's switch, a trigger, timer or script on
    SF_SHOWN = 1,    // drawn (an entity's visible flag)
    SF_SOLID = 2,    // players collide with it
    SF_ACTIVE = 3,   // a button pressed (or on its way down), a generator running
    SF_VENT_OFF = 4, // a steam vent switched off
    SF_COUNT = 5
};
enum : uint8_t { kStateFieldMask = (1u << SF_COUNT) - 1 };
struct LevelState
{
    uint32_t scene;  // scene_valid
    uint32_t table;  // the state table's hash
    uint16_t things; // the table's length, 1..kMaxStateThings
    uint8_t part;    // < level_state_parts(things): the things from part * kStatePartThings on
    uint32_t seq;    // not 0; per part, a newer one (serial order) replaces an older one
    // Field f of the part's thing i: bit i % 8 of bits[f][i / 8]. On the wire
    // each field takes (n + 7) / 8 bytes for the part's n things (fields in
    // SF_ order), the bits past n zero; the bytes past those are not sent.
    uint8_t bits[SF_COUNT][kStatePartThings / 8];
};
inline unsigned level_state_parts(unsigned things)
{
    return (things + (unsigned)kStatePartThings - 1) / (unsigned)kStatePartThings;
}
// The things in part `part` of a table of `things` (0 past its last part,
// and for a table past kMaxStateThings).
inline unsigned level_state_part_size(unsigned things, unsigned part)
{
    if (things > kMaxStateThings || part >= kStateParts)
        return 0;
    unsigned from = part * (unsigned)kStatePartThings;
    if (from >= things)
        return 0;
    unsigned n = things - from;
    return n < kStatePartThings ? n : (unsigned)kStatePartThings;
}
bool level_state_valid(const LevelState& s);
// The bytes a LEVEL_STATE (with its 3-byte message header) takes: 658 for a
// full part.
inline size_t level_state_msg_size(unsigned things, unsigned part)
{
    return 3 + kStateHeaderSize + SF_COUNT * ((level_state_part_size(things, part) + 7) / 8);
}
// Thing i of the part (i < kStatePartThings) as one byte, bit f its field f,
// and back (bits past SF_COUNT are not kept).
uint8_t level_state_get(const LevelState& s, unsigned i);
void level_state_put(LevelState* s, unsigned i, uint8_t fields);
// The guest's rule for a part that came (docs/MULTIPLAYER.md 15.4), pure:
// for each thing i of the part, `use[i]` holds the fields that mean something
// for its kind, `cur[i]` this game's own values now, `seen[i]` the host's
// values this game saw last. `full` (the first part after arriving, a reload
// or a reconnect): every field where this game differs from the host is due;
// otherwise only those whose host value changed since `seen`, so a change of
// the guest's own stays until the host changes the same thing. `due[i]` gets
// those fields OR'd in (to be set to the host's values, now in `seen[i]`);
// a field set due earlier and not done yet stays due. Returns how many things
// got a field due. The arrays hold level_state_part_size(in.things, in.part)
// bytes each.
unsigned level_state_due(const LevelState& in, bool full, const uint8_t* use, const uint8_t* cur, uint8_t* seen,
                         uint8_t* due);

// SAVE_PART (protocol 9, host to guest; docs/MULTIPLAYER.md 15.6): Join level
// from the title. A guest at its title, with no save of its own in the
// session, asks (EV_JOIN_REQ) and gets two parts of the host's save as it is
// now: its progress (the game's 'PLYR' client: tokens, shiny objects, chests,
// moves) and its menu counters ('CNTR': the task list), which its game then
// loads the host's level with. Sent only for a request of the guest's (whose
// number it carries), each part in a datagram of its own, again every 100 ms
// until the guest's EV_JOIN_ACK, 5 s at most; taken only for the newest
// request. Each part is the game's own save client, as words, each
// little-endian on the wire, of the client's exact size.
enum : size_t
{
    kPlyrWords = 82,  // the 'PLYR' client: 328 bytes (zMain.cpp's g_xser_sizeinfo)
    kCntrWords = 100, // the 'CNTR' client: 400 bytes (a client of no size of its own)
    kSavePartMaxWords = kCntrWords,
    kSavePartHeader = 2 + 1 + 4 + 4, // req u16, part u8, scene u32, layout u32
};
enum SavePartKind : uint8_t
{
    SP_PLYR = 0, // the progress
    SP_CNTR = 1, // the menu counters (the task list) and the cheats
    SP_END
};
inline size_t save_part_words(uint8_t part)
{
    return part == SP_PLYR ? (size_t)kPlyrWords : part == SP_CNTR ? (size_t)kCntrWords : 0;
}
struct SavePart
{
    uint16_t req; // the guest's EV_JOIN_REQ number, not 0
    uint8_t part; // SP_*
    uint32_t scene; // the host's level these go with (scene_valid): the guest's game goes there
    uint32_t layout; // SP_CNTR: layout_hash of the task counters as the host's game lists them; SP_PLYR: 0
    uint32_t w[kSavePartMaxWords]; // save_part_words(part) words, the first bit (the client's own "there is
                                   // one") set; the words past them zero
};
bool save_part_valid(const SavePart& s);
inline size_t save_part_msg_size(uint8_t part)
{
    return 3 + kSavePartHeader + 4 * save_part_words(part);
}

// GHOST (protocol 14, either side; docs/GHOST.md "Co-op"): the time trial
// ghost's exchange (iGhostNet.h), whose messages must arrive whole, in order and
// once. Each GHOST carries at most one of them, numbered `id` (the sender's
// count, from 0 each session), and `ack`, the next number the sender expects
// from the other side (every one before it came). `len` 0 is an
// acknowledgement alone (its `id` is then 0). A message is one iGhostNet can
// decode, BEST, WANT, PART or MODE at its exact size (ghost_body_valid); anything
// else is a protocol violation. Each GHOST goes in a datagram of its own: an
// unacknowledged message is sent again after kGhostResend, then after twice
// that, and so on up to kGhostResend << kGhostBackoff until an acknowledgement
// moves on again (a partner whose inbox stays full, at its title or stalled,
// is not sent the window four times a second for as long as it lasts), at most
// kGhostWindow are on their way at once, and a receiver takes only the next one it expects (later ones come
// again).
enum : size_t
{
    kGhostHeader = 2 + 2,  // id u16, ack u16
    kGhostMsgMax = 976,    // iGhostNet::kMaxMessage (iNetGhost.cpp holds the two equal)
    kGhostWindow = 16,     // messages sent and not acknowledged yet
    kGhostBackoff = 3,     // a resend waits at most 2^3 times the first wait
};
struct GhostMsg
{
    uint16_t id;  // with len > 0: this message's number; 0 with len 0
    uint16_t ack; // the next number the sender expects
    uint16_t len; // 0 (an acknowledgement alone), or 1..kGhostMsgMax
    uint8_t data[kGhostMsgMax];
};
// The body, one iGhostNet message: BEST, WANT or PART that iGhostNet decodes
// (iNetGhost.cpp, which links the ghost's own decoders).
bool ghost_body_valid(const uint8_t* d, size_t n);
bool ghost_msg_valid(const GhostMsg& g);
inline size_t ghost_msg_size(const GhostMsg& g)
{
    return 3 + kGhostHeader + g.len;
}

// The two ends of the GHOST link, pure (iCoop.cpp's I/O thread runs them under
// its lock; tests/nettest.cpp runs them over a lossy loopback).
struct GhostOut
{
    uint8_t data[kGhostWindow][kGhostMsgMax];
    uint16_t len[kGhostWindow];
    uint64_t sent_at[kGhostWindow]; // 0: not sent yet
    uint8_t sends[kGhostWindow];    // times sent (each wait after the second doubles: kGhostBackoff)
    uint16_t base;  // the number of the oldest unacknowledged message
    uint8_t count;  // messages queued
};
void ghost_out_reset(GhostOut* o);
// Queues one message (ghost_body_valid); FALSE when the window is full or it is
// not valid (nothing queued).
bool ghost_out_push(GhostOut* o, const uint8_t* d, size_t n);
// The partner expects `next` now: every message before it came (the others'
// waits go back to the first, kGhostBackoff). FALSE for a number past what was
// sent (nothing changes); an older one that came late changes nothing either.
bool ghost_out_ack(GhostOut* o, uint16_t next);
// The oldest message due at `now`: never sent, or sent `resend` ago or more
// (after its second sending `resend` times 2, 4, then 8 at most: kGhostBackoff;
// `now` is never 0). Fills `out` (its `ack` left to the caller) and marks it
// sent; FALSE when none is due.
bool ghost_out_next(GhostOut* o, uint64_t now, uint64_t resend, GhostMsg* out);
struct GhostIn
{
    uint16_t expect; // the next number to take
    bool ack_due;    // a message came since the last acknowledgement went out
};
void ghost_in_reset(GhostIn* in);
// A GHOST came: TRUE when its message is the next expected (the caller takes
// it; `expect` moves on). A copy of one taken, or one past a gap, is not taken
// (the sender sends it again); either way an acknowledgement is due.
bool ghost_in_offer(GhostIn* in, const GhostMsg& g);

// BOWLS (protocol 18, either side; docs/MULTIPLAYER.md 22): the sender's
// SpongeBowl balls, so the other screen draws them. Newest wins: it goes in the
// datagram of the sender's PLAYER_STATE and is taken only with a newer one; a
// PLAYER_STATE without a BOWLS says the sender has none. Each ball is the
// sender's number for that bowl (`serial`, one a release, the same while it
// rolls; ascending in a message, no repeats), BB_* flags, its model's place and
// its turn (a quaternion scaled to 32767, as SE_ROT). A ball that popped at
// the sender (a hit, its time up, set off) comes with BB_POPPED for half a
// second, so a lost datagram does not lose its pop; the receiver plays it
// once; at most kMaxBowlPops popped balls in a message. The lightning ball (BB_LIGHTNING: the newest upgraded ball, whose 16
// bolts are about it; at most one, upgraded, not popped) brings its zaps not
// landed yet: where each bolt ends, in hundredths of a unit from that ball.
// The receiver only draws: nothing it shows hits anything (the host decides
// its enemies' damage: a guest's own balls claim their hits, 6.2).
enum : size_t
{
    kMaxBowlBalls = 32,   // balls in one BOWLS
    kMaxBowlZaps = 16,    // the lightning ball's zaps (the game's own most)
    kMaxBowlPops = 16,    // balls with BB_POPPED in one BOWLS (the sender keeps its newest 16 pops)
    kBowlsHeaderSize = 6, // scene u32, count u8, zaps u8
    kBowlBallSize = 23,   // serial u16, flags u8, pos f32 x 3, rot i16 x 4
    kBowlZapSize = 6,     // i16 x 3
};
enum : uint8_t
{
    BB_UPGRADED = 1 << 0,  // the upgraded SpongeBowl's ball
    BB_LIGHTNING = 1 << 1, // its 16 bolts are about it: upgraded, not popped, one ball at most
    BB_POPPED = 1 << 2,    // it popped where it is
    BB_MASK = 0x07,        // bits 3-7 reserved, zero
};
struct BowlBall
{
    uint16_t serial;
    uint8_t flags;  // BB_*
    float pos[3];   // finite, |v| <= kWorldLimit
    int16_t rot[4]; // x y z w, each in [-32767, 32767], not all zero
};
struct Bowls
{
    uint32_t scene; // scene_valid: the sender's level
    uint8_t count;  // 1..kMaxBowlBalls
    uint8_t zaps;   // 0..kMaxBowlZaps; more than 0 only with a lightning ball
    BowlBall b[kMaxBowlBalls];
    int16_t zap[kMaxBowlZaps][3]; // hundredths of a unit from the lightning ball; not -32768
};
bool bowls_valid(const Bowls& b);
// The bytes the BOWLS message (with its 3-byte message header) takes.
inline size_t bowls_msg_size(const Bowls& b)
{
    return 3 + kBowlsHeaderSize + kBowlBallSize * (size_t)b.count + kBowlZapSize * (size_t)b.zaps;
}

// The checks the guest's game makes of the host's parts before its game reads
// a bit of them, pure (no game types), as zSceneLoad reads them (the game's
// own bit order, as block_check's). PLYR: the progress, each value within the
// game's own ranges (as PROGRESS's: tokens, shiny objects, upgrade points
// spent, moves; each level's chests at most kMaxChests, and its pickups at
// most kCounterLimit). CNTR: `counters` counters (this game's own count of
// its task counters), each with its state (0 or 1) and its count (within
// kCounterLimit), then the cheats the save keeps, which are set to 0 here:
// the game ORs them into its own, so this game keeps its own and takes none
// of the host's. Both return PF_OK, or the first fault with `*at` (may be
// NULL) the counter's index (0 for PLYR); on PF_OK `bits` (may be NULL) gets
// how many bits the game reads, and the bits past those (which the game
// never reads) are set to 0. Bits past the part read as 0, as the game's own
// reads do.
struct PlyrValues
{
    uint32_t shiny, tokens, chest_total, chest_opened;
    int16_t spent;
    uint32_t chest[20], level_pickups[20];
    uint8_t powerup[kPowerUps];
};
enum PartFault : uint8_t
{
    PF_OK = 0,
    PF_EXISTS,   // its first bit says there is none
    PF_PROGRESS, // tokens, shiny objects, the chests or the upgrade points spent out of range
    PF_PICKUPS,  // a level's pickup count past kCounterLimit
    PF_POWERUP,  // a move past 2 (health past 3)
    PF_COUNTER,  // a counter's state is not 0 or 1, or its count is past kCounterLimit
    PF_END
};
const char* part_fault_text(uint8_t fault); // constant text, for the log
uint8_t plyr_check(uint32_t w[kPlyrWords], PlyrValues* out, size_t* at, size_t* bits);
uint8_t cntr_check(uint32_t w[kCntrWords], size_t counters, size_t* at, size_t* bits);

enum : uint32_t
{
    HAS_PSTATE = 1u << MSG_PLAYER_STATE,
    HAS_SNAPSHOT = 1u << MSG_SNAPSHOT,
    HAS_SNAP_ACK = 1u << MSG_SNAP_ACK,
    HAS_PING = 1u << MSG_PING,
    HAS_PONG = 1u << MSG_PONG,
    HAS_DISCONNECT = 1u << MSG_DISCONNECT,
    HAS_STALL = 1u << MSG_STALL,
    HAS_EVENT = 1u << MSG_EVENT,
    HAS_REL_ACK = 1u << MSG_REL_ACK,
    HAS_PICKUPS = 1u << MSG_PICKUPS,
    HAS_PROGRESS = 1u << MSG_PROGRESS,
    HAS_COUNTERS = 1u << MSG_COUNTERS,
    HAS_LEVEL_BLOCK = 1u << MSG_LEVEL_BLOCK,
    HAS_LEVEL_STATE = 1u << MSG_LEVEL_STATE,
    HAS_SAVE_PART = 1u << MSG_SAVE_PART,
    HAS_GHOST = 1u << MSG_GHOST,
    HAS_BOWLS = 1u << MSG_BOWLS,
    HAS_M1_ALL = HAS_PSTATE | HAS_PING | HAS_PONG | HAS_DISCONNECT,
    HAS_ALL = HAS_M1_ALL | HAS_SNAPSHOT | HAS_SNAP_ACK | HAS_STALL | HAS_EVENT | HAS_REL_ACK |
        HAS_PICKUPS | HAS_PROGRESS | HAS_COUNTERS | HAS_LEVEL_BLOCK | HAS_LEVEL_STATE | HAS_SAVE_PART |
        HAS_GHOST | HAS_BOWLS,
    // only the host sends these
    HAS_HOST_ONLY = HAS_SNAPSHOT | HAS_PICKUPS | HAS_PROGRESS | HAS_COUNTERS | HAS_LEVEL_BLOCK |
        HAS_LEVEL_STATE | HAS_SAVE_PART,
    HAS_GUEST_ONLY = HAS_SNAP_ACK,              // only the guest sends these
};

struct Payload
{
    uint32_t has;
    PlayerState pstate;
    Snapshot snap;
    uint32_t snap_ack; // SNAP_ACK: the newest snapshot seq the guest applied; not 0
    uint32_t ping, pong;
    uint8_t disconnect_reason; // DC_*
    // STALL: how long the sender's game thread has not run a frame, in ms,
    // 1..65535 (saturated). Sent by the sender's I/O thread, which keeps the
    // session up through a stall (a held window, a hitch, a level load).
    uint16_t stall_ms;
    // EVENT (M3): ev_count (1..kMaxEventsPerMsg) events with the ids ev_first
    // on; each type only from the side that sends it.
    uint16_t ev_first;
    uint8_t ev_count;
    GameEvent ev[kMaxEventsPerMsg];
    // REL_ACK (M3): the next event id the sender expects (every one before it arrived).
    uint16_t rel_ack;
    // PICKUPS (M3, host only).
    Pickups pick;
    // PROGRESS (protocol 7, host only).
    Progress prog;
    // COUNTERS (protocol 7, host only).
    Counters cnt;
    // LEVEL_BLOCK (protocol 9, host only).
    LevelBlock blk;
    // LEVEL_STATE (protocol 9, host only).
    LevelState lst;
    // SAVE_PART (protocol 9, host only): one part a datagram.
    SavePart part;
    // GHOST (protocol 14, either side): one a datagram.
    GhostMsg ghost;
    // BOWLS (protocol 18, either side): with the sender's PLAYER_STATE.
    Bowls bowls;
};

void payload_clear(Payload* p);

// Message framing is [type u8][len u16][body], types in strictly ascending
// order (each at most once), no trailing bytes. `from` is who sent it: M1's
// four types, STALL, EVENT, REL_ACK, GHOST and BOWLS come from either side (EV_HIT and
// EV_PICKUP only from the guest, EV_DAMAGE and EV_GRANT only from the host),
// SNAPSHOT, PICKUPS, PROGRESS, COUNTERS, LEVEL_BLOCK, LEVEL_STATE and
// SAVE_PART only from the host and SNAP_ACK only from the guest.
bool parse_payload(const uint8_t* d, size_t n, Role from, Payload* out);
// Canonical encoding of a whole payload. 0 when it does not fit or a field is
// out of its range (nothing invalid is ever sent).
size_t encode_payload(const Payload& p, Role from, uint8_t* out, size_t cap);

// One PLAYER_STATE body on its own (42 bytes), for tests.
size_t encode_player_state(const PlayerState& s, uint8_t* out, size_t cap);
bool parse_player_state(const uint8_t* d, size_t n, PlayerState* s);

// One SNAPSHOT body on its own, for tests and the snapshot builder's budget.
size_t encode_snapshot(const Snapshot& s, uint8_t* out, size_t cap);
bool parse_snapshot(const uint8_t* d, size_t n, Snapshot* s);
// The bytes a SNAPSHOT body with these entries takes.
size_t snapshot_size(const Snapshot& s);

// The bytes the EVENT message (with its 3-byte message header) takes for the
// first `count` of these events, the PICKUPS message for this many pickups,
// and the PROGRESS message.
size_t event_msg_size(const GameEvent* ev, unsigned count);
size_t pickups_msg_size(uint16_t count);
inline size_t progress_msg_size()
{
    return 3 + kProgressSize;
}
// One event's rules (its type's fields), for `from` the side sending it.
bool event_valid(const GameEvent& e, Role from);
// EV_HIT's direction as a unit vector (any non-zero dir, whatever its length,
// gives length 1). FALSE, and `out` all zero, for a hit with no direction.
bool hit_dir_unit(const int16_t dir[3], float out[3]);

// The partner's look as the receiver keeps it (EV_LOOK, docs/MULTIPLAYER.md
// 7.4). A look is state: the newest one replaces the one before, so every
// look that passed event_valid is taken, however many come at once (a
// receiver back from a stall drains a whole backlog in one frame, and the
// sender sends a look only when it changes, so a dropped newest look would
// never come again). Taking one is a few stores; what a flood could make
// costly is the receiver's log, so arrivals past kLooksPerSecond in a
// second are counted for it (`over`), and the caller logs those sparingly.
enum : int32_t { kLooksPerSecond = 8 };
struct LookInbox
{
    bool known;          // a look has come this session
    uint8_t character;   // CHAR_*
    uint8_t costume[2];  // SpongeBob's, Patrick's (< kCostumeChoices)
    uint32_t scene;      // the level it was sent from, or 0
    uint64_t window_ns;  // the start of the current one-second window
    int32_t in_window;   // looks taken in it
    uint32_t over;       // looks past kLooksPerSecond in their second, this session
};
void look_inbox_reset(LookInbox* in);
// Takes `e` (an EV_LOOK) at `now_ns`. Returns TRUE when it changed what is
// known; `*over_rate` (may be NULL) says whether this look came past the
// rate (it is taken all the same).
bool look_inbox_take(LookInbox* in, const GameEvent& e, uint64_t now_ns, bool* over_rate);

// The host's extras as the guest keeps them (EV_EXTRAS, docs/MULTIPLAYER.md
// 16). State, like a look: the newest replaces the one before, and taking one
// is three stores, so every one that passed event_valid is taken.
struct ExtrasInbox
{
    bool known;      // one has come this session
    uint8_t now;     // XB_*: the host's settings
    uint8_t at_load; // XB_*: the ones the host's level loaded with
    uint32_t scene;  // that level, or 0 (the host's title)
};
void extras_inbox_reset(ExtrasInbox* in);
// Takes `e` (an EV_EXTRAS). TRUE when it changed what is known; anything else,
// or bits outside XB_MASK, changes nothing.
bool extras_inbox_take(ExtrasInbox* in, const GameEvent& e);

// The partner's level signals as the receiver keeps them (docs/MULTIPLAYER.md
// 7.2): the newest EV_READY's and EV_GO's level, apart from the event inbox
// (the game thread waits for them between levels). An EV_LEVEL to a level
// forgets an EV_GO for that same level from an earlier visit, so the trip's
// start waits for the trip's own EV_GO (events are delivered in order, so it
// comes after the EV_LEVEL); an EV_GO for another level is kept.
struct LevelSignals
{
    uint32_t ready_scene; // 0: none
    uint32_t go_scene;    // 0: none
};
void level_signals_reset(LevelSignals* s);
// TRUE when `e` was an EV_READY or EV_GO and is kept here (not for the
// inbox); every other event, an EV_LEVEL too, goes on to the inbox.
bool level_signals_take(LevelSignals* s, const GameEvent& e);

// The guest's mailboxes for the host's protocol 9 messages
// (docs/MULTIPLAYER.md 15.2, 15.4, 15.6), filled by its I/O thread and
// emptied by its game thread, pure. A LEVEL_BLOCK is taken only for the
// request the game thread waits on (its scene and number), its first copy
// only; a SAVE_PART only for the request waited on, each part once; a
// LEVEL_STATE only when it is newer (by `seq`) than the last of its part. The
// offer's answer says what became of it: IN_AGAIN, a later copy of one taken
// or a state part no newer (the host sends again until it hears back: dropped
// quietly); IN_UNASKED, one nobody waits on (another level, an older request,
// or not a valid message: the caller logs a few).
enum InboxOffer : uint8_t
{
    IN_TAKEN = 1,
    IN_AGAIN = 2,
    IN_UNASKED = 3,
};
struct BlockInbox
{
    uint32_t want_scene;  // the request waited on (0: none)
    uint16_t want_req;
    bool have;            // its block came, not taken by the game thread yet
    LevelBlock blk;
    uint32_t taken_scene; // the request the game thread took last (0: none)
    uint16_t taken_req;
};
void block_inbox_reset(BlockInbox* in);
// The game thread waits on request `req` of `scene` from now (scene 0: on
// none); a block that came for an earlier request is forgotten.
void block_inbox_expect(BlockInbox* in, uint32_t scene, uint16_t req);
uint8_t block_inbox_offer(BlockInbox* in, const LevelBlock& b);
// The block of the request waited on, once (the request is then done).
bool block_inbox_take(BlockInbox* in, LevelBlock* out);
struct PartInbox
{
    uint16_t want_req; // the request waited on (0: none)
    bool have[SP_END];
    SavePart part[SP_END];
    uint16_t taken_req; // the request the game thread took last (0: none)
};
void part_inbox_reset(PartInbox* in);
void part_inbox_expect(PartInbox* in, uint16_t req); // 0: none
uint8_t part_inbox_offer(PartInbox* in, const SavePart& p);
// Both parts of the request waited on, once both came (the request is then
// done).
bool part_inbox_take(PartInbox* in, SavePart* plyr, SavePart* cntr);
struct StateInbox
{
    bool known[kStateParts]; // a part of this number came this session; `seq` its newest
    uint32_t seq[kStateParts];
    bool have[kStateParts]; // not taken by the game thread yet
    LevelState s[kStateParts];
};
void state_inbox_reset(StateInbox* in);
uint8_t state_inbox_offer(StateInbox* in, const LevelState& s);
// The newest of a part not taken yet (the lowest part first), one a call.
bool state_inbox_take(StateInbox* in, LevelState* out);

// Data packet header (cleartext, covered by the tag).
struct DataHeader
{
    uint32_t session_id;
    uint32_t seq;
    uint32_t ack;
    uint32_t ack_bits;
};
void encode_data_header(uint8_t out[kDataHeader], const DataHeader& h);
bool parse_data_header(const uint8_t* d, size_t n, DataHeader* h);

} // namespace iNet

#endif
