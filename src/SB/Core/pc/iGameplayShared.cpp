// Enhancements > Gameplay changes as the game reads them, a co-op host's while a
// joiner follows one (iGameplayShared.h).

#include "iGameplayShared.h"

#include "iCheats.h"
#include "iConfig.h"

namespace
{
    const char* Key(iGameplayShared which)
    {
        switch (which)
        {
        case iGAMEPLAY_MANLINESS_MAX:
            return "gameplay.manliness_max";
        case iGAMEPLAY_SLIDE_DRIVE_HEALTH:
            return "gameplay.slide_drive_health";
        case iGAMEPLAY_AIR_SPIN:
            return "game.patrick_air_spin";
        case iGAMEPLAY_BASH_MOMENTUM:
            return "game.bash_momentum";
        default:
            return NULL;
        }
    }

    U32 Bit(iGameplayShared which)
    {
        switch (which)
        {
        case iGAMEPLAY_MANLINESS_MAX:
            return ICHEATS_SHARED_GP_MANLINESS_MAX;
        case iGAMEPLAY_SLIDE_DRIVE_HEALTH:
            return ICHEATS_SHARED_GP_SLIDE_DRIVE_HEALTH;
        case iGAMEPLAY_AIR_SPIN:
            return ICHEATS_SHARED_GP_AIR_SPIN;
        case iGAMEPLAY_FLOP_ON_R:
            return ICHEATS_SHARED_GP_FLOP_ON_R;
        case iGAMEPLAY_BASH_MOMENTUM:
            return ICHEATS_SHARED_GP_BASH_MOMENTUM;
        default:
            return 0;
        }
    }
} // namespace

bool iGameplayOwnOn(iGameplayShared which)
{
    if (which == iGAMEPLAY_FLOP_ON_R)
    {
        // Any value but "r" is the attack button.
        const char* button = iConfigGetString("game.patrick_flop_button", "attack");
        return button != NULL && (button[0] == 'r' || button[0] == 'R') && button[1] == '\0';
    }
    const char* key = Key(which);
    return key != NULL && iConfigGetBool(key, FALSE) != 0;
}

bool iGameplayInForce(iGameplayShared which)
{
    const iCheatsShared* host = iCheatsSharedFollowed();
    if (host == NULL)
    {
        return iGameplayOwnOn(which);
    }
    return (host->port & Bit(which)) != 0;
}

S32 iGameplayOwnSpringboardPercent()
{
    S32 percent = iConfigGetInt("game.springboard_boost", 0);
    if (percent <= 0)
    {
        return 0;
    }
    if (percent < 5)
    {
        return 5;
    }
    return percent > (S32)ICHEATS_SHARED_GP_SPRINGBOARD_MAX ? (S32)ICHEATS_SHARED_GP_SPRINGBOARD_MAX
                                                             : percent;
}

S32 iGameplaySpringboardPercent()
{
    const iCheatsShared* host = iCheatsSharedFollowed();
    if (host == NULL)
    {
        return iGameplayOwnSpringboardPercent();
    }
    // iCheatsSharedPortValid has held it to 0 or 5 to 50.
    return (S32)((host->port & ICHEATS_SHARED_GP_SPRINGBOARD_MASK) >>
                 ICHEATS_SHARED_GP_SPRINGBOARD_SHIFT);
}

U32 iGameplaySharedBits()
{
    U32 bits = 0;
    for (S32 i = 0; i < iGAMEPLAY_SHARED_COUNT; i++)
    {
        if (iGameplayInForce((iGameplayShared)i))
        {
            bits |= Bit((iGameplayShared)i);
        }
    }
    bits |= (U32)iGameplaySpringboardPercent() << ICHEATS_SHARED_GP_SPRINGBOARD_SHIFT;
    return bits;
}
