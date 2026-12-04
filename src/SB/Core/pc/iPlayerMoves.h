#ifndef IPLAYERMOVES_H
#define IPLAYERMOVES_H

// Four of the settings in Enhancements > Gameplay changes, as zEntPlayer.cpp reads
// them. All are off by default, and off the game plays as the original.
//
//   game.patrick_air_spin     Patrick's spin attack in the air.
//   game.patrick_flop_button  with the spin on, the belly flop's button in the air:
//                             attack (the default): the attack button's first press
//                             in a jump spins, the next one belly flops; r: the
//                             game's R (RT), as in the mod kit, and the attack button
//                             spins again each time a spin ends.
//   game.springboard_boost    percent (5 to 50; 0 = off) a springboard that throws
//                             you straight up bounces you higher while jump is held.
//   game.bash_momentum        SpongeBob's bash keeps the speed he was moving at as
//                             it rises, instead of stopping dead.

#include "iConfig.h"
#include "xDebug.h"

// Co-op hook. A co-op build (v099-coop's iGameplayShared.h) puts what the host has in
// force for a joiner; iPlayerMovesBashMomentum reads the host's setting once that
// header lists the bash. Until then it is config.ini's. The co-op merge:
//   - iGameplayShared.h: iGAMEPLAY_BASH_MOMENTUM in the enum, before
//     iGAMEPLAY_SHARED_COUNT, with #define iGAMEPLAY_HAS_BASH_MOMENTUM beside it, and
//     iGameplayShared.cpp reading game.bash_momentum for it;
//   - iCheats.h: an ICHEATS_SHARED_GP_BASH_MOMENTUM bit in the port word (bits 22 and
//     23 are free), packed and unpacked with the others, and added to the mask that
//     iCheatsSharedPortValid allows: iCheatsSharedUnpack refuses a port word with a
//     bit it does not know (v099-coop 2093af7a), so without it a host with the bash
//     on is refused;
//   - iConfigTable.cpp: bash_momentum's comment gets the "the host decides in co-op"
//     line the other Gameplay changes have (v099-coop c91c7625).
// The #error below stops a merge that keeps this include but forgets the enum entry,
// which would otherwise leave a joiner on its own config.ini without a word.
#if defined(__has_include)
#if __has_include("iGameplayShared.h")
#include "iGameplayShared.h"
#endif
#endif
#if defined(IGAMEPLAYSHARED_H) && !defined(iGAMEPLAY_HAS_BASH_MOMENTUM)
#error "co-op merge: add iGAMEPLAY_BASH_MOMENTUM (iGameplayShared.h, ICHEATS_SHARED_GP_* bit)"
#endif

inline S32 iPlayerMovesAirSpin()
{
    return iConfigGetBool("game.patrick_air_spin", FALSE);
}

// TRUE with the spin on and its belly flop on R. Any value but "r" is the attack button.
inline S32 iPlayerMovesFlopOnR()
{
    if (!iPlayerMovesAirSpin())
    {
        return FALSE;
    }
    const char* button = iConfigGetString("game.patrick_flop_button", "attack");
    return button != NULL && (button[0] == 'r' || button[0] == 'R') && button[1] == '\0';
}

// R answered this frame by something the game updates before the player: a prompt that
// takes R (a gate, portal or warp talk box) or Mindy starting to talk. The belly
// flop on R then leaves the press to them. Kept for the one frame (gFrameCount, which
// the game loop counts after the player's update); +1 so the first frame is not taken.
inline U32& iPlayerMovesRTakenFrame()
{
    static U32 frame;
    return frame;
}

inline void iPlayerMovesTakeR()
{
    iPlayerMovesRTakenFrame() = gFrameCount + 1;
}

inline S32 iPlayerMovesRTaken()
{
    return iPlayerMovesRTakenFrame() == gFrameCount + 1;
}

// The springboard bounce's height scale: 1 when off. A hand-edited value outside
// 5 to 50 is brought inside it.
inline F32 iPlayerMovesSpringboardScale()
{
    S32 percent = iConfigGetInt("game.springboard_boost", 0);
    if (percent <= 0)
    {
        return 1.0f;
    }
    if (percent < 5)
    {
        percent = 5;
    }
    else if (percent > 50)
    {
        percent = 50;
    }
    return 1.0f + 0.01f * (F32)percent;
}

// Read once, as the bash starts (BubbleBashCB): a change takes effect at the next bash.
inline S32 iPlayerMovesBashMomentum()
{
#ifdef iGAMEPLAY_HAS_BASH_MOMENTUM
    return iGameplayInForce(iGAMEPLAY_BASH_MOMENTUM) ? TRUE : FALSE;
#else
    return iConfigGetBool("game.bash_momentum", FALSE);
#endif
}

#endif
