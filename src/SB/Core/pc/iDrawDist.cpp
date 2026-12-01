// video.draw_distance (iDrawDist.h).

#include "iDrawDist.h"

#include "iConfig.h"

#include <string.h>

namespace
{
    struct Level
    {
        const char* name;
        const char* label;
        F32 scale;
    };

    // Far: past any distance a level gives an object (the largest, in PT01, is
    // 19998); the far plane or the fog is then the limit.
    const Level kLevels[iDRAWDIST_COUNT] = {
        { "original", "Original", 1.0f },
        { "1.5x", "1.5x", 1.5f },
        { "2x", "2x", 2.0f },
        { "3x", "3x", 3.0f },
        { "4x", "4x", 4.0f },
        { "far", "Far", 1000.0f },
    };

    // The far plane grows with the distances up to 4x: the levels without fog
    // (the bosses' arenas, the sliding and flying levels) hold nothing past that.
    const F32 kFarClipMaxScale = 4.0f;

    bool SameWord(const char* a, const char* b)
    {
        for (; *a != '\0' && *b != '\0'; a++, b++)
        {
            char ca = *a >= 'A' && *a <= 'Z' ? (char)(*a - 'A' + 'a') : *a;
            if (ca != *b)
            {
                return false;
            }
        }
        return *a == '\0' && *b == '\0';
    }
} // namespace

const char* iDrawDistName(iDrawDistLevel level)
{
    return level >= 0 && level < iDRAWDIST_COUNT ? kLevels[level].name : NULL;
}

const char* iDrawDistLabel(iDrawDistLevel level)
{
    return level >= 0 && level < iDRAWDIST_COUNT ? kLevels[level].label : NULL;
}

iDrawDistLevel iDrawDistParse(const char* value, bool* ok)
{
    if (ok != NULL)
    {
        *ok = true;
    }
    if (value != NULL)
    {
        for (S32 i = 0; i < iDRAWDIST_COUNT; i++)
        {
            if (SameWord(value, kLevels[i].name))
            {
                return (iDrawDistLevel)i;
            }
        }
    }
    if (ok != NULL)
    {
        *ok = false;
    }
    return iDRAWDIST_ORIGINAL;
}

iDrawDistLevel iDrawDistMaxLevel()
{
#ifdef __3DS__
    // The 3DS draws the original levels at its limit already.
    return iDRAWDIST_1_5X;
#else
    return iDRAWDIST_FAR;
#endif
}

S32 iDrawDistAlphaModels(S32 original)
{
#ifdef __3DS__
    // The scene heap is tight: the console's length at Original, and room for 1.5x (2.25 times
    // the area) only when the level loads with it.
    return iDrawDistCurrent() == iDRAWDIST_ORIGINAL ? original : original * 9 / 4;
#else
    return original * 8;
#endif
}

iDrawDistLevel iDrawDistCurrent()
{
    const char* value = iConfigGetString("video.draw_distance", "original");
    const iDrawDistLevel level = iDrawDistParse(value, NULL);
    const iDrawDistLevel most = iDrawDistMaxLevel();
    return level > most ? most : level;
}

F32 iDrawDistScale()
{
    return kLevels[iDrawDistCurrent()].scale;
}

F32 iDrawDistFarClip(F32 farClip)
{
    const F32 scale = iDrawDistScale();
    return farClip * (scale < kFarClipMaxScale ? scale : kFarClipMaxScale);
}
