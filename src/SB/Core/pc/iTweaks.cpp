// Small optional changes to the HUD, the controls and the bosses' cameras
// (iTweaks.h). Each is a setting, off by default; this file only answers what
// is set and formats the timer, the game code makes the change.

#include "iTweaks.h"

#include "iConfig.h"

#include <stdio.h>

bool iTweakRaceTimer60ths()
{
    return iConfigGetBool("video.race_timer_60ths", FALSE) != 0;
}

void iTweakRaceTimerFormat(F32 seconds, char* out, S32 size)
{
    if (out == NULL || size <= 0)
    {
        return;
    }

    // As the code: the time times 60, single precision, cut to a whole 60th.
    const F32 sixtieths = seconds * 60.0f;
    U32 total = 0;
    if (sixtieths >= 4294967040.0f)
    {
        total = 0xFFFFFFFFu;
    }
    else if (sixtieths > 0.0f)
    {
        total = (U32)sixtieths;
    }

    const U32 sec = total / 60;
    snprintf(out, (size_t)size, "%u:%02u:%02u", (unsigned)(sec / 60), (unsigned)(sec % 60),
             (unsigned)(total % 60));
}

bool iTweakDpadMoveOff()
{
    return iConfigGetBool("input.dpad_move_off", FALSE) != 0;
}

const char* iTweakBossCamKey(iTweakBoss boss)
{
    switch (boss)
    {
    case iTWEAKBOSS_FROGFISH:
        return "camera.frogfish_cam_off";
    case iTWEAKBOSS_DENNIS1:
        return "camera.dennis1_cam_off";
    case iTWEAKBOSS_DENNIS2:
        return "camera.dennis2_cam_off";
    case iTWEAKBOSS_NEPTUNE:
        return "camera.neptune_cam_off";
    default:
        return NULL;
    }
}

bool iTweakBossCamOff(iTweakBoss boss)
{
    const char* key = iTweakBossCamKey(boss);
    return key != NULL && iConfigGetBool(key, FALSE) != 0;
}
