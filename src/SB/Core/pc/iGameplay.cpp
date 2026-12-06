// The Enhancements tab's "Gameplay changes" (iGameplay.h).

#include "iGameplay.h"

#include "iConfig.h"
#include "iGameplayShared.h"
#include "zGlobals.h"

namespace
{
    // The game's own cap (zRewardsMgr.cpp and the clamps beside each
    // IncManlinessPoints call).
    const U32 kManlinessCapOriginal = 99999;
    // The counter (globals.player.InvManlinessPoints, the save's value, the
    // conditionals' variable 19) is a U32 everywhere it is read.
    const U32 kManlinessCapMax = 0xFFFFFFFFu;

    // The original sliding and driving health (zEntPlayer.cpp's InvReset), and
    // the most the health meter has slots for (zHudKrabbyPattyMeter.cpp).
    const U32 kSlideDriveHealthOriginal = 3;
    const U32 kHealthMeterSlots = 6;

    U32 ClampToCap(S64 value)
    {
        const S64 cap = (S64)iGameplayManlinessCap();
        if (value < 0)
        {
            return 0;
        }
        return (U32)(value > cap ? cap : value);
    }
} // namespace

BOOL iGameplayManlinessMax()
{
    return iGameplayInForce(iGAMEPLAY_MANLINESS_MAX) ? TRUE : FALSE;
}

BOOL iGameplayManlinessQuiet()
{
    return iConfigGetBool("gameplay.manliness_quiet", FALSE) ? TRUE : FALSE;
}

U32 iGameplayManlinessCap()
{
    return iGameplayManlinessMax() ? kManlinessCapMax : kManlinessCapOriginal;
}

U32 iGameplayManlinessAdd(U32 cur, U32 points, U32 multiplier)
{
    return ClampToCap((S64)cur + (S64)(S32)points * (S64)multiplier);
}

U32 iGameplayManlinessSet(U32 points, U32 multiplier)
{
    const U64 value = (U64)points * (U64)multiplier;
    const U32 cap = iGameplayManlinessCap();
    return value > cap ? cap : (U32)value;
}

BOOL iGameplaySlideDriveHealth()
{
    return iGameplayInForce(iGAMEPLAY_SLIDE_DRIVE_HEALTH) ? TRUE : FALSE;
}

U32 iGameplaySlideDriveMaxHealth()
{
    if (!iGameplaySlideDriveHealth())
    {
        return kSlideDriveHealthOriginal;
    }

    U32 most = globals.player.sb.MaxHealth;
    if (globals.player.patrick.MaxHealth > most)
    {
        most = globals.player.patrick.MaxHealth;
    }
    if (most < kSlideDriveHealthOriginal)
    {
        most = kSlideDriveHealthOriginal;
    }
    if (most > kHealthMeterSlots)
    {
        most = kHealthMeterSlots;
    }
    return most;
}

void iGameplaySyncSlideDriveHealth()
{
    zPlayerSettings& s = globals.player.spongepat;
    s.MaxHealth = iGameplaySlideDriveMaxHealth();
    if (s.Health > s.MaxHealth)
    {
        s.Health = s.MaxHealth;
    }
}
