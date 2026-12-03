// The developer extras' settings (iDevExtras.h). The game side is
// iDevExtrasGame.cpp.

#include "iDevExtras.h"

#include "iCheats.h"
#include "iConfig.h"

const char* iDevExtraKey(iDevExtra extra)
{
    switch (extra)
    {
    case iDEVEXTRA_SUPER_GUITAR:
        return "developer.super_guitar";
    case iDEVEXTRA_ALWAYS_PORTAL:
        return "developer.always_portal";
    case iDEVEXTRA_CHARACTER_SWITCH:
        return "developer.character_switch";
    case iDEVEXTRA_SAFE_AREA:
        return "developer.safe_area";
    default:
        return NULL;
    }
}

bool iDevExtraOn(iDevExtra extra)
{
    const char* key = iDevExtraKey(extra);
    return key != NULL && iConfigGetBool(key, FALSE) != 0;
}

bool iDevExtraHostDecides(iDevExtra extra)
{
    return extra == iDEVEXTRA_SUPER_GUITAR || extra == iDEVEXTRA_ALWAYS_PORTAL ||
           extra == iDEVEXTRA_CHARACTER_SWITCH;
}

bool iDevExtraInForce(iDevExtra extra)
{
    const iCheatsShared* host = iCheatsSharedFollowed();
    if (host == NULL || !iDevExtraHostDecides(extra))
    {
        return iDevExtraOn(extra);
    }
    switch (extra)
    {
    case iDEVEXTRA_SUPER_GUITAR:
        return (host->gameFlags & IDEVEXTRA_SUPER_GUITAR_FLAG) != 0;
    case iDEVEXTRA_ALWAYS_PORTAL:
        return (host->port & ICHEATS_SHARED_DEV_ALWAYS_PORTAL) != 0;
    case iDEVEXTRA_CHARACTER_SWITCH:
        return (host->port & ICHEATS_SHARED_DEV_CHARACTER_SWITCH) != 0;
    default:
        return false;
    }
}

U32 iDevExtrasSharedBits()
{
    U32 bits = 0;
    if (iDevExtraInForce(iDEVEXTRA_ALWAYS_PORTAL))
    {
        bits |= ICHEATS_SHARED_DEV_ALWAYS_PORTAL;
    }
    if (iDevExtraInForce(iDEVEXTRA_CHARACTER_SWITCH))
    {
        bits |= ICHEATS_SHARED_DEV_CHARACTER_SWITCH;
    }
    return bits;
}
