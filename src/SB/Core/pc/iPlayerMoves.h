#ifndef IPLAYERMOVES_H
#define IPLAYERMOVES_H

// Two of the settings in Enhancements > Gameplay changes, as zEntPlayer.cpp reads
// them. Both are off by default, and off the game plays as the original.
//
//   game.patrick_air_spin   Patrick's spin attack in the air: the attack button's
//                           first press in a jump spins, the next one belly flops.
//   game.springboard_boost  percent (5 to 50; 0 = off) a springboard that throws
//                           you straight up bounces you higher when jump is down
//                           at any time from landing on it until the game lets
//                           you jump again, and for at least 0.2 s (zEntPlayer.cpp,
//                           sPCSpringboardLate).

#include "iConfig.h"

inline S32 iPlayerMovesAirSpin()
{
    return iConfigGetBool("game.patrick_air_spin", FALSE);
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
