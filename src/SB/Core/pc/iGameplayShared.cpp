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
        case iGAMEPLAY_SMASH_CANCEL:
            return "game.patrick_smash_cancel";
        case iGAMEPLAY_AIR_BASH:
            return "game.spongebob_air_bash";
        case iGAMEPLAY_BOWL_INSTANT:
            return "game.spongebowl_instant";
        case iGAMEPLAY_BOWL_MULTIPLE:
            return "game.spongebowl_multiple";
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
        case iGAMEPLAY_SMASH_CANCEL:
            return ICHEATS_SHARED_GP_SMASH_CANCEL;
        case iGAMEPLAY_AIR_BASH:
            return ICHEATS_SHARED_GP_AIR_BASH;
        case iGAMEPLAY_BOWL_INSTANT:
            return ICHEATS_SHARED_GP_BOWL_INSTANT;
        case iGAMEPLAY_BOWL_MULTIPLE:
            return ICHEATS_SHARED_GP_BOWL_MULTIPLE;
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

// --- Enhancements > Player options ------------------------------------------------------

namespace
{
    const char* const kUpgradeKeys[IGAMEPLAY_UPGRADE_MOVES] = {
        "upgrades.karate_spin_off", "upgrades.bash_off",      "upgrades.spongebowl_off",
        "upgrades.sonic_wave_off",  "upgrades.star_spin_off", "upgrades.cartwheel_off",
        "upgrades.smash_off",  "upgrades.throw_off",
    };

    // The host's newest word (a joiner's), in force only while following.
    U32 sHostOpts;
} // namespace

bool iGameplayOptsValid(U32 word)
{
    const U32 fogger = (word & IGAMEPLAY_OPTS_FOGGER_MASK) >> IGAMEPLAY_OPTS_FOGGER_SHIFT;
    return (word & ~IGAMEPLAY_OPTS_BITS) == 0 &&
           (fogger == 0 || (fogger >= IGAMEPLAY_OPTS_FOGGER_MIN && fogger <= IGAMEPLAY_OPTS_FOGGER_MAX &&
                            fogger != 100));
}

const char* iGameplayUpgradeKey(S32 slot)
{
    return slot >= 0 && slot < IGAMEPLAY_UPGRADE_MOVES ? kUpgradeKeys[slot] : NULL;
}

S32 iGameplayOwnFoggerPercent()
{
    F32 size = iConfigGetFloat("gameplay.fogger_size", 1.0f);
    if (!(size == size)) // NaN
    {
        return 100;
    }
    S32 percent = (S32)(size * 100.0f + 0.5f);
    if (percent < (S32)IGAMEPLAY_OPTS_FOGGER_MIN)
    {
        percent = (S32)IGAMEPLAY_OPTS_FOGGER_MIN;
    }
    if (percent > (S32)IGAMEPLAY_OPTS_FOGGER_MAX)
    {
        percent = (S32)IGAMEPLAY_OPTS_FOGGER_MAX;
    }
    return percent;
}

U32 iGameplayOwnOpts()
{
    U32 word = 0;
    for (S32 i = 0; i < IGAMEPLAY_UPGRADE_MOVES; i++)
    {
        if (iConfigGetBool(kUpgradeKeys[i], FALSE))
        {
            word |= 1u << i;
        }
    }
    if (iConfigGetBool("gameplay.hold_dash", FALSE))
    {
        word |= IGAMEPLAY_OPTS_DASH;
    }
    const S32 fogger = iGameplayOwnFoggerPercent();
    if (fogger != 100)
    {
        word |= (U32)fogger << IGAMEPLAY_OPTS_FOGGER_SHIFT;
    }
    return word;
}

U32 iGameplayOpts()
{
    return iCheatsSharedFollowed() != NULL ? sHostOpts : iGameplayOwnOpts();
}

void iGameplayOptsSetHost(U32 word)
{
    sHostOpts = iGameplayOptsValid(word) ? word : 0;
}

// Each reads only its own keys when not following (they are read every frame).
U32 iGameplayUpgradesOff()
{
    if (iCheatsSharedFollowed() != NULL)
    {
        return sHostOpts & IGAMEPLAY_OPTS_UPGRADES_OFF;
    }
    U32 bits = 0;
    for (S32 i = 0; i < IGAMEPLAY_UPGRADE_MOVES; i++)
    {
        if (iConfigGetBool(kUpgradeKeys[i], FALSE))
        {
            bits |= 1u << i;
        }
    }
    return bits;
}

bool iGameplayDash()
{
    if (iCheatsSharedFollowed() != NULL)
    {
        return (sHostOpts & IGAMEPLAY_OPTS_DASH) != 0;
    }
    return iConfigGetBool("gameplay.hold_dash", FALSE) != 0;
}

F32 iGameplayFoggerScale()
{
    U32 percent;
    if (iCheatsSharedFollowed() != NULL)
    {
        percent = (sHostOpts & IGAMEPLAY_OPTS_FOGGER_MASK) >> IGAMEPLAY_OPTS_FOGGER_SHIFT;
    }
    else
    {
        percent = (U32)iGameplayOwnFoggerPercent();
    }
    return percent == 0 || percent == 100 ? 1.0f : 0.01f * (F32)percent;
}
