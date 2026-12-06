// The Cheats tab's tables and state; see iCheats.h. No game code here: what
// reaches into the game is iCheatsGame.cpp.

#include "iCheats.h"

#include "iConfig.h"

#include <string.h>

namespace
{
    // --- the game's button codes ----------------------------------------------------
    //
    // zGameExtras.cpp's cheatList, row for row: the code (its key_code array's
    // last eight entries, the GameCube's X for XPAD_BUTTON_O and Y for
    // XPAD_BUTTON_SQUARE), the bit (flg_keep) and whether a second entry clears
    // it (flg_mode & 1). iCheatsGame.cpp checks every row against the game's
    // own table at startup and says so in the log.

    const char kUntilTitle[] = "Until you go back to the title screen.";

    const iCheatCode kCodes[] = {
        { "double_points", "Double Manliness Points", "XXYYXYYX", 0x40000, true,
          "Every Manliness Point you pick up counts twice.",
          "Until you quit the game. Entering the code a second time does not undo it, in the "
          "original either: the doubling stays." },
        { "max_health", "All health upgrades", "XXXXYXYX", 0x100, false,
          "SpongeBob's and Patrick's health goes up to six units, as if every health upgrade "
          "was bought. It does not fill your health up now.",
          "For good: it is saved with your game, and cannot be undone." },
        { "all_moves", "All moves", "YYXYXXYY", 0x20000, false,
          "Every move you have not learned yet is learned (at its first level).",
          "For good: moves are saved with your game, and cannot be undone." },
        { "all_macho_moves", "All moves, upgraded", "YYXYXXYX", 0x400000, false,
          "Every move is learned and upgraded to its Macho version.",
          "For good: moves are saved with your game, and cannot be undone." },
        { "all_tasks", "All tasks", "XYXXYXYY", 0x800000, false,
          "Every task the game has not given you yet is given, so the pause menu's task list "
          "can take you to any of them.",
          "For good: tasks are saved with your game, and cannot be undone." },
        { "spongebob_caveman", "SpongeBob: Caveman costume", "YYYYXYYY", 0x2000000, true,
          "From the next level you load, SpongeBob wears the caveman costume. It takes off "
          "SpongeBob's other costumes.",
          kUntilTitle },
        { "spongebob_ripped_shorts", "SpongeBob: Ripped Shorts costume", "YYYYXYYX", 0x4000000,
          true,
          "From the next level you load, SpongeBob wears the ripped shorts. It takes off "
          "SpongeBob's other costumes.",
          kUntilTitle },
        { "patrick_goofy_goober", "Patrick: Goofy Goober costume", "YYYYXYXY", 0x8000000, true,
          "From the next level you load, Patrick wears the Goofy Goober costume. It takes off "
          "Patrick's other costumes.",
          kUntilTitle },
        { "patrick_caveman", "Patrick: Caveman costume", "YYYYXYXX", 0x10000000, true,
          "From the next level you load, Patrick wears the caveman costume. It takes off "
          "Patrick's other costumes.",
          kUntilTitle },
    };

    const S32 kCodeCount = (S32)(sizeof(kCodes) / sizeof(kCodes[0]));

    // --- the Extras screen ---------------------------------------------------------------
    //
    // SB04.INI's "Extra" lines of type 4 and 5, named as the Extras screen
    // names them (MNUI's text).

    const iCheatExtra kExtras[] = {
        { 4, 1, "mermaid_spongebob", "Mermaid Man SpongeBob",
          "SpongeBob dressed as Mermaid Man.", true },
        { 4, 2, "plain_spongebob", "Plain Sponge SpongeBob", "SpongeBob as a plain sponge.",
          true },
        { 4, 3, "disco_patrick", "Disco Patrick", "Patrick in his disco outfit.", true },
        { 4, 4, "plain_patrick", "Plain Patrick", "Patrick's plain look.", true },
        { 5, 1, "targeting_hand", "New Targetting Hand",
          "A different hand marks what you are aiming at.", false },
        { 5, 2, "fish_hook_hand", "Fish Hook Hand",
          "A fish hook, not the hand, brings you back when you leave the level's edge.", false },
        { 5, 3, "cucaracha_horn", "La Cucaracha Horn", "The Patty Wagon's horn plays La Cucaracha.",
          false },
        { 5, 4, "long_antennas", "Long Buckethead Antennas",
          "The antennas of the bucket-headed fish are twice as long.", false },
        { 5, 5, "antenna_fountain", "Buckethead Antenna Fountain",
          "The antennas of the bucket-headed fish spray like fountains.", false },
        { 5, 6, "tiny_foggers", "Tiny Foggers", "The Fogger enemies are tiny.", false },
        { 5, 7, "magnetic_pickup", "Magnetic Pickup",
          "Pickups fly to you from four times as far away.", false },
    };

    const S32 kExtraCount = (S32)(sizeof(kExtras) / sizeof(kExtras[0]));

    // --- the port's cheats ---------------------------------------------------------------

    // The game's buttons as each platform's controller prints them, by kPadBindButtons'
    // row: what iCheatsButtonText puts in when no glyph set names them (the GameCube pad's
    // names are in docs/CHEATS.md). The tab names them by the player's chosen glyphs.
    struct ButtonName
    {
        const char* row;
        const char* name;
    };
    const ButtonName kButtonNames[] = {
#if defined(__SWITCH__) || defined(__3DS__)
        { "a", "B" },   { "b", "A" },   { "x", "Y" },     { "y", "X" },     { "lt", "ZL" },
        { "rt", "ZR" }, { "white", "L" }, { "black", "R" }, { "back", "-" },
        { "right_stick", "RS" }, { "right", "Right" },
#else
        { "a", "A" },   { "b", "B" },    { "x", "X" },     { "y", "Y" },     { "lt", "LT" },
        { "rt", "RT" }, { "white", "LB" }, { "black", "RB" }, { "back", "Back" },
        { "right_stick", "RS" }, { "right", "Right" },
#endif
    };

    const char kStuck[] = "It can take you where a level never meant you to go, and you can get "
                          "stuck: Quick death is a way out.";

    const iCheatPortInfo kPort[iCHEAT_PORT_COUNT] = {
        { "cheats.no_damage", "no_damage", "No damage",
          "Hits still knock you about, but take no health. Falling off the level and the few "
          "things that end a try at once still do.",
          NULL },
        { "cheats.fly", "fly", "Flight",
#if defined(__ANDROID__)
          "The developers' flight. Hold {white} and press {black} (on a controller; the touch "
          "controls have no white) to start and stop it. While flying you pass through walls, "
          "nothing hurts you, {y} rises, "
#else
          "The developers' flight. Hold {white} and press {black} to start and stop it. While "
          "flying you pass through walls, nothing hurts you, {y} rises, "
#endif
          "the Karate Spin button sinks, and holding a trigger flies faster.",
          "You can fly past what a level expects you to do, and into places it never meant "
          "you to reach: tasks may not start or finish, and you can get stuck. Save before "
          "you use it." },
        { "cheats.unlock_extras", "unlock_extras", "Extras without treasure chests",
          "This tab can switch every costume and function of the Extras screen on, however "
          "many treasure chests you have. The Extras screen itself still asks for the chests.",
          NULL },

        // 0.9.9: in iCheatPort's order. Each one's design, and how it differs
        // from the community code it comes from, is in docs/CHEATS.md.
        { "cheats.infinite_health", "infinite_health", "Infinite health",
          "Your health fills up again after every hit. Hits still knock you about, and a fall "
          "or a hazard that ends a try at once still does. Not the Patty Wagon's damage.",
          NULL, "Infinite health", iCHEAT_GROUP_HEALTH },
        { "cheats.moon_jump", "moon_jump", "Moon jump ({a}+{b})",
          "Hold {a} and {b} together to rise, for as long as you hold them.", kStuck,
          "Moon jump", iCHEAT_GROUP_HEALTH },
        { "cheats.super_jump", "super_jump", "Super jump ({lt}+{a})",
          "Hold {lt} and {a} while you jump to jump far higher. {lt} also centres the camera, as "
          "always.",
          kStuck, "Super jump", iCHEAT_GROUP_HEALTH },
        { "cheats.quick_death", "quick_death", "Quick death",
          "Press {lt}+{rt}+{back} together (or D-pad down, below) to lose all your "
          "health at once (in the Patty Wagon, a wreck): back to the last checkpoint without "
          "reloading the level. It costs a chance, as any fall does.",
          NULL, "Quick death", iCHEAT_GROUP_HEALTH },
        { "cheats.upgrade_points", "upgrade_points", "Infinite upgrade points",
          "You always have at least 30 unused upgrade points to spend in the upgrade window.",
          "Upgrades you buy with them are saved with your game.", "Free upgrades",
          iCHEAT_GROUP_UPGRADES },
        { "cheats.points_button", "points_button", "Points button (hold {y})",
          "Hold {y} to get Manliness Points, 120 a second, as if picked up: the cap, double "
          "points and the upgrade levels all count. Give points, next to it, gives 1,000 at once. "
          "In co-op they are your own points.",
          "The points are saved with your game. {y} also bashes, as with the original code.",
          "Points button", iCHEAT_GROUP_UPGRADES },
        { "cheats.infinite_nitros", "infinite_nitros", "Infinite nitros",
          "A Patty Wagon boost uses no nitro. A boost still needs one to start.", NULL,
          "Infinite nitros", iCHEAT_GROUP_DRIVING },
        { "cheats.nitro_far", "nitro_far", "Nitros send you far",
          "A Patty Wagon boost pushes at full strength at any speed, instead of fading out as "
          "the car gets faster.",
          NULL, "Far nitros", iCHEAT_GROUP_DRIVING },
        { "cheats.always_boost", "always_boost", "Always boosting",
          "The Patty Wagon boosts all the time, with no nitro and no {rt}. A wrecked car still "
          "stops.",
          NULL, "Always boosting", iCHEAT_GROUP_DRIVING },
        { "cheats.infinite_guitar", "infinite_guitar", "Infinite guitar time",
          "The Sonic Wave Guitar's wave never runs out: it flies until it hits something or you "
          "press {rt}.",
          NULL, "Endless guitar", iCHEAT_GROUP_DRIVING },
        { "cheats.pause_timer", "pause_timer", "Pause challenge timers",
          "The clocks of timed challenges stand still, so they never run out.", NULL,
          "Pause timers", iCHEAT_GROUP_CHALLENGES },
        { "cheats.bowl_aim", "bowl_aim", "Infinite bowling aim",
          "The SpongeBowl's wind-up lasts as long as you hold the button; let go to bowl. Its "
          "power still grows to the most.",
          NULL, "Endless bowl aim", iCHEAT_GROUP_CHALLENGES },
        { "cheats.flythrough_skip", "flythrough_skip", "Instant fly-through skips",
          "A level's fly-through can be skipped at once, not only after its first second.", NULL,
          "Skip fly-throughs", iCHEAT_GROUP_CHALLENGES },
        { "cheats.cruise_boost", "cruise_boost", "Cruise boost",
          "A SpongeBowl from a run keeps all of your speed instead of a fifth, so bowling as you "
          "run carries you along. The Sonic Wave can be fired while bowling.",
          kStuck, "Cruise boost", iCHEAT_GROUP_MOVEMENT },
        { "cheats.slippery", "slippery", "Everything is slippery",
          "Every floor is as slippery as the slipperiest in the game.", NULL, "Slippery floors",
          iCHEAT_GROUP_MOVEMENT },
        { "cheats.goo_frozen", "goo_frozen", "Goo stays frozen",
          "Goo you freeze stays frozen for good instead of melting.", NULL, "Goo stays frozen",
          iCHEAT_GROUP_OTHER },
        { "cheats.fruit_no_decay", "fruit_no_decay", "No fruit decay",
          "Fruit never rots away.", NULL, "Fruit never rots", iCHEAT_GROUP_OTHER },
        { "cheats.talk_control", "talk_control", "Move while talking",
          "You keep control while a talk box (Mindy and the others) is up, also where its text "
          "would freeze you partway through.",
          "{a} and {rt} may answer the talk box and also jump or act.", "Move while talking",
          iCHEAT_GROUP_OTHER },
        { "cheats.teleport_box", "teleport_box", "Teleport box mode",
          "The game thinks you are always in a teleport box: hits do nothing and enemies don't "
          "see you, but you can't Bash, Karate Spin, bowl or cartwheel.",
          NULL, "Teleport box mode", iCHEAT_GROUP_OTHER },
        { "cheats.spongeball_swap", "spongeball_swap", "SpongeBall swap",
          "Use the selected button to switch between SpongeBob and the SpongeBall. "
          "Switch to SpongeBob first in levels that start as Patrick and have both characters.",
          "Some routes require the level's original form.", "SpongeBall swap", iCHEAT_GROUP_CHARACTER },
        { "cheats.no_hans", "no_hans", "No Hans",
          "Hans's hand no longer brings you back when you leave the level. World's edge: only "
          "past the level's outer edge; its own out-of-bounds floors still bring Hans. "
          "Everywhere: never.",
          "Without Hans you can fall forever below a level: Quick death is a way out.",
          "No Hans", iCHEAT_GROUP_HEALTH, iCHEAT_KIND_CHOICE, "off|world_edge|all",
          "Off|World's edge|Everywhere", 2 },
        { "cheats.player_speed", "player_speed", "Player speed",
          "Double: everything you do runs twice as fast (moves, jumps, animations); the world "
          "does not. To run faster only while a button is held (the Speed Shoes), use "
          "Enhancements > Player options > Hold to dash.",
          kStuck, "Player speed", iCHEAT_GROUP_MOVEMENT, iCHEAT_KIND_CHOICE, "off|double",
          "Off|Double", (S32)ICHEATS_SHARED_VAL_SPEED_MAX },
        { "cheats.spin_stall", "spin_stall", "Spin stalling",
          "Every Karate Spin in a jump slows your fall, not only the first. Floaty: a spin stops "
          "the fall.",
          NULL, "Spin stalling", iCHEAT_GROUP_MOVEMENT, iCHEAT_KIND_CHOICE,
          "off|infinite|floaty", "Off|Every spin|Floaty", 2 },
        { "cheats.nitro_limit", "nitro_limit", "Nitro limit",
          "The most nitros the Patty Wagon can hold. Off: 10, as in the original.", NULL,
          "Nitro limit", iCHEAT_GROUP_DRIVING, iCHEAT_KIND_NUMBER, NULL, NULL,
          (S32)ICHEATS_SHARED_VAL_NITRO_MAX },
        { "cheats.character_switch", "character_switch", "Character switch",
          "Tap {white} (or D-pad up, below) to switch between SpongeBob and Patrick in levels "
          "that have both. A switch waits up to 3 seconds for a moment it can happen. In co-op, "
          "co-op's own switch is used.",
          NULL, "Switch character", iCHEAT_GROUP_CHARACTER },
    };

    const char* const kGroupNames[iCHEAT_GROUP_COUNT] = {
        "Port cheats",          "Health and survival", "Upgrades and points",
        "Driving and guitar",   "Challenges and timing", "Movement",
        "Other",                "Characters",
    };

    // A choice's index in "a|b|c", or -1.
    S32 ChoiceIndex(const char* list, const char* word)
    {
        S32 index = 0;
        const size_t n = strlen(word);
        for (const char* p = list; p != NULL && *p != '\0'; index++)
        {
            const char* bar = strchr(p, '|');
            const size_t len = bar != NULL ? (size_t)(bar - p) : strlen(p);
            if (len == n && strncmp(p, word, n) == 0)
            {
                return index;
            }
            p = bar != NULL ? bar + 1 : NULL;
        }
        return -1;
    }

    // Where a shared cheat's value is in the record: the word (0 port, 1
    // switches, 2 values, -1 none), its shift and its mask.
    struct Place
    {
        S32 word;
        S32 shift;
        U32 mask;
    };

    Place PlaceOf(S32 cheat)
    {
        Place at = { -1, 0, 0 };
        if (cheat < ICHEATS_PORT_WORD_CHEATS)
        {
            at.word = 0;
            at.shift = cheat;
            at.mask = 1;
        }
        else if (cheat <= ICHEATS_LAST_SWITCH)
        {
            at.word = 1;
            at.shift = cheat - ICHEATS_FIRST_SWITCH;
            at.mask = 1;
        }
        else if (cheat == iCHEAT_NO_HANS || cheat == iCHEAT_PLAYER_SPEED ||
                 cheat == iCHEAT_SPIN_STALL)
        {
            at.word = 2;
            at.shift = cheat == iCHEAT_NO_HANS      ? ICHEATS_SHARED_VAL_NO_HANS_SHIFT :
                       cheat == iCHEAT_PLAYER_SPEED ? ICHEATS_SHARED_VAL_SPEED_SHIFT :
                                                      ICHEATS_SHARED_VAL_SPIN_SHIFT;
            at.mask = ICHEATS_SHARED_VAL_CHOICE_MASK;
        }
        else if (cheat == iCHEAT_NITRO_LIMIT)
        {
            at.word = 2;
            at.shift = ICHEATS_SHARED_VAL_NITRO_SHIFT;
            at.mask = ICHEATS_SHARED_VAL_NITRO_MASK;
        }
        return at;
    }

    U32* WordOf(iCheatsShared* rec, S32 word)
    {
        return word == 0 ? &rec->port : word == 1 ? &rec->switches : &rec->values;
    }

    // --- what is in force ------------------------------------------------------------------

    // The one place the port's cheats are held: config.ini's as of the last
    // iCheatsApply, or the host's while one is followed.
    struct State
    {
        S32 own[iCHEAT_PORT_COUNT];
        bool following;
        iCheatsShared host;
    };

    State sState;

    const S32 kMaxRequests = 16;
    iCheatRequest sRequests[kMaxRequests];
    S32 sRequestCount;

    void Put32(U8* out, U32 v)
    {
        out[0] = (U8)v;
        out[1] = (U8)(v >> 8);
        out[2] = (U8)(v >> 16);
        out[3] = (U8)(v >> 24);
    }

    U32 Get32(const U8* in)
    {
        return (U32)in[0] | ((U32)in[1] << 8) | ((U32)in[2] << 16) | ((U32)in[3] << 24);
    }
} // namespace

S32 iCheatCodeCount()
{
    return kCodeCount;
}

const iCheatCode* iCheatCodeAt(S32 index)
{
    return index >= 0 && index < kCodeCount ? &kCodes[index] : NULL;
}

S32 iCheatCodeFind(const char* id)
{
    for (S32 i = 0; i < kCodeCount; i++)
    {
        if (strcmp(kCodes[i].id, id) == 0)
        {
            return i;
        }
    }
    return -1;
}

S32 iCheatExtraCount()
{
    return kExtraCount;
}

const iCheatExtra* iCheatExtraAt(S32 index)
{
    return index >= 0 && index < kExtraCount ? &kExtras[index] : NULL;
}

const iCheatExtra* iCheatExtraFind(S32 type, S32 id)
{
    for (S32 i = 0; i < kExtraCount; i++)
    {
        if (kExtras[i].type == type && kExtras[i].id == id)
        {
            return &kExtras[i];
        }
    }
    return NULL;
}

const iCheatExtra* iCheatExtraFindWord(const char* word)
{
    for (S32 i = 0; i < kExtraCount; i++)
    {
        if (strcmp(kExtras[i].word, word) == 0)
        {
            return &kExtras[i];
        }
    }
    return NULL;
}

const iCheatPortInfo* iCheatPortAt(iCheatPort cheat)
{
    return cheat >= 0 && cheat < iCHEAT_PORT_COUNT ? &kPort[cheat] : NULL;
}

S32 iCheatPortFind(const char* word)
{
    for (S32 i = 0; i < iCHEAT_PORT_COUNT; i++)
    {
        if (strcmp(kPort[i].word, word) == 0)
        {
            return i;
        }
    }
    return -1;
}

const char* iCheatGroupName(S32 group)
{
    return group >= 0 && group < iCHEAT_GROUP_COUNT ? kGroupNames[group] : "";
}

bool iCheatsIsShared(iCheatPort cheat)
{
    return PlaceOf(cheat).word >= 0;
}

S32 iCheatsValue(iCheatPort cheat)
{
    if (cheat < 0 || cheat >= iCHEAT_PORT_COUNT)
    {
        return 0;
    }
    const Place at = PlaceOf(cheat);
    if (sState.following && at.word >= 0)
    {
        return (S32)((*WordOf(&sState.host, at.word) >> at.shift) & at.mask);
    }
    return sState.own[cheat];
}

S32 iCheatsOwnValue(iCheatPort cheat)
{
    return cheat >= 0 && cheat < iCHEAT_PORT_COUNT ? sState.own[cheat] : 0;
}

bool iCheatsInForce(iCheatPort cheat)
{
    return iCheatsValue(cheat) != 0;
}

void iCheatsApply()
{
    for (S32 i = 0; i < iCHEAT_PORT_COUNT; i++)
    {
        const iCheatPortInfo& info = kPort[i];
        S32 v = 0;
        if (info.kind == iCHEAT_KIND_CHOICE)
        {
            // An unknown word is off.
            v = ChoiceIndex(info.choices, iConfigGetString(info.key, "off"));
            v = v < 0 ? 0 : v;
        }
        else if (info.kind == iCHEAT_KIND_NUMBER)
        {
            // "off" reads as 0; out of range is held to it.
            v = (S32)iConfigGetInt(info.key, 0);
            v = v < 0 ? 0 : v > info.max ? info.max : v;
        }
        else
        {
            v = iConfigGetBool(info.key, FALSE) != 0 ? 1 : 0;
        }
        sState.own[i] = v;
    }
}

void iCheatsButtonText(const char* text, char* out, size_t size, iCheatsButtonNamer name)
{
    if (size == 0)
    {
        return;
    }
    size_t n = 0;
    for (const char* p = text != NULL ? text : ""; *p != '\0' && n + 1 < size;)
    {
        const char* close = *p == '{' ? strchr(p, '}') : NULL;
        if (close != NULL && close - p - 1 > 0 && close - p - 1 < 16)
        {
            char row[16];
            memcpy(row, p + 1, (size_t)(close - p - 1));
            row[close - p - 1] = '\0';
            const char* shown = name != NULL ? name(row) : NULL;
            for (S32 i = 0; shown == NULL && i < (S32)(sizeof(kButtonNames) / sizeof(kButtonNames[0])); i++)
            {
                if (strcmp(kButtonNames[i].row, row) == 0)
                {
                    shown = kButtonNames[i].name;
                }
            }
            if (shown != NULL)
            {
                for (; *shown != '\0' && n + 1 < size; shown++)
                {
                    out[n++] = *shown;
                }
                p = close + 1;
                continue;
            }
        }
        out[n++] = *p++;
    }
    out[n] = '\0';
}

bool iCheatsDpadFree()
{
    return iConfigGetBool("input.dpad_move_off", FALSE) != 0;
}

bool iCheatsQuickDeathOnDpad()
{
    return iCheatsDpadFree() &&
           strcmp(iConfigGetString("cheats.quick_death_button", "lrz"), "dpad_down") == 0;
}

bool iCheatsCharSwitchOnDpad()
{
    return iCheatsDpadFree() &&
           strcmp(iConfigGetString("cheats.character_switch_button", "lb"), "dpad_up") == 0;
}

bool iCheatsSpongeBallOnDpad()
{
    return iCheatsDpadFree() &&
           strcmp(iConfigGetString("cheats.spongeball_swap_button", "rs"), "dpad_right") == 0;
}

void iCheatsAllPortOff()
{
    for (S32 i = 0; i < iCHEAT_PORT_COUNT; i++)
    {
        iConfigSet(kPort[i].key, kPort[i].kind == iCHEAT_KIND_NUMBER ? "0" : "off");
    }
    iConfigSet("cheats.enemy_health", "off");
    iCheatsApply();
}

bool iCheatsRequest(iCheatRequestKind kind, S32 value)
{
    // A guest's own points are its own (the host decides only whether the cheat is on).
    if ((sState.following && kind != iCHEAT_REQUEST_POINTS) || sRequestCount >= kMaxRequests)
    {
        return false;
    }
    sRequests[sRequestCount].kind = kind;
    sRequests[sRequestCount].value = value;
    sRequestCount++;
    return true;
}

bool iCheatsNextRequest(iCheatRequest* out)
{
    if (sRequestCount == 0)
    {
        return false;
    }
    *out = sRequests[0];
    sRequestCount--;
    memmove(&sRequests[0], &sRequests[1], sizeof(sRequests[0]) * sRequestCount);
    return true;
}

// The port's first cheats keep below the Developer tab's bits of iCheatsShared::port,
// and the 0.9.9 switches fit their word.
static_assert(ICHEATS_PORT_WORD_CHEATS <= 16, "iCheatsShared::port: the port's cheats below bit 16");
static_assert(ICHEATS_FIRST_SWITCH == ICHEATS_PORT_WORD_CHEATS &&
                  ICHEATS_SHARED_SW_BITS == (1u << ICHEATS_SWITCH_COUNT) - 1u,
              "iCheatsShared::switches: one bit per 0.9.9 switch");
static_assert(iCHEAT_NITRO_LIMIT == ICHEATS_LAST_SWITCH + 4 &&
                  iCHEAT_CHARACTER_SWITCH == iCHEAT_PORT_COUNT - 1,
              "iCheatPort: the switches, then the four values, then the character switch");

void iCheatsSharedPack(const iCheatsShared* in, U8* out)
{
    Put32(out + 0, in->version);
    Put32(out + 4, in->port);
    Put32(out + 8, in->gameFlags);
    Put32(out + 12, in->extrasOn[0]);
    Put32(out + 16, in->extrasOn[1]);
    Put32(out + 20, in->pointsMultiplier);
    Put32(out + 24, in->challenges);
    Put32(out + 28, in->switches);
    Put32(out + 32, in->values);
}

bool iCheatsSharedUnpack(const U8* in, size_t size, iCheatsShared* out)
{
    if (size < ICHEATS_SHARED_BYTES || Get32(in) != ICHEATS_SHARED_VERSION ||
        !iCheatsSharedPortValid(Get32(in + 4)) || !iCheatsSharedChallengesValid(Get32(in + 24)) ||
        !iCheatsSharedValuesValid(Get32(in + 28), Get32(in + 32)))
    {
        return false;
    }
    out->version = Get32(in + 0);
    out->port = Get32(in + 4);
    out->gameFlags = Get32(in + 8);
    out->extrasOn[0] = Get32(in + 12);
    out->extrasOn[1] = Get32(in + 16);
    out->pointsMultiplier = Get32(in + 20);
    out->challenges = Get32(in + 24);
    out->switches = Get32(in + 28);
    out->values = Get32(in + 32);
    return true;
}

void iCheatsSharedPutCheats(iCheatsShared* out)
{
    for (S32 i = 0; i < iCHEAT_PORT_COUNT; i++)
    {
        const Place at = PlaceOf(i);
        if (at.word >= 0)
        {
            *WordOf(out, at.word) |= ((U32)iCheatsValue((iCheatPort)i) & at.mask) << at.shift;
        }
    }
}

static void (*sFollowHook)(bool following);

void iCheatsSetFollowHook(void (*hook)(bool following))
{
    sFollowHook = hook;
}

void iCheatsSharedSet(const iCheatsShared* host)
{
    const bool was = sState.following;
    sState.host = *host;
    sState.following = true;
    // A joiner's own requests are not the host's choice.
    sRequestCount = 0;
    if (!was && sFollowHook != NULL)
    {
        sFollowHook(true);
    }
}

void iCheatsSharedRelease()
{
    const bool was = sState.following;
    sState.following = false;
    if (was && sFollowHook != NULL)
    {
        sFollowHook(false);
    }
}

bool iCheatsFollowing()
{
    return sState.following;
}

const iCheatsShared* iCheatsSharedFollowed()
{
    return sState.following ? &sState.host : NULL;
}
