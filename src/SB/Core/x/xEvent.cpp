#include "xEvent.h"

#include "xEnt.h"
#include "xstransvc.h"
#include "zScene.h"

#ifdef PLATFORM_PC
#include "iCoop.h"
#endif

void zEntEvent(char* to, U32 toEvent)
{
    U32 id = xStrHash(to);
    xBase* sendTo = zSceneFindObject(id);

    if (sendTo)
    {
        zEntEvent(sendTo, toEvent);
    }
}

void zEntEvent(U32 toID, U32 toEvent)
{
    xBase* sendTo = zSceneFindObject(toID);

    if (sendTo)
    {
        zEntEvent(sendTo, toEvent);
    }
}

void zEntEvent(U32 toID, U32 toEvent, F32 toParam0, F32 toParam1, F32 toParam2, F32 toParam3)
{
    xBase* sendTo;
    F32 toParam[4];

    toParam[0] = toParam0;
    toParam[1] = toParam1;
    toParam[2] = toParam2;
    toParam[3] = toParam3;

    sendTo = zSceneFindObject(toID);

    if (sendTo)
    {
        zEntEvent(sendTo, toEvent, toParam);
    }
}

void zEntEvent(xBase* from, U32 fromEvent, xBase* to, U32 toEvent, const F32* toParam,
               xBase* toParamWidget, U32 toParamWidgetID, ForceEvent forceEvent)
{
#ifdef PLATFORM_PC
    // Online co-op (docs/MULTIPLAYER.md 15.5): on the host, an event a
    // guest's button press started runs in the partner's scope, where one
    // meant for this game's own player, camera or screen is not handled (2).
    // One flag test otherwise; the flag is never set while co-op is off.
    S32 coopScope = gCoopEventScope ? iCoopScopeEnter(from, to, toEvent) : 0;
    // Protocol 15 (15.12): on a guest, a hit the game's own code sent (no
    // sender, or a SpongeBowl ball, which sends its own) to a thing the
    // host's game runs is also asked of the host. One flag test otherwise;
    // the flag is never set while co-op is off.
    if (gCoopGuestHits)
    {
        iCoopGuestThingHit(from, to, toEvent);
    }
#endif

    if (toEvent == eEventDisable)
    {
        xBaseDisable(to);
    }
    else if (toEvent == eEventEnable)
    {
        xBaseEnable(to);
    }

#ifdef PLATFORM_PC
    if (coopScope != 2 && to->eventFunc && (xBaseIsEnabled(to) || forceEvent == FE_YES))
#else
    if (to->eventFunc && (xBaseIsEnabled(to) || forceEvent == FE_YES))
#endif
    {
        to->eventFunc(from, to, toEvent, toParam, toParamWidget, toParamWidgetID);

        if (to->baseFlags & 0x20)
        {
            if (toEvent == eEventCollisionOn || toEvent == eEventCollision_Visible_On)
            {
                ((xEnt*)to)->collisionEventReceived = 1;
            }
            else if (toEvent == eEventCollisionOff || toEvent == eEventCollision_Visible_Off)
            {
                ((xEnt*)to)->collisionEventReceived = 2;
            }
        }
    }

    if (xBaseIsEnabled(to) && to->linkCount)
    {
        xLinkAsset* idx = to->link;

        for (S32 i = 0; i < to->linkCount; i++, idx++)
        {
            if (toEvent == idx->srcEvent)
            {
                if (!idx->chkAssetID || (from && idx->chkAssetID == from->id))
                {
                    xBase* sendTo = zSceneFindObject(idx->dstAssetID);

                    if (sendTo)
                    {
                        xBase* b = NULL;

                        if (idx->paramWidgetAssetID)
                        {
                            b = zSceneFindObject(idx->paramWidgetAssetID);

                            if (!b)
                            {
                                b = (xBase*)xSTFindAsset(idx->paramWidgetAssetID, NULL);
                            }
                        }

                        zEntEvent(to, toEvent, sendTo, idx->dstEvent, idx->param, b,
                                  idx->paramWidgetAssetID, FE_NO);
                    }
                }
            }
        }
    }

#ifdef PLATFORM_PC
    if (coopScope != 0)
    {
        iCoopScopeLeave(to, toEvent);
    }
#endif
}
