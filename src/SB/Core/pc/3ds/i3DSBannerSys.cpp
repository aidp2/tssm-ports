// The banner maker's libctru side (i3DSBanner.h): the text screens, the buttons, the software
// keyboard and the install of the new title through AM. Compiled with libctru's short enums,
// as the updater's i3DSUpdateSys.cpp is; nothing of the game's is included.

#include "3ds/i3DS.h"
#include "3ds/i3DSBanner.h"

#include <3ds.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/iosupport.h>
#include <sys/statvfs.h>

namespace
{
    PrintConsole sTop, sBottom;
    bool sOpen;
    bool sOwnGfx;
    const devoptab_t* sSavedStdout;
    const devoptab_t* sSavedStderr;
    u64 sLastDraw;
    char sStatus[64];
    char sMessage[1200];
    uint64_t sDone, sTotal;

    void Present()
    {
        gfxFlushBuffers();
        gfxSwapBuffers();
        gspWaitForVBlank();
    }

    // The top screen: the heading is drawn once, the status and the message each time.
    char sHeading[64];

    void DrawTop()
    {
        consoleSelect(&sTop);
        consoleClear();
        printf("\x1b[1;1H\x1b[33;1m %s\x1b[0m\n\n", sHeading);
        printf(" %s\n", sStatus);
        if (sTotal > 0)
        {
            const int width = 40;
            const int fill = (int)((double)sDone / (double)sTotal * width);
            char bar[64];
            for (int i = 0; i < width; i++)
            {
                bar[i] = i < fill ? '#' : '.';
            }
            bar[width] = '\0';
            printf(" [%s]\n", bar);
        }
        else
        {
            printf("\n");
        }
        printf("\n");
        // wrapped at 48 columns
        const char* p = sMessage;
        while (*p != '\0')
        {
            int n = 0, cut = 0;
            while (p[n] != '\0' && p[n] != '\n' && n < 48)
            {
                if (p[n] == ' ')
                {
                    cut = n;
                }
                n++;
            }
            if (p[n] != '\0' && p[n] != '\n' && cut > 0)
            {
                n = cut;
            }
            printf(" %.*s\n", n, p);
            p += n;
            while (*p == ' ')
            {
                p++;
            }
            if (*p == '\n')
            {
                p++;
            }
        }
        Present();
    }
} // namespace

void i3DSMakerOpen(const char* heading)
{
    fflush(stdout);
    fflush(stderr);
    sSavedStdout = devoptab_list[STD_OUT];
    sSavedStderr = devoptab_list[STD_ERR];
    sOwnGfx = !gspHasGpuRight();
    if (sOwnGfx)
    {
        gfxInitDefault();
    }
    consoleInit(GFX_TOP, &sTop);
    consoleInit(GFX_BOTTOM, &sBottom);
    sOpen = true;
    snprintf(sHeading, sizeof(sHeading), "%s", heading != NULL ? heading : "");
    sStatus[0] = '\0';
    sMessage[0] = '\0';
    sDone = sTotal = 0;
    DrawTop();
}

void i3DSMakerClose(void)
{
    if (!sOpen)
    {
        return;
    }
    fflush(stdout);
    fflush(stderr);
    // The game can resume in this process. Restore its log tee before freeing the screens.
    devoptab_list[STD_OUT] = sSavedStdout;
    devoptab_list[STD_ERR] = sSavedStderr;
    if (sOwnGfx)
    {
        gfxExit();
    }
    sOpen = false;
}

void i3DSMakerLog(const char* line)
{
    if (!sOpen)
    {
        return;
    }
    consoleSelect(&sBottom);
    // Whole words to a line: the bottom screen is 40 columns, and a full line of 40 wraps by
    // itself before its newline.
    const char* p = line;
    int left = 400;
    while (*p != '\0' && left > 0)
    {
        int n = 0, cut = 0;
        while (p[n] != '\0' && n < 39)
        {
            if (p[n] == ' ')
            {
                cut = n;
            }
            n++;
        }
        if (p[n] != '\0' && cut > 0)
        {
            n = cut;
        }
        printf("%.*s\n", n, p);
        p += n;
        left -= n;
        while (*p == ' ')
        {
            p++;
        }
    }
    fflush(stdout);
    // The bottom screen is redrawn by the next Present on the top's draw.
    const u64 now = osGetTime();
    if (now - sLastDraw > 100)
    {
        sLastDraw = now;
        gfxFlushBuffers();
        gfxSwapBuffers();
    }
}

void i3DSMakerStatus(const char* what, uint64_t done, uint64_t total)
{
    if (!sOpen)
    {
        return;
    }
    const u64 now = osGetTime();
    const bool same = strncmp(sStatus, what, sizeof(sStatus) - 1) == 0;
    if (same && done != total && now - sLastDraw < 150)
    {
        return;
    }
    snprintf(sStatus, sizeof(sStatus), "%s", what);
    sDone = done;
    sTotal = total;
    sLastDraw = now;
    DrawTop();
}

void i3DSMakerMessage(const char* text)
{
    if (!sOpen)
    {
        return;
    }
    snprintf(sMessage, sizeof(sMessage), "%s", text != NULL ? text : "");
    DrawTop();
}

int i3DSMakerWait(int timeoutMs)
{
    const u64 start = osGetTime();
    while (aptMainLoop())
    {
        hidScanInput();
        const u32 down = hidKeysDown();
        if (down & KEY_A)
        {
            return 1;
        }
        if (down & KEY_B)
        {
            return 2;
        }
        if (down & KEY_START)
        {
            return 3;
        }
        if (timeoutMs > 0 && osGetTime() - start >= (u64)timeoutMs)
        {
            return 0;
        }
        if (sOpen)
        {
            Present();
        }
        else
        {
            svcSleepThread(16000000);
        }
    }
    return 3;
}

int i3DSMakerKeyboard(const char* initial, char* out, size_t outSize)
{
    if (out == NULL || outSize < 2)
    {
        return 0;
    }
    SwkbdState kb;
    swkbdInit(&kb, SWKBD_TYPE_NORMAL, 2, 48);
    swkbdSetHintText(&kb, "The name on the HOME Menu");
    swkbdSetValidation(&kb, SWKBD_NOTEMPTY_NOTBLANK, 0, 0);
    if (initial != NULL && initial[0] != '\0')
    {
        swkbdSetInitialText(&kb, initial);
    }
    const SwkbdButton button = swkbdInputText(&kb, out, outSize);
    return button == SWKBD_BUTTON_CONFIRM && out[0] != '\0' ? 1 : 0;
}

// ------------------------------------------------------------------------------- the install

namespace
{
    bool sAm;
    Handle sCia;

    void Say(char* out, size_t outSize, const char* fmt, ...) __attribute__((format(printf, 3, 4)));
    void Say(char* out, size_t outSize, const char* fmt, ...)
    {
        if (out == NULL || outSize == 0)
        {
            return;
        }
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(out, outSize, fmt, ap);
        va_end(ap);
    }
} // namespace

int i3DSMakerAmBegin(uint64_t needBytes, char* why, size_t whySize)
{
    struct statvfs vfs;
    const unsigned long long freeBytes =
        statvfs("sdmc:/", &vfs) == 0 ? (unsigned long long)vfs.f_bavail * vfs.f_frsize : 0;
    if (freeBytes != 0 && needBytes + 2 * 1024 * 1024 > freeBytes)
    {
        Say(why, whySize, "Not enough free space on the SD card (it needs %.1f MB). The game was left as it was.",
            (double)needBytes / (1024.0 * 1024.0));
        return 0;
    }
    Result rc = amInit();
    if (R_FAILED(rc))
    {
        Say(why, whySize, "The system's title installer could not be reached (%#lx). The game was left as it was.",
            (unsigned long)rc);
        return 0;
    }
    sAm = true;
    // HOME and sleep wait while AM writes and commits.
    i3DSHoldHome(1);
    sCia = 0;
    rc = AM_StartCiaInstall(MEDIATYPE_SD, &sCia);
    if (R_FAILED(rc))
    {
        i3DSHoldHome(0);
        amExit();
        sAm = false;
        Say(why, whySize, "The system's title installer did not start (%#lx). The game was left as it was.",
            (unsigned long)rc);
        return 0;
    }
    return 1;
}

// The last refused AM write, for banner-maker.log.
static char sAmError[160];

const char* i3DSMakerAmLastError(void)
{
    return sAmError;
}

int i3DSMakerAmWrite(const void* data, size_t n, uint64_t off)
{
    if (!sAm || sCia == 0)
    {
        return 0;
    }
    u32 wrote = 0;
    const Result rc = FSFILE_Write(sCia, &wrote, off, data, (u32)n, 0);
    if (R_FAILED(rc) || wrote != n)
    {
        char line[160];
        snprintf(line, sizeof(line), "AM write refused at byte %llu (%lu bytes, %lu written): %#lx",
                 (unsigned long long)off, (unsigned long)n, (unsigned long)wrote, (unsigned long)rc);
        i3DSMakerLog(line);
        snprintf(sAmError, sizeof(sAmError), "%s", line);
        return 0;
    }
    return 1;
}

int i3DSMakerAmFinish(char* why, size_t whySize)
{
    if (!sAm || sCia == 0)
    {
        return 0;
    }
    const Result rc = AM_FinishCiaInstall(sCia);
    sCia = 0;
    i3DSHoldHome(0);
    amExit();
    sAm = false;
    if (R_FAILED(rc))
    {
        Say(why, whySize, "The system did not finish the install (%#lx). The game was left as it was.",
            (unsigned long)rc);
        return 0;
    }
    return 1;
}

void i3DSMakerAmCancel(void)
{
    if (!sAm)
    {
        return;
    }
    if (sCia != 0)
    {
        AM_CancelCIAInstall(sCia);
        sCia = 0;
    }
    i3DSHoldHome(0);
    amExit();
    sAm = false;
}

uint16_t i3DSMakerInstalledVersion(uint64_t titleId)
{
    if (R_FAILED(amInit()))
    {
        return 0;
    }
    u64 id = titleId;
    AM_TitleInfo info;
    memset(&info, 0, sizeof(info));
    const Result rc = AM_GetTitleInfo(MEDIATYPE_SD, 1, &id, &info);
    amExit();
    return R_SUCCEEDED(rc) ? info.version : 0;
}

int i3DSMakerRebootSystem(void)
{
    fflush(stdout);
    const Result rc = APT_HardwareResetAsync();
    if (R_FAILED(rc))
    {
        printf("tssm: banner maker: APT_HardwareResetAsync %#lx\n", (unsigned long)rc);
        fflush(stdout);
        return 0;
    }
    const u64 start = osGetTime();
    while (osGetTime() - start < 10000)
    {
        if (!aptMainLoop())
        {
            return 1;
        }
        svcSleepThread(50000000);
    }
    return 0;
}

int i3DSMakerRestartAfterQuit(void)
{
    aptSetChainloaderToSelf();
    return 1;
}
