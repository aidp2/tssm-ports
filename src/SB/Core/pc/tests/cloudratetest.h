#ifndef CLOUDRATETEST_H
#define CLOUDRATETEST_H

#include <types.h>

#include "iOriginalRate.h"

// tssm_cloudratetest: one particle of a cloud flown through the game's own
// update (tests/cloudratetest_game.cpp).

#define CLOUDRUN_FRAMES 64

struct CloudRun
{
    F32 reach;                  // how far it went
    F32 rise;                   // how far its lift took it up
    F32 speed;                  // its speed at the end
    S32 frames;                 // the updates it took
    F32 vel[CLOUDRUN_FRAMES];   // its speed after each of the first updates
};

// A particle of a Fogger's breath (FogSysUpdate) or of a puff (PuffSysUpdate)
// that keeps `pct_keep` percent of its speed each original frame, started at
// `speed` and flown for `seconds` in frames of `dt`, with the GameCube holding
// `held` retraces (iExtrasHeldRetraces; 0 for none). `lift` pushes it up, as the
// emitters' acc_base does. `pace` is the enemy clouds setting (iEnemyCloudPace,
// an iCloudPace) and `level` the level's own retrace count (globals.minVSyncCnt:
// 2 in the GameCube's six 30 fps levels); 0 takes `held`, or 1.
CloudRun CloudTestFog(F32 pct_keep, F32 dt, S32 held, F32 seconds, F32 speed, F32 lift = 0.0f,
                      S32 pace = iCLOUD_SAME_SIZE, S32 level = 0);
CloudRun CloudTestPuff(F32 pct_keep, F32 dt, S32 held, F32 seconds, F32 speed, F32 lift = 0.0f,
                       S32 pace = iCLOUD_SAME_SIZE, S32 level = 0);

// A breath's (0) or a puff's (1) particles in the game's own blocks: how many
// one block takes, and how many all of them take, one system alone.
struct CloudPool
{
    S32 stride;
    S32 first;
    S32 total;
};
CloudPool CloudTestPool(S32 which);

#endif
