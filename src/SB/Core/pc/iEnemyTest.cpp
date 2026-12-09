// TSSM_TEST_NMELOG (iEnemyTest.h): the Poppers and Spinners for the checks of the
// enemy options (iEnemyTweaks.h). Port-only, compiled with the game units.

#include "iEnemyTest.h"

#include "iEnemyTweaks.h"
#include "xBehaviour.h"
#include "xEnt.h"
#include "zEntPlayer.h"
#include "zGlobals.h"
#include "zNMECommon.h"
#include "zNMETypeStandard.h"
#include "zNPCMgr.h"
#include "zNPCTypes.h"

extern F32 gRealTimeElapsed;

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace
{
    bool sParsed;
    S32 sEvery;
    // The game's clock as the log sees it: each frame's measured time added up.
    F64 sClock;

    const S32 kMaxTracked = 64;
    const void* sTracked[kMaxTracked];
    S32 sTrackedGoal[kMaxTracked];
    S32 sTrackedCount;

    const char* GoalName(S32 gid)
    {
        switch (gid)
        {
        case NME_GOAL_POPPER_NORMAL:
            return "normal";
        case NME_GOAL_POPPER_AWARE:
        case NME_GOAL_SPINNER_AWARE:
            return "aware";
        case NME_GOAL_POPPER_BATTLE:
        case NME_GOAL_SPINNER_BATTLE:
            return "battle";
        case NME_GOAL_POPPER_ATTACK:
            return "attack";
        case NME_GOAL_POPPER_EVADE:
            return "evade";
        case NME_GOAL_POPPER_WOUND:
        case NME_GOAL_WOUND:
            return "wound";
        case NME_GOAL_NOTICE:
            return "notice";
        case NME_GOAL_SPOOKED:
            return "spooked";
        case NME_GOAL_TAUNT:
            return "taunt";
        case NME_GOAL_IDLE:
            return "idle";
        case NME_GOAL_PATROL:
            return "patrol";
        case NME_GOAL_WANDER:
            return "wander";
        case NME_GOAL_EVILPAT:
            return "evilpat";
        case NME_GOAL_STUNNED:
            return "stunned";
        case NME_GOAL_AFTERLIFE:
            return "afterlife";
        case NME_GOAL_SPAWN:
            return "spawn";
        case NME_GOAL_SCAREWAIT:
            return "scarewait";
        case NME_GOAL_SCARE:
            return "scare";
        case NME_GOAL_PATCARRY:
        case NME_GOAL_PATTWIRL:
        case NME_GOAL_PATTHROW:
            return "carried";
        default:
            return "other";
        }
    }

    const char* KindOf(S32 type)
    {
        if (type >= NME_TYPE_POPPER_V1 && type <= NME_TYPE_POPPER_V3)
        {
            return "popper";
        }
        if (type >= NME_TYPE_SPINNER_V1 && type <= NME_TYPE_SPINNER_V3)
        {
            return "spinner";
        }
        // The SpongeBowl options' checks (tools/gameplay_runs.py): Mervyn deflects the ball.
        if (type >= NME_TYPE_MERVYN_V1 && type <= NME_TYPE_MERVYN_V3)
        {
            return "mervyn";
        }
        return NULL;
    }

    S32* TrackedGoal(const void* who)
    {
        for (S32 i = 0; i < sTrackedCount; i++)
        {
            if (sTracked[i] == who)
            {
                return &sTrackedGoal[i];
            }
        }
        if (sTrackedCount == kMaxTracked)
        {
            return NULL;
        }
        sTracked[sTrackedCount] = who;
        sTrackedGoal[sTrackedCount] = -1;
        return &sTrackedGoal[sTrackedCount++];
    }
} // namespace

void iEnemyTestFrame(S32 frame)
{
    if (!sParsed)
    {
        sParsed = true;
        const char* every = getenv("TSSM_TEST_NMELOG");
        sEvery = every != NULL ? atoi(every) : 0;
    }
    if (sEvery <= 0 || globals.sceneCur == NULL)
    {
        return;
    }
    sClock += gRealTimeElapsed;

    xEnt* plyr = xglobals->___player_ent_dont_use_directly;
    if (plyr == NULL || plyr->model == NULL || plyr->model->Anim == NULL ||
        plyr->model->Anim->Single == NULL || plyr->model->Anim->Single->State == NULL)
    {
        return;
    }
    const xVec3* pp = xEntGetPos(plyr);
    const xAnimState* st = plyr->model->Anim->Single->State;
    const bool sneak = iEnemySneakAnim(st->UserFlags, gCurrentPlayer == eCurrentPlayerSpongeBob);
    const bool periodic = frame % sEvery == 0;

    st_XORDEREDARRAY* list = zNPCMgr_GetNPCList();
    if (list == NULL)
    {
        return;
    }
    bool playerLogged = false;
    for (S32 i = 0; i < list->cnt; i++)
    {
        zNMECommon* npc = (zNMECommon*)list->list[i];
        const char* kind = KindOf((S32)npc->itemType);
        if (kind == NULL || npc->model == NULL || npc->psy_self == NULL)
        {
            continue;
        }
        const S32 gid = npc->psy_self->GIDOfActive();
        S32* last = TrackedGoal(npc);
        const bool changed = last != NULL && *last != gid;
        if (last != NULL)
        {
            *last = gid;
        }
        if (!periodic && !changed)
        {
            continue;
        }

        if (!playerLogged)
        {
            printf("tssm: test: frame %d: t %.3f player %d at (%.2f, %.2f, %.2f) anim %s flags "
                   "0x%x sneak %d\n",
                   (int)frame, sClock, (int)gCurrentPlayer, pp->x, pp->y, pp->z, st->Name,
                   (unsigned)st->UserFlags, sneak ? 1 : 0);
            playerLogged = true;
        }
        const xMat4x3* mat = (xMat4x3*)npc->model->Mat;
        const F32 dx = pp->x - mat->pos.x;
        const F32 dz = pp->z - mat->pos.z;
        char goal[32];
        snprintf(goal, sizeof(goal), "%s", GoalName(gid));
        if (strcmp(goal, "other") == 0)
        {
            snprintf(goal, sizeof(goal), "goal%08X", (unsigned)gid);
        }
        // Both kinds are standard enemies; a dazed one says whether its stars are up.
        if (((zNMEStandard*)npc)->haz_dazed != NULL)
        {
            snprintf(goal + strlen(goal), sizeof(goal) - strlen(goal), "+stars");
        }
        // What the level forces (0 never, 1 normal, 2 always): a forced notice is kept.
        printf("tssm: test: frame %d: t %.3f %s %08X %s%s at (%.2f, %.2f, %.2f) facing (%.2f, "
               "%.2f) player %.2f away %s detect %d attack %d\n",
               (int)frame, sClock, kind, (unsigned)npc->id, goal, changed ? " (new)" : "",
               mat->pos.x, mat->pos.y, mat->pos.z, mat->at.x, mat->at.z,
               xsqrt(dx * dx + dz * dz),
               iEnemyIsBehind(dx, dz, mat->at.x, mat->at.z) ? "behind" : "in front",
               (int)npc->runtimeData.overrideDetect, (int)npc->runtimeData.overrideAttack);
    }
    fflush(stdout);
}
