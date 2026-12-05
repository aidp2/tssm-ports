// A stand-in for the Gecko engine (iGecko.h) while it is not in the build
// (CMake option TSSM_GECKO_STUB): every code is checked as "does not run", with
// one line saying why, and nothing ever runs. The Codes tab works on top of it
// as it will on the real engine; the engine's own files replace this one.

#include "iGecko.h"

#include <stdio.h>
#include <string.h>

iGeckoCheckResult iGeckoCheck(const char* text, iGeckoFormat format, iGeckoLineReport* reports,
                              S32 maxReports)
{
    iGeckoCheckResult result;
    result.status = IGECKO_CODE_DOES_NOT_RUN;
    result.format = format;
    result.changesSave = false;
    result.appliesNextLoad = false;
    result.lineCount = 0;
    for (const char* p = text != NULL ? text : ""; *p != '\0';)
    {
        const char* nl = strchr(p, '\n');
        const char* end = nl != NULL ? nl : p + strlen(p);
        for (const char* c = p; c < end; c++)
        {
            if (*c != ' ' && *c != '\t' && *c != '\r')
            {
                result.lineCount++;
                break;
            }
        }
        p = nl != NULL ? nl + 1 : end;
    }
    if (reports != NULL && maxReports > 0)
    {
        reports[0].line = 1;
        reports[0].status = IGECKO_LINE_UNKNOWN;
        snprintf(reports[0].text, sizeof(reports[0].text),
                 "the code engine is not in this build yet");
    }
    return result;
}

void iGeckoSetActive(const iGeckoActiveCode* codes, S32 n)
{
    (void)codes;
    (void)n;
}

void iGeckoGameTick(F32 dt)
{
    (void)dt;
}

void iGeckoMenuTick(F32 dt)
{
    (void)dt;
}

void iGeckoStartupPass()
{
}
