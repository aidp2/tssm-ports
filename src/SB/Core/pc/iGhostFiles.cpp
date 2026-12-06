// The time trial ghost's files beside the save slot (iGhostSettings.h).

#include "iGhostSettings.h"

#include "iHost.h"
#include "iSaveStore.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const U32 kGhostScenes[IGHOST_SCENES] = { 'BB01', 'GG02', 'PT02', 'TT02', 'DE02', 'SC02', 'TR01' };

namespace
{
    U32 sClearGeneration;
}

bool iGhostSlot(S32* target, S32* game)
{
    if (iSaveStoreAutoSaveSlot(target, game))
    {
        return true;
    }
    // TSSM_TEST_GHOSTSLOT=A1: a test run that boots straight into a level (no
    // save loaded) keeps its ghosts beside that slot, so a second run reads them.
    static int sTestRead;
    static S32 sTestTarget;
    static S32 sTestGame;
    if (sTestRead == 0)
    {
        const char* v = getenv("TSSM_TEST_GHOSTSLOT");
        sTestRead = (v != NULL && iSaveStoreParseSlot(v, &sTestTarget, &sTestGame)) ? 1 : 2;
    }
    if (sTestRead == 1)
    {
        *target = sTestTarget;
        *game = sTestGame;
        return true;
    }
    return false;
}

void iGhostSceneName(U32 scene, char* out)
{
    for (int i = 0; i < 4; i++)
    {
        char c = (char)(scene >> (24 - 8 * i));
        out[i] = ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) ? c : '_';
    }
    out[4] = '\0';
}

void iGhostFilePath(S32 target, S32 game, U32 scene, U8 task, char* out, size_t outsize)
{
    char slot[512];
    char name[8];
    iSaveStoreSlotPath(target, game, slot, sizeof(slot));
    iGhostSceneName(scene, name);
    snprintf(out, outsize, "%s-%s-%d.ghost", slot, name, (int)task);
}

bool iGhostReadFile(S32 target, S32 game, U32 scene, U8 task, std::vector<U8>& out)
{
    char path[600];
    iGhostFilePath(target, game, scene, task, path, sizeof(path));
    out.clear();
    iHostFileInfo info;
    if (!iHostStat(path, &info))
    {
        return false;
    }
    // Never more than a ghost can be: a damaged or foreign file is not read whole.
    if (!info.is_file || info.size > (U64)iGhost::kMaxBlob)
    {
        printf("tssm: ghost: %s is larger than a ghost can be; not read\n", path);
        return false;
    }
    return iSaveStoreReadFile(path, out, NULL, 0);
}

bool iGhostWriteFile(S32 target, S32 game, U32 scene, U8 task, const std::vector<U8>& blob,
                     char* err, size_t errsize)
{
    char path[600];
    iGhostFilePath(target, game, scene, task, path, sizeof(path));
    return !blob.empty() && iSaveStoreWriteFile(path, &blob[0], blob.size(), false, err, errsize);
}

S32 iGhostCountFiles(S32 target, S32 game)
{
    S32 n = 0;
    for (S32 s = 0; s < IGHOST_SCENES; s++)
    {
        for (U8 t = 1; t <= IGHOST_TASKS; t++)
        {
            char path[600];
            iGhostFilePath(target, game, kGhostScenes[s], t, path, sizeof(path));
            iHostFileInfo info;
            if (iHostStat(path, &info) && info.is_file)
            {
                n++;
            }
        }
    }
    return n;
}

S32 iGhostClearFiles(S32 target, S32 game)
{
    S32 n = 0;
    for (S32 s = 0; s < IGHOST_SCENES; s++)
    {
        for (U8 t = 1; t <= IGHOST_TASKS; t++)
        {
            char path[600];
            iGhostFilePath(target, game, kGhostScenes[s], t, path, sizeof(path));
            iHostFileInfo info;
            if (iHostStat(path, &info) && iHostRemoveFile(path))
            {
                n++;
            }
        }
    }
    sClearGeneration++;
    printf("tssm: ghost: %d saved ghost(s) deleted\n", (int)n);
    return n;
}

U32 iGhostClearGeneration()
{
    return sClearGeneration;
}
