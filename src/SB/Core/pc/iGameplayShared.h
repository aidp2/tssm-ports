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
    // game.patrick_smash_cancel (iPlayerMoves.h).
    iGAMEPLAY_SMASH_CANCEL,
    // game.spongebob_air_bash (iPlayerMoves.h).
    iGAMEPLAY_AIR_BASH,
    // game.spongebowl_instant (iPlayerMoves.h).
    iGAMEPLAY_BOWL_INSTANT,
    // game.spongebowl_multiple (iPlayerMoves.h).
    iGAMEPLAY_BOWL_MULTIPLE,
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

// --- Enhancements > Player options (Proboscis-2's suggestions, iPlayerOpts.h) ----------
// The ones that change how the game plays travel as one word of their own, beside the
// cheat record in EV_EXTRAS (iNetProto.h's kPlayerOpts*): a joiner follows the host's
// while iCheatsFollowing, and its own are back when the session ends. Each player's own:
// the dash button and the overlay's Upgrades button (only presses).
//
// Bits 0 to 7: a move whose bought upgrade is turned off, by its PowerUp slot
// (ePOWERUPMENU_KarateSpin .. ePOWERUPMENU_Throw).
#define IGAMEPLAY_OPTS_UPGRADES_OFF 0xFFu
// Bit 8: hold to dash.
#define IGAMEPLAY_OPTS_DASH (1u << 8)
// Bits 16 to 24: the Fogger size in percent, 25 to 400; 0 is 100 (off).
#define IGAMEPLAY_OPTS_FOGGER_SHIFT 16
#define IGAMEPLAY_OPTS_FOGGER_MASK (0x1FFu << IGAMEPLAY_OPTS_FOGGER_SHIFT)
#define IGAMEPLAY_OPTS_FOGGER_MIN 25u
#define IGAMEPLAY_OPTS_FOGGER_MAX 400u
#define IGAMEPLAY_OPTS_BITS (IGAMEPLAY_OPTS_UPGRADES_OFF | IGAMEPLAY_OPTS_DASH | IGAMEPLAY_OPTS_FOGGER_MASK)
// The moves with an upgrade to turn off (PowerUp slots 0 to 7).
#define IGAMEPLAY_UPGRADE_MOVES 8

// TRUE for a word a host may send: no bit outside IGAMEPLAY_OPTS_BITS, and a Fogger size
// of 0 or 25 to 400 (100 is sent as 0).
bool iGameplayOptsValid(U32 word);

// config.ini's word, and the one in force: the host's while following one.
U32 iGameplayOwnOpts();
U32 iGameplayOpts();

// A joiner: the host's newest word (iCoopExtras.cpp, before iCheatsSharedSet). In force
// only while iCheatsFollowing.
void iGameplayOptsSetHost(U32 word);

// upgrades.<move>_off for PowerUp slot 0 to 7, else NULL.
const char* iGameplayUpgradeKey(S32 slot);

// The bits of the moves whose upgrade is turned off, in force.
U32 iGameplayUpgradesOff();

// gameplay.hold_dash in force.
bool iGameplayDash();

// gameplay.fogger_size as read: percent, 25 to 400 (100 = off; a hand-typed value is
// brought inside, a word or nothing is 100).
S32 iGameplayOwnFoggerPercent();
// The Fogger size multiplier in force: 1 when off.
F32 iGameplayFoggerScale();

#endif
