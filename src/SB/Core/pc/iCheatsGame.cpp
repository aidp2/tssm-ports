// The Cheats tab's game side; see iCheats.h. Port-only, compiled with the game
// units because it reads and writes the game's state.

#include "iCheats.h"

#include "iChallengeConfig.h"
#include "iConfig.h"
#include "iDevExtras.h"
#include "iGameplayShared.h"
#include "iPadBind.h"
#include "iTime.h"
#include "xCounter.h"
#include "xEntBoulder.h"
#include "xGroup.h"
#include "xPad.h"
#include "xSnd.h"
#include "xString.h"
#include "xstransvc.h"
#include "zEntPlayer.h"
#include "zGame.h"
#include "zGameExtras.h"
#include "zGlobals.h"
#include "zMenuSB.h"
#include "zScene.h"
#include "zCar.h"
#include "zPlayerSB.h"
#include "zRewards.h"
#include "zCamera.h"
#include "zEntCruiseBubble.h"
#include "zEntPlayerBungeeState.h"
#include "zEntPlayerOOBState.h"
#include "zEntTeleportBox.h"
#include "zFX.h"
#include "zRaceTimer.h"
#include "zWad2.h"
#include "iCoop.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// zThrown.cpp (PLATFORM_PC): the lowest running fruit timer, or -1, for the cheat log.
F32 zThrown_PcLowestKillTimer();
// zGoo.cpp: the level's goo, for the test word goofreeze.
extern zGooParams* zgoo_gps;
extern S32 zgoo_nused;

namespace
{
    // Frames of zGameLoop so far, and how the tab tells a level is running: a
    // frame of the tab with no frame of zGameLoop since the one before is a
    // miss, and three in a row are the title screen or a movie. So is a last
    // frame of zGameLoop long ago: the tab opened again at the title screen.
    U32 sGameFrames;
    U32 sFramesSeen;
    S32 sMisses = 3;
    iTime sGameFrameAt;

    // The developers' switches the port's cheats hold, while this file has
    // changed them: the original's values go back when a cheat is turned off,
    // and nothing is written while none was ever on.
    bool sNoDamageHeld;
    bool sFlyHeld;

    bool sTableChecked;

    // --- the tables against the game's ----------------------------------------------

    // cheatList's row as iCheatCode spells it: the last eight presses.
    void CodeText(const GECheat* rec, char* out)
    {
        for (S32 i = 0; i < 8; i++)
        {
            const U32 button = rec->key_code[8 + i];
            out[i] = button == XPAD_BUTTON_O ? 'X' : button == XPAD_BUTTON_SQUARE ? 'Y' : '?';
        }
        out[8] = '\0';
    }

    void CheckTable()
    {
        S32 rows = 0;
        while (zGameExtras_PCCheat(rows) != NULL)
        {
            rows++;
        }

        S32 wrong = rows == iCheatCodeCount() ? 0 : 1;
        for (S32 i = 0; i < rows && i < iCheatCodeCount(); i++)
        {
            const GECheat* rec = zGameExtras_PCCheat(i);
            const iCheatCode* code = iCheatCodeAt(i);
            char text[9];
            CodeText(rec, text);
            if (strcmp(text, code->code) != 0 || (U32)rec->flg_keep != code->flag ||
                ((rec->flg_mode & 1) != 0) != code->toggles)
            {
                printf("tssm: cheats: code %d (%s) is %s, bit 0x%X, mode %d in the game\n", (int)i,
                       code->id, text, (unsigned)rec->flg_keep, (int)rec->flg_mode);
                wrong++;
            }
        }

        if (wrong == 0)
        {
            printf("tssm: cheats: the tab's %d button codes are the game's\n", (int)rows);
        }
        else
        {
            printf("tssm: cheats: the tab's button codes are NOT the game's (%d in the game)\n",
                   (int)rows);
        }
        fflush(stdout);
    }

    // --- the game's own cheats ----------------------------------------------------------

    // The Extras screen opens a row once the treasure chests reach its count
    // (zUICustomExtrasManager::SelectCurrentIcon); the tab does too, unless the
    // port's unlock_extras says otherwise.
    bool ExtraOpen(S32 chestsNeeded)
    {
        return (U32)chestsNeeded <= globals.player.InvTreasureChestTotal ||
               iCheatsInForce(iCHEAT_UNLOCK_EXTRAS);
    }

    void TakeRequest(const iCheatRequest& request)
    {
        switch (request.kind)
        {
        case iCHEAT_REQUEST_CODE:
        {
            const iCheatCode* code = iCheatCodeAt(request.value);
            if (code == NULL || zGameExtras_PCCheat(request.value) == NULL)
            {
                break;
            }
            zGameExtras_PCEnterCheat(request.value, true);
            printf("tssm: cheats: code %s entered from the tab, cheat word 0x%08X\n", code->id,
                   (unsigned)zGameExtras_CheatFlags());
            break;
        }
        case iCHEAT_REQUEST_EXTRA:
        {
            S32 type, id, chests, status;
            if (!zMenuSB_PCExtra(request.value, &type, &id, &chests, &status) ||
                (type != 4 && type != 5))
            {
                break;
            }
            const iCheatExtra* extra = iCheatExtraFind(type, id);
            const char* word = extra != NULL ? extra->word : "?";
            // Locked, it can still be switched off (it was switched on while
            // unlock_extras was on).
            if (!ExtraOpen(chests) && status == 0)
            {
                printf("tssm: cheats: extra %s stays locked (%d treasure chests needed, %u "
                       "held)\n",
                       word, (int)chests, (unsigned)globals.player.InvTreasureChestTotal);
                break;
            }
            zMenuSB_PCToggleExtra(request.value);
            zMenuSB_PCExtra(request.value, &type, &id, &chests, &status);
            printf("tssm: cheats: extra %s switched %s from the tab\n", word,
                   status != 0 ? "on" : "off");
            break;
        }
        case iCHEAT_REQUEST_REFILL:
            if (globals.player.s != NULL && globals.player.s->Health != 0 &&
                globals.player.s->Health < globals.player.s->MaxHealth)
            {
                globals.player.s->Health = globals.player.s->MaxHealth;
                printf("tssm: cheats: health refilled to %u\n",
                       (unsigned)globals.player.s->Health);
            }
            break;
        case iCHEAT_REQUEST_POINTS:
            // The Points button's Give points: through the game's own bookkeeping, as a pickup
            // (and the Y hold) gives them; this player's own points, also as a co-op guest.
            if (iCheatsInForce(iCHEAT_POINTS_BUTTON) && globals.player.rewardsMgr != NULL &&
                request.value > 0)
            {
                globals.player.rewardsMgr->IncManlinessPoints((U32)request.value, false);
                printf("tssm: cheats: %d Manliness Points given from the tab, %u now\n",
                       (int)request.value, (unsigned)globals.player.InvManlinessPoints);
            }
            else
            {
                printf("tssm: cheats: Give points refused (the Points button is off)\n");
            }
            break;
        }
        fflush(stdout);
    }

    // --- a host's state -----------------------------------------------------------------

    bool sBorrowedCheats;
    iCheatsShared sOwnCheats;

    // Copy reversible settings directly. Re-entering codes would also grant
    // permanent unlocks to the guest, outside co-op's normal progress sharing.
    void FollowHost(const iCheatsShared& host)
    {
        const U32 mine = (U32)zGameExtras_CheatFlags();
        if (mine != host.gameFlags)
        {
            zGameExtras_PCSetCheatFlags((S32)host.gameFlags);
            printf("tssm: cheats: cheat word 0x%08X (was 0x%08X)\n",
                   (unsigned)host.gameFlags, (unsigned)mine);
            fflush(stdout);
        }

        const S32 rows = zMenuSB_PCExtraCount();
        for (S32 row = 0; row < rows && row < ICHEATS_SHARED_EXTRAS; row++)
        {
            S32 type, id, chests, status;
            zMenuSB_PCExtra(row, &type, &id, &chests, &status);
            const S32 want = (host.extrasOn[row / 32] >> (row % 32)) & 1;
            if ((type == 4 || type == 5) && (status != 0) != (want != 0))
            {
                zMenuSB_PCSetExtraStatus(row, want);
            }
        }

        if (host.pointsMultiplier >= 1 && host.pointsMultiplier <= 2 &&
            globals.player.InvManlinessPointsMultiplier != host.pointsMultiplier)
        {
            globals.player.InvManlinessPointsMultiplier = host.pointsMultiplier;
        }
    }

    // --- the port's cheats -----------------------------------------------------------------

    void HoldPortCheats()
    {
        // zMainReadINI sets TakeDamage to 1 and CheatFlyToggle to 0 and nothing
        // in the game changes either.
        if (iCheatsInForce(iCHEAT_NO_DAMAGE))
        {
            if (!sNoDamageHeld)
            {
                printf("tssm: cheats: no damage on\n");
                fflush(stdout);
            }
            globals.player.g.TakeDamage = 0;
            sNoDamageHeld = true;
        }
        else if (sNoDamageHeld)
        {
            globals.player.g.TakeDamage = 1;
            sNoDamageHeld = false;
            printf("tssm: cheats: no damage off\n");
            fflush(stdout);
        }

        // Turned off in mid-air, the buttons keep working until the player has
        // used them to land: zEntPlayer_Update's own way out of flight.
        if (iCheatsInForce(iCHEAT_FLY) || (sFlyHeld && globals.player.cheat_mode != 0))
        {
            if (!sFlyHeld)
            {
                printf("tssm: cheats: flight on\n");
                fflush(stdout);
            }
            globals.player.g.CheatFlyToggle = 1;
            sFlyHeld = true;
        }
        else if (sFlyHeld)
        {
            globals.player.g.CheatFlyToggle = 0;
            sFlyHeld = false;
            printf("tssm: cheats: flight off\n");
            fflush(stdout);
        }
    }

    // --- the 0.9.9 cheats run here (iCheats.h) --------------------------------------------

    // In play, as the community codes check their buttons: a level running, not
    // paused, the player in control.
    bool InPlay()
    {
        return gGameState == eGameState_Play && !zGameIsPaused() && !globals.player.ControlOff &&
               globals.pad0 != NULL && globals.player.s != NULL &&
               xglobals->___player_ent_dont_use_directly != NULL;
    }

    bool Held(U32 buttons)
    {
        return globals.pad0 != NULL && (globals.pad0->on & buttons) == buttons;
    }

    // The buttons (GameCube names in the comments; xPad.h's bits are the PS2's). The
    // Points button is Y alone, as the code's (the owner's answer 2), though Y also bashes.
    const U32 kMoonJump = XPAD_BUTTON_X | XPAD_BUTTON_TRIANGLE;               // A+B
    const U32 kQuickDeath = XPAD_BUTTON_L1 | XPAD_BUTTON_R1 | XPAD_BUTTON_Z; // L+R+Z
    const U32 kPointsButton = XPAD_BUTTON_SQUARE;                           // Y
    // Moon jump's rise (the code's 0x4100 high half: 8.0 a second), the points
    // button's rate (the code's 2 a frame at 60) and the upgrade points' floor.
    const F32 kMoonJumpRise = 8.0f;
    const F32 kPointsPerSecond = 120.0f;
    const S16 kUpgradePoints = 30;

    F32 sPointsCarry;

    void HoldNewCheats()
    {
        xEnt* player = xglobals->___player_ent_dont_use_directly;
        zPlayerSettings* s = globals.player.s;

        // Filled up, but never revived at 0: the game's own death goes on.
        if (iCheatsInForce(iCHEAT_INFINITE_HEALTH) && s != NULL && s->Health != 0 &&
            s->Health < s->MaxHealth)
        {
            s->Health = s->MaxHealth;
        }

        if (iCheatsInForce(iCHEAT_UPGRADE_POINTS) &&
            globals.player.CurrentUnusedSkillPoints < kUpgradePoints)
        {
            globals.player.CurrentUnusedSkillPoints = kUpgradePoints;
        }

        if (!InPlay())
        {
            sPointsCarry = 0.0f;
            return;
        }

        // A speed, so the same at every frame rate.
        if (iCheatsInForce(iCHEAT_MOON_JUMP) && player->frame != NULL &&
            gCurrentPlayer != eCurrentPlayerCar && Held(kMoonJump))
        {
            player->frame->vel.y = kMoonJumpRise;
        }

        if (iCheatsInForce(iCHEAT_POINTS_BUTTON) && globals.player.rewardsMgr != NULL &&
            Held(kPointsButton))
        {
            sPointsCarry += kPointsPerSecond * globals.update_dt;
            const U32 n = (U32)sPointsCarry;
            sPointsCarry -= (F32)n;
            if (n != 0)
            {
                globals.player.rewardsMgr->IncManlinessPoints(n, false);
            }
        }
        else
        {
            sPointsCarry = 0.0f;
        }

        // After the refill above, which skips 0, so the two work together. A fresh
        // press: the buttons all held, one of them pressed this frame.
        if (iCheatsInForce(iCHEAT_QUICK_DEATH) && s->Health != 0)
        {
            const bool press = iCheatsQuickDeathOnDpad() ?
                                   (globals.pad0->pressed & XPAD_BUTTON_DOWN) != 0 :
                                   Held(kQuickDeath) && (globals.pad0->pressed & kQuickDeath) != 0;
            // While LT and RT are held for it, Back (Z) is the combo's, not the upgrade
            // window's: its press is taken from this frame before the game reads it.
            if (!iCheatsQuickDeathOnDpad() && Held(XPAD_BUTTON_L1 | XPAD_BUTTON_R1))
            {
                globals.pad0->pressed &= ~(XPAD_BUTTON_Z | XPAD_BUTTON_SELECT);
            }
            if (press && gCurrentPlayer == eCurrentPlayerCar)
            {
                // The Patty Wagon's damage is its own (zCar::damageLevel, one hit per spin):
                // wrecked at once, and the game's own wreck takes it to the lost chance.
                zCarPcWreck(zEntPlayerCarGetCar());
                printf("tssm: cheats: quick death (Patty Wagon: wrecked)\n");
                fflush(stdout);
            }
            else if (press)
            {
                // The game's own kill (eEventKill: the SpongeBall ended, a hit of all the
                // health, the death's sounds and rewards), whatever No damage says; the
                // code's plain 0 if the game refused it (a teleport box).
                const U32 take = globals.player.g.TakeDamage;
                globals.player.g.TakeDamage = 1;
                zEntEvent(player, eEventKill);
                globals.player.g.TakeDamage = take;
                if (s->Health != 0)
                {
                    s->Health = 0;
                }
                printf("tssm: cheats: quick death\n");
                fflush(stdout);
            }
        }
    }

    // --- the character switch -----------------------------------------------------------
    //
    // Taken from co-op's switch (iCoopLook.cpp): a tap of the white button (under
    // 0.6 s, with none of iCheatsWhiteWith's buttons down meanwhile, so flight's
    // white+black and other combinations are not taps), or D-pad up while the D-pad is
    // free, asks for a switch; it waits up to 3 s for a moment the game allows one, at
    // most one per 0.7 s. Nothing is saved: a switch lasts until the level ends, as the
    // game's own switch events do. (The SpongeBall swap is left for later: the owner's
    // answer 11 wants it in every level, on its own button.)

    const F32 kTapUnder = 0.6f;
    const F32 kAskFor = 3.0f;
    const F32 kSwitchGap = 0.7f;

    enum Ask
    {
        ASK_NONE,
        ASK_SPONGEBOB,
        ASK_PATRICK
    };

    iTime sWhiteDownAt;
    bool sWhiteDown;
    bool sWhiteSpoiled;
    S32 sAsk = ASK_NONE;
    iTime sAskAt;
    iTime sLastSwitchAt;
    bool sSwitchedOnce;
    xScene* sAskScene;

    // Why the player cannot change now (NULL: it can).
    const char* WhyNot(bool ball = false)
    {
        xEnt* p = xglobals->___player_ent_dont_use_directly;
        if (globals.sceneCur == NULL || p == NULL || p->model == NULL)
        {
            return "not in a level";
        }
        if (globals.player.model_spongebob == NULL || (!ball && globals.player.model_patrick == NULL))
        {
            return "this level has one character only";
        }
        if ((gCurrentPlayer != eCurrentPlayerSpongeBob &&
             (ball || gCurrentPlayer != eCurrentPlayerPatrick)) ||
            gCurrentPlayer != lastgCurrentPlayer)
        {
            return "not now";
        }
        if (bungee_state::active() || cruise_bubble::active() || oob_state::enabled() ||
            zEntPlayerIsInSlidingMode() || (!ball && player_is_sponge_ball()) ||
            (ball && (zEntTeleportBox_playerIn() || globals.player.HangEnt != NULL ||
                      globals.sceneCur->pendingPortal != NULL)))
        {
            return "not in this move";
        }
        if (globals.cmgr != NULL || zCameraIsFlyCamRunning() || gGameState != eGameState_Play ||
            zGameIsPaused())
        {
            return "not during a cutscene or a pause";
        }
        if (globals.player.ControlOff || globals.player.carry.grabbed != NULL ||
            globals.player.s == NULL || globals.player.s->Health == 0 ||
            globals.player.cheat_mode)
        {
            return "not right now";
        }
        return NULL;
    }

    const char* AskName(S32 ask)
    {
        return ask == ASK_SPONGEBOB ? "SpongeBob" : "Patrick";
    }

    // A tap of the switch's button this frame.
    bool SwitchTapped(iTime now)
    {
        if (globals.pad0 == NULL)
        {
            return false;
        }
        if (iCheatsCharSwitchOnDpad())
        {
            sWhiteDown = false;
            return (globals.pad0->pressed & XPAD_BUTTON_UP) != 0 && gGameState == eGameState_Play &&
                   !zGameIsPaused();
        }
        const U32 with = iCheatsWhiteWith();
        const bool white = (globals.pad0->on & XPAD_BUTTON_L2) != 0;
        if (white && !sWhiteDown)
        {
            sWhiteDown = true;
            sWhiteDownAt = now;
            sWhiteSpoiled = (globals.pad0->on & with) != 0;
            return false;
        }
        if (white)
        {
            if ((globals.pad0->on & with) != 0)
            {
                sWhiteSpoiled = true;
            }
            return false;
        }
        if (!sWhiteDown)
        {
            return false;
        }
        sWhiteDown = false;
        return !sWhiteSpoiled && iTimeDiffSec(sWhiteDownAt, now) < kTapUnder &&
               gGameState == eGameState_Play && !zGameIsPaused();
    }

    void CharSwitchFrame()
    {
        const iTime now = iTimeGet();
        // In co-op, co-op's own switch (iCoopLook.cpp) has the white button.
        const bool chars = iCheatsInForce(iCHEAT_CHARACTER_SWITCH) && !iCoopHudActive();

        if (globals.sceneCur != sAskScene)
        {
            sAskScene = globals.sceneCur;
            sAsk = ASK_NONE;
        }

        if (!chars)
        {
            sWhiteDown = false;
            sAsk = ASK_NONE;
            return;
        }

        if (SwitchTapped(now))
        {
            sAsk = gCurrentPlayer == eCurrentPlayerPatrick   ? ASK_SPONGEBOB :
                   gCurrentPlayer == eCurrentPlayerSpongeBob ? ASK_PATRICK :
                                                               ASK_NONE;
            sAskAt = now;
            const char* why = sAsk == ASK_NONE ? "only SpongeBob or Patrick switch" : WhyNot();
            printf("tssm: cheats: switch tapped: %s%s%s\n",
                   sAsk == ASK_NONE ? "nothing to switch to" : AskName(sAsk),
                   why != NULL && sAsk != ASK_NONE ? ", waiting: " : "",
                   why != NULL && sAsk != ASK_NONE ? why : "");
            fflush(stdout);
        }

        if (sAsk == ASK_NONE)
        {
            return;
        }
        const char* why = WhyNot();
        if (iTimeDiffSec(sAskAt, now) > kAskFor)
        {
            printf("tssm: cheats: could not switch to %s within 3 s (%s)\n", AskName(sAsk),
                   why != NULL ? why : "?");
            fflush(stdout);
            sAsk = ASK_NONE;
            return;
        }
        if (why != NULL || (sSwitchedOnce && iTimeDiffSec(sLastSwitchAt, now) < kSwitchGap))
        {
            return;
        }

        xEnt* p = xglobals->___player_ent_dont_use_directly;
        F32 param[4] = { sAsk == ASK_PATRICK ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f };
        zEntEvent(p, eEventPlrSwitchCharacter, param);
        printf("tssm: cheats: switched to %s\n", AskName(sAsk));
        fflush(stdout);
        sLastSwitchAt = now;
        sSwitchedOnce = true;
        sAsk = ASK_NONE;
    }

    const U32 kSpongeBallPack = 'PLY4';
    bool sLoadedSpongeBallPack;
    bool sTriedSpongeBallPack;
} // namespace

void iCheatsSpongeBallFrame()
{
    const bool enabled = iCheatsInForce(iCHEAT_SPONGEBALL_SWAP);
    if ((!enabled && !zEntPlayerPcCheatSpongeBallActive()) || WhyNot(true) != NULL)
    {
        return;
    }
    if (!enabled)
    {
        zEntPlayerPcToggleSpongeBall(NULL, 0);
        return;
    }
    const U32 mask = iCheatsSpongeBallOnDpad() ? XPAD_BUTTON_RIGHT : IPAD_BUTTON_RIGHT_STICK;
    if (globals.pad0 == NULL || !(globals.pad0->pressed & mask) ||
        (globals.pad0->pressed & XPAD_BUTTON_START))
    {
        return;
    }

    U32 size = 0;
    xEntAsset* asset = NULL;
    if (boulderVehicle == NULL && iCheatsSpongeBallModelInfo() != NULL)
    {
        asset = (xEntAsset*)xSTFindAsset(xStrHash("BOULDER_VEHICLE"), &size);
    }
    zEntPlayerPcToggleSpongeBall(asset, size);
}

void* iCheatsSpongeBallModelInfo()
{
    if (globals.sceneCur == NULL || !iCheatsInForce(iCHEAT_SPONGEBALL_SWAP))
    {
        return NULL;
    }
    const U32 model = xStrHash("sb_ball_bind.MINF");
    void* info = xSTFindAsset(model, NULL);
    if (info == NULL && !sTriedSpongeBallPack)
    {
        // Only PLY4 is needed. Loading after scene setup keeps its BOUL asset
        // out of the level's object lists, including its save and event tables.
        sTriedSpongeBallPack = true;
        if (xSTPreLoadScene(kSpongeBallPack, NULL, 1, 0, NULL) != 0)
        {
            sLoadedSpongeBallPack = true;
            xSTQueueSceneAssets(kSpongeBallPack, 1);
            while (xSTLoadStep(kSpongeBallPack) < 1.0f)
            {
            }
            xSTDisconnect(kSpongeBallPack, 1);
            info = xSTFindAsset(model, NULL);
        }
    }
    return info;
}

void iCheatsSpongeBallSceneExit()
{
    zEntPlayerPcSpongeBallSceneExit();
    if (sLoadedSpongeBallPack)
    {
        xSTUnLoadSceneMany(kSpongeBallPack, 1);
    }
    sLoadedSpongeBallPack = sTriedSpongeBallPack = false;
}

U32 iCheatsWhiteWith()
{
    // Flight's black (R2, and the Z it and Back carry), Y, and the two triggers.
    return XPAD_BUTTON_R2 | XPAD_BUTTON_Z | XPAD_BUTTON_SQUARE | XPAD_BUTTON_R1 | XPAD_BUTTON_L1;
}

S32 iCheatsNitroLimit(S32 original)
{
    const S32 limit = iCheatsValue(iCHEAT_NITRO_LIMIT);
    return limit > 0 ? limit : original;
}

F32 iCheatsPlayerTimeScale()
{
    return iCheatsValue(iCHEAT_PLAYER_SPEED) == 1 ? 2.0f : 1.0f;
}

bool iCheatsSuperJumpHeld()
{
    return iCheatsInForce(iCHEAT_SUPER_JUMP) &&
           Held(XPAD_BUTTON_L1 | XPAD_BUTTON_X); // L+A
}

void iCheatsGameFrame()
{
    sGameFrames++;
    sGameFrameAt = iTimeGet();

    if (!sTableChecked)
    {
        sTableChecked = true;
        CheckTable();
    }

    iCheatRequest request;
    while (iCheatsNextRequest(&request))
    {
        TakeRequest(request);
    }

    const iCheatsShared* host = iCheatsSharedFollowed();
    if (host != NULL)
    {
        if (!sBorrowedCheats)
        {
            iCheatsSharedGet(&sOwnCheats);
            sBorrowedCheats = true;
        }
        FollowHost(*host);
    }

    HoldPortCheats();
    HoldNewCheats();
    CharSwitchFrame();
}

void iCheatsGameReleaseHost()
{
    iCheatsSharedRelease();
    if (sBorrowedCheats)
    {
        FollowHost(sOwnCheats);
        globals.player.InvManlinessPointsMultiplier = sOwnCheats.pointsMultiplier;
        sBorrowedCheats = false;
        HoldPortCheats();
        printf("tssm: cheats: restored the guest's own cheat settings\n");
    }
}

void iCheatsSharedGet(iCheatsShared* out)
{
    memset(out, 0, sizeof(*out));
    out->version = ICHEATS_SHARED_VERSION;
    // The port's cheats: the first three in `port`, the 0.9.9 ones in `switches`
    // and `values`.
    iCheatsSharedPutCheats(out);
    // The Developer tab's switches the host decides (iDevExtras.h).
    out->port |= iDevExtrasSharedBits();
    // Enhancements > Gameplay changes (iGameplayShared.h).
    out->port |= iGameplaySharedBits();
    out->gameFlags = (U32)zGameExtras_CheatFlags();
    const S32 rows = zMenuSB_PCExtraCount();
    for (S32 row = 0; row < rows && row < ICHEATS_SHARED_EXTRAS; row++)
    {
        S32 type, id, chests, status;
        zMenuSB_PCExtra(row, &type, &id, &chests, &status);
        if ((type == 4 || type == 5) && status != 0)
        {
            out->extrasOn[row / 32] |= 1u << (row % 32);
        }
    }
    out->pointsMultiplier = globals.player.InvManlinessPointsMultiplier;
    // Enhancements > Challenges (iChallengeConfig.h).
    out->challenges = iChallengeSharedBits();
}

void iCheatsGetStatus(iCheatsStatus* out)
{
    if (sGameFrames != sFramesSeen)
    {
        sFramesSeen = sGameFrames;
        sMisses = 0;
    }
    else if (sMisses < 3)
    {
        sMisses++;
    }

    memset(out, 0, sizeof(*out));
    out->inGame = sMisses < 3 && iTimeDiffSec(sGameFrameAt, iTimeGet()) < 1.0f;
    if (!out->inGame)
    {
        // Nothing asked for in one game is left for the next.
        iCheatRequest stale;
        while (iCheatsNextRequest(&stale))
        {
        }
    }
    out->gameFlags = (U32)zGameExtras_CheatFlags();
    out->pointsMultiplier = globals.player.InvManlinessPointsMultiplier;
    out->chests = globals.player.InvTreasureChestTotal;
    out->flying = globals.player.cheat_mode != 0;
    if (globals.player.s != NULL)
    {
        out->health = globals.player.s->Health;
        out->maxHealth = globals.player.s->MaxHealth;
    }
}

S32 iCheatsExtraRows()
{
    return zMenuSB_PCExtraCount();
}

bool iCheatsExtraRow(S32 row, S32* type, S32* id, S32* chestsNeeded, bool* on)
{
    S32 status = 0;
    if (!zMenuSB_PCExtra(row, type, id, chestsNeeded, &status))
    {
        return false;
    }
    *on = status != 0;
    return true;
}

// --- TSSM_TEST_CHEAT, TSSM_TEST_CHEATLOG --------------------------------------------------

namespace
{
    struct TestEvent
    {
        S32 frame;
        char what[96];
    };

    const S32 kMaxTestEvents = 48;
    TestEvent sTestEvents[kMaxTestEvents];
    S32 sTestEventCount;
    S32 sTestLogEvery;
    bool sTestParsed;

    void ParseTest()
    {
        const char* log = getenv("TSSM_TEST_CHEATLOG");
        if (log != NULL && atoi(log) > 0)
        {
            sTestLogEvery = atoi(log);
        }

        const char* list = getenv("TSSM_TEST_CHEAT");
        if (list == NULL || list[0] == '\0')
        {
            return;
        }

        static char buf[4096];
        snprintf(buf, sizeof(buf), "%s", list);
        for (char* entry = strtok(buf, ","); entry != NULL; entry = strtok(NULL, ","))
        {
            char* end;
            long frame = strtol(entry, &end, 10);
            if (end == entry || frame < 1 || *end != ':' || sTestEventCount >= kMaxTestEvents)
            {
                printf("tssm: test: TSSM_TEST_CHEAT: '%s' is not frame:what\n", entry);
                continue;
            }
            sTestEvents[sTestEventCount].frame = (S32)frame;
            snprintf(sTestEvents[sTestEventCount].what, sizeof(sTestEvents[0].what), "%s",
                     end + 1);
            sTestEventCount++;
        }
        fflush(stdout);
    }

    // The row of the Extras list holding this type and id, or -1.
    S32 ExtraRow(S32 type, S32 id)
    {
        const S32 rows = zMenuSB_PCExtraCount();
        for (S32 row = 0; row < rows; row++)
        {
            S32 t, i, chests, status;
            zMenuSB_PCExtra(row, &t, &i, &chests, &status);
            if (t == type && i == id)
            {
                return row;
            }
        }
        return -1;
    }

    void RunTest(S32 frame, const char* what)
    {
        bool ok = false;
        if (strncmp(what, "code:", 5) == 0)
        {
            const S32 index = iCheatCodeFind(what + 5);
            ok = index >= 0 && iCheatsRequest(iCHEAT_REQUEST_CODE, index);
        }
        else if (strncmp(what, "extra:", 6) == 0)
        {
            const iCheatExtra* extra = iCheatExtraFindWord(what + 6);
            const S32 row = extra != NULL ? ExtraRow(extra->type, extra->id) : -1;
            ok = row >= 0 && iCheatsRequest(iCHEAT_REQUEST_EXTRA, row);
        }
        else if (strcmp(what, "refill") == 0)
        {
            ok = iCheatsRequest(iCHEAT_REQUEST_REFILL, 0);
        }
        else if (strncmp(what, "port:", 5) == 0)
        {
            // port:<word>:on|off (a choice's word or a number for the 0.9.9
            // choices and numbers), or port:alloff. Set as the tab sets them, less
            // the save.
            char word[48];
            snprintf(word, sizeof(word), "%s", what + 5);
            char* colon = strchr(word, ':');
            if (strcmp(word, "alloff") == 0)
            {
                iCheatsAllPortOff();
                ok = true;
            }
            else if (colon != NULL)
            {
                *colon = '\0';
                const S32 cheat = iCheatPortFind(word);
                const iCheatPortInfo* info = cheat >= 0 ? iCheatPortAt((iCheatPort)cheat) : NULL;
                if (info != NULL && (info->kind != iCHEAT_KIND_SWITCH ||
                                     strcmp(colon + 1, "on") == 0 || strcmp(colon + 1, "off") == 0))
                {
                    iConfigSet(iCheatPortAt((iCheatPort)cheat)->key, colon + 1);
                    iCheatsApply();
                    ok = true;
                }
            }
        }
        else if (strncmp(what, "hit:", 4) == 0)
        {
            // A hit of that many health units, as an enemy's.
            const U32 before = globals.player.s != NULL ? globals.player.s->Health : 0;
            const S32 result = zEntPlayer_Damage(NULL, (U32)atoi(what + 4));
            printf("tssm: test: frame %d: hit %d: zEntPlayer_Damage returned %d, health %u to "
                   "%u\n",
                   (int)frame, atoi(what + 4), (int)result, (unsigned)before,
                   (unsigned)(globals.player.s != NULL ? globals.player.s->Health : 0));
            ok = true;
        }
        else if (strncmp(what, "host:", 5) == 0)
        {
            // host:<port>:<cheat word>:<extras low>:<extras high>:<multiplier>[:<challenges>
            // [:<switches>:<values>]], all hexadecimal: a host's state arriving, through the
            // wire form.
            iCheatsShared in;
            memset(&in, 0, sizeof(in));
            in.version = ICHEATS_SHARED_VERSION;
            unsigned port, flags, lo, hi, mult, challenges = 0, switches = 0, values = 0;
            if (sscanf(what + 5, "%x:%x:%x:%x:%x:%x:%x:%x", &port, &flags, &lo, &hi, &mult,
                       &challenges, &switches, &values) >= 5)
            {
                in.challenges = challenges;
                in.switches = switches;
                in.values = values;
                in.port = port;
                in.gameFlags = flags;
                in.extrasOn[0] = lo;
                in.extrasOn[1] = hi;
                in.pointsMultiplier = mult;
                U8 wire[ICHEATS_SHARED_BYTES];
                iCheatsShared out;
                iCheatsSharedPack(&in, wire);
                if (iCheatsSharedUnpack(wire, sizeof(wire), &out))
                {
                    iCheatsSharedSet(&out);
                    ok = true;
                }
            }
        }
        else if (strcmp(what, "goofreeze") == 0)
        {
            // A freezy fruit's hit on the level's first goo that can freeze, as
            // zThrownCollide_ThrowFreeze's (zThrown.cpp) at the goo's own middle.
            for (S32 i = 0; i < zgoo_nused && !ok; i++)
            {
                xEnt* goo = zgoo_gps[i].goo_ent;
                if (goo == NULL || goo->model == NULL || goo->model->Data == NULL)
                {
                    continue;
                }
                S32 before = 0;
                S32 after = 0;
                for (S32 g = 0; g < 24; g++)
                {
                    before += zFXGooInstances[g].state == zFXGooStateFreezing;
                }
                xVec3 at = *(xVec3*)&goo->model->Mat->pos;
                zFXGooFreeze(goo->model->Data, &at, (xVec3*)&goo->model->Mat->pos);
                for (S32 g = 0; g < 24; g++)
                {
                    after += zFXGooInstances[g].state == zFXGooStateFreezing;
                }
                if (after > before)
                {
                    printf("tssm: test: frame %d: goo %s frozen as by a freezy fruit (%d "
                           "freezing)\n",
                           (int)frame, xSTAssetName(goo->id), (int)after);
                    ok = true;
                }
            }
        }
        else if (strcmp(what, "release") == 0)
        {
            iCheatsGameReleaseHost();
            ok = true;
        }
        else if (strncmp(what, "points:", 7) == 0 && globals.player.rewardsMgr != NULL)
        {
            // Manliness Points set to that many, as a save's are loaded (zScene.cpp).
            const U32 multiplier = globals.player.InvManlinessPointsMultiplier;
            globals.player.InvManlinessPointsMultiplier = 1;
            globals.player.rewardsMgr->IncManlinessPoints((U32)strtoul(what + 7, NULL, 10), true);
            globals.player.InvManlinessPointsMultiplier = multiplier;
            ok = true;
        }
        else if (strcmp(what, "givebutton") == 0)
        {
            // The tab's Give points button (the Points button's), as a click asks for it.
            ok = iCheatsRequest(iCHEAT_REQUEST_POINTS, ICHEATS_GIVE_POINTS);
        }
        else if (strncmp(what, "give:", 5) == 0 && globals.player.rewardsMgr != NULL)
        {
            // That many Manliness Points added, as a pickup adds them.
            globals.player.rewardsMgr->IncManlinessPoints((U32)strtoul(what + 5, NULL, 10), false);
            ok = true;
        }
        else if (strncmp(what, "shiny:", 6) == 0)
        {
            // The GiveShinyObject event (zEntPlayer.cpp): a signed amount.
            zEntPlayer_GiveShinyObject(atoi(what + 6));
            ok = true;
        }
        else if (strncmp(what, "gameplay:", 9) == 0)
        {
            // gameplay:<key>:on|off, a [gameplay] setting switched as the tab switches it,
            // less the save.
            char key[64];
            snprintf(key, sizeof(key), "gameplay.%s", what + 9);
            char* colon = strchr(key, ':');
            if (colon != NULL)
            {
                *colon = '\0';
                iConfigSet(key, colon + 1);
                ok = true;
            }
        }
        else if (strcmp(what, "losechance") == 0)
        {
            // A lost chance, as running out of health gives one.
            zGameStateSwitch(eGameState_LoseChance);
            ok = true;
        }
        else if (strncmp(what, "nitro:", 6) == 0 && gCurrentPlayer == eCurrentPlayerCar)
        {
            // That many nitros, one at a time, as pickups give them (zEntPickup.cpp asks
            // CanPickupNitros first).
            zCar* car = zEntPlayerCarGetCar();
            for (S32 i = atoi(what + 6); i > 0 && car->CanPickupNitros(); i--)
            {
                car->AddNitros(1);
            }
            ok = true;
        }
        else if (strncmp(what, "upgrade:", 8) == 0)
        {
            // An upgrade bought in the upgrade window (eEventUpgradePowerUp).
            F32 param[4] = { (F32)atoi(what + 8), 0.0f, 0.0f, 0.0f };
            zEntEvent(xglobals->___player_ent_dont_use_directly, eEventUpgradePowerUp, param);
            ok = true;
        }
        else if (strcmp(what, "carhit") == 0 && gCurrentPlayer == eCurrentPlayerCar)
        {
            // A hit on the Patty Wagon, as the level's eEventHit gives one.
            zEntPlayerCarGetCar()->HandleEvent(NULL, NULL, eEventHit, NULL, NULL, 0);
            ok = true;
        }

        printf("tssm: test: frame %d: cheat %s%s\n", (int)frame, what,
               ok ? "" : ": not understood, or refused");
        fflush(stdout);
    }

    void LogTest(S32 frame)
    {
        // The task counters, as zMenuSB_SaveMenuCounters walks them: how many
        // are "not given" (1), "given" (2) and "completed" (3).
        S32 tasks[4] = { 0, 0, 0, 0 };
        if (globals.sceneCur != NULL)
        {
            xGroup* group = (xGroup*)zSceneFindObject(xStrHash("TASK COUNTER GROUP"));
            const U32 n = group != NULL ? xGroupGetCount(group) : 0;
            for (U32 i = 0; i < n; i++)
            {
                const _xCounter* counter = (const _xCounter*)xGroupGetItemPtr(group, i);
                if (counter != NULL && counter->count >= 0 && counter->count <= 3)
                {
                    tasks[counter->count]++;
                }
            }
        }

        iCheatsShared now;
        iCheatsSharedGet(&now);
        const zPlayerGlobals& p = globals.player;
        printf("tssm: test: frame %d: cheats word 0x%08X multiplier %u health %u/%u max sb %u "
               "pat %u powerups %u,%u,%u,%u,%u,%u,%u,%u,%u,%u takedamage %u flytoggle %u "
               "flying %d extras 0x%08X%08X chests %u tasks %d/%d/%d port 0x%X following %d "
               "y %.2f challenges 0x%X\n",
               (int)frame, (unsigned)now.gameFlags, (unsigned)now.pointsMultiplier,
               (unsigned)(p.s != NULL ? p.s->Health : 0),
               (unsigned)(p.s != NULL ? p.s->MaxHealth : 0), (unsigned)p.sb.MaxHealth,
               (unsigned)p.patrick.MaxHealth, p.g.PowerUp[0], p.g.PowerUp[1], p.g.PowerUp[2],
               p.g.PowerUp[3], p.g.PowerUp[4], p.g.PowerUp[5], p.g.PowerUp[6], p.g.PowerUp[7],
               p.g.PowerUp[8], p.g.PowerUp[9], (unsigned)p.g.TakeDamage,
               (unsigned)p.g.CheatFlyToggle, (int)p.cheat_mode, (unsigned)now.extrasOn[1],
               (unsigned)now.extrasOn[0], (unsigned)p.InvTreasureChestTotal, (int)tasks[1],
               (int)tasks[2], (int)tasks[3], (unsigned)now.port, iCheatsFollowing() ? 1 : 0,
               xglobals->___player_ent_dont_use_directly != NULL &&
                       xglobals->___player_ent_dont_use_directly->frame != NULL ?
                   xglobals->___player_ent_dont_use_directly->frame->mat.pos.y :
                   0.0f,
               (unsigned)now.challenges);
        // The Manliness Points, what the HUD's number shows, the Patty Wagon's damage model (-1
        // off the car), and how many sounds the HUD's counter has played, for the [gameplay]
        // checks. The first line also names the counter's four sound groups (res.sound).
        const char* hud = "";
        unsigned sounds = 0;
        if (xglobals->___player_ent_dont_use_directly != NULL)
        {
            const zHud::ManlinessMeter& meter =
                ((zPlayerSB*)xglobals->___player_ent_dont_use_directly)->manlinessMeter;
            if (meter.barMeter != NULL)
            {
                hud = meter.barMeter->buffer;
                sounds = (unsigned)meter.barMeter->sounds_played;
                static bool sToldGroups;
                if (!sToldGroups)
                {
                    sToldGroups = true;
                    // Each group, then the sounds in it (iSnd's TSSM_SND names a play by those).
                    const xhud::meter_asset& res = meter.barMeter->res;
                    const U32 groups[4] = { res.sound.start_increment, res.sound.increment,
                                            res.sound.start_decrement, res.sound.decrement };
                    printf("tssm: test: points counter sounds:");
                    for (S32 g = 0; g < 4; g++)
                    {
                        printf(" %08x (", (unsigned)groups[g]);
                        const iSndGroupHandle h =
                            groups[g] != 0 ? xSndMgrGetSoundGroup(groups[g]) : -1;
                        if (h != -1)
                        {
                            const xSndGroup* group = xSndMgr_GetGroup(h);
                            for (U32 i = 0; i < group->header.uInfoCount; i++)
                            {
                                printf("%s%08x", i ? " " : "",
                                       (unsigned)group->aSndGroupInfo[i].uSoundNameHash);
                            }
                        }
                        printf(")");
                    }
                    printf("\n");
                }
            }
        }
        printf("tssm: test: frame %d: points %u range %u skill %d hud '%s' car %d sounds %u\n",
               (int)frame, (unsigned)p.InvManlinessPoints, (unsigned)p.ManlinessPointsCurrentRange,
               (int)p.CurrentUnusedSkillPoints, hud,
               gCurrentPlayer == eCurrentPlayerCar ? (int)zEntPlayerCarGetCar()->damageLevel : -1,
               sounds);

        // The 0.9.9 cheats' checks: the character and whether it is the SpongeBall, Hans, the flying
        // Sonic Wave's life, the Patty Wagon's nitros (-1 off the car), control, the
        // challenge clocks (-1 without one), goo not normal, the lowest fruit timer
        // (-1 without one), the player's vertical speed and the shared words.
        S32 goo[4] = { 0, 0, 0, 0 };
        for (S32 i = 0; i < 24; i++)
        {
            const U32 state = (U32)zFXGooInstances[i].state;
            if (state < 4)
            {
                goo[state]++;
            }
        }
        const zRaceTimer* time =
            globals.sceneCur != NULL ? (const zRaceTimer*)zSceneFindObject(xStrHash("TIMERACE_TIMER")) : NULL;
        const zRaceTimer* macho =
            globals.sceneCur != NULL ? (const zRaceTimer*)zSceneFindObject(xStrHash("MANTIME_TIMER")) : NULL;
        xEnt* pe = xglobals->___player_ent_dont_use_directly;
        printf("tssm: test: frame %d: more char %d ball %d oob %d guitar %.2f nitros %d ctl %u "
               "timers %.2f/%.2f goo %d/%d/%d fruit %.2f vy %.2f switches 0x%X values 0x%X "
               "ball_update %d ball_speed %.3f\n",
               (int)frame, (int)gCurrentPlayer, player_is_sponge_ball() ? 1 : 0,
               oob_state::enabled() ? 1 : 0, cruise_bubble::flying(),
               gCurrentPlayer == eCurrentPlayerCar ? (int)zEntPlayerCarGetCar()->numNitros : -1,
               (unsigned)p.ControlOff, time != NULL ? time->elapsedTime : -1.0f,
               macho != NULL ? macho->elapsedTime : -1.0f, goo[1], goo[2], goo[3],
               zThrown_PcLowestKillTimer(),
               pe != NULL && pe->frame != NULL ? pe->frame->vel.y : 0.0f, (unsigned)now.switches,
               (unsigned)now.values, zEntPlayerPcSpongeBallRolling() ? 1 : 0,
               boulderVehicle != NULL ? xVec3Length(&boulderVehicle->vel) : 0.0f);
        fflush(stdout);
    }
} // namespace

void iCheatsTestFrame(S32 frame)
{
    if (!sTestParsed)
    {
        sTestParsed = true;
        ParseTest();
    }

    for (S32 i = 0; i < sTestEventCount; i++)
    {
        if (sTestEvents[i].frame == frame)
        {
            RunTest(frame, sTestEvents[i].what);
        }
    }

    if (sTestLogEvery > 0 && frame % sTestLogEvery == 0)
    {
        LogTest(frame);
    }
}
