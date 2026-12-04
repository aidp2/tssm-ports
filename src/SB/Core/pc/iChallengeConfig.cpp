// The challenge options' settings, time text and records file (iChallengeConfig.h).

#include "iChallengeConfig.h"

#include "iCheats.h"
#include "iConfig.h"
#include "iHost.h"
#include "iTweaks.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static_assert(ICHALLENGE_MAX_NEXT_RINGS - 1 == ICHEATS_SHARED_CH_NEXT_RINGS_MAX,
              "co-op: the rings shown at once fit the challenges word");

namespace
{
    // The host's word while a joiner follows one; NULL otherwise.
    const iCheatsShared* Host()
    {
        return iCheatsSharedFollowed();
    }

    bool Switch(const char* key, U32 bit)
    {
        const iCheatsShared* host = Host();
        if (host != NULL)
        {
            return (host->challenges & bit) != 0;
        }
        return iConfigGetBool(key, FALSE) != 0;
    }
} // namespace

S32 iChallengeOwnNextRings()
{
    const S32 n = iConfigGetInt("rings.next_rings", 1);
    return n < 1 ? 1 : (n > ICHALLENGE_MAX_NEXT_RINGS ? ICHALLENGE_MAX_NEXT_RINGS : n);
}

S32 iChallengeNextRings()
{
    const iCheatsShared* host = Host();
    if (host != NULL)
    {
        // iCheatsSharedChallengesValid has held it to 0 to 4.
        return 1 + (S32)(host->challenges & ICHEATS_SHARED_CH_NEXT_RINGS_MASK);
    }
    return iChallengeOwnNextRings();
}

bool iChallengeRingCheckpoints()
{
    return Switch("rings.checkpoints", ICHEATS_SHARED_CH_CHECKPOINTS);
}

bool iChallengeNoTimeLimit()
{
    return Switch("rings.no_time_limit", ICHEATS_SHARED_CH_NO_TIME_LIMIT);
}

bool iChallengeShowBoth()
{
    return Switch("time.show_both", ICHEATS_SHARED_CH_SHOW_BOTH);
}

bool iChallengeBothTokens()
{
    return Switch("time.both_tokens", ICHEATS_SHARED_CH_BOTH_TOKENS);
}

U32 iChallengeSharedBits()
{
    U32 bits = (U32)(iChallengeNextRings() - 1) & ICHEATS_SHARED_CH_NEXT_RINGS_MASK;
    bits |= iChallengeRingCheckpoints() ? ICHEATS_SHARED_CH_CHECKPOINTS : 0u;
    bits |= iChallengeNoTimeLimit() ? ICHEATS_SHARED_CH_NO_TIME_LIMIT : 0u;
    bits |= iChallengeShowBoth() ? ICHEATS_SHARED_CH_SHOW_BOTH : 0u;
    bits |= iChallengeBothTokens() ? ICHEATS_SHARED_CH_BOTH_TOKENS : 0u;
    return bits;
}

bool iChallengeHostDecides()
{
    return iCheatsFollowing();
}

void iChallengeFormatTime(F32 seconds, char* out, S32 size)
{
    if (out == NULL || size <= 0)
    {
        return;
    }
    if (iTweakRaceTimer60ths())
    {
        iTweakRaceTimerFormat(seconds, out, size);
        return;
    }

    // As zRaceTimer's tag: whole seconds, minutes only from one minute on.
    const U32 sec = seconds > 0.0f ? (U32)seconds : 0;
    if (sec >= 60)
    {
        snprintf(out, (size_t)size, "%u:%02u", (unsigned)(sec / 60), (unsigned)(sec % 60));
    }
    else
    {
        snprintf(out, (size_t)size, "%02u", (unsigned)sec);
    }
}

iChallengeRecord* iChallengeRecordFor(iChallengeRecords& r, const char* scene, bool make)
{
    for (S32 i = 0; i < r.count; i++)
    {
        if (strncmp(r.rec[i].scene, scene, 4) == 0)
        {
            return &r.rec[i];
        }
    }
    if (!make || r.count >= ICHALLENGE_MAX_RECORDS)
    {
        return NULL;
    }
    iChallengeRecord& rec = r.rec[r.count++];
    memset(&rec, 0, sizeof(rec));
    strncpy(rec.scene, scene, 4);
    rec.scene[4] = '\0';
    return &rec;
}

void iChallengeRecordsRead(const char* path, iChallengeRecords& r)
{
    r.count = 0;
    FILE* f = path != NULL ? fopen(path, "rb") : NULL;
    if (f == NULL)
    {
        return;
    }

    char line[128];
    iChallengeRecord* cur = NULL;
    while (fgets(line, sizeof(line), f) != NULL)
    {
        char scene[8];
        char key[32];
        char value[32];
        if (line[0] == '[' && sscanf(line, "[%4[A-Za-z0-9]", scene) == 1 && strlen(scene) == 4 &&
            line[5] == ']')
        {
            cur = iChallengeRecordFor(r, scene, true);
        }
        else if (cur != NULL && sscanf(line, " %31[a-z_] = %31s", key, value) == 2)
        {
            if (strcmp(key, "ring_best") == 0)
            {
                const F32 t = (F32)atof(value);
                cur->ringBest = t > 0.0f && t < 1.0e6f ? t : 0.0f;
            }
            else if (strcmp(key, "macho_held") == 0)
            {
                cur->machoHeld = atoi(value) == 1;
            }
        }
    }
    fclose(f);
}

bool iChallengeRecordsWrite(const char* path, const iChallengeRecords& r)
{
    if (path == NULL)
    {
        return false;
    }

    // Written whole, then put in place, so a crash leaves the old file or the new one.
    char tmp[600];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    FILE* f = fopen(tmp, "wb");
    if (f == NULL)
    {
        return false;
    }
    fprintf(f, "# TSSM Dehydrated: challenge records for the save beside this file\n"
               "# (Enhancements > Challenges). Not part of the save.\n");
    for (S32 i = 0; i < r.count; i++)
    {
        const iChallengeRecord& rec = r.rec[i];
        if (rec.ringBest <= 0.0f && !rec.machoHeld)
        {
            continue;
        }
        fprintf(f, "[%s]\n", rec.scene);
        if (rec.ringBest > 0.0f)
        {
            fprintf(f, "ring_best = %.4f\n", rec.ringBest);
        }
        if (rec.machoHeld)
        {
            fprintf(f, "macho_held = 1\n");
        }
    }
    const bool ok = fflush(f) == 0;
    if (ok)
    {
        iHostFlushFile(f);
    }
    if (fclose(f) != 0 || !ok)
    {
        remove(tmp);
        return false;
    }
    // Put over the old file in one step (on Windows too, where rename() will not
    // replace a file), so a stop at any point leaves one or the other whole.
    if (!iHostRenameReplace(tmp, path))
    {
        remove(tmp);
        return false;
    }
    return true;
}
