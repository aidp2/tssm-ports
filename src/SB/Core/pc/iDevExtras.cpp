// The developer extras' settings (iDevExtras.h). The game side is
// iDevExtrasGame.cpp.

#include "iDevExtras.h"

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
