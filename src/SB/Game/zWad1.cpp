#include "zWad1.h"

#include "zActionLine.cpp"
#include "zAnimCache.cpp"
#include "zAnimList.cpp"
#include "zAssetTypes.cpp"
#include "zAsync.cpp"
#include "zBusStop.cpp"
#include "zCam.cpp"
#include "zCamCar.cpp"
#include "zCamDrive.cpp"
#include "zCamera.cpp"
#include "zCameraFly.cpp"
#include "zCameraTweak.cpp"
#include "zCamMarker.cpp"
#include "zCamSB.cpp"
#include "zCar.cpp"
#include "zCollGeom.cpp"
#include "zConditional.cpp"
#include "zConfig.cpp"
#include "zCutsceneMgr.cpp"
#include "zDestructible.cpp"
#include "zDiscoFloor.cpp"
#include "zDispatcher.cpp"
#include "zEGenerator.cpp"
#include "zEnv.cpp"
#include "zEvent.cpp"

#ifdef PLATFORM_PC
#include "gecko/roots_zWad1.inc"
#include "xEnt.h"
#include "zGlobals.h"

std::vector<Gecko::Field> geckoCameraFields(bool checking)
{
    static xVec3 probe = {};
    xVec3* velocity = &probe;
    if (!checking)
    {
        // The camera publishes a reference to the current player's velocity.
        xEnt* player = globals.___player_ent_dont_use_directly;
        velocity = player && player->frame ? &player->frame->vel : nullptr;
        if (!velocity || velocity != zcam_playervel)
            return {};
    }
    return {
        Gecko::scalar(0, 4, "zcam_playervel->x", velocity->x),
        Gecko::scalar(4, 4, "zcam_playervel->y", velocity->y),
        Gecko::scalar(8, 4, "zcam_playervel->z", velocity->z),
    };
}
#endif
