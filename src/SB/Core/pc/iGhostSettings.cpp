// The time trial ghost's settings (iGhostSettings.h). The files beside the save
// are iGhostFiles.cpp, so a program that only reads the settings (the tweak
// test) does not link the save store.

#include "iGhostSettings.h"

#include "iConfig.h"

#include <string.h>

bool iGhostEnabled()
{
    return iConfigGetBool("ghost.time_trial", FALSE) != 0;
}

iGhost::CoopMode iGhostCoopSetting()
{
    const char* v = iConfigGetString("ghost.coop", "fastest");
    return (v != NULL && strcmp(v, "mine") == 0) ? iGhost::kCoopMine : iGhost::kCoopFastest;
}
