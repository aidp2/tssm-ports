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
//   - replaying finished tasks (iReplay.h): replay.tasks in the table, off and written
//     off, on once set; which levels and tasks are replayed and how; the best-time rule;
//     the token ledger (no second token, a new task's token in either order).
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
//   - the bash's momentum (iPlayerMoves.h): game.bash_momentum in the table as an
//     on/off setting that is off, written off, answered off, on once set, saved.
//   - Patrick's smash cancel (iPlayerMoves.h): game.patrick_smash_cancel the same
//     way, and in co-op the host's (bit 23 of the record's port word).
//   - SpongeBob's bash in midair (iPlayerMoves.h): game.spongebob_air_bash the
//     same way, and in co-op the host's (bit 30 of the record's port word).
//   - the SpongeBowl's instant bowling and multiple balls (iPlayerMoves.h):
//     game.spongebowl_instant and game.spongebowl_multiple the same way, each on
//     by itself, and in co-op the host's (bits 13 and 14 of the record's port
//     word).
//   - the enemy options (iEnemyTweaks.h): gameplay.popper_sneak and
//     gameplay.spinner_dizzy in the table as on/off settings that are off,
//     written off, each on by itself and saved; gameplay.spinner_dizzy_seconds
//     (10, 1 to 60, read held to that, decimals kept); which player
//     animations are the sneak, and which side of an enemy is behind it.
//   - the enemy clouds (iEnemyTweaks.h): gameplay.enemy_clouds in the table, once,
//     as original|same_size|gamecube that is same_size, written so into a new
//     file with its comment; the defaults beside it unchanged; each word read in
//     any case (an unknown one as same_size), saved changing that line alone, and
//     same_size giving the file back.
//   - the Manliness Points cap and sound (iGameplay.h): two settings, off,
//     either on alone, and an older file with only the cap on keeps it on and
//     the sound not muted.
//   - the time trial ghost (iGhostSettings.h): ghost.time_trial in the table as
//     an on/off setting that is off, ghost.coop as fastest|mine that is
//     fastest, both written so into a new file, answered so, each changed and
//     saved; an unknown word for ghost.coop is the default.
//   - the Codes tab's [codes] enabled (on/off, off) and file (codes.ini), written so into a
//     new file, answered so, changed and saved.
//   - Enhancements > Player options (iGameplayShared.h): gameplay.fogger_size (1, 0.25
//     to 4, read to the percent and held inside), gameplay.hold_dash and dash_button,
//     the eight upgrades.<move>_off and upgrades.menu_button, all off and written off;
//     each on by itself and saved; the word and its check; a joiner following the
//     host's word, a bad one taken as all off, and its own back after.
//
// The pad table is a stand-in here (below), as in tssm_cheattest; the config
// layer is the game's own, over a config.ini in the scratch folder.

#include "iChallengeConfig.h"
#include "iCheats.h"
#include "iConfig.h"
#include "iConfigTable.h"
#include "iDevExtras.h"
#include "iDrawDist.h"
#include "iEnemyTweaks.h"
#include "iGameplayShared.h"
#include "iGhostSettings.h"
#include "iOriginalRate.h"
#include "iPadBind.h"
#include "iPlayerMoves.h"
#include "iReplay.h"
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

    const char* keys[3 + iTWEAKBOSS_COUNT] = {
        "video.race_timer_60ths", "input.dpad_move_off", "game.skip_all_movies"
    };
    S32 n = 3;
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
    iConfigSet("game.skip_all_movies", "on");
    CHECK(iConfigGetBool("game.skip_all_movies", FALSE) && iConfigGetBool("game.intro_movies", FALSE));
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
    CHECK(strstr(text, "skip_all_movies = on") != NULL);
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
static void TestBashMomentum(const char* scratch)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/config.ini", scratch);
    static char text[131072];

    const iConfigSetting* row = iConfigTableFind("game.bash_momentum");
    CHECK(row != NULL && row->kind == ICONFIG_BOOL && strcmp(row->value, "off") == 0 &&
          row->comment != NULL);
    CHECK(ReadFile(path, text, sizeof(text)));
    CHECK(strstr(text, "bash_momentum = off") != NULL);

    // Off by default: the original bash.
    CHECK(!iPlayerMovesBashMomentum());
    iConfigSet("game.bash_momentum", "on");
    CHECK(iPlayerMovesBashMomentum());
    CHECK(iConfigSave());
    CHECK(ReadFile(path, text, sizeof(text)));
    CHECK(strstr(text, "bash_momentum = on") != NULL);

    iConfigSet("game.bash_momentum", "off");
    CHECK(!iPlayerMovesBashMomentum());
    CHECK(iConfigSave());
    CHECK(ReadFile(path, text, sizeof(text)));
    CHECK(strstr(text, "bash_momentum = off") != NULL);
}

// After TestConfig: the config layer is loaded, over the scratch folder's file.
static void TestSmashCancel(const char* scratch)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/config.ini", scratch);
    static char text[131072];

    const iConfigSetting* row = iConfigTableFind("game.patrick_smash_cancel");
    CHECK(row != NULL && row->kind == ICONFIG_BOOL && strcmp(row->value, "off") == 0 &&
          row->comment != NULL);
    CHECK(ReadFile(path, text, sizeof(text)));
    CHECK(strstr(text, "patrick_smash_cancel = off") != NULL);

    // Off by default: the original smash.
    CHECK(!iPlayerMovesSmashCancel());
    iConfigSet("game.patrick_smash_cancel", "on");
    CHECK(iPlayerMovesSmashCancel());
    CHECK(iConfigSave());
    CHECK(ReadFile(path, text, sizeof(text)));
    CHECK(strstr(text, "patrick_smash_cancel = on") != NULL);

    iConfigSet("game.patrick_smash_cancel", "off");
    CHECK(!iPlayerMovesSmashCancel());
    CHECK(iConfigSave());
    CHECK(ReadFile(path, text, sizeof(text)));
    CHECK(strstr(text, "patrick_smash_cancel = off") != NULL);
}

// After TestConfig: the config layer is loaded, over the scratch folder's file.
static void TestAirBash(const char* scratch)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/config.ini", scratch);
    static char text[131072];

    const iConfigSetting* row = iConfigTableFind("game.spongebob_air_bash");
    CHECK(row != NULL && row->kind == ICONFIG_BOOL && strcmp(row->value, "off") == 0 &&
          row->comment != NULL);
    CHECK(ReadFile(path, text, sizeof(text)));
    CHECK(strstr(text, "spongebob_air_bash = off") != NULL);

    // Off by default: the bash only from the ground, as the original.
    CHECK(!iPlayerMovesAirBash());
    iConfigSet("game.spongebob_air_bash", "on");
    CHECK(iPlayerMovesAirBash());
    CHECK(iConfigSave());
    CHECK(ReadFile(path, text, sizeof(text)));
    CHECK(strstr(text, "spongebob_air_bash = on") != NULL);

    iConfigSet("game.spongebob_air_bash", "off");
    CHECK(!iPlayerMovesAirBash());
    CHECK(iConfigSave());
    CHECK(ReadFile(path, text, sizeof(text)));
    CHECK(strstr(text, "spongebob_air_bash = off") != NULL);
}

// After TestConfig: the config layer is loaded, over the scratch folder's file.
static void TestBowl(const char* scratch)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/config.ini", scratch);
    static char text[131072];

    const char* keys[] = { "game.spongebowl_instant", "game.spongebowl_multiple" };
    const char* lines[2][2] = { { "spongebowl_instant = off", "spongebowl_instant = on" },
                                { "spongebowl_multiple = off", "spongebowl_multiple = on" } };
    for (S32 i = 0; i < 2; i++)
    {
        const iConfigSetting* row = iConfigTableFind(keys[i]);
        CHECK(row != NULL && row->kind == ICONFIG_BOOL && strcmp(row->value, "off") == 0 &&
              row->comment != NULL);
    }
    CHECK(ReadFile(path, text, sizeof(text)));
    CHECK(strstr(text, lines[0][0]) != NULL && strstr(text, lines[1][0]) != NULL);

    // Off by default: the original's toss and its one ball at a time.
    CHECK(!iPlayerMovesInstantBowl() && !iPlayerMovesMultiBowl());
    // Each on by itself.
    iConfigSet("game.spongebowl_instant", "on");
    CHECK(iPlayerMovesInstantBowl() && !iPlayerMovesMultiBowl());
    iConfigSet("game.spongebowl_instant", "off");
    iConfigSet("game.spongebowl_multiple", "on");
    CHECK(!iPlayerMovesInstantBowl() && iPlayerMovesMultiBowl());
    iConfigSet("game.spongebowl_instant", "on");
    CHECK(iPlayerMovesInstantBowl() && iPlayerMovesMultiBowl());
    CHECK(iConfigSave());
    CHECK(ReadFile(path, text, sizeof(text)));
    CHECK(strstr(text, lines[0][1]) != NULL && strstr(text, lines[1][1]) != NULL);

    iConfigSet("game.spongebowl_instant", "off");
    iConfigSet("game.spongebowl_multiple", "off");
    CHECK(!iPlayerMovesInstantBowl() && !iPlayerMovesMultiBowl());
    CHECK(iConfigSave());
    CHECK(ReadFile(path, text, sizeof(text)));
    CHECK(strstr(text, lines[0][0]) != NULL && strstr(text, lines[1][0]) != NULL);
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
    CHECK((ICHEATS_SHARED_DEV_ALWAYS_PORTAL & ((1u << ICHEATS_PORT_WORD_CHEATS) - 1u)) == 0 &&
          (ICHEATS_SHARED_DEV_CHARACTER_SWITCH & ((1u << ICHEATS_PORT_WORD_CHEATS) - 1u)) == 0 &&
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

// After TestConfig: replay.tasks (iReplay.h) in the table, off, and what it replays; the
// best-time rule and the token ledger.
static void TestReplay(const char* scratch)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/config.ini", scratch);
    static char text[131072];

    const iConfigSetting* row = iConfigTableFind("replay.tasks");
    CHECK(row != NULL && row->kind == ICONFIG_BOOL && strcmp(row->value, "off") == 0 &&
          row->comment != NULL);
    CHECK(ReadFile(path, text, sizeof(text)));
    CHECK(strstr(text, "[replay]") != NULL && strstr(text, "tasks = off") != NULL);
    CHECK(!iReplayTasksOn());
    iConfigSet("replay.tasks", "on");
    CHECK(iReplayTasksOn());
    CHECK(iConfigSave());
    CHECK(ReadFile(path, text, sizeof(text)));
    CHECK(strstr(text, "tasks = on") != NULL);
    iConfigSet("replay.tasks", "off");
    CHECK(!iReplayTasksOn());
    CHECK(iConfigSave());

    // Mindy's seven levels, tasks 1 to 4; the bosses and sub-scenes; nothing else.
    static const char* const kMindy[] = { "BB01", "GG02", "PT02", "TT02", "DE02", "SC02", "TR01" };
    for (size_t i = 0; i < sizeof(kMindy) / sizeof(kMindy[0]); i++)
    {
        for (S32 t = 1; t <= 4; t++)
        {
            CHECK(iReplayKindOf(kMindy[i], t) == iREPLAY_MINDY);
        }
        CHECK(iReplayKindOf(kMindy[i], 5) == iREPLAY_NONE);
        CHECK(iReplayKindOf(kMindy[i], 0) == iREPLAY_NONE);
    }
    static const char* const kEmpty[] = { "B101", "B201", "B301", "B401", "FB01", "FB02",
                                          "FB03", "BL01", "BL02", "BL03", "BL04", "AM01",
                                          "AM02", "AM03", "AM04" };
    for (size_t i = 0; i < sizeof(kEmpty) / sizeof(kEmpty[0]); i++)
    {
        CHECK(iReplayKindOf(kEmpty[i], 1) == iREPLAY_EMPTY);
    }
    // B402 has no task of its own (B401's 100% ending) and nothing a save keeps.
    static const char* const kStory[] = { "BB02", "BB03", "DE01", "TT01", "TR02", "TR03",
                                          "JK01", "JK02", "PT01", "PT03", "MNU3", "B402" };
    for (size_t i = 0; i < sizeof(kStory) / sizeof(kStory[0]); i++)
    {
        CHECK(iReplayKindOf(kStory[i], 1) == iREPLAY_NONE);
    }
    CHECK(iReplayKindOf(NULL, 1) == iREPLAY_NONE);
    CHECK(strcmp(iReplayMindyBox(1), "MINDY_1_MAINCHAL_TASKBOX") == 0);
    CHECK(strcmp(iReplayMindyBox(4), "MINDY_4_MANTIME_TASKBOX") == 0);
    CHECK(iReplayMindyBox(0) == NULL && iReplayMindyBox(6) == NULL);

    // Counting up, less is better; counting down, more time left is.
    CHECK(iReplayBestTimeBetter(false, 100.0f, 145.0f) &&
          !iReplayBestTimeBetter(false, 150.0f, 145.0f));
    CHECK(iReplayBestTimeBetter(false, 13.5f, 32768.0f));
    CHECK(iReplayBestTimeBetter(true, 20.0f, 10.0f) && !iReplayBestTimeBetter(true, 0.0f, 0.0f));

    // A replayed task: its pickup with no rise gives nothing.
    iReplayLedger l;
    iReplayLedgerReset(&l);
    CHECK(!iReplayLedgerPickup(&l, 1.0f));
    CHECK(l.granted == 0);
    // A new task, its counter first (SC02's end scripts): the pickup 3 s later gives it.
    iReplayLedgerReset(&l);
    CHECK(!iReplayLedgerRise(&l, 10.0f));
    CHECK(iReplayLedgerPickup(&l, 13.0f) && l.granted == 1);
    // The pickup first, the counter in the same frame (BB01's).
    iReplayLedgerReset(&l);
    CHECK(!iReplayLedgerPickup(&l, 5.0f));
    CHECK(iReplayLedgerRise(&l, 5.0f) && l.granted == 1);
    // A replayed task's pickup long before does not pay for a later rise; that rise waits for
    // its own pickup.
    iReplayLedgerReset(&l);
    CHECK(!iReplayLedgerPickup(&l, 5.0f));
    CHECK(!iReplayLedgerRise(&l, 5.0f + iREPLAY_PICKUP_WAIT + 1.0f));
    CHECK(iReplayLedgerPickup(&l, 50.0f) && l.granted == 1);
    CHECK(!iReplayLedgerPickup(&l, 51.0f) && l.granted == 1);
    // A rise with no pickup expires too: a finished task's token picked up long after
    // gives nothing.
    iReplayLedgerReset(&l);
    CHECK(!iReplayLedgerRise(&l, 10.0f));
    CHECK(!iReplayLedgerPickup(&l, 10.0f + iREPLAY_PICKUP_WAIT + 1.0f) && l.granted == 0);
    CHECK(l.rises == 0 && l.pickups == 1);
    // Two new tasks in one replay, each with its pickup: two tokens.
    iReplayLedgerReset(&l);
    CHECK(!iReplayLedgerRise(&l, 10.0f) && iReplayLedgerPickup(&l, 12.0f));
    CHECK(!iReplayLedgerRise(&l, 100.0f) && iReplayLedgerPickup(&l, 103.0f) && l.granted == 2);
}

// After TestConfig: the config layer is loaded, over the scratch folder's file.
static void TestEnemyTweaks(const char* scratch)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/config.ini", scratch);
    static char text[131072];
    CHECK(ReadFile(path, text, sizeof(text)));

    const char* keys[2] = { "gameplay.popper_sneak", "gameplay.spinner_dizzy" };
    for (S32 i = 0; i < 2; i++)
    {
        const iConfigSetting* row = iConfigTableFind(keys[i]);
        CHECK(row != NULL && row->kind == ICONFIG_BOOL && strcmp(row->value, "off") == 0 &&
              row->comment != NULL);
        char line[96];
        snprintf(line, sizeof(line), "%s = off", strchr(keys[i], '.') + 1);
        CHECK(strstr(text, line) != NULL);
    }
    CHECK(!iEnemyPopperSneak() && !iEnemySpinnerDizzy());

    iConfigSet("gameplay.popper_sneak", "on");
    CHECK(iEnemyPopperSneak() && !iEnemySpinnerDizzy());
    iConfigSet("gameplay.popper_sneak", "off");
    iConfigSet("gameplay.spinner_dizzy", "on");
    CHECK(!iEnemyPopperSneak() && iEnemySpinnerDizzy());
    iConfigSet("gameplay.popper_sneak", "on");
    CHECK(iConfigSave());
    CHECK(ReadFile(path, text, sizeof(text)));
    CHECK(strstr(text, "popper_sneak = on") != NULL);
    CHECK(strstr(text, "spinner_dizzy = on") != NULL);
    iConfigSet("gameplay.popper_sneak", "off");
    iConfigSet("gameplay.spinner_dizzy", "off");
    CHECK(!iEnemyPopperSneak() && !iEnemySpinnerDizzy());
    CHECK(iConfigSave());

    // The seconds: a float row of 1 to 60 that is 10, written 10; read held to the range.
    const iConfigSetting* secs = iConfigTableFind("gameplay.spinner_dizzy_seconds");
    CHECK(secs != NULL && secs->kind == ICONFIG_FLOAT && strcmp(secs->value, "10") == 0 &&
          secs->min == 1.0f && secs->max == 60.0f);
    CHECK(strstr(text, "spinner_dizzy_seconds = 10") != NULL);
    CHECK(iEnemySpinnerDizzySeconds() == 10.0f);
    iConfigSet("gameplay.spinner_dizzy_seconds", "7.5");
    CHECK(iEnemySpinnerDizzySeconds() == 7.5f);
    iConfigSet("gameplay.spinner_dizzy_seconds", "0.25");
    CHECK(iEnemySpinnerDizzySeconds() == 1.0f);
    iConfigSet("gameplay.spinner_dizzy_seconds", "0");
    CHECK(iEnemySpinnerDizzySeconds() == 1.0f);
    iConfigSet("gameplay.spinner_dizzy_seconds", "-3");
    CHECK(iEnemySpinnerDizzySeconds() == 1.0f);
    iConfigSet("gameplay.spinner_dizzy_seconds", "nan");
    CHECK(iEnemySpinnerDizzySeconds() == 10.0f);
    iConfigSet("gameplay.spinner_dizzy_seconds", "600");
    CHECK(iEnemySpinnerDizzySeconds() == 60.0f);
    iConfigSet("gameplay.spinner_dizzy_seconds", "ten");
    CHECK(iEnemySpinnerDizzySeconds() == 10.0f);
    iConfigSet("gameplay.spinner_dizzy_seconds", "12.50");
    CHECK(iConfigSave());
    CHECK(ReadFile(path, text, sizeof(text)));
    CHECK(strstr(text, "spinner_dizzy_seconds = 12.50") != NULL);
    iConfigSet("gameplay.spinner_dizzy_seconds", "10");
    CHECK(iConfigSave());

    // SpongeBob's walk (Walk01, 0x44) and the tiptoe's flag (2) are the sneak; idle (0x1), the
    // run (Run01, 0x46), a fall (0xa), a hit (0x80) are not, nor is anyone else's walk.
    CHECK(iEnemySneakAnim(0x44, true) && iEnemySneakAnim(0x2, true));
    CHECK(!iEnemySneakAnim(0x1, true) && !iEnemySneakAnim(0x46, true));
    CHECK(!iEnemySneakAnim(0xa, true) && !iEnemySneakAnim(0x80, true));
    CHECK(!iEnemySneakAnim(0x44, false));

    // Facing +z: behind is z below it; the line across is not behind.
    CHECK(iEnemyIsBehind(0.0f, -1.0f, 0.0f, 1.0f) && iEnemyIsBehind(5.0f, -0.1f, 0.0f, 1.0f));
    CHECK(!iEnemyIsBehind(0.0f, 1.0f, 0.0f, 1.0f) && !iEnemyIsBehind(5.0f, 0.0f, 0.0f, 1.0f));
    // The Popper of the PT01 runs, facing (0.36, 0.93), with the player 12 units each way.
    CHECK(iEnemyIsBehind(-4.32f, -11.16f, 0.36f, 0.93f));
    CHECK(!iEnemyIsBehind(4.37f, 11.26f, 0.36f, 0.93f));
}

// After TestConfig: the config layer is loaded, over the scratch folder's file.
static void TestEnemyClouds(const char* scratch)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/config.ini", scratch);
    static char before[131072];
    static char text[131072];
    CHECK(iConfigSave());
    CHECK(ReadFile(path, before, sizeof(before)));

    // One row, [gameplay] enemy_clouds: original|same_size|gamecube, same_size,
    // written so into a new file with its comment above it.
    S32 rows = 0;
    for (S32 i = 0; i < kConfigSettingCount; i++)
    {
        rows += strcmp(kConfigSettings[i].name, "enemy_clouds") == 0;
    }
    CHECK(rows == 1);
    const iConfigSetting* row = iConfigTableFind("gameplay.enemy_clouds");
    CHECK(row != NULL && row->kind == ICONFIG_ENUM && strcmp(row->value, "same_size") == 0 &&
          row->choices != NULL && strcmp(row->choices, "original|same_size|gamecube") == 0 &&
          row->comment != NULL && row->group == NULL);
    CHECK(row != NULL && strcmp(iConfigTableStartValue(row), "same_size") == 0);
    CHECK(strstr(before, "enemy_clouds = same_size") != NULL);
    CHECK(strstr(before, "; Enemy clouds (the Foggers' breath") != NULL);
    CHECK(row != NULL && iConfigTableValidate(row, "original", NULL, 0) &&
          iConfigTableValidate(row, "same_size", NULL, 0) && iConfigTableValidate(row, "gamecube", NULL, 0) &&
          !iConfigTableValidate(row, "fast", NULL, 0));
    CHECK(iEnemyCloudPace() == iCLOUD_SAME_SIZE);

    // The other defaults it sits among are unchanged.
    const struct
    {
        const char* key;
        const char* value;
    } kOthers[] = { { "video.framerate", "60" },          { "video.vsync", "on" },
                    { "gameplay.popper_sneak", "off" },   { "gameplay.spinner_dizzy", "off" },
                    { "gameplay.spinner_dizzy_seconds", "10" }, { "gameplay.fogger_size", "1" },
                    { "gameplay.hold_dash", "off" },      { "gameplay.manliness_max", "off" } };
    for (size_t i = 0; i < sizeof(kOthers) / sizeof(kOthers[0]); i++)
    {
        const iConfigSetting* other = iConfigTableFind(kOthers[i].key);
        CHECK(other != NULL && strcmp(other->value, kOthers[i].value) == 0);
    }
    const iConfigSetting* lock = iConfigTableFind("extras.frame_lock");
    const iConfigSetting* glow = iConfigTableFind("extras.glow");
    CHECK(lock != NULL && glow != NULL && strcmp(lock->value, glow->value) == 0);

    // Each word, in any case; an unknown one is same_size. Saved, the file
    // changes in that line alone, and same_size again gives the file back.
    const struct
    {
        const char* word;
        S32 pace;
    } kWords[] = { { "original", iCLOUD_ORIGINAL }, { "gamecube", iCLOUD_GAMECUBE },
                   { "same_size", iCLOUD_SAME_SIZE } };
    for (size_t i = 0; i < sizeof(kWords) / sizeof(kWords[0]); i++)
    {
        iConfigSet("gameplay.enemy_clouds", kWords[i].word);
        CHECK(iEnemyCloudPace() == kWords[i].pace);
        CHECK(iConfigSave());
        CHECK(ReadFile(path, text, sizeof(text)));
        char line[64];
        snprintf(line, sizeof(line), "enemy_clouds = %s", kWords[i].word);
        char* at = strstr(text, line);
        CHECK(at != NULL);
        if (at != NULL)
        {
            // Put same_size back in the text read: then it is the file before.
            static char back[131072];
            snprintf(back, sizeof(back), "%.*senemy_clouds = same_size%s", (int)(at - text), text,
                     at + strlen(line));
            CHECK(strcmp(back, before) == 0);
        }
    }
    CHECK(strcmp(text, before) == 0);
    iConfigSet("gameplay.enemy_clouds", "Original");
    CHECK(iEnemyCloudPace() == iCLOUD_ORIGINAL);
    iConfigSet("gameplay.enemy_clouds", "GAMECUBE");
    CHECK(iEnemyCloudPace() == iCLOUD_GAMECUBE);
    iConfigSet("gameplay.enemy_clouds", "fast");
    CHECK(iEnemyCloudPace() == iCLOUD_SAME_SIZE);
    iConfigSet("gameplay.enemy_clouds", "");
    CHECK(iEnemyCloudPace() == iCLOUD_SAME_SIZE);
    iConfigSet("gameplay.enemy_clouds", "same_size");
    CHECK(iConfigSave());
    CHECK(ReadFile(path, text, sizeof(text)));
    CHECK(strcmp(text, before) == 0);
}

// After TestConfig: the config layer is loaded, over the scratch folder's file.
static void TestChallenges(const char* scratch)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/config.ini", scratch);
    static char text[131072];
    CHECK(ReadFile(path, text, sizeof(text)));

    const iConfigSetting* rings = iConfigTableFind("rings.next_rings");
    CHECK(rings != NULL && rings->kind == ICONFIG_INT && strcmp(rings->value, "1") == 0 &&
          rings->min == 1.0f && rings->max == 5.0f && rings->comment != NULL);
    CHECK(ICHALLENGE_MAX_NEXT_RINGS == 5);
    CHECK(strstr(text, "next_rings = 1") != NULL);
    const char* keys[] = { "rings.checkpoints", "rings.no_time_limit", "time.show_both",
                           "time.both_tokens" };
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
    {
        const iConfigSetting* row = iConfigTableFind(keys[i]);
        CHECK(row != NULL && row->kind == ICONFIG_BOOL && strcmp(row->value, "off") == 0 &&
              row->comment != NULL);
        char line[96];
        snprintf(line, sizeof(line), "%s = off", strchr(keys[i], '.') + 1);
        CHECK(strstr(text, line) != NULL);
    }

    // Off: the original.
    CHECK(iChallengeNextRings() == 1);
    CHECK(!iChallengeRingCheckpoints() && !iChallengeNoTimeLimit());
    CHECK(!iChallengeShowBoth() && !iChallengeBothTokens());

    iConfigSet("rings.next_rings", "3");
    CHECK(iChallengeNextRings() == 3);
    iConfigSet("rings.next_rings", "5");
    CHECK(iChallengeNextRings() == 5);
    // A hand-typed value past the most the game draws is held to it.
    iConfigSet("rings.next_rings", "9");
    CHECK(iChallengeNextRings() == 5);
    iConfigSet("rings.next_rings", "0");
    CHECK(iChallengeNextRings() == 1);
    iConfigSet("rings.next_rings", "2");
    CHECK(iChallengeNextRings() == 2);
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
    {
        iConfigSet(keys[i], "on");
    }
    CHECK(iChallengeRingCheckpoints() && iChallengeNoTimeLimit());
    CHECK(iChallengeShowBoth() && iChallengeBothTokens());
    CHECK(iConfigSave());
    CHECK(ReadFile(path, text, sizeof(text)));
    CHECK(strstr(text, "next_rings = 2") != NULL && strstr(text, "both_tokens = on") != NULL);

    // The time text: as the race timer's tag, or in 60ths.
    char t[32];
    iChallengeFormatTime(7.9f, t, sizeof(t));
    CHECK(strcmp(t, "07") == 0);
    iChallengeFormatTime(83.5f, t, sizeof(t));
    CHECK(strcmp(t, "1:23") == 0);
    iChallengeFormatTime(-2.0f, t, sizeof(t));
    CHECK(strcmp(t, "00") == 0);
    iConfigSet("video.race_timer_60ths", "on");
    iChallengeFormatTime(83.5f, t, sizeof(t));
    CHECK(strcmp(t, "1:23:30") == 0);
    iConfigSet("video.race_timer_60ths", "off");

    // The records file.
    char file[1100];
    snprintf(file, sizeof(file), "%s/SpongeBobMovie01.challenges", scratch);
    remove(file);
    iChallengeRecords r;
    iChallengeRecordsRead(file, r);
    CHECK(r.count == 0);
    CHECK(iChallengeRecordFor(r, "BB01", false) == NULL);
    iChallengeRecord* bb = iChallengeRecordFor(r, "BB01", true);
    CHECK(bb != NULL && bb->ringBest == 0.0f && !bb->machoHeld);
    bb->ringBest = 83.25f;
    iChallengeRecord* de = iChallengeRecordFor(r, "DE02", true);
    de->machoHeld = true;
    iChallengeRecordFor(r, "TT02", true); // empty: not written
    CHECK(iChallengeRecordFor(r, "BB01", true) == bb && r.count == 3);
    CHECK(iChallengeRecordsWrite(file, r));

    iChallengeRecords back;
    iChallengeRecordsRead(file, back);
    CHECK(back.count == 2);
    const iChallengeRecord* b1 = iChallengeRecordFor(back, "BB01", false);
    const iChallengeRecord* d2 = iChallengeRecordFor(back, "DE02", false);
    CHECK(b1 != NULL && b1->ringBest > 83.24f && b1->ringBest < 83.26f && !b1->machoHeld);
    CHECK(d2 != NULL && d2->ringBest == 0.0f && d2->machoHeld);
    CHECK(iChallengeRecordFor(back, "TT02", false) == NULL);

    // A write that cannot happen leaves the file as it was.
    char badDir[1200];
    snprintf(badDir, sizeof(badDir), "%s/no such folder/x.challenges", scratch);
    CHECK(!iChallengeRecordsWrite(badDir, r));
    iChallengeRecordsRead(file, back);
    CHECK(back.count == 2);

    // Damaged lines are skipped; a missing file is no records.
    FILE* f = fopen(file, "wb");
    CHECK(f != NULL);
    if (f != NULL)
    {
        fprintf(f, "ring_best = 5\n[BB01]\nring_best = -4\nmacho_held = 2\n[TOOLONG]\n"
                   "[GG02]\nring_best = 61.5\nnonsense\n");
        fclose(f);
    }
    iChallengeRecordsRead(file, back);
    CHECK(back.count == 2);
    b1 = iChallengeRecordFor(back, "BB01", false);
    const iChallengeRecord* g2 = iChallengeRecordFor(back, "GG02", false);
    CHECK(b1 != NULL && b1->ringBest == 0.0f && !b1->machoHeld);
    CHECK(g2 != NULL && g2->ringBest == 61.5f);
    remove(file);
    iChallengeRecordsRead(file, back);
    CHECK(back.count == 0);
    iChallengeRecordsRead(NULL, back);
    CHECK(back.count == 0);

    // A full table takes no more.
    iChallengeRecords full;
    full.count = 0;
    for (S32 i = 0; i < ICHALLENGE_MAX_RECORDS; i++)
    {
        char scene[8];
        snprintf(scene, sizeof(scene), "S%03d", (int)i);
        CHECK(iChallengeRecordFor(full, scene, true) != NULL);
    }
    CHECK(iChallengeRecordFor(full, "ZZ99", true) == NULL);

    iConfigSet("rings.next_rings", "1");
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
    {
        iConfigSet(keys[i], "off");
    }
    CHECK(iConfigSave());
}

// After TestChallenges. Enhancements > Challenges in co-op (iChallengeConfig.h): a host's in
// the record's challenges word; a joiner follows them and its own are back after.
static void TestChallengesCoop()
{
    const char* keys[] = { "rings.checkpoints", "rings.no_time_limit", "time.show_both",
                           "time.both_tokens" };
    const U32 bits[] = { ICHEATS_SHARED_CH_CHECKPOINTS, ICHEATS_SHARED_CH_NO_TIME_LIMIT,
                         ICHEATS_SHARED_CH_SHOW_BOTH, ICHEATS_SHARED_CH_BOTH_TOKENS };
    CHECK(!iCheatsFollowing() && !iChallengeHostDecides());
    // Off: one ring, nothing on, an empty word.
    CHECK(iChallengeSharedBits() == 0);

    // A host's own, as the game reads them (a hand-typed 9 is 5).
    iConfigSet("rings.next_rings", "9");
    iConfigSet("rings.no_time_limit", "on");
    iConfigSet("time.both_tokens", "on");
    CHECK(iChallengeSharedBits() ==
          (4u | ICHEATS_SHARED_CH_NO_TIME_LIMIT | ICHEATS_SHARED_CH_BOTH_TOKENS));
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
    {
        iConfigSet(keys[i], "on");
        CHECK((iChallengeSharedBits() & bits[i]) != 0);
    }
    CHECK(iCheatsSharedChallengesValid(iChallengeSharedBits()) &&
          iCheatsSharedChallengesValid(ICHEATS_SHARED_CH_BITS & ~3u) &&
          !iCheatsSharedChallengesValid(5u) && !iCheatsSharedChallengesValid(7u) &&
          !iCheatsSharedChallengesValid(1u << 7) && !iCheatsSharedChallengesValid(1u << 31));

    // Over the wire: a host with two rings and only the checkpoints.
    iCheatsShared host;
    memset(&host, 0, sizeof(host));
    host.version = ICHEATS_SHARED_VERSION;
    host.pointsMultiplier = 1;
    host.challenges = 1u | ICHEATS_SHARED_CH_CHECKPOINTS;
    U8 wire[ICHEATS_SHARED_BYTES];
    iCheatsSharedPack(&host, wire);
    CHECK(wire[24] == 0x09 && wire[25] == 0 && wire[26] == 0 && wire[27] == 0);
    iCheatsShared got;
    CHECK(iCheatsSharedUnpack(wire, sizeof(wire), &got) && got.challenges == host.challenges);

    // A joiner with all five of its own on follows it.
    iCheatsSharedSet(&got);
    CHECK(iCheatsFollowing() && iChallengeHostDecides());
    CHECK(iChallengeNextRings() == 2 && iChallengeRingCheckpoints() && !iChallengeNoTimeLimit() &&
          !iChallengeShowBoth() && !iChallengeBothTokens());
    // Its own settings are untouched.
    CHECK(iChallengeOwnNextRings() == 5 && iConfigGetBool("time.both_tokens", FALSE));
    // The host's word with every switch and five rings.
    host.challenges = 4u | ICHEATS_SHARED_CH_NO_TIME_LIMIT | ICHEATS_SHARED_CH_SHOW_BOTH |
                      ICHEATS_SHARED_CH_BOTH_TOKENS;
    iCheatsSharedSet(&host);
    CHECK(iChallengeNextRings() == 5 && !iChallengeRingCheckpoints() && iChallengeNoTimeLimit() &&
          iChallengeShowBoth() && iChallengeBothTokens());

    // The session ends: the joiner's own are back.
    iCheatsSharedRelease();
    CHECK(!iChallengeHostDecides() && iChallengeNextRings() == 5 && iChallengeRingCheckpoints() &&
          iChallengeNoTimeLimit() && iChallengeShowBoth() && iChallengeBothTokens());

    iConfigSet("rings.next_rings", "1");
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
    {
        iConfigSet(keys[i], "off");
    }
    CHECK(iChallengeSharedBits() == 0);
    CHECK(iConfigSave());
}

// After TestDevExtrasCoop. Enhancements > Gameplay changes in co-op (iGameplayShared.h): a
// host's in the record's port word; a joiner follows them and its own are back after.
static void TestGameplayCoop()
{
    static const char* kBools[] = { "gameplay.manliness_max", "gameplay.slide_drive_health",
                                    "game.patrick_air_spin", "game.bash_momentum",
                                    "game.patrick_smash_cancel", "game.spongebob_air_bash",
                                    "game.spongebowl_instant", "game.spongebowl_multiple" };
    for (size_t i = 0; i < sizeof(kBools) / sizeof(kBools[0]); i++)
    {
        iConfigSet(kBools[i], "off");
    }
    iConfigSet("game.patrick_flop_button", "attack");
    iConfigSet("game.springboard_boost", "0");

    // The bits sit above the Developer tab's and below nothing else, and the check allows them.
    const U32 gp = ICHEATS_SHARED_GP_MANLINESS_MAX | ICHEATS_SHARED_GP_SLIDE_DRIVE_HEALTH |
                   ICHEATS_SHARED_GP_AIR_SPIN | ICHEATS_SHARED_GP_FLOP_ON_R |
                   ICHEATS_SHARED_GP_BASH_MOMENTUM | ICHEATS_SHARED_GP_SMASH_CANCEL |
                   ICHEATS_SHARED_GP_AIR_BASH;
    // The SpongeBowl's two sit below the Developer tab's, above the port's own cheats, apart
    // from every other bit, and the check allows them.
    const U32 bowl = ICHEATS_SHARED_GP_BOWL_INSTANT | ICHEATS_SHARED_GP_BOWL_MULTIPLE;
    CHECK(bowl == ((1u << 13) | (1u << 14)) && (bowl & gp) == 0 &&
          (bowl & (ICHEATS_SHARED_DEV_ALWAYS_PORTAL | ICHEATS_SHARED_DEV_CHARACTER_SWITCH |
                   ((1u << ICHEATS_PORT_WORD_CHEATS) - 1u) | ICHEATS_SHARED_GP_SPRINGBOARD_MASK)) == 0);
    CHECK((ICHEATS_SHARED_PORT_BITS & bowl) == bowl && iCheatsSharedPortValid(bowl) &&
          iCheatsSharedPortValid(gp | bowl | (50u << ICHEATS_SHARED_GP_SPRINGBOARD_SHIFT)) &&
          !iCheatsSharedPortValid(1u << 12) && !iCheatsSharedPortValid(1u << 15));
    CHECK((gp & (ICHEATS_SHARED_DEV_ALWAYS_PORTAL | ICHEATS_SHARED_DEV_CHARACTER_SWITCH |
                 ((1u << ICHEATS_PORT_WORD_CHEATS) - 1u) | ICHEATS_SHARED_GP_SPRINGBOARD_MASK)) == 0);
    CHECK((ICHEATS_SHARED_PORT_BITS & gp) == gp);
    CHECK(iCheatsSharedPortValid(gp | (50u << ICHEATS_SHARED_GP_SPRINGBOARD_SHIFT)) &&
          iCheatsSharedPortValid(5u << ICHEATS_SHARED_GP_SPRINGBOARD_SHIFT) &&
          !iCheatsSharedPortValid(4u << ICHEATS_SHARED_GP_SPRINGBOARD_SHIFT) &&
          !iCheatsSharedPortValid(51u << ICHEATS_SHARED_GP_SPRINGBOARD_SHIFT) &&
          iCheatsSharedPortValid(1u << 30) && !iCheatsSharedPortValid(1u << 31) &&
          !iCheatsSharedPortValid(1u << 8));

    // Not in co-op: config.ini's, nothing on.
    CHECK(!iCheatsFollowing() && iGameplaySharedBits() == 0);
    CHECK(!iPlayerMovesAirSpin() && !iPlayerMovesFlopOnR() && iPlayerMovesSpringboardScale() == 1.0f);
    CHECK(!iPlayerMovesBashMomentum() && !iPlayerMovesSmashCancel() && !iPlayerMovesAirBash());
    CHECK(!iPlayerMovesInstantBowl() && !iPlayerMovesMultiBowl());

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
    iConfigSet("game.bash_momentum", "on");
    CHECK(iGameplaySharedBits() == (ICHEATS_SHARED_GP_MANLINESS_MAX | ICHEATS_SHARED_GP_AIR_SPIN |
                                    ICHEATS_SHARED_GP_FLOP_ON_R | ICHEATS_SHARED_GP_BASH_MOMENTUM |
                                    (35u << ICHEATS_SHARED_GP_SPRINGBOARD_SHIFT)));
    iConfigSet("game.patrick_smash_cancel", "on");
    CHECK(iGameplaySharedBits() == (ICHEATS_SHARED_GP_MANLINESS_MAX | ICHEATS_SHARED_GP_AIR_SPIN |
                                    ICHEATS_SHARED_GP_FLOP_ON_R | ICHEATS_SHARED_GP_BASH_MOMENTUM |
                                    ICHEATS_SHARED_GP_SMASH_CANCEL |
                                    (35u << ICHEATS_SHARED_GP_SPRINGBOARD_SHIFT)));
    iConfigSet("game.spongebob_air_bash", "on");
    CHECK(iGameplaySharedBits() == (ICHEATS_SHARED_GP_MANLINESS_MAX | ICHEATS_SHARED_GP_AIR_SPIN |
                                    ICHEATS_SHARED_GP_FLOP_ON_R | ICHEATS_SHARED_GP_BASH_MOMENTUM |
                                    ICHEATS_SHARED_GP_SMASH_CANCEL | ICHEATS_SHARED_GP_AIR_BASH |
                                    (35u << ICHEATS_SHARED_GP_SPRINGBOARD_SHIFT)));

    // A host's SpongeBowl switches: its bits, each by itself.
    iConfigSet("game.spongebowl_instant", "on");
    CHECK((iGameplaySharedBits() & bowl) == ICHEATS_SHARED_GP_BOWL_INSTANT);
    iConfigSet("game.spongebowl_instant", "off");
    iConfigSet("game.spongebowl_multiple", "on");
    CHECK((iGameplaySharedBits() & bowl) == ICHEATS_SHARED_GP_BOWL_MULTIPLE);
    iConfigSet("game.spongebowl_multiple", "off");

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
          !iPlayerMovesFlopOnR() && !iPlayerMovesBashMomentum() && !iPlayerMovesSmashCancel() &&
          !iPlayerMovesAirBash() && iGameplaySpringboardPercent() == 20 &&
          iPlayerMovesSpringboardScale() == 1.0f + 0.01f * 20.0f);
    // Its own settings are untouched.
    CHECK(iGameplayOwnOn(iGAMEPLAY_MANLINESS_MAX) && iGameplayOwnOn(iGAMEPLAY_AIR_SPIN) &&
          iGameplayOwnOn(iGAMEPLAY_FLOP_ON_R) && iGameplayOwnOn(iGAMEPLAY_BASH_MOMENTUM) &&
          iGameplayOwnOn(iGAMEPLAY_SMASH_CANCEL) && iGameplayOwnOn(iGAMEPLAY_AIR_BASH) &&
          iGameplayOwnSpringboardPercent() == 35);

    // The host's bash momentum: the joiner's own off follows it.
    iConfigSet("game.bash_momentum", "off");
    host.port = ICHEATS_SHARED_GP_BASH_MOMENTUM;
    iCheatsSharedPack(&host, wire);
    CHECK(wire[6] == 0x40 && iCheatsSharedUnpack(wire, sizeof(wire), &got) &&
          got.port == ICHEATS_SHARED_GP_BASH_MOMENTUM);
    iCheatsSharedSet(&got);
    CHECK(iPlayerMovesBashMomentum() && !iGameplayOwnOn(iGAMEPLAY_BASH_MOMENTUM));
    iConfigSet("game.bash_momentum", "on");

    // The host's smash cancel (bit 23, the top bit of the wire's byte 6): the joiner's own
    // off follows it.
    iConfigSet("game.patrick_smash_cancel", "off");
    host.port = ICHEATS_SHARED_GP_SMASH_CANCEL;
    iCheatsSharedPack(&host, wire);
    CHECK(wire[6] == 0x80 && iCheatsSharedUnpack(wire, sizeof(wire), &got) &&
          got.port == ICHEATS_SHARED_GP_SMASH_CANCEL && iCheatsSharedPortValid(got.port));
    iCheatsSharedSet(&got);
    CHECK(iPlayerMovesSmashCancel() && !iGameplayOwnOn(iGAMEPLAY_SMASH_CANCEL) &&
          !iPlayerMovesBashMomentum());
    iConfigSet("game.patrick_smash_cancel", "on");

    // The host's air bash (bit 30, 0x40 in the wire's byte 7, beside the springboard's percent
    // of 0): the joiner's own off follows it.
    iConfigSet("game.spongebob_air_bash", "off");
    host.port = ICHEATS_SHARED_GP_AIR_BASH;
    iCheatsSharedPack(&host, wire);
    CHECK(wire[6] == 0 && wire[7] == 0x40 && iCheatsSharedUnpack(wire, sizeof(wire), &got) &&
          got.port == ICHEATS_SHARED_GP_AIR_BASH && iCheatsSharedPortValid(got.port));
    iCheatsSharedSet(&got);
    CHECK(iPlayerMovesAirBash() && !iGameplayOwnOn(iGAMEPLAY_AIR_BASH) &&
          !iPlayerMovesBashMomentum() && !iPlayerMovesSmashCancel() &&
          iGameplaySpringboardPercent() == 0);
    // With the springboard's percent beside it in the same byte.
    host.port = ICHEATS_SHARED_GP_AIR_BASH | (50u << ICHEATS_SHARED_GP_SPRINGBOARD_SHIFT);
    iCheatsSharedPack(&host, wire);
    CHECK(wire[7] == (0x40 | 50) && iCheatsSharedUnpack(wire, sizeof(wire), &got) &&
          got.port == host.port && iCheatsSharedPortValid(got.port));
    iCheatsSharedSet(&got);
    CHECK(iPlayerMovesAirBash() && iGameplaySpringboardPercent() == 50);
    iConfigSet("game.spongebob_air_bash", "on");

    // The host's (bits 13 and 14, 0x20 and 0x40 in the wire's byte 5): the joiner's own off
    // follows them, each by itself, and its own are untouched.
    host.port = ICHEATS_SHARED_GP_BOWL_INSTANT;
    iCheatsSharedPack(&host, wire);
    CHECK(wire[5] == 0x20 && wire[6] == 0 && wire[7] == 0 &&
          iCheatsSharedUnpack(wire, sizeof(wire), &got) && got.port == host.port &&
          iCheatsSharedPortValid(got.port));
    iCheatsSharedSet(&got);
    CHECK(iPlayerMovesInstantBowl() && !iPlayerMovesMultiBowl() &&
          !iGameplayOwnOn(iGAMEPLAY_BOWL_INSTANT) && !iPlayerMovesAirBash());
    host.port = ICHEATS_SHARED_GP_BOWL_MULTIPLE;
    iCheatsSharedPack(&host, wire);
    CHECK(wire[5] == 0x40 && iCheatsSharedUnpack(wire, sizeof(wire), &got) &&
          got.port == host.port && iCheatsSharedPortValid(got.port));
    iCheatsSharedSet(&got);
    CHECK(!iPlayerMovesInstantBowl() && iPlayerMovesMultiBowl() &&
          !iGameplayOwnOn(iGAMEPLAY_BOWL_MULTIPLE));
    // A joiner with both on follows a host with neither.
    iConfigSet("game.spongebowl_instant", "on");
    iConfigSet("game.spongebowl_multiple", "on");
    host.port = ICHEATS_SHARED_GP_AIR_BASH;
    iCheatsSharedSet(&host);
    CHECK(!iPlayerMovesInstantBowl() && !iPlayerMovesMultiBowl() &&
          iGameplayOwnOn(iGAMEPLAY_BOWL_INSTANT) && iGameplayOwnOn(iGAMEPLAY_BOWL_MULTIPLE));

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
          !iPlayerMovesFlopOnR() && iPlayerMovesBashMomentum() && iPlayerMovesSmashCancel() &&
          iPlayerMovesAirBash() && iGameplaySpringboardPercent() == 35);
    CHECK(iPlayerMovesInstantBowl() && iPlayerMovesMultiBowl());

    for (size_t i = 0; i < sizeof(kBools) / sizeof(kBools[0]); i++)
    {
        iConfigSet(kBools[i], "off");
    }
    iConfigSet("game.patrick_flop_button", "attack");
    iConfigSet("game.springboard_boost", "0");
    CHECK(iGameplaySharedBits() == 0);
}

// After TestConfig. The 0.9.9 cheats' D-pad buttons (iCheats.h) follow input.dpad_move_off as
// iTweakDpadMoveOff reads it: D-pad down for quick death, up for the character switch and
// right for the SpongeBall swap only
// while the D-pad moves nothing; their [cheats] keys are in the table with their defaults.
static void TestCheatsDpad()
{
    const char* keys[] = { "cheats.quick_death_button", "cheats.character_switch_button",
                           "cheats.spongeball_swap_button" };
    const char* defs[] = { "lrz", "lb", "rs" };
    const char* pads[] = { "dpad_down", "dpad_up", "dpad_right" };
    for (S32 i = 0; i < 3; i++)
    {
        const iConfigSetting* row = iConfigTableFind(keys[i]);
        CHECK(row != NULL && row->kind == ICONFIG_ENUM && strcmp(row->value, defs[i]) == 0 &&
              row->comment != NULL && strstr(row->choices, pads[i]) != NULL);
        iConfigSet(keys[i], pads[i]);
    }
    iConfigSet("input.dpad_move_off", "off");
    CHECK(!iTweakDpadMoveOff() && !iCheatsDpadFree() && !iCheatsQuickDeathOnDpad() &&
          !iCheatsCharSwitchOnDpad() && !iCheatsSpongeBallOnDpad());
    iConfigSet("input.dpad_move_off", "on");
    CHECK(iTweakDpadMoveOff() && iCheatsDpadFree() && iCheatsQuickDeathOnDpad() &&
          iCheatsCharSwitchOnDpad() && iCheatsSpongeBallOnDpad());
    for (S32 i = 0; i < 3; i++)
    {
        iConfigSet(keys[i], defs[i]);
    }
    CHECK(!iCheatsQuickDeathOnDpad() && !iCheatsCharSwitchOnDpad() && !iCheatsSpongeBallOnDpad());
    iConfigSet("input.dpad_move_off", "off");
    const iConfigSetting* row = iConfigTableFind("cheats.nitro_limit");
    CHECK(row != NULL && row->kind == ICONFIG_INT && strcmp(row->value, "0") == 0 && row->max == 99.0f);
    // The review's fix pass: player speed is off or double (hold to run faster is hold to dash),
    // the Points button is Y alone, and the dash's help says white and black reach the game.
    row = iConfigTableFind("cheats.player_speed");
    CHECK(row != NULL && row->kind == ICONFIG_ENUM && strcmp(row->choices, "off|double") == 0 &&
          strstr(row->comment, "hold_dash") != NULL);
    row = iConfigTableFind("cheats.points_button");
    CHECK(row != NULL && strstr(row->comment, "Hold Y") != NULL && strstr(row->comment, "LB") == NULL);
    row = iConfigTableFind("cheats.spongeball_swap");
    CHECK(row != NULL && row->kind == ICONFIG_BOOL && strcmp(row->value, "off") == 0);
    row = iConfigTableFind("gameplay.dash_button");
    CHECK(row != NULL && strstr(row->comment, "also reach the game") != NULL);
}

// After TestConfig. The Codes tab's two settings (iCodesState.h): the master switch off
// and the file codes.ini, in the table and written so; changed and saved.
static void TestCodesSettings(const char* scratch)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/config.ini", scratch);
    static char text[131072];
    CHECK(ReadFile(path, text, sizeof(text)));

    const iConfigSetting* on = iConfigTableFind("codes.enabled");
    CHECK(on != NULL && on->kind == ICONFIG_BOOL && strcmp(on->value, "off") == 0 &&
          on->comment != NULL);
    const iConfigSetting* file = iConfigTableFind("codes.file");
    CHECK(file != NULL && file->kind == ICONFIG_STRING && strcmp(file->value, "codes.ini") == 0 &&
          file->group != NULL && strcmp(file->group, "enabled") == 0);
    CHECK(strstr(text, "[codes]") != NULL);
    CHECK(strstr(text, "enabled = off") != NULL);
    CHECK(strstr(text, "file = codes.ini") != NULL);
    CHECK(iConfigGetBool("codes.enabled", TRUE) == FALSE);
    CHECK(strcmp(iConfigGetString("codes.file", ""), "codes.ini") == 0);

    iConfigSet("codes.enabled", "on");
    iConfigSet("codes.file", "my codes.ini");
    CHECK(iConfigGetBool("codes.enabled", FALSE) == TRUE);
    CHECK(iConfigSave());
    CHECK(ReadFile(path, text, sizeof(text)));
    CHECK(strstr(text, "enabled = on") != NULL);
    CHECK(strstr(text, "file = my codes.ini") != NULL);
    iConfigSet("codes.enabled", "off");
    iConfigSet("codes.file", "codes.ini");
    CHECK(iConfigSave());
}

// After TestConfig: the config layer is loaded, over the scratch folder's file.
static void TestGhost(const char* scratch)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/config.ini", scratch);
    static char text[131072];
    CHECK(ReadFile(path, text, sizeof(text)));

    const iConfigSetting* row = iConfigTableFind("ghost.time_trial");
    CHECK(row != NULL && row->kind == ICONFIG_BOOL && strcmp(row->value, "off") == 0 &&
          row->comment != NULL);
    const iConfigSetting* coop = iConfigTableFind("ghost.coop");
    CHECK(coop != NULL && coop->kind == ICONFIG_ENUM && strcmp(coop->value, "fastest") == 0 &&
          coop->choices != NULL && strcmp(coop->choices, "fastest|mine") == 0 &&
          coop->comment != NULL);
    CHECK(strstr(text, "[ghost]") != NULL);
    CHECK(strstr(text, "time_trial = off") != NULL);
    CHECK(strstr(text, "coop = fastest") != NULL);
    CHECK(!iGhostEnabled() && iGhostCoopSetting() == iGhost::kCoopFastest);

    iConfigSet("ghost.time_trial", "on");
    CHECK(iGhostEnabled());
    iConfigSet("ghost.coop", "mine");
    CHECK(iGhostCoopSetting() == iGhost::kCoopMine);
    CHECK(iConfigSave());
    CHECK(ReadFile(path, text, sizeof(text)));
    CHECK(strstr(text, "time_trial = on") != NULL);
    CHECK(strstr(text, "coop = mine") != NULL);
    iConfigSet("ghost.coop", "nobody");
    CHECK(iGhostCoopSetting() == iGhost::kCoopFastest);
    iConfigSet("ghost.time_trial", "off");
    iConfigSet("ghost.coop", "fastest");
    CHECK(!iGhostEnabled() && iGhostCoopSetting() == iGhost::kCoopFastest);
    CHECK(iConfigSave());
}

// After TestConfig. Enhancements > Player options (iPlayerOpts.h, iGameplayShared.h): the
// table's rows, off and written off; the word as config.ini gives it; a joiner follows the
// host's word and has its own back after.
static void TestPlayerOptions(const char* scratch)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/config.ini", scratch);
    static char text[131072];
    CHECK(ReadFile(path, text, sizeof(text)));

    // Every row off by default (the Fogger size 1), written so.
    const iConfigSetting* fog = iConfigTableFind("gameplay.fogger_size");
    CHECK(fog != NULL && fog->kind == ICONFIG_FLOAT && strcmp(fog->value, "1") == 0 &&
          fog->min == 0.25f && fog->max == 4.0f && fog->comment != NULL);
    CHECK(strstr(text, "fogger_size = 1") != NULL);
    const iConfigSetting* dash = iConfigTableFind("gameplay.hold_dash");
    CHECK(dash != NULL && dash->kind == ICONFIG_BOOL && strcmp(dash->value, "off") == 0);
    CHECK(strstr(text, "hold_dash = off") != NULL);
    const iConfigSetting* button = iConfigTableFind("gameplay.dash_button");
    CHECK(button != NULL && button->kind == ICONFIG_ENUM && strcmp(button->value, "back") == 0 &&
          button->choices != NULL && strcmp(button->choices, "back|lb|rb") == 0 &&
          button->group != NULL && strcmp(button->group, "hold_dash") == 0);
    CHECK(strstr(text, "dash_button = back") != NULL);
    CHECK(strstr(text, "[upgrades]") != NULL);
    for (S32 i = 0; i < IGAMEPLAY_UPGRADE_MOVES; i++)
    {
        const char* key = iGameplayUpgradeKey(i);
        CHECK(key != NULL);
        const iConfigSetting* row = key != NULL ? iConfigTableFind(key) : NULL;
        CHECK(row != NULL && row->kind == ICONFIG_BOOL && strcmp(row->value, "off") == 0 &&
              row->comment != NULL);
        char line[96];
        snprintf(line, sizeof(line), "%s = off", key != NULL ? strchr(key, '.') + 1 : "");
        CHECK(strstr(text, line) != NULL);
    }
    CHECK(iGameplayUpgradeKey(-1) == NULL && iGameplayUpgradeKey(IGAMEPLAY_UPGRADE_MOVES) == NULL);
    const iConfigSetting* menu = iConfigTableFind("upgrades.menu_button");
    CHECK(menu != NULL && menu->kind == ICONFIG_BOOL && strcmp(menu->value, "off") == 0);
    CHECK(strstr(text, "menu_button = off") != NULL);

    // All off: the word is 0 and the game reads the original.
    CHECK(!iCheatsFollowing() && iGameplayOwnOpts() == 0 && iGameplayOpts() == 0);
    CHECK(iGameplayUpgradesOff() == 0 && !iGameplayDash() && iGameplayFoggerScale() == 1.0f &&
          iGameplayOwnFoggerPercent() == 100);

    // The Fogger size: read to the nearest percent, held to 25 to 400; 1 is off.
    iConfigSet("gameplay.fogger_size", "1.5");
    CHECK(iGameplayOwnFoggerPercent() == 150 && iGameplayFoggerScale() == 0.01f * 150.0f &&
          iGameplayOwnOpts() == (150u << IGAMEPLAY_OPTS_FOGGER_SHIFT));
    iConfigSet("gameplay.fogger_size", "0.1");
    CHECK(iGameplayOwnFoggerPercent() == 25);
    iConfigSet("gameplay.fogger_size", "9");
    CHECK(iGameplayOwnFoggerPercent() == 400);
    iConfigSet("gameplay.fogger_size", "big");
    CHECK(iGameplayOwnFoggerPercent() == 100 && iGameplayFoggerScale() == 1.0f);
    iConfigSet("gameplay.fogger_size", "nan");
    CHECK(iGameplayOwnFoggerPercent() == 100);
    iConfigSet("gameplay.fogger_size", "1");
    CHECK(iGameplayOwnOpts() == 0);

    // Each on by itself.
    iConfigSet("upgrades.spongebowl_off", "on");
    CHECK(iGameplayUpgradesOff() == (1u << 2) && iGameplayOwnOpts() == (1u << 2));
    iConfigSet("upgrades.throw_off", "on");
    CHECK(iGameplayUpgradesOff() == ((1u << 2) | (1u << 7)));
    iConfigSet("gameplay.hold_dash", "on");
    CHECK(iGameplayDash() && iGameplayOwnOpts() == ((1u << 2) | (1u << 7) | IGAMEPLAY_OPTS_DASH));
    CHECK(iGameplayOptsValid(iGameplayOwnOpts()));
    CHECK(iConfigSave());
    CHECK(ReadFile(path, text, sizeof(text)));
    CHECK(strstr(text, "spongebowl_off = on") != NULL && strstr(text, "throw_off = on") != NULL &&
          strstr(text, "hold_dash = on") != NULL);

    // The word check.
    CHECK(iGameplayOptsValid(0) && iGameplayOptsValid(IGAMEPLAY_OPTS_BITS & ~IGAMEPLAY_OPTS_FOGGER_MASK) &&
          iGameplayOptsValid(25u << IGAMEPLAY_OPTS_FOGGER_SHIFT) &&
          iGameplayOptsValid(400u << IGAMEPLAY_OPTS_FOGGER_SHIFT) &&
          !iGameplayOptsValid(100u << IGAMEPLAY_OPTS_FOGGER_SHIFT) &&
          !iGameplayOptsValid(24u << IGAMEPLAY_OPTS_FOGGER_SHIFT) &&
          !iGameplayOptsValid(401u << IGAMEPLAY_OPTS_FOGGER_SHIFT) && !iGameplayOptsValid(1u << 9) &&
          !iGameplayOptsValid(1u << 31));

    // A joiner with bowl and throw off and the dash follows a host with only the Karate Spin
    // off and Foggers at 2x.
    iGameplayOptsSetHost((1u << 0) | (200u << IGAMEPLAY_OPTS_FOGGER_SHIFT));
    iCheatsShared host;
    memset(&host, 0, sizeof(host));
    host.version = ICHEATS_SHARED_VERSION;
    host.pointsMultiplier = 1;
    iCheatsSharedSet(&host);
    CHECK(iCheatsFollowing() && iGameplayUpgradesOff() == 1u && !iGameplayDash() &&
          iGameplayFoggerScale() == 2.0f &&
          iGameplayOpts() == ((1u << 0) | (200u << IGAMEPLAY_OPTS_FOGGER_SHIFT)));
    // Its own settings wait, untouched.
    CHECK(iGameplayOwnOpts() == ((1u << 2) | (1u << 7) | IGAMEPLAY_OPTS_DASH) &&
          iGameplayOwnFoggerPercent() == 100);
    // A bad word from a host is taken as all off.
    iGameplayOptsSetHost(1u << 30);
    CHECK(iGameplayOpts() == 0 && iGameplayFoggerScale() == 1.0f);
    iGameplayOptsSetHost(IGAMEPLAY_OPTS_DASH);
    CHECK(iGameplayDash() && iGameplayUpgradesOff() == 0);

    // The session ends: its own are back.
    iCheatsSharedRelease();
    CHECK(!iCheatsFollowing() && iGameplayUpgradesOff() == ((1u << 2) | (1u << 7)) && iGameplayDash() &&
          iGameplayFoggerScale() == 1.0f);

    for (S32 i = 0; i < IGAMEPLAY_UPGRADE_MOVES; i++)
    {
        iConfigSet(iGameplayUpgradeKey(i), "off");
    }
    iConfigSet("gameplay.hold_dash", "off");
    CHECK(iGameplayOwnOpts() == 0);
    CHECK(iConfigSave());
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
    TestCheatsDpad();
    TestDevExtras(argv[1]);
    TestDevExtrasCoop();
    TestGameplayCoop();
    TestPlayerOptions(argv[1]);
    TestFlopButton(argv[1]);
    TestBashMomentum(argv[1]);
    TestSmashCancel(argv[1]);
    TestAirBash(argv[1]);
    TestBowl(argv[1]);
    TestDrawDistance(argv[1]);
    TestEnemyTweaks(argv[1]);
    TestEnemyClouds(argv[1]);
    TestChallenges(argv[1]);
    TestChallengesCoop();
    TestReplay(argv[1]);
    TestGhost(argv[1]);
    TestCodesSettings(argv[1]);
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
