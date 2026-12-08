// The program's name on screen (iHost.h, iHostDisplayTitle).
//
// The program ships as "TSSM Dehydrated" and nothing in it is named after the
// game until the player's own game files have been found and accepted; then
// the windows, the overlay and the About tab say the long name. Message boxes
// and everything fixed at build time keep the build-time name, so an error
// about missing files never shows the long one. No host #ifdef: the same on
// every system.

#include "iHost.h"

#include <string.h>

static bool sAccepted;

const char* iHostTitleFor(const char* buildName, bool accepted)
{
    if (buildName == NULL || buildName[0] == '\0')
    {
        buildName = TSSM_DEFAULT_TITLE;
    }
    // A builder's own name is theirs to show, before and after.
    if (accepted && strcmp(buildName, TSSM_DEFAULT_TITLE) == 0)
    {
        return TSSM_LONG_TITLE;
    }
    return buildName;
}

const char* iHostDisplayTitle()
{
    return iHostTitleFor(TSSM_GAME_TITLE, sAccepted);
}

bool iHostSetGameFilesAccepted(bool accepted)
{
    const char* before = iHostDisplayTitle();
    sAccepted = accepted;
    const char* after = iHostDisplayTitle();
    if (strcmp(before, after) == 0)
    {
        return false;
    }
    printf("tssm: title: %s (game files %s)\n", after, accepted ? "accepted" : "not accepted");
    fflush(stdout);
    return true;
}

bool iHostGameFilesAccepted()
{
    return sAccepted;
}
