// tssm_tweaktest: the small optional changes' settings and the race timer's
// 60ths text (iTweaks.h), without the game.
//
//   tssm_tweaktest <scratch folder>
//
// What it checks:
//   - the 60ths text: whole and part seconds, minutes, a time below zero, the
//     60th a time is cut to, and a short buffer;
//   - every setting through the real config.ini layer: in the table as an
//     on/off setting that is off, written off into a new file, answered off,
//     and on once set.
//   - the draw distance (iDrawDist.h): video.draw_distance in the table with its
//     six words, written as original, read as each word, an unknown word as
//     Original, and the far plane and alpha list it gives.
//   - the developer extras (iDevExtras.h): every [developer] key in the table as
//     an on/off setting that is off, written off into a new file, answered off,
//     each on by itself, and saved; in co-op (iCheatsShared) a joiner plays with
//     the host's guitar, Always Portal and character switch and keeps its own
//     safe-area frame, the host sends its own as ICHEATS_SHARED_DEV_* bits, a
//     record without them (an older host) has them off, and the joiner's own are
//     back when the session ends.
//   - Patrick's belly flop button (iPlayerMoves.h): game.patrick_flop_button in
//     the table as attack|r, written as attack, on R only with the midair spin
//     on and the value r, saved; and the one frame an R press is kept from it.
//   - the Manliness Points cap and sound (iGameplay.h): two settings, off,
//     either on alone, and an older file with only the cap on keeps it on and
//     the sound not muted.
//
// The pad table is a stand-in here (below), as in tssm_cheattest; the config
// layer is the game's own, over a config.ini in the scratch folder.

#include "iCheats.h"
#include "iConfig.h"
#include "iConfigTable.h"
#include "iDevExtras.h"
#include "iDrawDist.h"
#include "iGameplayShared.h"
#include "iPadBind.h"
#include "iPlayerMoves.h"
#include "iTweaks.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <direct.h>
#else
#include <sys/stat.h>
#endif

// --- stand-ins ---------------------------------------------------------------------

const iPadBindButton kPadBindButtons[] = { { "a", 0, "a", "space", NULL, 0 } };
const S32 kPadBindButtonCount = 1;

const iPadBindButton* iPadBindFind(const char* name)
{
    return strcmp(name, "a") == 0 ? &kPadBindButtons[0] : NULL;
}

const char* iPadBindDescribe(const iPadBindButton*)
{
    return NULL;
}

const char* iPadBindPadDefault(const iPadBindButton* button)
{
    return button->pad;
}

// The game loop's frame count (xDebug.cpp), which iPlayerMoves.h reads.
U32 gFrameCount;

// --- checks ------------------------------------------------------------------------

static int sFailures;
static int sChecks;

#define CHECK(cond)                                                                                \
    do                                                                                             \
    {                                                                                              \
        sChecks++;                                                                                 \
        if (!(cond))                                                                               \
        {                                                                                          \
            sFailures++;                                                                           \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                 \
        }                                                                                          \
    } while (0)

static bool ReadFile(const char* path, char* out, size_t outSize)
{
    FILE* f = fopen(path, "rb");
    if (f == NULL)
    {
        return false;
    }
    size_t n = fread(out, 1, outSize - 1, f);
    out[n] = '\0';
    fclose(f);
    return true;
}

static bool Formats(F32 seconds, const char* want)
{
    char text[32];
    iTweakRaceTimerFormat(seconds, text, sizeof(text));
    if (strcmp(text, want) != 0)
    {
        printf("  %.4f s gave \"%s\", not \"%s\"\n", seconds, text, want);
        return false;
    }
    return true;
}

static void TestFormat()
{
    CHECK(Formats(0.0f, "0:00:00"));
    CHECK(Formats(1.0f, "0:01:00"));
    CHECK(Formats(0.5f, "0:00:30"));
    CHECK(Formats(59.99f, "0:59:59"));
    CHECK(Formats(60.0f, "1:00:00"));
    CHECK(Formats(75.25f, "1:15:15"));
    CHECK(Formats(605.0f + 59.0f / 60.0f, "10:05:59"));
    // Cut, not rounded: 1/120 of a second is no 60th yet.
    CHECK(Formats(1.0f / 120.0f, "0:00:00"));
    CHECK(Formats(-3.0f, "0:00:00"));

    char small[4];
    iTweakRaceTimerFormat(75.25f, small, sizeof(small));
    CHECK(strcmp(small, "1:1") == 0);
    iTweakRaceTimerFormat(75.25f, NULL, 8); // no crash
}

static void TestConfig(const char* scratch)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/config.ini", scratch);
    remove(path);

    static char env[1100];
    snprintf(env, sizeof(env), "TSSM_CONFIG=%s", path);
    putenv(env);
    iConfigLoad();

    static char text[131072];
    CHECK(ReadFile(path, text, sizeof(text)));
    CHECK(strstr(text, "[camera]") != NULL);

    const char* keys[3 + iTWEAKBOSS_COUNT] = { "video.race_timer_60ths", "input.dpad_move_off" };
    S32 n = 2;
    for (S32 i = 0; i < iTWEAKBOSS_COUNT; i++)
    {
        keys[n++] = iTweakBossCamKey((iTweakBoss)i);
    }
    CHECK(iTweakBossCamKey(iTWEAKBOSS_COUNT) == NULL);
    CHECK(!iTweakBossCamOff(iTWEAKBOSS_COUNT));

    for (S32 i = 0; i < n; i++)
    {
        const iConfigSetting* row = iConfigTableFind(keys[i]);
        CHECK(row != NULL && row->kind == ICONFIG_BOOL && strcmp(row->value, "off") == 0 &&
              row->comment != NULL);
        char line[96];
        snprintf(line, sizeof(line), "%s = off", strchr(keys[i], '.') + 1);
        CHECK(strstr(text, line) != NULL);
        CHECK(iConfigGetBool(keys[i], TRUE) == FALSE);
    }
    for (S32 i = 0; i < iTWEAKBOSS_COUNT; i++)
    {
        CHECK(!iTweakBossCamOff((iTweakBoss)i));
    }
    CHECK(!iTweakRaceTimer60ths());
    CHECK(!iTweakDpadMoveOff());

    // Each on by itself.
    iConfigSet("video.race_timer_60ths", "on");
    CHECK(iTweakRaceTimer60ths() && !iTweakDpadMoveOff());
    iConfigSet("input.dpad_move_off", "on");
    CHECK(iTweakDpadMoveOff());
    for (S32 i = 0; i < iTWEAKBOSS_COUNT; i++)
    {
        iConfigSet(iTweakBossCamKey((iTweakBoss)i), "on");
        for (S32 j = 0; j < iTWEAKBOSS_COUNT; j++)
        {
            CHECK(iTweakBossCamOff((iTweakBoss)j) == (j <= i));
        }
    }
    CHECK(iConfigSave());
    CHECK(ReadFile(path, text, sizeof(text)));
    CHECK(strstr(text, "race_timer_60ths = on") != NULL);
    CHECK(strstr(text, "dpad_move_off = on") != NULL);
    CHECK(strstr(text, "neptune_cam_off = on") != NULL);

    for (S32 i = 0; i < n; i++)
    {
        iConfigSet(keys[i], "off");
    }
    CHECK(!iTweakRaceTimer60ths() && !iTweakDpadMoveOff() &&
          !iTweakBossCamOff(iTWEAKBOSS_FROGFISH));
    CHECK(iConfigSave());
}

// After TestConfig: the config layer is loaded, over the scratch folder's file.
static void TestFlopButton(const char* scratch)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/config.ini", scratch);
    static char text[131072];

    const iConfigSetting* spin = iConfigTableFind("game.patrick_air_spin");
    CHECK(spin != NULL && spin->kind == ICONFIG_BOOL && strcmp(spin->value, "off") == 0);
    const iConfigSetting* row = iConfigTableFind("game.patrick_flop_button");
    CHECK(row != NULL && row->kind == ICONFIG_ENUM && strcmp(row->value, "attack") == 0 &&
          row->choices != NULL && strcmp(row->choices, "attack|r") == 0 && row->comment != NULL);
    CHECK(ReadFile(path, text, sizeof(text)));
    CHECK(strstr(text, "patrick_flop_button = attack") != NULL);

    // Defaults: the spin off, the flop on the attack button.
    CHECK(!iPlayerMovesAirSpin());
    CHECK(strcmp(iConfigGetString("game.patrick_flop_button", "?"), "attack") == 0);
    CHECK(!iPlayerMovesFlopOnR());

    // R alone does nothing while the spin is off (the original game).
    iConfigSet("game.patrick_flop_button", "r");
    CHECK(!iPlayerMovesFlopOnR());

    // The spin on: attack keeps the flop on the attack button, r moves it to R.
    iConfigSet("game.patrick_air_spin", "on");
    iConfigSet("game.patrick_flop_button", "attack");
    CHECK(iPlayerMovesAirSpin() && !iPlayerMovesFlopOnR());
    iConfigSet("game.patrick_flop_button", "r");
    CHECK(iPlayerMovesFlopOnR());
    iConfigSet("game.patrick_flop_button", "R");
    CHECK(iPlayerMovesFlopOnR());
    // A value it does not know is the attack button, the default.
    iConfigSet("game.patrick_flop_button", "rt");
    CHECK(!iPlayerMovesFlopOnR());
    iConfigSet("game.patrick_flop_button", "");
    CHECK(!iPlayerMovesFlopOnR());

    iConfigSet("game.patrick_flop_button", "r");
    CHECK(iConfigSave());
    CHECK(ReadFile(path, text, sizeof(text)));
    CHECK(strstr(text, "patrick_flop_button = r") != NULL);
    CHECK(strstr(text, "patrick_air_spin = on") != NULL);

    // An R press a prompt or Mindy answered is kept from the flop for that frame only.
    gFrameCount = 0;
    CHECK(!iPlayerMovesRTaken());
    gFrameCount = 41;
    CHECK(!iPlayerMovesRTaken());
    iPlayerMovesTakeR();
    CHECK(iPlayerMovesRTaken());
    gFrameCount = 42;
    CHECK(!iPlayerMovesRTaken());
    gFrameCount = 0xFFFFFFFFu; // and at the count's last frame, before it wraps
    CHECK(!iPlayerMovesRTaken());
    iPlayerMovesTakeR();
    CHECK(iPlayerMovesRTaken());

    iConfigSet("game.patrick_air_spin", "off");
    iConfigSet("game.patrick_flop_button", "attack");
    CHECK(!iPlayerMovesFlopOnR());
    CHECK(iConfigSave());
}

// Last, after TestFlopButton. The Manliness Points settings (iGameplay.h): the cap and the counter's
// sound, two on/off settings that are off, written off, and switched one without the other; an
// older file with only manliness_max = on keeps the cap on and the sound as it was (not muted).
static void TestManliness(const char* scratch)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/config.ini", scratch);
    static char text[131072];

    const char* keys[2] = { "gameplay.manliness_max", "gameplay.manliness_quiet" };
    CHECK(ReadFile(path, text, sizeof(text)));
    for (S32 i = 0; i < 2; i++)
    {
        const iConfigSetting* row = iConfigTableFind(keys[i]);
        CHECK(row != NULL && row->kind == ICONFIG_BOOL && strcmp(row->value, "off") == 0 &&
              row->comment != NULL);
        char line[96];
        snprintf(line, sizeof(line), "%s = off", strchr(keys[i], '.') + 1);
        CHECK(strstr(text, line) != NULL);
        CHECK(iConfigGetBool(keys[i], TRUE) == FALSE);
    }

    iConfigSet("gameplay.manliness_quiet", "on");
    CHECK(iConfigGetBool("gameplay.manliness_quiet", FALSE) &&
          !iConfigGetBool("gameplay.manliness_max", TRUE));
    iConfigSet("gameplay.manliness_quiet", "off");
    iConfigSet("gameplay.manliness_max", "on");
    CHECK(iConfigGetBool("gameplay.manliness_max", FALSE) &&
          !iConfigGetBool("gameplay.manliness_quiet", TRUE));
    CHECK(iConfigSave());
    CHECK(ReadFile(path, text, sizeof(text)));
    CHECK(strstr(text, "manliness_max = on") != NULL);
    CHECK(strstr(text, "manliness_quiet = off") != NULL);

    // A 0.9.8 test build's file: manliness_max = on, no manliness_quiet line.
    FILE* f = fopen(path, "wb");
    CHECK(f != NULL);
    if (f != NULL)
    {
        fputs("[gameplay]\r\nmanliness_max = on\r\n", f);
        fclose(f);
    }
    iConfigLoad();
    CHECK(iConfigGetBool("gameplay.manliness_max", FALSE));
    CHECK(!iConfigGetBool("gameplay.manliness_quiet", TRUE));

    iConfigSet("gameplay.manliness_max", "off");
    CHECK(iConfigSave());
}

// After TestConfig: the config layer is loaded, over the scratch folder's file.
static void TestDrawDistance(const char* scratch)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/config.ini", scratch);
    static char text[131072];

    const iConfigSetting* row = iConfigTableFind("video.draw_distance");
    CHECK(row != NULL && row->kind == ICONFIG_ENUM && strcmp(row->value, "original") == 0 &&
          row->choices != NULL && strcmp(row->choices, "original|1.5x|2x|3x|4x|far") == 0 &&
          row->comment != NULL);
    CHECK(ReadFile(path, text, sizeof(text)));
    CHECK(strstr(text, "draw_distance = original") != NULL);

    // Original: the console's distances, far plane and alpha list.
    CHECK(iDrawDistCurrent() == iDRAWDIST_ORIGINAL);
    CHECK(iDrawDistScale() == 1.0f);
    CHECK(iDrawDistFarClip(400.0f) == 400.0f);
    CHECK(iDrawDistAlphaModels(512) >= 512);

    // Each word, and the table's words are the module's.
    static const F32 kScales[iDRAWDIST_COUNT] = { 1.0f, 1.5f, 2.0f, 3.0f, 4.0f, 1000.0f };
    static const F32 kFar[iDRAWDIST_COUNT] = { 400.0f, 600.0f, 800.0f, 1200.0f, 1600.0f, 1600.0f };
    char words[128] = "";
    for (S32 i = 0; i < iDRAWDIST_COUNT; i++)
    {
        const iDrawDistLevel level = (iDrawDistLevel)i;
        snprintf(words + strlen(words), sizeof(words) - strlen(words), "%s%s", i ? "|" : "",
                 iDrawDistName(level));
        CHECK(iDrawDistLabel(level) != NULL);
        bool ok = false;
        CHECK(iDrawDistParse(iDrawDistName(level), &ok) == level && ok);

        iConfigSet("video.draw_distance", iDrawDistName(level));
        const iDrawDistLevel most = iDrawDistMaxLevel();
        const iDrawDistLevel used = level > most ? most : level;
        CHECK(iDrawDistCurrent() == used);
        CHECK(iDrawDistScale() == kScales[used]);
        CHECK(iDrawDistFarClip(400.0f) == kFar[used]);
    }
    CHECK(row != NULL && strcmp(words, row->choices) == 0);
    CHECK(iDrawDistName(iDRAWDIST_COUNT) == NULL && iDrawDistLabel(iDRAWDIST_COUNT) == NULL);

    // Case does not matter; a word it does not know is Original.
    bool ok = true;
    CHECK(iDrawDistParse("FAR", &ok) == iDRAWDIST_FAR && ok);
    CHECK(iDrawDistParse("5x", &ok) == iDRAWDIST_ORIGINAL && !ok);
    CHECK(iDrawDistParse("", &ok) == iDRAWDIST_ORIGINAL && !ok);
    CHECK(iDrawDistParse(NULL, &ok) == iDRAWDIST_ORIGINAL && !ok);
    iConfigSet("video.draw_distance", "farther");
    CHECK(iDrawDistCurrent() == iDRAWDIST_ORIGINAL && iDrawDistScale() == 1.0f);

    // The sky objects: PT02_CLOUD_SIMP and SKYDOME_MECH_01 (FB01 to FB03), at any setting.
    CHECK(iDrawDistIsSky(0xDCF40E44) && iDrawDistIsSky(0xAD0A1F90));
    CHECK(!iDrawDistIsSky(0) && !iDrawDistIsSky(0x26CDD304));

    iConfigSet("video.draw_distance", "2x");
    CHECK(iConfigSave());
    CHECK(ReadFile(path, text, sizeof(text)));
    CHECK(strstr(text, "draw_distance = 2x") != NULL);
    iConfigSet("video.draw_distance", "original");
    CHECK(iDrawDistScale() == 1.0f);
    CHECK(iConfigSave());
}

// After TestConfig: the config layer is loaded, over the scratch folder's file.
static void TestDevExtras(const char* scratch)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/config.ini", scratch);
    static char text[131072];
    CHECK(ReadFile(path, text, sizeof(text)));
    CHECK(strstr(text, "[developer]") != NULL);

    CHECK(iDevExtraKey(iDEVEXTRA_COUNT) == NULL && !iDevExtraOn(iDEVEXTRA_COUNT));
    for (S32 i = 0; i < iDEVEXTRA_COUNT; i++)
    {
        const char* key = iDevExtraKey((iDevExtra)i);
        CHECK(key != NULL && strncmp(key, "developer.", 10) == 0);
        const iConfigSetting* row = key != NULL ? iConfigTableFind(key) : NULL;
        CHECK(row != NULL && row->kind == ICONFIG_BOOL && strcmp(row->value, "off") == 0 &&
              row->comment != NULL);
        char line[96];
        snprintf(line, sizeof(line), "%s = off", key != NULL ? key + 10 : "?");
        CHECK(strstr(text, line) != NULL);
        CHECK(!iDevExtraOn((iDevExtra)i));
    }

    // Each on by itself.
    for (S32 i = 0; i < iDEVEXTRA_COUNT; i++)
    {
        iConfigSet(iDevExtraKey((iDevExtra)i), "on");
        for (S32 j = 0; j < iDEVEXTRA_COUNT; j++)
        {
            CHECK(iDevExtraOn((iDevExtra)j) == (i == j));
        }
        iConfigSet(iDevExtraKey((iDevExtra)i), "off");
    }

    iConfigSet("developer.character_switch", "on");
    CHECK(iConfigSave());
    CHECK(ReadFile(path, text, sizeof(text)));
    CHECK(strstr(text, "character_switch = on") != NULL);
    iConfigSet("developer.character_switch", "off");
    CHECK(!iDevExtraOn(iDEVEXTRA_CHARACTER_SWITCH));
    CHECK(iConfigSave());
}

// After TestDevExtras: every [developer] key off.
static void TestDevExtrasCoop()
{
    CHECK(iDevExtraHostDecides(iDEVEXTRA_SUPER_GUITAR) &&
          iDevExtraHostDecides(iDEVEXTRA_ALWAYS_PORTAL) &&
          iDevExtraHostDecides(iDEVEXTRA_CHARACTER_SWITCH) &&
          !iDevExtraHostDecides(iDEVEXTRA_SAFE_AREA) && !iDevExtraHostDecides(iDEVEXTRA_COUNT));
    CHECK((ICHEATS_SHARED_DEV_ALWAYS_PORTAL & ((1u << iCHEAT_PORT_COUNT) - 1u)) == 0 &&
          (ICHEATS_SHARED_DEV_CHARACTER_SWITCH & ((1u << iCHEAT_PORT_COUNT) - 1u)) == 0 &&
          ICHEATS_SHARED_DEV_ALWAYS_PORTAL != ICHEATS_SHARED_DEV_CHARACTER_SWITCH);
    CHECK((ICHEATS_SHARED_PORT_BITS & ICHEATS_SHARED_DEV_ALWAYS_PORTAL) != 0 &&
          (ICHEATS_SHARED_PORT_BITS & ICHEATS_SHARED_DEV_CHARACTER_SWITCH) != 0);

    // Not in co-op: what is in force is config.ini's.
    CHECK(iDevExtrasSharedBits() == 0);
    for (S32 i = 0; i <= iDEVEXTRA_COUNT; i++)
    {
        CHECK(!iDevExtraInForce((iDevExtra)i));
    }

    // A host: its own two, sent as bits; the guitar goes in its cheat word, not here.
    iConfigSet("developer.always_portal", "on");
    CHECK(iDevExtrasSharedBits() == ICHEATS_SHARED_DEV_ALWAYS_PORTAL);
    iConfigSet("developer.character_switch", "on");
    iConfigSet("developer.super_guitar", "on");
    iConfigSet("developer.safe_area", "on");
    CHECK(iDevExtrasSharedBits() ==
          (ICHEATS_SHARED_DEV_ALWAYS_PORTAL | ICHEATS_SHARED_DEV_CHARACTER_SWITCH));
    CHECK(iDevExtraInForce(iDEVEXTRA_ALWAYS_PORTAL) &&
          iDevExtraInForce(iDEVEXTRA_CHARACTER_SWITCH) &&
          iDevExtraInForce(iDEVEXTRA_SUPER_GUITAR) && iDevExtraInForce(iDEVEXTRA_SAFE_AREA));

    // Over the wire and back: the bits ride in `port`, beside the port's cheats,
    // and the port's cheats read only their own.
    iCheatsShared host;
    memset(&host, 0, sizeof(host));
    host.version = ICHEATS_SHARED_VERSION;
    host.port = (1u << iCHEAT_FLY) | ICHEATS_SHARED_DEV_CHARACTER_SWITCH;
    host.pointsMultiplier = 1;
    U8 wire[ICHEATS_SHARED_BYTES];
    iCheatsSharedPack(&host, wire);
    CHECK(wire[4] == (U8)(1u << iCHEAT_FLY) && wire[5] == 0 && wire[6] == 2 && wire[7] == 0);
    iCheatsShared got;
    CHECK(iCheatsSharedUnpack(wire, sizeof(wire), &got) && got.port == host.port);

    // A joiner whose own settings are all on follows a host with only the
    // character switch: the host's three, its own frame.
    iCheatsSharedSet(&got);
    CHECK(iCheatsFollowing());
    CHECK(!iDevExtraInForce(iDEVEXTRA_ALWAYS_PORTAL));
    CHECK(iDevExtraInForce(iDEVEXTRA_CHARACTER_SWITCH));
    CHECK(!iDevExtraInForce(iDEVEXTRA_SUPER_GUITAR));
    CHECK(iDevExtraInForce(iDEVEXTRA_SAFE_AREA));
    CHECK(iCheatsInForce(iCHEAT_FLY) && !iCheatsInForce(iCHEAT_NO_DAMAGE) &&
          !iCheatsInForce(iCHEAT_UNLOCK_EXTRAS));
    // Its own settings are untouched, and changing them meanwhile changes nothing.
    CHECK(iDevExtraOn(iDEVEXTRA_ALWAYS_PORTAL) && iDevExtraOn(iDEVEXTRA_SUPER_GUITAR));
    iConfigSet("developer.character_switch", "off");
    CHECK(iDevExtraInForce(iDEVEXTRA_CHARACTER_SWITCH));

    // The host changes its mind: Always Portal on, the guitar's bit in its word.
    host.port = ICHEATS_SHARED_DEV_ALWAYS_PORTAL;
    host.gameFlags = IDEVEXTRA_SUPER_GUITAR_FLAG;
    iCheatsSharedSet(&host);
    CHECK(iDevExtraInForce(iDEVEXTRA_ALWAYS_PORTAL) &&
          !iDevExtraInForce(iDEVEXTRA_CHARACTER_SWITCH) &&
          iDevExtraInForce(iDEVEXTRA_SUPER_GUITAR));

    // A host from before these were sent: no bits, so off for the session.
    host.port = 0;
    host.gameFlags = 0;
    iCheatsSharedSet(&host);
    CHECK(!iDevExtraInForce(iDEVEXTRA_ALWAYS_PORTAL) &&
          !iDevExtraInForce(iDEVEXTRA_CHARACTER_SWITCH) &&
          !iDevExtraInForce(iDEVEXTRA_SUPER_GUITAR) && iDevExtraInForce(iDEVEXTRA_SAFE_AREA));

    // The session ends: the joiner's own are back, as they are now.
    iCheatsSharedRelease();
    CHECK(!iCheatsFollowing());
    CHECK(iDevExtraInForce(iDEVEXTRA_ALWAYS_PORTAL) &&
          !iDevExtraInForce(iDEVEXTRA_CHARACTER_SWITCH) &&
          iDevExtraInForce(iDEVEXTRA_SUPER_GUITAR) && iDevExtraInForce(iDEVEXTRA_SAFE_AREA));

    for (S32 i = 0; i < iDEVEXTRA_COUNT; i++)
    {
        iConfigSet(iDevExtraKey((iDevExtra)i), "off");
        CHECK(!iDevExtraInForce((iDevExtra)i));
    }
    CHECK(iConfigSave());
}

// After TestDevExtrasCoop. Enhancements > Gameplay changes in co-op (iGameplayShared.h): a
// host's in the record's port word; a joiner follows them and its own are back after.
static void TestGameplayCoop()
{
    static const char* kBools[] = { "gameplay.manliness_max", "gameplay.slide_drive_health",
                                    "game.patrick_air_spin" };
    for (size_t i = 0; i < sizeof(kBools) / sizeof(kBools[0]); i++)
    {
        iConfigSet(kBools[i], "off");
    }
    iConfigSet("game.patrick_flop_button", "attack");
    iConfigSet("game.springboard_boost", "0");

    // The bits sit above the Developer tab's and below nothing else, and the check allows them.
    const U32 gp = ICHEATS_SHARED_GP_MANLINESS_MAX | ICHEATS_SHARED_GP_SLIDE_DRIVE_HEALTH |
                   ICHEATS_SHARED_GP_AIR_SPIN | ICHEATS_SHARED_GP_FLOP_ON_R;
    CHECK((gp & (ICHEATS_SHARED_DEV_ALWAYS_PORTAL | ICHEATS_SHARED_DEV_CHARACTER_SWITCH |
                 ((1u << iCHEAT_PORT_COUNT) - 1u) | ICHEATS_SHARED_GP_SPRINGBOARD_MASK)) == 0);
    CHECK((ICHEATS_SHARED_PORT_BITS & gp) == gp);
    CHECK(iCheatsSharedPortValid(gp | (50u << ICHEATS_SHARED_GP_SPRINGBOARD_SHIFT)) &&
          iCheatsSharedPortValid(5u << ICHEATS_SHARED_GP_SPRINGBOARD_SHIFT) &&
          !iCheatsSharedPortValid(4u << ICHEATS_SHARED_GP_SPRINGBOARD_SHIFT) &&
          !iCheatsSharedPortValid(51u << ICHEATS_SHARED_GP_SPRINGBOARD_SHIFT) &&
          !iCheatsSharedPortValid(1u << 22) && !iCheatsSharedPortValid(1u << 8));

    // Not in co-op: config.ini's, nothing on.
    CHECK(!iCheatsFollowing() && iGameplaySharedBits() == 0);
    CHECK(!iPlayerMovesAirSpin() && !iPlayerMovesFlopOnR() && iPlayerMovesSpringboardScale() == 1.0f);

    // A host: its own, as the game reads them (a hand-typed 3 is 5).
    iConfigSet("gameplay.manliness_max", "on");
    iConfigSet("game.patrick_air_spin", "on");
    iConfigSet("game.patrick_flop_button", "r");
    iConfigSet("game.springboard_boost", "3");
    CHECK(iGameplaySharedBits() == (ICHEATS_SHARED_GP_MANLINESS_MAX | ICHEATS_SHARED_GP_AIR_SPIN |
                                    ICHEATS_SHARED_GP_FLOP_ON_R |
                                    (5u << ICHEATS_SHARED_GP_SPRINGBOARD_SHIFT)));
    iConfigSet("game.springboard_boost", "35");
    CHECK(iGameplaySpringboardPercent() == 35 && iPlayerMovesFlopOnR());

    // Over the wire and back.
    iCheatsShared host;
    memset(&host, 0, sizeof(host));
    host.version = ICHEATS_SHARED_VERSION;
    host.port = ICHEATS_SHARED_GP_SLIDE_DRIVE_HEALTH | (20u << ICHEATS_SHARED_GP_SPRINGBOARD_SHIFT);
    host.pointsMultiplier = 1;
    U8 wire[ICHEATS_SHARED_BYTES];
    iCheatsSharedPack(&host, wire);
    CHECK(wire[6] == 0x08 && wire[7] == 20);
    iCheatsShared got;
    CHECK(iCheatsSharedUnpack(wire, sizeof(wire), &got) && got.port == host.port &&
          iCheatsSharedPortValid(got.port));

    // A joiner with its own spin, flop on R, cap and 35% follows a host with only the
    // sliding health and 20%.
    iCheatsSharedSet(&got);
    CHECK(iCheatsFollowing());
    CHECK(!iGameplayInForce(iGAMEPLAY_MANLINESS_MAX) &&
          iGameplayInForce(iGAMEPLAY_SLIDE_DRIVE_HEALTH) && !iPlayerMovesAirSpin() &&
          !iPlayerMovesFlopOnR() && iGameplaySpringboardPercent() == 20 &&
          iPlayerMovesSpringboardScale() == 1.0f + 0.01f * 20.0f);
    // Its own settings are untouched.
    CHECK(iGameplayOwnOn(iGAMEPLAY_MANLINESS_MAX) && iGameplayOwnOn(iGAMEPLAY_AIR_SPIN) &&
          iGameplayOwnOn(iGAMEPLAY_FLOP_ON_R) && iGameplayOwnSpringboardPercent() == 35);

    // The host's spin with the flop on R: the joiner's flop is on R, its own button aside.
    host.port = ICHEATS_SHARED_GP_AIR_SPIN | ICHEATS_SHARED_GP_FLOP_ON_R;
    iConfigSet("game.patrick_flop_button", "attack");
    iCheatsSharedSet(&host);
    CHECK(iPlayerMovesAirSpin() && iPlayerMovesFlopOnR() && iGameplaySpringboardPercent() == 0);
    // The flop's bit without the spin does nothing, as for config.ini.
    host.port = ICHEATS_SHARED_GP_FLOP_ON_R;
    iCheatsSharedSet(&host);
    CHECK(!iPlayerMovesAirSpin() && !iPlayerMovesFlopOnR());

    // The session ends: the joiner's own are back.
    iCheatsSharedRelease();
    CHECK(!iCheatsFollowing() && iGameplayInForce(iGAMEPLAY_MANLINESS_MAX) &&
          !iGameplayInForce(iGAMEPLAY_SLIDE_DRIVE_HEALTH) && iPlayerMovesAirSpin() &&
          !iPlayerMovesFlopOnR() && iGameplaySpringboardPercent() == 35);

    for (size_t i = 0; i < sizeof(kBools) / sizeof(kBools[0]); i++)
    {
        iConfigSet(kBools[i], "off");
    }
    iConfigSet("game.patrick_flop_button", "attack");
    iConfigSet("game.springboard_boost", "0");
    CHECK(iGameplaySharedBits() == 0);
}

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        printf("usage: tssm_tweaktest <scratch folder>\n");
        return 2;
    }

#ifdef _WIN32
    _mkdir(argv[1]);
#else
    mkdir(argv[1], 0777);
#endif

    TestFormat();
    TestConfig(argv[1]);
    TestDevExtras(argv[1]);
    TestDevExtrasCoop();
    TestGameplayCoop();
    TestFlopButton(argv[1]);
    TestDrawDistance(argv[1]);
    // Last: it loads a file of its own, with only [gameplay] in it.
    TestManliness(argv[1]);

    if (sFailures != 0)
    {
        printf("tssm_tweaktest: %d of %d checks failed\n", sFailures, sChecks);
        return 1;
    }
    printf("tssm_tweaktest: all %d checks passed\n", sChecks);
    return 0;
}
