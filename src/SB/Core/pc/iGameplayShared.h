#ifndef IGAMEPLAYSHARED_H
#define IGAMEPLAYSHARED_H

#include <types.h>

// Enhancements > Gameplay changes as the game reads them: config.ini's, or a co-op
// host's while a joiner follows one (iCheatsFollowing). They change how the game
// plays, so in co-op the host decides them for both games, as it does its cheats
// and the Developer tab's switches: they ride in iCheatsShared's port word as the
// ICHEATS_SHARED_GP_* bits and the springboard percent (iCheats.h). A joiner's own
// settings wait, untouched, and are in force again when the session ends.
//
// No game code here, so tssm_tweaktest links it with iCheats.cpp alone. The game
// reads these through iGameplay.h and iPlayerMoves.h.
enum iGameplayShared
{
    // gameplay.manliness_max (iGameplay.h).
    iGAMEPLAY_MANLINESS_MAX,
    // gameplay.slide_drive_health (iGameplay.h).
    iGAMEPLAY_SLIDE_DRIVE_HEALTH,
    // game.patrick_air_spin (iPlayerMoves.h).
    iGAMEPLAY_AIR_SPIN,
    // game.patrick_flop_button = r (iPlayerMoves.h); what it does needs the spin on.
    iGAMEPLAY_FLOP_ON_R,
    // game.bash_momentum (iPlayerMoves.h).
    iGAMEPLAY_BASH_MOMENTUM,
    iGAMEPLAY_SHARED_COUNT
};

// Whether config.ini has it on. FALSE past the end.
bool iGameplayOwnOn(iGameplayShared which);

// What is in force: the host's while following one, else config.ini's. FALSE past
// the end.
bool iGameplayInForce(iGameplayShared which);

// game.springboard_boost as it is read: 0 (off) or 5 to 50, a hand-typed 1 to 4
// as 5 and anything above 50 as 50.
S32 iGameplayOwnSpringboardPercent();

// The springboard percent in force: the host's while following one.
S32 iGameplaySpringboardPercent();

// The ICHEATS_SHARED_GP_* bits and the springboard percent of what is in force, for
// iCheatsShared::port (a host's own settings).
U32 iGameplaySharedBits();

#endif
