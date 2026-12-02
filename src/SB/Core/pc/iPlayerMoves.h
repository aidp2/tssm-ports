#ifndef IPLAYERMOVES_H
#define IPLAYERMOVES_H

// Three of the settings in Enhancements > Gameplay changes, as zEntPlayer.cpp reads
// them. All are off by default, and off the game plays as the original.
//
//   game.patrick_air_spin     Patrick's spin attack in the air.
//   game.patrick_flop_button  with the spin on, the belly flop's button in the air:
//                             attack (the default): the attack button's first press
//                             in a jump spins, the next one belly flops; r: the
//                             game's R (RT), as in the mod kit, and the attack button
//                             spins again each time a spin ends.
//   game.springboard_boost    percent (5 to 50; 0 = off) a springboard that throws
//                             you straight up bounces you higher when jump is down
//                             at any time from landing on it until the game lets
//                             you jump again, and for at least 0.2 s
//                             (zEntPlayer.cpp, sPCSpringboardLate).

#include "iConfig.h"
#include "xDebug.h"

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

#endif
