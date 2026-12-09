#ifndef ICHEATS_H
#define ICHEATS_H

#include <types.h>

#include <stddef.h>

// PC-only: the Cheats tab's two halves (docs/CHEATS.md). Adapted from the BfBB
// PC port's iCheats. The GameCube build has none of this: the one call into it
// from game code (zGameLoop) is under PLATFORM_PC.
//
// THE GAME'S OWN CHEATS are the original's and stay the original's: its nine
// button codes (zGameExtras.cpp's cheatList) and the costumes and functions of
// its Extras screen (zMenuSB.cpp's list). The tab asks for one with
// iCheatsRequestCode or iCheatsRequestExtra; the request waits until the next
// frame of zGameLoop, where iCheatsGameFrame hands it to the game's own code
// (zGameExtras_PCEnterCheat, zMenuSB_PCToggleExtra: what a matched code and the
// Extras screen's select do). Nothing about them is in config.ini; they are
// saved, reset and forgotten exactly as the original does it. Entering a code
// with the buttons works as before and is seen by the tab, which reads the
// game's state every frame.
//
// THE PORT'S CHEATS are config.ini's [cheats] section, each off by default, and
// never part of a save. One struct holds what is in force (iCheatsInForce);
// iCheatsGameFrame applies it every frame of zGameLoop and puts back the
// original's value when one is turned off. With all of them off it writes
// nothing.
//
// CO-OP: iCheatsShared is everything here that changes how the game plays. The
// host fills one with iCheatsSharedGet and sends it; a joiner hands it to
// iCheatsSharedSet and from then on follows it (its own switches are locked,
// iCheatsFollowing) until iCheatsSharedRelease.
//
// iCheats.cpp is the tables and the state, with no game code (so
// tests/cheattest.cpp links it alone); iCheatsGame.cpp is a game unit.

// --- the game's button codes ---------------------------------------------------------

struct iCheatCode
{
    // The word for it in TSSM_TEST_CHEAT and the docs: "max_health".
    const char* id;
    const char* name;
    // The eight presses, as the GameCube's X and Y: "XXXXYXYX".
    const char* code;
    // Its bit in the game's cheat word (zGameExtras_CheatFlags).
    U32 flag;
    // TRUE when entering it again clears the bit (the costumes, double points).
    bool toggles;
    // What it does and how long it lasts, for the tab.
    const char* what;
    const char* lasts;
};

// In cheatList's order: a code's index is its row there.
S32 iCheatCodeCount();
const iCheatCode* iCheatCodeAt(S32 index);
S32 iCheatCodeFind(const char* id);

// The low 16 bits of the cheat word are what a save keeps (zGameExtras_Save).
#define ICHEATS_SAVED_FLAGS 0xFFFFu

// --- the Extras screen's costumes and functions ---------------------------------------

struct iCheatExtra
{
    // As SB04.INI's Extra lines name them: type 4 is a costume, 5 a function.
    S32 type;
    S32 id;
    // "mermaid_spongebob": TSSM_TEST_CHEAT's word.
    const char* word;
    // The Extras screen's own name for it.
    const char* name;
    const char* what;
    // TRUE when it shows at the next level load rather than at once.
    bool nextLevel;
};

S32 iCheatExtraCount();
const iCheatExtra* iCheatExtraAt(S32 index);
const iCheatExtra* iCheatExtraFind(S32 type, S32 id);
const iCheatExtra* iCheatExtraFindWord(const char* word);

// --- the port's cheats ------------------------------------------------------------------

enum iCheatPort
{
    // Hits knock the player about but take no health: the developers' switch
    // zGlobalSettings::TakeDamage, which zEntPlayer_Damage reads.
    iCHEAT_NO_DAMAGE,
    // The developers' flight: zGlobalSettings::CheatFlyToggle, with which white
    // held and black pressed (L2 and Z) starts and stops it.
    iCHEAT_FLY,
    // The tab switches the Extras screen's costumes and functions whatever the
    // treasure chest count. Not game logic by itself.
    iCHEAT_UNLOCK_EXTRAS,

    // 0.9.9: the community's codes as port cheats (docs/CHEATS.md, "More port
    // cheats"; plans/reports/port-cheats-099.md has each one's design). Switches,
    // each a bit of iCheatsShared::switches (its bit: cheat - ICHEATS_FIRST_SWITCH).
    iCHEAT_INFINITE_HEALTH,  // health refilled to the maximum, never revived at 0
    iCHEAT_MOON_JUMP,        // A+B held: rise
    iCHEAT_SUPER_JUMP,       // LT+A held: a jump's gravity is 1.0
    iCHEAT_QUICK_DEATH,      // LT+RT+Back (or D-pad down): health to 0
    iCHEAT_UPGRADE_POINTS,   // the unused upgrade points never below 30
    iCHEAT_POINTS_BUTTON,    // Y held: Manliness Points, 120 a second (and the tab's Give points)
    iCHEAT_INFINITE_NITROS,  // a boost takes no nitro
    iCHEAT_NITRO_FAR,        // a boost pushes at full strength at every speed
    iCHEAT_ALWAYS_BOOST,     // the Patty Wagon always boosts
    iCHEAT_INFINITE_GUITAR,  // the Sonic Wave never runs out
    iCHEAT_PAUSE_TIMER,      // challenge timers (zRaceTimer) stand still
    iCHEAT_BOWL_AIM,         // the bowl's wind-up never times out
    iCHEAT_FLYTHROUGH_SKIP,  // a fly-through can be skipped at once
    iCHEAT_CRUISE_BOOST,     // bowls chain, keeping their speed
    iCHEAT_SLIPPERY,         // every floor as slick as the slickest
    iCHEAT_GOO_FROZEN,       // frozen goo stays frozen
    iCHEAT_FRUIT_NO_DECAY,   // thrown fruit never rots
    iCHEAT_TALK_CONTROL,     // a talk box takes no control away
    iCHEAT_TELEPORT_BOX,     // the game thinks you are in a teleport box
    iCHEAT_SPONGEBALL_SWAP,  // switch between SpongeBob and the SpongeBall
    // Choices and numbers, in iCheatsShared::values (ICHEATS_SHARED_VAL_*).
    iCHEAT_NO_HANS,          // 0 off, 1 the world's edge only, 2 everywhere
    iCHEAT_PLAYER_SPEED,     // 0 off, 1 double (the owner's answer 6: no "hold" choice; hold to
                             // run faster is Enhancements > Player options' hold to dash)
    iCHEAT_SPIN_STALL,       // 0 off, 1 infinite, 2 floaty (and infinite)
    iCHEAT_NITRO_LIMIT,      // 0 off (10, the original), else the most nitros held
    // Each player's own, never in iCheatsShared: in co-op, co-op's own switch
    // (iCoopLook.cpp) is used instead.
    iCHEAT_CHARACTER_SWITCH, // the white button (or D-pad up) switches SpongeBob and Patrick
    iCHEAT_PORT_COUNT
};

// The first three are bits 0 to 2 of iCheatsShared::port; the switches from
// iCHEAT_INFINITE_HEALTH on are bits of iCheatsShared::switches.
#define ICHEATS_PORT_WORD_CHEATS 3
#define ICHEATS_FIRST_SWITCH iCHEAT_INFINITE_HEALTH
#define ICHEATS_LAST_SWITCH iCHEAT_SPONGEBALL_SWAP
#define ICHEATS_SWITCH_COUNT (ICHEATS_LAST_SWITCH - ICHEATS_FIRST_SWITCH + 1)

// What a cheat's setting is: on/off, one of a list of words, or a number.
enum iCheatKind
{
    iCHEAT_KIND_SWITCH,
    iCHEAT_KIND_CHOICE,
    iCHEAT_KIND_NUMBER
};

// The Cheats tab's headings for the 0.9.9 cheats.
enum iCheatGroup
{
    iCHEAT_GROUP_FIRST, // the first three, under "Port cheats"
    iCHEAT_GROUP_HEALTH,
    iCHEAT_GROUP_UPGRADES,
    iCHEAT_GROUP_DRIVING,
    iCHEAT_GROUP_CHALLENGES,
    iCHEAT_GROUP_MOVEMENT,
    iCHEAT_GROUP_OTHER,
    iCHEAT_GROUP_CHARACTER,
    iCHEAT_GROUP_COUNT
};

struct iCheatPortInfo
{
    const char* key;  // "cheats.no_damage"
    const char* word; // "no_damage"
    // name, what and caution name the game's buttons as {a}, {b}, {x}, {y}, {lt}, {rt},
    // {white}, {black}, {back} (kPadBindButtons' rows): iCheatsButtonText puts in what the
    // player's glyphs call them.
    const char* name;
    const char* what;
    // What it can do to a game in progress; NULL when nothing.
    const char* caution;
    // 0.9.9 (zero for the first three): the row's label on the 3DS, Switch and
    // Android (18 characters at most), its heading, its kind, and for a choice
    // its config words ("off|world_edge|all", the first is off) and the labels
    // shown for them, '|' between; for a number its highest value (0 is off).
    const char* shortName;
    S32 group;
    S32 kind;
    const char* choices;
    const char* choiceLabels;
    S32 max;
};

// The heading's text ("Health and survival").
const char* iCheatGroupName(S32 group);

const iCheatPortInfo* iCheatPortAt(iCheatPort cheat);
S32 iCheatPortFind(const char* word);

// What is in force: the host's while following one, else config.ini's as of the
// last iCheatsApply.
bool iCheatsInForce(iCheatPort cheat);
// The same as a number: 0 or 1 for a switch, the choice's index (0 off), or
// the number (0 off).
S32 iCheatsValue(iCheatPort cheat);
// This game's own (config.ini's), whatever a host says: the tab's rows.
S32 iCheatsOwnValue(iCheatPort cheat);
// FALSE for the cheats each co-op player keeps their own (the character switch).
bool iCheatsIsShared(iCheatPort cheat);

// The buttons, each player's own (never shared): TRUE for D-pad down (quick
// death) and D-pad up (the character switch), which are only used while
// input.dpad_move_off is on; else LT+RT+Back and the white button (LB).
bool iCheatsQuickDeathOnDpad();
bool iCheatsCharSwitchOnDpad();
bool iCheatsSpongeBallOnDpad();
// Whether the D-pad is free for them (input.dpad_move_off).
bool iCheatsDpadFree();

// `text` with each {row} (a kPadBindButtons row name: {a}, {lt}, {white}, ...) replaced by
// what `name` calls that button, or by this platform's printed name when `name` is NULL or
// gives NULL; written to out (cut at size). The tab passes the player's chosen glyphs
// (iPadPromptsButtonText).
typedef const char* (*iCheatsButtonNamer)(const char* row);
void iCheatsButtonText(const char* text, char* out, size_t size, iCheatsButtonNamer name);

// Re-reads [cheats] from the config layer. iSystemInit calls it once; the tab
// after it changes a key. They apply from the next frame of zGameLoop.
void iCheatsApply();

// Every port cheat off in the config layer (the caller saves the file) and
// applied.
void iCheatsAllPortOff();

// --- requests from the tab -------------------------------------------------------------

enum iCheatRequestKind
{
    iCHEAT_REQUEST_CODE,  // value: the code's index
    iCHEAT_REQUEST_EXTRA, // value: the row of the Extras list
    iCHEAT_REQUEST_REFILL, // the port's one-shot: health to the maximum
    // The Points button's Give points (value: the points), taken only while the Points
    // button is in force. Each player's own points, so a co-op guest may ask too.
    iCHEAT_REQUEST_POINTS
};

// What the tab's Give points button gives at a press.
#define ICHEATS_GIVE_POINTS 1000

struct iCheatRequest
{
    iCheatRequestKind kind;
    S32 value;
};

// Queues one for the next frame of zGameLoop. FALSE (and nothing queued) while
// following a host (but for iCHEAT_REQUEST_POINTS), or when the queue is full.
bool iCheatsRequest(iCheatRequestKind kind, S32 value);
// The oldest request, taken off the queue; FALSE when there is none.
bool iCheatsNextRequest(iCheatRequest* out);

// --- co-op ---------------------------------------------------------------------------------

// 2: the `challenges` word (Enhancements > Challenges), four bytes more; 3: the
// `switches` and `values` words (the 0.9.9 port cheats), eight bytes more.
#define ICHEATS_SHARED_VERSION 4u
// Room for every row of the Extras list (zMenuSB.cpp's sExtrasList[50]).
#define ICHEATS_SHARED_EXTRAS 64

// iCheatsShared::port's bits from 16 up: the Developer tab's switches the host
// decides for both games (iDevExtras.h). A record without them (0) has them off,
// and a game that reads only the bits below 16 is not changed by them, so the
// version and the 24 bytes stay as they were.
#define ICHEATS_SHARED_DEV_ALWAYS_PORTAL (1u << 16)
#define ICHEATS_SHARED_DEV_CHARACTER_SWITCH (1u << 17)
// From bit 18: Enhancements > Gameplay changes, which the host decides too
// (iGameplayShared.h): six switches, from bit 24 the springboard bounce's percent
// (0, or 5 to 50), and above it a seventh switch, the air bash (bit 30). The
// Manliness sound is only heard: each player's own. Bit 31 is left free, so the
// SpongeBowl's two switches sit in the port cheats' room below 16 (bits 13
// and 14): the port has three of those, and its 0.9.9 cheats have their
// own words (`switches`, `values`).
#define ICHEATS_SHARED_GP_MANLINESS_MAX (1u << 18)
#define ICHEATS_SHARED_GP_SLIDE_DRIVE_HEALTH (1u << 19)
#define ICHEATS_SHARED_GP_AIR_SPIN (1u << 20)
#define ICHEATS_SHARED_GP_FLOP_ON_R (1u << 21)
#define ICHEATS_SHARED_GP_BASH_MOMENTUM (1u << 22)
#define ICHEATS_SHARED_GP_SMASH_CANCEL (1u << 23)
#define ICHEATS_SHARED_GP_SPRINGBOARD_SHIFT 24
#define ICHEATS_SHARED_GP_SPRINGBOARD_MASK (0x3Fu << ICHEATS_SHARED_GP_SPRINGBOARD_SHIFT)
#define ICHEATS_SHARED_GP_SPRINGBOARD_MAX 50u
#define ICHEATS_SHARED_GP_AIR_BASH (1u << 30)
#define ICHEATS_SHARED_GP_BOWL_INSTANT (1u << 13)
#define ICHEATS_SHARED_GP_BOWL_MULTIPLE (1u << 14)
// Every bit `port` can have: what a co-op check of a record allows (iNetProto.h's
// kCheatsPortBits, which iCoopExtras.cpp holds equal to it).
#define ICHEATS_SHARED_PORT_BITS                                                  \
    (((1u << ICHEATS_PORT_WORD_CHEATS) - 1u) | ICHEATS_SHARED_DEV_ALWAYS_PORTAL | \
     ICHEATS_SHARED_DEV_CHARACTER_SWITCH | ICHEATS_SHARED_GP_MANLINESS_MAX |      \
     ICHEATS_SHARED_GP_SLIDE_DRIVE_HEALTH | ICHEATS_SHARED_GP_AIR_SPIN |          \
     ICHEATS_SHARED_GP_FLOP_ON_R | ICHEATS_SHARED_GP_BASH_MOMENTUM |              \
     ICHEATS_SHARED_GP_SMASH_CANCEL | ICHEATS_SHARED_GP_SPRINGBOARD_MASK |        \
     ICHEATS_SHARED_GP_AIR_BASH | ICHEATS_SHARED_GP_BOWL_INSTANT |                \
     ICHEATS_SHARED_GP_BOWL_MULTIPLE)

// TRUE for a `port` a host may send: no bit outside ICHEATS_SHARED_PORT_BITS, and a
// springboard percent of 0 or 5 to 50.
inline bool iCheatsSharedPortValid(U32 port)
{
    const U32 spring =
        (port & ICHEATS_SHARED_GP_SPRINGBOARD_MASK) >> ICHEATS_SHARED_GP_SPRINGBOARD_SHIFT;
    return (port & ~ICHEATS_SHARED_PORT_BITS) == 0 &&
           (spring == 0 || (spring >= 5 && spring <= ICHEATS_SHARED_GP_SPRINGBOARD_MAX));
}

// iCheatsShared::challenges (version 2): Enhancements > Challenges, which the host
// decides too (iChallengeConfig.h): the rings shown at once less one (0 to 4) in the
// low three bits, then the four switches.
#define ICHEATS_SHARED_CH_NEXT_RINGS_MASK 0x7u
#define ICHEATS_SHARED_CH_NEXT_RINGS_MAX 4u
#define ICHEATS_SHARED_CH_CHECKPOINTS (1u << 3)
#define ICHEATS_SHARED_CH_NO_TIME_LIMIT (1u << 4)
#define ICHEATS_SHARED_CH_SHOW_BOTH (1u << 5)
#define ICHEATS_SHARED_CH_BOTH_TOKENS (1u << 6)
#define ICHEATS_SHARED_CH_BITS 0x7Fu

// TRUE for a `challenges` a host may send: no bit outside ICHEATS_SHARED_CH_BITS, and
// at most five rings.
inline bool iCheatsSharedChallengesValid(U32 challenges)
{
    return (challenges & ~ICHEATS_SHARED_CH_BITS) == 0 &&
           (challenges & ICHEATS_SHARED_CH_NEXT_RINGS_MASK) <= ICHEATS_SHARED_CH_NEXT_RINGS_MAX;
}

// iCheatsShared::switches: a bit per 0.9.9 switch, from
// ICHEATS_FIRST_SWITCH (bit 0) to ICHEATS_LAST_SWITCH (bit 18).
#define ICHEATS_SHARED_SW_BITS 0xFFFFFu
// iCheatsShared::values (version 3): the 0.9.9 choices and the nitro limit.
#define ICHEATS_SHARED_VAL_NO_HANS_SHIFT 0
#define ICHEATS_SHARED_VAL_SPEED_SHIFT 2
#define ICHEATS_SHARED_VAL_SPIN_SHIFT 4
#define ICHEATS_SHARED_VAL_CHOICE_MASK 0x3u
#define ICHEATS_SHARED_VAL_CHOICE_MAX 2u
// player_speed has two choices (off, double).
#define ICHEATS_SHARED_VAL_SPEED_MAX 1u
#define ICHEATS_SHARED_VAL_NITRO_SHIFT 8
#define ICHEATS_SHARED_VAL_NITRO_MASK 0x7Fu
#define ICHEATS_SHARED_VAL_NITRO_MAX 99u
#define ICHEATS_SHARED_VAL_BITS 0x7F3Fu

// TRUE for a `switches` and `values` a host may send: no bit outside the
// switches, No Hans and spin stall 0 to 2, player speed 0 or 1 and the nitro limit 0 to 99.
inline bool iCheatsSharedValuesValid(U32 switches, U32 values)
{
    const U32 c = ICHEATS_SHARED_VAL_CHOICE_MASK;
    return (switches & ~ICHEATS_SHARED_SW_BITS) == 0 && (values & ~ICHEATS_SHARED_VAL_BITS) == 0 &&
           ((values >> ICHEATS_SHARED_VAL_NO_HANS_SHIFT) & c) <= ICHEATS_SHARED_VAL_CHOICE_MAX &&
           ((values >> ICHEATS_SHARED_VAL_SPEED_SHIFT) & c) <= ICHEATS_SHARED_VAL_SPEED_MAX &&
           ((values >> ICHEATS_SHARED_VAL_SPIN_SHIFT) & c) <= ICHEATS_SHARED_VAL_CHOICE_MAX &&
           ((values >> ICHEATS_SHARED_VAL_NITRO_SHIFT) & ICHEATS_SHARED_VAL_NITRO_MASK) <=
               ICHEATS_SHARED_VAL_NITRO_MAX;
}

struct iCheatsShared
{
    U32 version;
    // Bit per iCheatPort in force, below 16; the ICHEATS_SHARED_DEV_* and
    // ICHEATS_SHARED_GP_* bits above.
    U32 port;
    // The game's cheat word.
    U32 gameFlags;
    // Bit per row of the Extras list whose costume or function is on.
    U32 extrasOn[ICHEATS_SHARED_EXTRAS / 32];
    // globals.player.InvManlinessPointsMultiplier (the double points code
    // leaves it at 2).
    U32 pointsMultiplier;
    // The ICHEATS_SHARED_CH_* bits (version 2).
    U32 challenges;
    // The 0.9.9 port cheats: a bit per switch, and the
    // ICHEATS_SHARED_VAL_* fields.
    U32 switches;
    U32 values;
};

// 36 bytes, little-endian, whatever the platform: what goes on the wire.
#define ICHEATS_SHARED_BYTES 36
void iCheatsSharedPack(const iCheatsShared* in, U8* out);
// FALSE for another version or a short buffer; `out` is left alone then.
bool iCheatsSharedUnpack(const U8* in, size_t size, iCheatsShared* out);

// The port's cheats in force, ORed into `out`'s port, switches and values words.
void iCheatsSharedPutCheats(iCheatsShared* out);

// A joiner: follow this state from now on. Its own requests are dropped and its
// [cheats] keys wait.
void iCheatsSharedSet(const iCheatsShared* host);
void iCheatsSharedRelease();
void iCheatsGameReleaseHost();
bool iCheatsFollowing();
// Called with true when this game starts following a host and with false when it
// stops (the Codes tab: a guest's codes stop while joined). NULL for none.
void iCheatsSetFollowHook(void (*hook)(bool following));
// The state being followed, or NULL. The game side holds the game to it every
// frame of zGameLoop.
const iCheatsShared* iCheatsSharedFollowed();

// --- the game side (iCheatsGame.cpp, a game unit) --------------------------------------------

// zGameLoop, every frame, right after the original's own cheat entry
// (zGameExtras_SceneUpdate): the tab's requests, a host's state, and the port's
// cheats.
void iCheatsGameFrame();
void iCheatsSpongeBallFrame();
void iCheatsSpongeBallSceneExit();
void* iCheatsSpongeBallModelInfo();

// A host: the state to send, read from the game as it is now.
void iCheatsSharedGet(iCheatsShared* out);

// What the tab shows, read from the game as it is now.
struct iCheatsStatus
{
    // TRUE while zGameLoop is running a level: the only time a request is taken.
    bool inGame;
    U32 gameFlags;
    U32 pointsMultiplier;
    U32 chests;  // globals.player.InvTreasureChestTotal
    bool flying; // globals.player.cheat_mode
    U32 health;
    U32 maxHealth;
};
// Once per drawn frame of the tab (it also notes that a frame was drawn, which
// is how inGame is told).
void iCheatsGetStatus(iCheatsStatus* out);

// The Extras list as the game holds it: how many rows, and one row. FALSE past
// the end. A row whose type is not 4 or 5 is a movie, sound or art pack.
S32 iCheatsExtraRows();
bool iCheatsExtraRow(S32 row, S32* type, S32* id, S32* chestsNeeded, bool* on);

// --- the 0.9.9 cheats' readers for game code (iCheatsGame.cpp) -----------------------

// The most nitros the Patty Wagon holds: `original` (MAX_NITROS) unless the nitro
// limit is set.
S32 iCheatsNitroLimit(S32 original);
// The player update's time step multiplier: 2 with player speed "double", else 1.
F32 iCheatsPlayerTimeScale();
// TRUE while super jump's LT+A are held in play.
bool iCheatsSuperJumpHeld();
// The buttons the white button (LB) goes with (flight's black, the triggers, Y, and
// Back/black's Z): a press of white during which any of them is down is neither a tap nor
// a hold, for the character switch here and co-op's own (iCoopLook.cpp).
U32 iCheatsWhiteWith();

// TSSM_TEST_CHEAT and TSSM_TEST_CHEATLOG (iTestEvents.h), once per presented
// frame.
void iCheatsTestFrame(S32 frame);

#endif
