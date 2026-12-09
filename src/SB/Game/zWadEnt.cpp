#ifdef PLATFORM_PC
#define GECKO_TABLE
#else
#define GECKO_TABLE const
#endif

#include "zEnt.cpp"
#include "zEntButton.cpp"
#include "zEntCruiseBubble.cpp"
#include "zEntHangable.cpp"
#include "zEntPickup.cpp"
#include "zEntPlayer.cpp"
#include "zEntPlayerFX.cpp"
#include "zEntPlayerBungeeState.cpp"
#include "zEntPlayerCar.cpp"
#include "zEntPlayerOOBState.cpp"
#include "zEntSimpleObj.cpp"
#include "zEntPlayerSlideFX.cpp"
#include "zEntTeleportBox.cpp"
#include "zEntTrigger.cpp"

#undef GECKO_TABLE

#ifdef PLATFORM_PC
#include "gecko/roots_zWadEnt.inc"
#endif
