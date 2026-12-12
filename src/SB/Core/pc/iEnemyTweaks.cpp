// The enemy options of Enhancements > Gameplay changes (iEnemyTweaks.h). This
// file answers what is set; the game code makes the change.

#include "iEnemyTweaks.h"

#include "iConfig.h"
#include "iOriginalRate.h"

#include <ctype.h>

namespace
{
    // The words of a setting, in any case, as the overlay's lists read them.
    bool SameWord(const char* a, const char* b)
    {
        for (; *a != '\0' && *b != '\0'; a++, b++)
        {
            if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            {
                return false;
            }
        }
        return *a == *b;
    }
} // namespace

bool iEnemyPopperSneak()
{
    return iConfigGetBool("gameplay.popper_sneak", FALSE) != 0;
}

bool iEnemySpinnerDizzy()
{
    return iConfigGetBool("gameplay.spinner_dizzy", FALSE) != 0;
}

F32 iEnemySpinnerDizzySeconds()
{
    const F32 seconds =
        iConfigGetFloat("gameplay.spinner_dizzy_seconds", kEnemySpinnerDizzyDefault);
    if (seconds != seconds)
    {
        return kEnemySpinnerDizzyDefault;
    }
    if (seconds < kEnemySpinnerDizzyMin)
    {
        return kEnemySpinnerDizzyMin;
    }
    return seconds > kEnemySpinnerDizzyMax ? kEnemySpinnerDizzyMax : seconds;
}

S32 iEnemyCloudPace()
{
    const char* pace = iConfigGetString("gameplay.enemy_clouds", "same_size");
    if (SameWord(pace, "original"))
    {
        return iCLOUD_ORIGINAL;
    }
    if (SameWord(pace, "gamecube"))
    {
        return iCLOUD_GAMECUBE;
    }
    return iCLOUD_SAME_SIZE;
}

bool iEnemySneakAnim(U32 animUserFlags, bool spongebob)
{
    const U32 move = animUserFlags & 0x1e;
    return spongebob && (move == 2 || move == 4);
}

bool iEnemyIsBehind(F32 dx, F32 dz, F32 atx, F32 atz)
{
    return dx * atx + dz * atz < 0.0f;
}
