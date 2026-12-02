#ifndef IDEVEXTRAS_H
#define IDEVEXTRAS_H

#include <types.h>

// PC-only: the Enhancements tab's "Developer extras", config.ini's [developer]
// section. Each is a switch the original developers left in the game, whose code and
// data are all in the GameCube release: the port only turns it on. Each is off by
// default, and off the game does what the original does. None is part of a save.
//
// This file only answers what is set (no game code, so tssm_tweaktest links it
// alone). The game side is iDevExtrasGame.cpp, which holds the game's own switches
// every frame of zGameLoop and puts back the original's value when one is turned
// off; the safe-area frame is set where the game reads it (xScrFx.cpp's
// xScrFxRender), so it shows in the menus too.
enum iDevExtra
{
    // developer.super_guitar: the cheat bit 0x20000000 of the game's cheat word, which
    // cruise_bubble::launch reads (zEntCruiseBubble.cpp) to fly the Sonic Wave Guitar
    // with load_cheat_tweak's settings. No row of cheatList sets it. A save keeps only
    // the low 16 bits of the word (zGameExtras_Save).
    iDEVEXTRA_SUPER_GUITAR,
    // developer.always_portal: zGlobalSettings::CheatAlwaysPortal, the "Always
    // Portal" variable of zVar.cpp, which the pause menu's task warp tests.
    iDEVEXTRA_ALWAYS_PORTAL,
    // developer.character_switch: zGlobalSettings::CheatPlayerSwitch, read by
    // zEntPlayer_UpdateCharacterSwitchingInMidPlayerUpdate (all four D-pad directions)
    // and by zGameLoop and zEntPlayer_Move, which stop the D-pad walking while it is
    // on. A port option that puts something of its own on the D-pad has to give way
    // to it while this is on.
    iDEVEXTRA_CHARACTER_SWITCH,
    // developer.safe_area: xScrFx.cpp's g_debugRenderSafeArea (xScrFxDrawSafeArea).
    iDEVEXTRA_SAFE_AREA,
    iDEVEXTRA_COUNT
};

// "developer.super_guitar", or NULL past the end.
const char* iDevExtraKey(iDevExtra extra);

// Whether config.ini has it on. FALSE past the end.
bool iDevExtraOn(iDevExtra extra);

// The game side (iDevExtrasGame.cpp, a game unit): zGameLoop, every frame, beside
// iCheatsGameFrame.
void iDevExtrasGameFrame();

#endif
