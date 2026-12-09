#ifndef IPLAYERMOVES_H
#define IPLAYERMOVES_H

// Eight of the settings in Enhancements > Gameplay changes, as zEntPlayer.cpp reads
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
//   game.bash_momentum        SpongeBob's bash keeps the speed he was moving at as
//                             it rises, instead of stopping dead.
//   game.patrick_smash_cancel jump during Patrick's smash (his belly flop from the
//                             air), before it lands, stops it: he falls on as from
//                             a jump, with air control and no jump of its own; his
//                             double jump is his if he had not used it before the
//                             smash; the attack spins once on the way down, with
//                             patrick_air_spin on or off; no second smash until he
//                             lands (zEntPlayer.cpp, PatrickSmashCancelCheck).
//   game.spongebob_air_bash   SpongeBob's bash in the air (after a jump, a double
//                             jump, a fall, a bounce): one bash until he lands
//                             (zEntPlayer.cpp, PcAirBashCheck).
//   game.spongebowl_instant   the SpongeBowl's ball leaves the moment the button is
//                             let go (or the wind-up is full), with the original's
//                             power and aim, without the rest of the wind-up and
//                             the toss (zEntPlayer.cpp, PcInstantBowlCheck).
//   game.spongebowl_multiple  a new SpongeBowl while a ball is still out: the one
//                             out rolls on, with no limit of ours on how many
//                             (zEntPlayer.cpp, PcBowlHandOff). The button follows
//                             his upgrade: with the upgraded SpongeBowl a press
//                             while his ball rolls sets it off, as in the original
//                             game (kMultiBowlUpgradedPressThrows below).
//
// In co-op the host's eight are in force for a joiner (iGameplayShared.h).

#include "iConfig.h"
#include "iGameplayShared.h"
#include "xDebug.h"

inline S32 iPlayerMovesAirSpin()
{
    return iGameplayInForce(iGAMEPLAY_AIR_SPIN) ? TRUE : FALSE;
}

// TRUE with the spin on and its belly flop on R. Any value but "r" is the attack button.
inline S32 iPlayerMovesFlopOnR()
{
    return iPlayerMovesAirSpin() && iGameplayInForce(iGAMEPLAY_FLOP_ON_R) ? TRUE : FALSE;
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
// 5 to 50 is brought inside it (iGameplayOwnSpringboardPercent).
inline F32 iPlayerMovesSpringboardScale()
{
    return 1.0f + 0.01f * (F32)iGameplaySpringboardPercent();
}

// Read once, as the bash starts (BubbleBashCB): a change takes effect at the next bash.
inline S32 iPlayerMovesBashMomentum()
{
    return iGameplayInForce(iGAMEPLAY_BASH_MOMENTUM) ? TRUE : FALSE;
}

// Read at each jump press during a smash: a change applies at once.
inline S32 iPlayerMovesSmashCancel()
{
    return iGameplayInForce(iGAMEPLAY_SMASH_CANCEL) ? TRUE : FALSE;
}

// Read at each bash press in the air: a change applies at once.
inline S32 iPlayerMovesAirBash()
{
    return iGameplayInForce(iGAMEPLAY_AIR_BASH) ? TRUE : FALSE;
}

// Read each frame of the wind-up: a change applies at once.
inline S32 iPlayerMovesInstantBowl()
{
    return iGameplayInForce(iGAMEPLAY_BOWL_INSTANT) ? TRUE : FALSE;
}

// Read at each bowl and as each ball leaves: a change applies to the next bowl. Balls out
// when it is turned off roll on to their end.
inline S32 iPlayerMovesMultiBowl()
{
    return iGameplayInForce(iGAMEPLAY_BOWL_MULTIPLE) ? TRUE : FALSE;
}

// "Multiple bowling balls" with the upgraded SpongeBowl: what the button does while his upgraded
// ball rolls. The owner's answer (2026-12-07): "It should follow your current upgrade status. No
// button." So it sets the ball off, as in the original game, and only the plain SpongeBowl (no
// upgrade, or its upgrade turned off in Player options) throws another ball. TRUE is the other
// reading: the press always throws another ball, and an upgraded ball goes off only by itself
// (where it ends, or when a newer ball pops it with none to be had to roll on).
static const bool kMultiBowlUpgradedPressThrows = false;

// zEntPlayer.cpp (BbowlCheck, zEntPlayer_Update): TRUE when a press while the upgraded ball rolls
// throws another ball instead of setting that one off.
inline S32 iPlayerMovesMultiBowlUpgradedThrows()
{
    return (kMultiBowlUpgradedPressThrows && iPlayerMovesMultiBowl()) ? TRUE : FALSE;
}

#endif
