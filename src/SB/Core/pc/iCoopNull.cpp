#include "iCoop.h"
#include "iCoopLocal.h"

// A build without co-op (TSSM_COOP=OFF in CMakeLists.txt; always the 3DS): the
// shared code's calls into co-op, each giving the answer co-op gives while it
// is off (iCoop.h), so the game is exactly the single-player game. The Co-op
// tab's half is gui/iGuiCoopNull.cpp.

bool gCoopEventScope = false;
bool gCoopGuestHits = false;

// --- the game's hooks (iCoop.h) ---

void iCoopFrame(F32, S32)
{
}

void iCoopRenderPartner()
{
}

void iCoopRenderPartnerBalls()
{
}

bool iCoopWorldGuestPose(xBase*, F32, bool)
{
    return false;
}

bool iCoopWorldGuestOwns(xBase*)
{
    return false;
}

bool iCoopWorldNoDamage(xBase*)
{
    return false;
}

void iCoopStandInBegin(xBase*)
{
}

void iCoopStandInEnd()
{
}

bool iCoopStandInActive()
{
    return false;
}

bool iCoopCullNearPartner(const F32*, F32)
{
    return false;
}

void iCoopWorldDeathFx(xBase*)
{
}

bool iCoopNoAutoSave()
{
    return false;
}

void iCoopWorldSceneExit()
{
}

void iCoopWorldSceneReset()
{
}

bool iCoopGuestHit(xBase*, S32, const F32*)
{
    return false;
}

bool iCoopClaimPowerup(S32*)
{
    return false;
}

S32 iCoopStandInHit(xBase*, U32, S32, const F32*, S32)
{
    return 0;
}

void iCoopStandInEvent(xBase*, U32, const F32*)
{
}

bool iCoopStandInNear(const F32*)
{
    return false;
}

bool iCoopGuestRespawn()
{
    return false;
}

U32 iCoopGuestRespawns(bool* pending)
{
    if (pending != NULL)
    {
        *pending = false;
    }
    return 0;
}

bool iCoopPickupTouch(xBase*)
{
    return false;
}

// The game's own test: zNMECommon::Damage's "tmr_invuln < 0 && IsPresent()".
bool iCoopEnemyHittable(xBase*, F32 invuln, S32 present, S32, const F32*, S32, S32)
{
    return invuln < 0.0f && present;
}

bool iCoopGuestBreakableHit(xBase*, U32, const F32*)
{
    return false;
}

bool iCoopParticleWanted()
{
    return false;
}

void iCoopParticleHit(const F32*, F32)
{
}

bool iCoopPickupGiven(xBase*)
{
    return false;
}

bool iCoopPickupNoAward(xBase*)
{
    return false;
}

bool iCoopCounterHeld(xBase*, U32)
{
    return false;
}

bool iCoopProgressClaim(S32, S32)
{
    return false;
}

bool iCoopKeepSceneSave(U32)
{
    return false;
}

void iCoopButtonPress(xBase*, U32)
{
}

S32 iCoopScopeEnter(xBase*, xBase*, U32)
{
    return 0;
}

void iCoopScopeLeave(xBase*, U32)
{
}

void iCoopGuestThingHit(xBase*, xBase*, U32)
{
}

void iCoopMenuFrame()
{
}

bool iCoopHoldsTitle()
{
    return false;
}

bool iCoopCutsTitleMovie()
{
    return false;
}

void iCoopGameStart(U32)
{
}

void iCoopLevelStartBarrier(U32)
{
}

bool iCoopRefusePortal(U32)
{
    return false;
}

bool iCoopRefusePadPress(xBase*, U32)
{
    return false;
}

void iCoopTalkStarting(xBase*)
{
}

void iCoopTalkStarted(xBase*, const char*, const void*)
{
}

bool iCoopTalkShown(xBase*)
{
    return false;
}

bool iCoopTalkShownEvent(xBase*, U32)
{
    return false;
}

void iCoopTalkStopped(xBase*)
{
}

S32 iCoopTalkHold(xBase*, U8*)
{
    return 0;
}

void iCoopTalkStepped(xBase*, bool, bool)
{
}

bool iCoopMovieSkipStart(U32)
{
    return false;
}

void iCoopMovieStopped(U32)
{
}

bool iCoopMovieSkipRefused()
{
    return false;
}

bool iCoopMovieCut()
{
    return false;
}

bool iCoopMovieFollowsHost()
{
    return false;
}

void iCoopShowCutsceneStart(xBase*, const F32*)
{
}

void iCoopShowCutsceneEnd(xBase*)
{
}

void iCoopShowFlyStart(xBase*)
{
}

void iCoopShowFlyStop()
{
}

bool iCoopMaySkipShow()
{
    return true;
}

bool iCoopNoSave()
{
    return false;
}

bool iCoopCostumeOverride(S32, U32*)
{
    return false;
}

S32 iCoopExtraPlayerPacks(U32, const U32*, S32, U32*, S32)
{
    return 0;
}

void* iCoopLocalModelInfo(S32, U32*)
{
    return NULL;
}

// --- the platform layer ---

void iCoopInit()
{
}

void iCoopShutdown()
{
}

void iCoopGameBeat()
{
}

void iCoopMovieBusy(bool)
{
}

void iCoopKick()
{
}

void iCoopRejoin()
{
}

bool iCoopNeedsPassword()
{
    return false;
}

void iCoopGoToHost()
{
}

bool iCoopHudActive()
{
    return false;
}

void iCoopTestBlackout(F32)
{
}

bool iCoopTestPressClaim(xBase*, U32)
{
    return false;
}

// --- local co-op (iCoopLocal.h): always the only copy ---

iCoopLocalRole iCoopLocalGetRole()
{
    return ICOOP_LOCAL_OFF;
}

bool iCoopLocalPlayer2()
{
    return false;
}

bool iCoopLocalAvailable()
{
    return false;
}

void iCoopLocalInit()
{
}

void iCoopLocalApplyBoot()
{
}

void iCoopLocalShutdown()
{
}
