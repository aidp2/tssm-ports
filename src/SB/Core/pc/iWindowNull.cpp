#include "iWindow.h"
#include "iHost.h"

#include <stdlib.h>

// The window for a build that does not draw.
//
// This is not a placeholder for a missing implementation -- it is what the
// port does when it is built with TSSM_RENDER_BACKEND=NULL, and it is the
// correct answer in that configuration. There is no device, so there is no
// window to own, nothing to pump and nothing to present.
//
// It exists because the interface is not optional. rw/camera.cpp calls
// iWindowPump, iWindowShouldClose, iWindowGetVSync and iWindowPaceFrame from
// RwCameraShowRaster, and rw/engine_start.cpp calls iWindowGetSize -- all of
// them unconditionally, because the per-frame host obligations hang off the
// present rather than off a main loop the port does not own. A configuration
// with no window still links that code, which is why leaving the backend out
// of the link broke rw_selftest.exe rather than only tssm.exe.

static bool sOpened;
static S32 sWidth;
static S32 sHeight;
static iWindowMode sMode = iWINDOW_WINDOWED;
static S32 sFrameRate = 60;
static S32 sVSync = TRUE;
static S32 sShouldClose;

S32 iWindowOpen(const iWindowParams* params)
{
    if (params == NULL || sOpened)
    {
        return FALSE;
    }

    // Succeeds, because nothing can go wrong: the failure the other backends
    // report is a window the OS would not give, and none is asked for here.
    // The size and mode are recorded rather than acted on, so that the
    // questions below have the answers the caller asked for.
    sOpened = true;
    sWidth = params->width;
    sHeight = params->height;
    sMode = params->mode;

    return TRUE;
}

void iWindowClose()
{
    sOpened = false;
    sWidth = 0;
    sHeight = 0;
    sMode = iWINDOW_WINDOWED;
}

void iWindowPump()
{
}

// No display to pace to. iSystem.cpp's iVSync does the same deadline
// arithmetic for the loops that have no renderer, and a headless build is
// meant to run as fast as the machine allows -- the self-tests are the caller.
//
// TSSM_NULL_PACE=1 paces it to video.framerate anyway, with iVSync's deadline
// arithmetic: a frame-time measurement of the game without drawing (the 3DS
// study, iD0Stats.h) wants the game's own time step, not whatever step a
// machine running flat out produces.
void iWindowPaceFrame()
{
    static S32 sPace = -1;
    if (sPace < 0)
    {
        const char* env = getenv("TSSM_NULL_PACE");
        sPace = (env != NULL && atoi(env) > 0) ? 1 : 0;
    }
    if (!sPace || sFrameRate <= 0)
    {
        return;
    }

    static U64 sNext;
    static bool sStarted;
    const U64 now = iHostMonotonicNs();
    if (!sStarted)
    {
        sNext = now;
        sStarted = true;
    }

    sNext += 1000000000ULL / (U64)sFrameRate;
    if (sNext < now)
    {
        sNext = now;
        return;
    }
    iHostSleepUntilNs(sNext);
}

void iWindowSetFrameRate(S32 fps)
{
    sFrameRate = fps;
}

void iWindowSetFrameRateCeiling(S32 fps)
{
    (void)fps;
}

// Nothing is paced here, so the GameCube's hold paces nothing either.
void iWindowSetFrameLock(S32 count)
{
    (void)count;
}

S32 iWindowGetFrameLock()
{
    return 0;
}

S32 iWindowGetFrameRate()
{
    return sFrameRate;
}

// No frames are handed to a display, so there is no frame work to report.
void iWindowSetFrameWorkHook(iWindowFrameWorkFn hook)
{
    (void)hook;
}

void iWindowFrameWorkDone()
{
}

// Nothing is paced here.
S32 iWindowGetPacedRate()
{
    return 0;
}

// Nothing is paced, so the game keeps the measured time.
F32 iWindowGameFrameTime(F32 measured)
{
    return measured;
}

// No monitor, so the rate cannot be determined. video.framerate = display
// falls back to the configured cap on this answer.
S32 iWindowGetDisplayRefreshRate()
{
    return 0;
}

S32 iWindowGetDisplaySize(S32*, S32*)
{
    return FALSE;
}

void iWindowSetVSync(S32 on)
{
    sVSync = on;
}

S32 iWindowGetVSync()
{
    return sVSync;
}

// Only the game can ask: there is no window to close. A headless run otherwise
// ends when the game ends or when the process is killed.
S32 iWindowShouldClose()
{
    return sShouldClose;
}

void iWindowRequestClose()
{
    sShouldClose = TRUE;
}

void iWindowGetSize(S32* width, S32* height)
{
    if (width != NULL)
    {
        *width = sWidth;
    }

    if (height != NULL)
    {
        *height = sHeight;
    }
}

iWindowMode iWindowGetMode()
{
    return sMode;
}

// No window to change.
S32 iWindowSetMode(iWindowMode)
{
    return FALSE;
}

void iWindowSetExclusive(S32)
{
}

void* iWindowNativeHandle()
{
    return NULL;
}

const char* iWindowGetTitle()
{
    return "";
}

// Nothing to defer: librw's NULL backend creates no window of its own, so
// there is no handover to wait for.
const iWindowDeferred* iWindowDeferredParams()
{
    return NULL;
}

void iWindowDeferredCreated()
{
}

const char* iWindowBackendName()
{
    return "null";
}

// No window, no icon.
void iWindowSetIcon(SDL_Window*)
{
}
#ifdef _WIN32
bool iWindowSetPngIcon(SDL_Window*, const char*)
{
    return false;
}
#endif
