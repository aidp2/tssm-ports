// TSSM_TEST_SEND: an event to a scene object by name at a given frame, for
// unattended runs (iTestSend.h). Port-only; compiled with the game units
// because it calls game code. Nothing happens unless the variable is set.

#include "iTestSend.h"

#include "iCoop.h"
#include "xEvent.h"
#include "xString.h"
#include "zBase.h"
#include "zEntButton.h"
#include "zGlobals.h"
#include "zScene.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace
{
    struct Send
    {
        S32 frame;
        char name[64];
        U32 event;
    };

    const S32 kMaxSends = 8;

    Send sSends[kMaxSends];
    S32 sSendCount;
    bool sParsed;

    // TSSM_TEST_PRESS: a button's press with attack bits, or only co-op's
    // claim of one.
    struct Press
    {
        S32 frame;
        char name[64];
        U32 mask;
        bool force;
    };
    Press sPresses[kMaxSends];
    S32 sPressCount;

    void ParsePresses(const char* list)
    {
        char buf[512];
        snprintf(buf, sizeof(buf), "%s", list);
        for (char* tok = strtok(buf, ","); tok != NULL; tok = strtok(NULL, ","))
        {
            if (sPressCount == kMaxSends)
            {
                printf("tssm: test: TSSM_TEST_PRESS has more than %d entries; the rest are ignored\n",
                       (int)kMaxSends);
                break;
            }
            Press& p = sPresses[sPressCount];
            int frame = 0;
            unsigned mask = 0;
            char how[16] = "";
            if (sscanf(tok, "%d:%63[^:]:%x:%15s", &frame, p.name, &mask, how) >= 3 && frame > 1 && mask != 0 &&
                (how[0] == '\0' || strcmp(how, "force") == 0))
            {
                p.frame = frame;
                p.mask = mask;
                p.force = how[0] != '\0';
                sPressCount++;
            }
            else
            {
                printf("tssm: test: TSSM_TEST_PRESS: '%s' is not frame:name:mask[:force]; ignored\n", tok);
            }
        }
        fflush(stdout);
    }

    void Parse(const char* list)
    {
        char buf[512];
        snprintf(buf, sizeof(buf), "%s", list);

        for (char* tok = strtok(buf, ","); tok != NULL; tok = strtok(NULL, ","))
        {
            if (sSendCount == kMaxSends)
            {
                printf("tssm: test: TSSM_TEST_SEND has more than %d entries; the rest are "
                       "ignored\n",
                       (int)kMaxSends);
                break;
            }
            Send& s = sSends[sSendCount];
            unsigned event = eEventRun;
            int frame = 0;
            if (sscanf(tok, "%d:%63[^:]:%u", &frame, s.name, &event) >= 2 && frame > 1)
            {
                s.frame = frame;
                s.event = event;
                sSendCount++;
            }
            else
            {
                printf("tssm: test: TSSM_TEST_SEND: '%s' is not frame:name[:event]; ignored\n",
                       tok);
            }
        }
        fflush(stdout);
    }
} // namespace

void iTestSendFrame(S32 frame)
{
    if (!sParsed)
    {
        sParsed = true;
        const char* list = getenv("TSSM_TEST_SEND");
        if (list != NULL && list[0] != '\0')
        {
            Parse(list);
        }
        const char* presses = getenv("TSSM_TEST_PRESS");
        if (presses != NULL && presses[0] != '\0')
        {
            ParsePresses(presses);
        }
    }

    for (S32 i = 0; i < sPressCount; i++)
    {
        const Press& p = sPresses[i];
        if (p.frame != frame)
        {
            continue;
        }
        xBase* b = globals.sceneCur != NULL ? zSceneFindObject(xStrHash(p.name)) : NULL;
        if (b == NULL || b->baseType != eBaseTypeButton)
        {
            printf("tssm: test: frame %d: TSSM_TEST_PRESS: no button %s in this scene\n", (int)frame, p.name);
            fflush(stdout);
            continue;
        }
        _zEntButton* bt = (_zEntButton*)b;
        if (p.force)
        {
            bool sent = iCoopTestPressClaim(b, p.mask);
            printf("tssm: test: frame %d: co-op's claim of a press of %s with %05x %s (TSSM_TEST_PRESS force; its "
                   "state here %u)\n",
                   (int)frame, p.name, (unsigned)p.mask, sent ? "sent" : "not sent", (unsigned)bt->state);
        }
        else
        {
            U32 before = bt->state;
            zEntButton_Press(bt, p.mask);
            printf("tssm: test: frame %d: %s pressed with %05x (TSSM_TEST_PRESS): state %u, then %u\n", (int)frame,
                   p.name, (unsigned)p.mask, (unsigned)before, (unsigned)bt->state);
        }
        fflush(stdout);
    }

    for (S32 i = 0; i < sSendCount; i++)
    {
        if (sSends[i].frame != frame)
        {
            continue;
        }
        xBase* b = globals.sceneCur != NULL ? zSceneFindObject(xStrHash(sSends[i].name)) : NULL;
        printf("tssm: test: frame %d: event %u to %s%s (TSSM_TEST_SEND)\n", (int)frame,
               (unsigned)sSends[i].event, sSends[i].name,
               b != NULL ? "" : ": no such object in this scene");
        fflush(stdout);
        if (b != NULL)
        {
            zEntEvent(b, sSends[i].event);
        }
    }
}
