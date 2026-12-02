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
//   - the Manliness Points cap and sound (iGameplay.h): two settings, off,
//     either on alone, and an older file with only the cap on keeps it on and
//     the sound not muted.
//
// The pad table is a stand-in here (below), as in tssm_cheattest; the config
// layer is the game's own, over a config.ini in the scratch folder.

#include "iConfig.h"
#include "iConfigTable.h"
#include "iPadBind.h"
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

// After TestConfig. The Manliness Points settings (iGameplay.h): the cap and the counter's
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
    TestManliness(argv[1]);

    if (sFailures != 0)
    {
        printf("tssm_tweaktest: %d of %d checks failed\n", sFailures, sChecks);
        return 1;
    }
    printf("tssm_tweaktest: all %d checks passed\n", sChecks);
    return 0;
}
