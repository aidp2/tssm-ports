// Replaying finished tasks: the parts without the game (iReplay.h).

#include "iReplay.h"

#include "iConfig.h"

#include <string.h>

namespace
{
    // Mindy's challenge levels: the four Patty Wagon levels, then the three sliding ones.
    // Each has the same five-box chain, and tasks 1 to 4 of its Menu line are the chain's.
    const char* const kMindyScenes[] = { "BB01", "GG02", "PT02", "TT02", "DE02", "SC02", "TR01" };

    // Levels whose first visit is the task's start: the bosses and the one-task sub-scenes.
    // Not B402: it has no Menu entry (B401's 100% ending leads there) and no persistent
    // object, so its block holds nothing a replay would have to set aside.
    const char* const kEmptyScenes[] = { "B101", "B201", "B301", "B401", "FB01", "FB02",
                                         "FB03", "BL01", "BL02", "BL03", "BL04", "AM01",
                                         "AM02", "AM03", "AM04" };

    const char* const kMindyBoxes[] = { "MINDY_1_MAINCHAL_TASKBOX", "MINDY_2_TIMERACE_TASKBOX",
                                        "MINDY_3_RINGRACE_TASKBOX", "MINDY_4_MANTIME_TASKBOX",
                                        "MINDY_5_BESTTIME_TASKBOX" };

    bool InList(const char* const* list, size_t n, const char* scene)
    {
        for (size_t i = 0; i < n; i++)
        {
            if (strncmp(list[i], scene, 4) == 0)
            {
                return true;
            }
        }
        return false;
    }
} // namespace

bool iReplayTasksOn()
{
    return iConfigGetBool("replay.tasks", FALSE) != FALSE;
}

iReplayKind iReplayKindOf(const char* scene, S32 task)
{
    if (scene == NULL)
    {
        return iREPLAY_NONE;
    }
    // Task 5 (Best Time) has no token and no Menu entry.
    if (InList(kMindyScenes, sizeof(kMindyScenes) / sizeof(kMindyScenes[0]), scene))
    {
        return (task >= 1 && task <= 4) ? iREPLAY_MINDY : iREPLAY_NONE;
    }
    if (InList(kEmptyScenes, sizeof(kEmptyScenes) / sizeof(kEmptyScenes[0]), scene))
    {
        return iREPLAY_EMPTY;
    }
    return iREPLAY_NONE;
}

const char* iReplayMindyBox(S32 step)
{
    return (step >= 1 && step <= 5) ? kMindyBoxes[step - 1] : NULL;
}

bool iReplayBestTimeBetter(bool countDown, F32 now, F32 before)
{
    return countDown ? now > before : now < before;
}

void iReplayLedgerReset(iReplayLedger* l)
{
    l->pickups = 0;
    l->pickupAt = 0.0f;
    l->rises = 0;
    l->riseAt = 0.0f;
    l->granted = 0;
}

bool iReplayLedgerPickup(iReplayLedger* l, F32 now)
{
    // A rise long before, with no pickup of its own, is not this pickup's.
    if (l->rises > 0 && now - l->riseAt <= iREPLAY_PICKUP_WAIT)
    {
        l->rises--;
        l->granted++;
        return true;
    }
    l->rises = 0;
    l->pickups++;
    l->pickupAt = now;
    return false;
}

bool iReplayLedgerRise(iReplayLedger* l, F32 now)
{
    // A replayed task's token, held back long before, is not this task's.
    if (l->pickups > 0 && now - l->pickupAt <= iREPLAY_PICKUP_WAIT)
    {
        l->pickups--;
        l->granted++;
        return true;
    }
    l->pickups = 0;
    l->rises++;
    l->riseAt = now;
    return false;
}
