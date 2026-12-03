// The developer extras' game side (iDevExtras.h). Port-only, compiled with the game
// units because it writes the game's own switches.

#include "iDevExtras.h"

#include "iCheats.h"
#include "zGameExtras.h"
#include "zGlobals.h"

#include <stdio.h>

namespace
{
    // zEntCruiseBubble.cpp's test in cruise_bubble::launch.
    const S32 kSuperGuitarBit = (S32)IDEVEXTRA_SUPER_GUITAR_FLAG;

    // The switches this file has changed: the original's values go back when one is
    // turned off, and nothing is written while none was ever on.
    bool sSuperGuitarHeld;
    bool sAlwaysPortalHeld;
    bool sCharacterSwitchHeld;
    // A co-op host was followed last frame.
    bool sWasFollowing;

    void Say(const char* what, bool on)
    {
        printf("tssm: developer: %s %s%s\n", what, on ? "on" : "off",
               iCheatsFollowing() ? " (the co-op host's)" : "");
        fflush(stdout);
    }
} // namespace

// zGameLoop, every frame, beside iCheatsGameFrame. zMainParseINIGlobals sets
// CheatPlayerSwitch and CheatAlwaysPortal to 0, and zMenuLoop clears the cheat word at
// the title screen; nothing else in the game writes them.
void iDevExtrasGameFrame()
{
    // A co-op joiner takes the host's whole cheat word (iCheatsShared), this bit with it.
    const bool following = iCheatsFollowing();
    if (!following)
    {
        const S32 word = zGameExtras_CheatFlags();
        // The session has just ended: the bit is the host's, and is put right for this
        // game's own setting below. No row of cheatList sets it.
        if (sWasFollowing)
        {
            sSuperGuitarHeld = (word & kSuperGuitarBit) != 0;
        }
        if (iDevExtraOn(iDEVEXTRA_SUPER_GUITAR))
        {
            if (!sSuperGuitarHeld)
            {
                Say("super sonic wave guitar", true);
            }
            if ((word & kSuperGuitarBit) == 0)
            {
                zGameExtras_PCSetCheatFlags(word | kSuperGuitarBit);
            }
            sSuperGuitarHeld = true;
        }
        else if (sSuperGuitarHeld)
        {
            zGameExtras_PCSetCheatFlags(word & ~kSuperGuitarBit);
            sSuperGuitarHeld = false;
            Say("super sonic wave guitar", false);
        }
    }
    sWasFollowing = following;

    // These two are the host's while a co-op joiner follows one (iDevExtraInForce);
    // this game's own settings are back when the session ends.
    if (iDevExtraInForce(iDEVEXTRA_ALWAYS_PORTAL))
    {
        if (!sAlwaysPortalHeld)
        {
            Say("always portal", true);
        }
        globals.player.g.CheatAlwaysPortal = 1;
        sAlwaysPortalHeld = true;
    }
    else if (sAlwaysPortalHeld)
    {
        globals.player.g.CheatAlwaysPortal = 0;
        sAlwaysPortalHeld = false;
        Say("always portal", false);
    }

    if (iDevExtraInForce(iDEVEXTRA_CHARACTER_SWITCH))
    {
        if (!sCharacterSwitchHeld)
        {
            Say("d-pad character switch", true);
        }
        globals.player.g.CheatPlayerSwitch = 1;
        sCharacterSwitchHeld = true;
    }
    else if (sCharacterSwitchHeld)
    {
        globals.player.g.CheatPlayerSwitch = 0;
        sCharacterSwitchHeld = false;
        Say("d-pad character switch", false);
    }
}
