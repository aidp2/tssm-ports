// The game's own cloud particle updates (zNMEParFXTypeFogBreath.cpp's
// FogSysUpdate and zNMEParFXTypePuffRing.cpp's PuffSysUpdate), compiled into
// tssm_cloudratetest with the game's flags (CMakeLists.txt), so the test runs
// the update the game runs rather than a copy of it, and the game's particle
// blocks (xParticleBatch.cpp). What else the files
// reach for is stood in for below: no camera sees the particles (so nothing is
// drawn and nobody is hurt), and the hold, the level's count and the enemy
// clouds setting are the test's to set.

#include "zWadNME.h"

#include "zNMEParFXTypeFogBreath.cpp"
#include "zNMEParFXTypePuffRing.cpp"
#include "xParticleBatch.cpp"

#include "tests/cloudratetest.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

// ---- stand-ins -----------------------------------------------------------------

static S32 sHeld;
static S32 sPace = iCLOUD_SAME_SIZE;
alignas(16) static U8 sPlayer[sizeof(zPlayer)];
zGlobals globals;
xGlobals* xglobals = &globals;
NPARInfo* g_npar_info[NPAR_TYP_NOMORE];
NPARMgmt g_npar_mgmt[NPAR_TYP_NOMORE];

S32 iExtrasHeldRetraces()
{
    return sHeld;
}

S32 iEnemyCloudPace()
{
    return sPace;
}

void iCoopParticleHit(const F32*, F32)
{
}

RwFrustumTestResult RwCameraFrustumTestSphere(const RwCamera*, const RwSphere*)
{
    return rwSPHEREOUTSIDE;
}

S32 zEntPlayer_DamageNPCKnockBack(xBase*, U32, xVec3*, ePlayerNMEDamage)
{
    return 0;
}

U32 gActiveHeap;

void* xMemAlloc(U32, U32 size, S32)
{
    return malloc(size);
}

RpAtomic* RpPTankAtomicUnlock(RpAtomic* atomic)
{
    return atomic;
}

RwInt32 _rpPTankAtomicDataOffset;

U32 xrand_GenRandInt32()
{
    return 0x80000000u;
}

F32 icos(F32 a)
{
    return cosf(a);
}

F32 isin(F32 a)
{
    return sinf(a);
}

F32 xDangleClamp(F32 a)
{
    return a;
}

// ---- the runs --------------------------------------------------------------------

namespace
{
    template <class Par, class Emitter>
    CloudRun Fly(S32 (*update)(U8*, S32, ptank_pool&, F32, void*), Emitter& emitter, F32 dt,
                 S32 held, F32 seconds, F32 speed, F32 lift, S32 pace, S32 level)
    {
        sHeld = held;
        sPace = pace;
        globals.minVSyncCnt = (U32)(level > 0 ? level : held > 1 ? held : 1);
        xglobals->___player_ent_dont_use_directly = (zPlayer*)sPlayer;

        Par par;
        memset(&par, 0, sizeof(par));
        par.emitter = &emitter;
        par.vel.assign(0.0f, 0.0f, speed);
        par.tym_lifespan = 100.0f;
        par.tmr_remain = 100.0f;
        par.fac_abuse = lift != 0.0f ? 1.0f : 0.0f;
        par.pct_keep = (U8)emitter.pct_keep;
        par.size = 1.0f;

        CloudRun run;
        run.frames = 0;
        F32 t = 0.0f;
        ptank_pool pool;
        while (t < seconds)
        {
            update((U8*)&par, 1, pool, dt, NULL);
            if (run.frames < CLOUDRUN_FRAMES)
            {
                run.vel[run.frames] = par.vel.z;
            }
            run.frames++;
            t += dt;
        }
        run.reach = par.pos.z;
        run.rise = par.pos.y;
        run.speed = par.vel.z;
        return run;
    }
} // namespace

CloudRun CloudTestFog(F32 pct_keep, F32 dt, S32 held, F32 seconds, F32 speed, F32 lift, S32 pace,
                      S32 level)
{
    static FogBreathEmitter emitter;
    memset(&emitter, 0, sizeof(emitter));
    emitter.pct_keep = (S8)pct_keep;
    emitter.siz_base[0] = 0.05f;
    emitter.siz_base[1] = 1.4f;
    emitter.colr_base.a = 0xC8;
    emitter.acc_base.assign(0.0f, lift, 0.0f);
    return Fly<FogParticle>(FogBreath::FogSysUpdate, emitter, dt, held, seconds, speed, lift, pace,
                            level);
}

CloudRun CloudTestPuff(F32 pct_keep, F32 dt, S32 held, F32 seconds, F32 speed, F32 lift, S32 pace,
                       S32 level)
{
    static PuffEmitter emitter;
    memset(&emitter, 0, sizeof(emitter));
    emitter.pct_keep = (S8)pct_keep;
    emitter.siz_base[0] = 0.05f;
    emitter.siz_base[1] = 1.4f;
    emitter.colr_base.a = 0xC8;
    emitter.acc_base.assign(0.0f, lift, 0.0f);
    return Fly<PuffParticle>(PuffRing::PuffSysUpdate, emitter, dt, held, seconds, speed, lift, pace,
                             level);
}

CloudPool CloudTestPool(S32 which)
{
    xParticleBatchSystem system;
    memset(&system, 0, sizeof(system));
    system.stride = which == 0 ? (S32)sizeof(FogParticle) : (S32)sizeof(PuffParticle);
    xParticleBatchSceneEnter();
    const S32 id = xParticleBatchAddSystem(system);
    CloudPool pool;
    U8* mem;
    pool.stride = system.stride;
    pool.first = xParticleBatchEmit(id, 1000, &mem);
    pool.total = pool.first;
    for (S32 n; (n = xParticleBatchEmit(id, 1000, &mem)) > 0;)
    {
        pool.total += n;
    }
    return pool;
}
