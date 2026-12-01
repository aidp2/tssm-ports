#ifndef ITWEAKS_H
#define ITWEAKS_H

#include <types.h>

// Small optional changes to the HUD, the controls and the bosses' cameras,
// each a config.ini setting that is off by default. With all of them off the
// game does what the original does. The game code asks these where the change
// is made (zRaceTimer.cpp, zGame.cpp, zEntPlayer*.cpp, zNMETypeBoss*.cpp,
// zPlayerSB.cpp), always inside #ifdef PLATFORM_PC.

// video.race_timer_60ths: the race and challenge timers' text as
// minutes:seconds:60ths of a second.
bool iTweakRaceTimer60ths();

// The 60ths text for a time in seconds: "M:SS:FF", minutes always shown, as
// the community code "Race Timer Text Tags Display Minutes:Seconds:60ths of a
// Second" writes it. A time below zero shows as 0:00:00 (the GameCube's float to
// unsigned conversion stops at 0).
void iTweakRaceTimerFormat(F32 seconds, char* out, S32 size);

// input.dpad_move_off: the D-pad (and what is bound to it, the arrow keys on
// a keyboard) no longer moves the player in play; the stick still does, and
// the menus and the pause screen still hear the D-pad.
bool iTweakDpadMoveOff();

// camera.*_cam_off: a boss's own camera, which takes over from the player's
// while the fight is on, is not used; the player's camera stays.
enum iTweakBoss
{
    iTWEAKBOSS_FROGFISH,
    iTWEAKBOSS_DENNIS1,
    iTWEAKBOSS_DENNIS2,
    iTWEAKBOSS_NEPTUNE,
    iTWEAKBOSS_COUNT
};
bool iTweakBossCamOff(iTweakBoss boss);
const char* iTweakBossCamKey(iTweakBoss boss);

#endif
