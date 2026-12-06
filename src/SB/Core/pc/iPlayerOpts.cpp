// Enhancements > Player options: the dash button and the overlay's Upgrades button
// (iPlayerOpts.h). The Fogger size and the upgrades turned off are read where the game
// uses them (zNMETypeStdFogger.cpp, zEntPlayer.cpp).

#include "iPlayerOpts.h"

#include "iConfig.h"
#include "iCheats.h"
#include "iGameplayShared.h"
#include "iTime.h"
#include "gui/iGui.h"

#include "xDebug.h"
#include "xEnt.h"
#include "xEntBoulder.h"
#include "xPad.h"
#include "zEntPlayer.h"
#include "zGame.h"
#include "zGameState.h"
#include "zGlobals.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern F32 gRealTimeElapsed;

namespace
{
    struct DashButton
    {
        const char* word;
        // The bit only this button sets, and every bit it sets (iPadBindTable.cpp: Back
        // and black both set Z as well).
        U32 own;
        U32 all;
        // TRUE when the game is not to see the press while it is a dash: only Back, whose
        // press opens the upgrade window. White and black do nothing alone in play, and are
        // what other buttons go with (flight's white+black, the character switch's white
        // tap), so they pass through.
        bool holdBack;
    };
    const DashButton kDashButtons[] = {
        { "back", XPAD_BUTTON_SELECT, XPAD_BUTTON_SELECT | XPAD_BUTTON_Z, true },
        { "lb", XPAD_BUTTON_L2, XPAD_BUTTON_L2, false },
        { "rb", XPAD_BUTTON_R2, XPAD_BUTTON_R2 | XPAD_BUTTON_Z, false },
    };
    const S32 kDashButtonCount = (S32)(sizeof(kDashButtons) / sizeof(kDashButtons[0]));

    // gameplay.dash_button: back (the default) for any other word.
    const DashButton& DashButtonSetting()
    {
        const char* word = iConfigGetString("gameplay.dash_button", "back");
        for (S32 i = 0; i < kDashButtonCount; i++)
        {
            if (word != NULL && strcmp(word, kDashButtons[i].word) == 0)
            {
                return kDashButtons[i];
            }
        }
        return kDashButtons[0];
    }

    // The bits held back from the game while a dash is on this button: none for a button
    // that passes through; else the bits it sets, less Z while another button that sets Z
    // is down too.
    U32 Withheld(const DashButton& b, U32 on)
    {
        if (!b.holdBack)
        {
            return 0;
        }
        U32 bits = b.all;
        if ((bits & XPAD_BUTTON_Z) != 0)
        {
            for (S32 i = 0; i < kDashButtonCount; i++)
            {
                if (&kDashButtons[i] != &b && (kDashButtons[i].all & XPAD_BUTTON_Z) &&
                    (on & kDashButtons[i].own))
                {
                    bits &= ~XPAD_BUTTON_Z;
                }
            }
        }
        return bits;
    }

    // The Cheats tab's character switch on the white button (its own, never the host's).
    bool CharSwitchOnWhite()
    {
        return iCheatsOwnValue(iCHEAT_CHARACTER_SWITCH) != 0 && !iCheatsCharSwitchOnDpad();
    }

    // Quick death in force on its default buttons, with LT and RT down.
    bool QuickDeathCombo(U32 on)
    {
        const U32 triggers = XPAD_BUTTON_L1 | XPAD_BUTTON_R1;
        return (on & triggers) == triggers && iCheatsInForce(iCHEAT_QUICK_DEATH) &&
               !iCheatsQuickDeathOnDpad();
    }

    bool InPlay()
    {
        return gGameState == eGameState_Play && !zGameIsPaused() && globals.sceneCur != NULL &&
               !globals.player.ControlOff && !iGuiIsOpen();
    }

    // The press being held back: which button, and since when.
    const DashButton* sHeld;
    iTime sHeldSince;
    bool sDashing;
    // A press to hand the game this frame (a tap let go, or the overlay's Upgrades).
    U32 sTapBits;
    bool sWindowQueued;

    void Log(const char* what)
    {
        printf("tssm: player options: %s\n", what);
        fflush(stdout);
    }
} // namespace

namespace
{
    U32 PadStep(U32 on, U32 prevRaw)
    {
        // The overlay's Upgrades button: once the overlay is closed, one press of Back.
        if (sWindowQueued && !iGuiIsOpen())
        {
            sWindowQueued = false;
            if (iPlayerOptsUpgradeWindowReady())
            {
                sTapBits |= XPAD_BUTTON_SELECT | XPAD_BUTTON_Z;
                Log("upgrades button: Back pressed for the game's upgrade window");
            }
            else
            {
                Log("upgrades button: not in play any more, nothing pressed");
            }
        }

        // A tap let go last frame (or the window's press): this frame the game sees it
        // down, and next frame up, as a pad's quickest press.
        if (sTapBits != 0)
        {
            on |= sTapBits;
            sTapBits = 0;
            return on;
        }

        if (sHeld != NULL)
        {
            if (iGuiIsOpen())
            {
                // The overlay opened over it (Back+Start): the press is the overlay's.
                sHeld = NULL;
                sDashing = false;
                return on;
            }
            if (on & sHeld->own)
            {
                return on & ~Withheld(*sHeld, on);
            }
            // Let go: a short press was a tap, handed to the game next frame (this frame
            // the button is up, so the game sees a fresh press).
            const F32 held = iTimeDiffSec(sHeldSince, iTimeGet());
            if (!sHeld->holdBack)
            {
                // The game saw the press all along: nothing to hand it.
                Log("dash ended");
            }
            else if (held < kPlayerOptsTapSeconds)
            {
                sTapBits = sHeld->all;
                Log("dash button tapped: passed to the game");
            }
            else
            {
                Log("dash ended");
            }
            sHeld = NULL;
            sDashing = false;
            return on;
        }

        if (!iGameplayDash() || !InPlay())
        {
            return on;
        }
        const DashButton& b = DashButtonSetting();
        // Only a fresh press: one already down when play began stays the game's.
        if ((on & b.own) && !(prevRaw & b.own))
        {
            if (b.own == XPAD_BUTTON_L2 && CharSwitchOnWhite())
            {
                // The character switch's tap has the white button (the tab greys lb out).
                Log("no dash on lb: the character switch's button");
                return on;
            }
            if (b.own == XPAD_BUTTON_SELECT && QuickDeathCombo(on))
            {
                // LT+RT+Back is quick death's: the press is the game's at once.
                Log("no dash: LT+RT+Back is quick death's");
                return on;
            }
            sHeld = &b;
            sHeldSince = iTimeGet();
            sDashing = true;
            char line[64];
            snprintf(line, sizeof(line), "dash started (%s held)", b.word);
            Log(line);
            return on & ~Withheld(b, on);
        }
        return on;
    }

    U32 sPrevRaw;
} // namespace

// TSSM_TEST_OPTSLOG=<n>: every n frames in a level, what is in force and what the moves
// use (tools/gameplay_runs.py, tools/coop_test.py).
// TSSM_TEST_OPTSSET=<frame>:<section.key>:<value>[,...]: at that frame (gFrameCount), a
// setting changed as the tab changes it, less the save (at most 8).
static void TestSet()
{
    static S32 sCount = -1;
    static U32 sFrame[8];
    static char sKey[8][48];
    static char sValue[8][16];
    if (sCount < 0)
    {
        sCount = 0;
        const char* list = getenv("TSSM_TEST_OPTSSET");
        while (list != NULL && *list != '\0' && sCount < 8)
        {
            unsigned frame = 0;
            char key[48], value[16];
            if (sscanf(list, "%u:%47[^:]:%15[^,]", &frame, key, value) == 3)
            {
                sFrame[sCount] = frame;
                strcpy(sKey[sCount], key);
                strcpy(sValue[sCount], value);
                sCount++;
            }
            list = strchr(list, ',');
            list = list != NULL ? list + 1 : NULL;
        }
    }
    // TSSM_TEST_UPGRADES_BUTTON=<frame>: the overlay's Upgrades button, pressed at that frame.
    static S32 sButtonFrame = -1;
    if (sButtonFrame < 0)
    {
        const char* at = getenv("TSSM_TEST_UPGRADES_BUTTON");
        sButtonFrame = at != NULL ? atoi(at) : 0;
    }
    if (sButtonFrame > 0 && (U32)sButtonFrame == gFrameCount)
    {
        printf("tssm: player options: frame %u: test presses the overlay's Upgrades button (%s)\n",
               (unsigned)gFrameCount, iPlayerOptsUpgradeWindowReady() ? "ready" : "not ready");
        fflush(stdout);
        iPlayerOptsQueueUpgradeWindow();
    }
    for (S32 i = 0; i < sCount; i++)
    {
        if (sFrame[i] == gFrameCount)
        {
            iConfigSet(sKey[i], sValue[i]);
            printf("tssm: player options: frame %u: test set %s = %s\n", (unsigned)gFrameCount,
                   sKey[i], sValue[i]);
            fflush(stdout);
        }
    }
}

static void TestLog()
{
    TestSet();
    static S32 sEvery = -1;
    if (sEvery < 0)
    {
        const char* every = getenv("TSSM_TEST_OPTSLOG");
        sEvery = every != NULL ? atoi(every) : 0;
    }
    if (sEvery <= 0 || gFrameCount % (U32)sEvery != 0 || globals.sceneCur == NULL)
    {
        return;
    }
    char raw[IGAMEPLAY_UPGRADE_MOVES + 1];
    char used[IGAMEPLAY_UPGRADE_MOVES + 1];
    for (S32 i = 0; i < IGAMEPLAY_UPGRADE_MOVES; i++)
    {
        raw[i] = (char)('0' + (globals.player.g.PowerUp[i] % 10));
        used[i] = (char)('0' + (zEntPlayer_PcPowerUp(i) % 10));
    }
    raw[IGAMEPLAY_UPGRADE_MOVES] = used[IGAMEPLAY_UPGRADE_MOVES] = '\0';
    const U32 word = iGameplayOpts();
    xVec3 pos = { 0.0f, 0.0f, 0.0f };
    xEnt* player = (xEnt*)xglobals->___player_ent_dont_use_directly;
    if (player != NULL && player->frame != NULL)
    {
        pos = player->frame->mat.pos;
    }
    xEntBoulder* plain = globals.player.bubblebowl[0];
    xEntBoulder* macho = globals.player.bubblebowl[1];
    printf("tssm: player options: frame %u word 0x%08X following %d powerup %s used %s dash %s "
           "scale %.1f fogger %.2f paused %d control_off %d dt %.5f at (%.3f, %.3f, %.3f) bowl "
           "%d%d\n",
           (unsigned)gFrameCount, (unsigned)word, iCheatsSharedFollowed() != NULL ? 1 : 0, raw, used,
           (word & IGAMEPLAY_OPTS_DASH) ? "on" : "off", iPlayerOptsDashScale(), iGameplayFoggerScale(),
           zGameIsPaused() ? 1 : 0, globals.player.ControlOff != 0 ? 1 : 0, gRealTimeElapsed, pos.x,
           pos.y, pos.z, plain != NULL && xEntIsVisible(plain) ? 1 : 0,
           macho != NULL && xEntIsVisible(macho) ? 1 : 0);
    fflush(stdout);
}

U32 iPlayerOptsPad(U32 on)
{
    const U32 raw = on;
    on = PadStep(on, sPrevRaw);
    sPrevRaw = raw;
    TestLog();
    return on;
}

bool iPlayerOptsDashUses(U32 bit)
{
    return iGameplayDash() && (DashButtonSetting().own & bit) != 0 &&
           !(DashButtonSetting().own == XPAD_BUTTON_L2 && CharSwitchOnWhite());
}

bool iPlayerOptsDashLbOffered()
{
    return !CharSwitchOnWhite();
}

F32 iPlayerOptsDashScale()
{
    return sDashing && sHeld != NULL && iGameplayDash() ? kPlayerOptsDashScale : 1.0f;
}

bool iPlayerOptsUpgradeWindowReady()
{
    return gGameState == eGameState_Play && !zGameIsPaused() && globals.sceneCur != NULL &&
           !globals.player.ControlOff;
}

void iPlayerOptsQueueUpgradeWindow()
{
    sWindowQueued = true;
}

S32 iPlayerOptsBoughtLevel(S32 slot)
{
    if (slot < 0 || slot >= IGAMEPLAY_UPGRADE_MOVES || gGameState != eGameState_Play ||
        globals.sceneCur == NULL)
    {
        return -1;
    }
    return globals.player.g.PowerUp[slot];
}
