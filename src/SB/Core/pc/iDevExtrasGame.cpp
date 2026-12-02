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
    const S32 kSuperGuitarBit = 0x20000000;

    // The switches this file has changed: the original's values go back when one is
    // turned off, and nothing is written while none was ever on.
    bool sSuperGuitarHeld;
    bool sAlwaysPortalHeld;
    bool sCharacterSwitchHeld;

    void Say(const char* what, bool on)
    {
        printf("tssm: developer: %s %s\n", what, on ? "on" : "off");
        fflush(stdout);
    }
} // namespace

// zGameLoop, every frame, beside iCheatsGameFrame. zMainParseINIGlobals sets
// CheatPlayerSwitch and CheatAlwaysPortal to 0, and zMenuLoop clears the cheat word at
// the title screen; nothing else in the game writes them.
void iDevExtrasGameFrame()
{
    // A co-op joiner takes the host's whole cheat word (iCheatsShared), this bit with it.
    if (!iCheatsFollowing())
    {
        const S32 word = zGameExtras_CheatFlags();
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

    if (iDevExtraOn(iDEVEXTRA_ALWAYS_PORTAL))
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

    if (iDevExtraOn(iDEVEXTRA_CHARACTER_SWITCH))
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
