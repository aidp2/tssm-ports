// Replaying finished tasks: the game side (iReplay.h, docs/REPLAY.md).

#include "iReplay.h"

#include "xBase.h"
#include "xCounter.h"
#include "xEvent.h"
#include "xGroup.h"
#include "xString.h"
#include "xserializer.h"
#include "zBase.h"
#include "zGlobals.h"
#include "zRaceTimer.h"
#include "zSaveLoad.h"
#include "zScene.h"
#include "zTaskBox.h"
#include "iTime.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace
{
    // A scene's serializer client (xSER_init_buffers).
    const S32 kBlockBytes = 400;
    const S32 kBlockWords = kBlockBytes / 4;
    const S32 kMaxNoted = 64;
    const S32 kMaxTaskCounters = 128;
    const S32 kTokenCount = 3;

    struct Request
    {
        bool set;
        S32 world; // 1-based, as the counters' names
        S32 task;
        U32 scene;
        iReplayKind kind;
    };

    struct Noted
    {
        xBase* b;
        S32 bit;
    };

    struct Replay
    {
        bool on;
        Request req;
        S32 real[kBlockWords]; // the scene's block as the player left it
        bool realExists;
        bool recording;
        bool posKnown;
        Noted noted[kMaxNoted];
        S32 nNoted;
        iReplayLedger ledger;
        _xCounter* taskCounters[kMaxTaskCounters];
        S32 nTaskCounters;
        _xCounter* chainCounters[6]; // the world's COUNTER_ww_01..05, Mindy levels
        S32 merged[kBlockWords];
    };

    Request sPending;
    Replay sReplay;
    iTime sStartedAt;

    F32 Now()
    {
        return iTimeDiffSec(sStartedAt, iTimeGet());
    }
    bool sLogRead;
    bool sDetail;

    bool Detail()
    {
        if (!sLogRead)
        {
            sLogRead = true;
            const char* env = getenv("TSSM_TEST_REPLAYLOG");
            sDetail = env != NULL && env[0] != '\0' && env[0] != '0';
        }
        return sDetail;
    }

    bool Logging()
    {
        return iReplayTasksOn() || Detail();
    }

    void SceneName(U32 id, char out[5])
    {
        out[0] = (char)(id >> 24);
        out[1] = (char)(id >> 16);
        out[2] = (char)(id >> 8);
        out[3] = (char)id;
        out[4] = '\0';
    }

    _xCounter* FindCounter(S32 world, S32 task, const char* worldName)
    {
        char name[32];
        snprintf(name, sizeof(name), "COUNTER_%02d_%02d_%.4s", (int)world, (int)task, worldName);
        xBase* b = zSceneFindObject(xStrHash(name));
        return (b != NULL && b->baseType == eBaseTypeCounter) ? (_xCounter*)b : NULL;
    }

    xBase* Find(const char* name)
    {
        return zSceneFindObject(xStrHash(name));
    }

    // Enables or disables a dispatcher of the scene, if it has one by that name.
    void SetDispatcher(const char* name, bool enable)
    {
        xBase* b = Find(name);
        if (b != NULL && b->baseType == eBaseTypeDispatcher)
        {
            if (enable)
            {
                xBaseEnable(b);
            }
            else
            {
                xBaseDisable(b);
            }
            if (Logging())
            {
                printf("tssm: replay: %s %s\n", name, enable ? "enabled" : "disabled");
            }
        }
    }

    // An xSerial reading or writing `buf` from bit `bit`, as xSerial does its own client.
    struct BlockCursor
    {
        st_SERIAL_CLIENTINFO clt;
        xSerial s;

        BlockCursor(S32* buf, S32 bit)
        {
            clt.idtag = 0;
            clt.membuf = buf;
            clt.trueoff = 0;
            clt.actsize = kBlockBytes;
            s.idtag = 0;
            s.baseoff = 0;
            s.ctxtdata = &clt;
            s.warned = FALSE;
            s.curele = bit / 32;
            s.bitidx = bit % 32;
            s.bittally = bit;
        }
    };

    bool BlockExists(S32* buf)
    {
        BlockCursor c(buf, 0);
        S32 exists = 0;
        c.s.Read_b1(&exists);
        return exists != 0;
    }

    F32 ReadF32(S32* buf, S32 bit)
    {
        BlockCursor c(buf, bit);
        F32 v = 0.0f;
        c.s.Read(&v);
        return v;
    }

    void WriteF32(S32* buf, S32 bit, F32 v)
    {
        BlockCursor c(buf, bit);
        c.s.Write(v);
    }

    U8 ReadU8(S32* buf, S32 bit)
    {
        BlockCursor c(buf, bit);
        U8 v = 0;
        c.s.Read(&v);
        return v;
    }

    void WriteU8(S32* buf, S32 bit, U8 v)
    {
        BlockCursor c(buf, bit);
        c.s.Write(v);
    }

    // A best time read from the real block is used only when it is one a race timer can
    // hold: count-up timers start at 32768 (no time yet), count-down ones at 0.
    bool PlausibleTime(F32 t)
    {
        return t == t && t >= 0.0f && t <= 32768.0f;
    }

    void ApplyBestTime(zRaceTimer* timer, F32 best)
    {
        // As zSceneLoad's race timer case.
        timer->bestTime = best;
        timer->startTime = (timer->raceTimerAsset->startTime < 0) ?
                               timer->bestTime :
                               timer->raceTimerAsset->startTime;
        timer->victoryTime = (timer->raceTimerAsset->victoryTime < 0) ?
                                 timer->bestTime :
                                 timer->raceTimerAsset->victoryTime;
        timer->totalTime = ((timer->raceTimerAsset->countDown & 1) ? 1 : -1) *
                           (timer->startTime - timer->victoryTime);
    }

    // The chain step (1..5) of a Mindy task box, or 0.
    S32 MindyStep(const xBase* b)
    {
        for (S32 k = 1; k <= 5; k++)
        {
            if (b->id == xStrHash(iReplayMindyBox(k)))
            {
                return k;
            }
        }
        return 0;
    }

    void CollectTaskCounters()
    {
        sReplay.nTaskCounters = 0;
        xGroup* group = (xGroup*)Find("TASK COUNTER GROUP");
        if (group == NULL)
        {
            return;
        }
        const U32 n = xGroupGetCount(group);
        for (U32 i = 0; i < n && sReplay.nTaskCounters < kMaxTaskCounters; i++)
        {
            xBase* b = xGroupGetItemPtr(group, i);
            if (b != NULL && b->baseType == eBaseTypeCounter)
            {
                sReplay.taskCounters[sReplay.nTaskCounters++] = (_xCounter*)b;
            }
        }
    }

    bool IsTaskCounter(const xBase* b)
    {
        for (S32 i = 0; i < sReplay.nTaskCounters; i++)
        {
            if (sReplay.taskCounters[i] == b)
            {
                return true;
            }
        }
        return false;
    }

    void LogChain(const char* when)
    {
        if (!Detail())
        {
            return;
        }
        for (S32 k = 1; k <= 5; k++)
        {
            ztaskbox* box = (ztaskbox*)Find(iReplayMindyBox(k));
            if (box == NULL || box->baseType != eBaseTypeTaskBox)
            {
                continue;
            }
            S32 hops = 0;
            ztaskbox* cur = box->current;
            while (cur != NULL && cur->current != cur && hops < 8)
            {
                cur = cur->current;
                hops++;
            }
            printf("tssm: replay: %s: box %d state %d enabled %d running %d current %d\n", when,
                   (int)k, (int)(S32)box->state, (int)box->flag.enabled, (int)box->flag.running,
                   cur != NULL ? (int)MindyStep(cur) : -1);
        }
        static const char* const kDisps[] = { "FLYTHROUGH_DISP",       "FLYTHOUGH_DISP",
                                              "MINDY_CONVER_DISP",     "COUNTER_DISP",
                                              "MINDY_1_ON_DEATH_DISP", "MINDY_2_ON_DEATH_DISP",
                                              "MINDY_3_ON_DEATH_DISP", "MINDY_4_ON_DEATH_DISP",
                                              "MINDY_5_ON_DEATH_DISP" };
        for (size_t i = 0; i < sizeof(kDisps) / sizeof(kDisps[0]); i++)
        {
            xBase* b = Find(kDisps[i]);
            if (b != NULL)
            {
                printf("tssm: replay: %s: %s enabled %d persistent %d\n", when, kDisps[i],
                       (int)xBaseIsEnabled(b), (int)((b->baseFlags & 0x2) != 0));
            }
        }
        fflush(stdout);
    }

    void LogCounters(const char* when, S32 world, const char* worldName)
    {
        if (!Detail())
        {
            return;
        }
        char line[256];
        int at = snprintf(line, sizeof(line), "tssm: replay: %s: counters %02d", when, (int)world);
        for (S32 t = 1; t <= 6; t++)
        {
            _xCounter* c = FindCounter(world, t, worldName);
            at += snprintf(line + at, sizeof(line) - at, " %d", c != NULL ? (int)c->count : -1);
        }
        printf("%s; tokens %u\n", line, (unsigned)globals.player.InvGoofyGoober);
        fflush(stdout);
    }

    // The Mindy recipe: as if the player had finished tasks 1..n-1 and come back.
    void MindyRecipe(S32 n)
    {
        for (S32 k = 1; k < n; k++)
        {
            ztaskbox* box = (ztaskbox*)Find(iReplayMindyBox(k));
            if (box != NULL && box->baseType == eBaseTypeTaskBox && box->flag.enabled)
            {
                // What zSceneLoad's read of a finished box does.
                box->set_state(ztaskbox::STATE_INVALID);
            }
            // The talk box of step k+1 only turns off step k's restart dispatchers.
            char name[40];
            snprintf(name, sizeof(name), "MINDY_%d_ON_DEATH_DISP", (int)k);
            SetDispatcher(name, false);
            snprintf(name, sizeof(name), "MINDY_%d_ON_FORCERESET_DISP", (int)k);
            SetDispatcher(name, false);
        }
        // The level's one-shot first-visit dispatchers as a revisit has them: no fly-through,
        // Mindy's conversation at once, the first task's counter left alone.
        SetDispatcher("FLYTHROUGH_DISP", false);
        SetDispatcher("FLYTHOUGH_DISP", false);
        SetDispatcher("COUNTER_DISP", false);
        SetDispatcher("MINDY_CONVER_DISP", true);
    }

    // The player's real block with this replay's progress put in: better best times, and
    // Mindy task boxes finished for a task whose counter is now 3.
    void BuildMerged()
    {
        memcpy(sReplay.merged, sReplay.real, sizeof(sReplay.merged));
        if (!sReplay.realExists || !sReplay.posKnown)
        {
            return;
        }
        for (S32 i = 0; i < sReplay.nNoted; i++)
        {
            xBase* b = sReplay.noted[i].b;
            const S32 bit = sReplay.noted[i].bit;
            if (b->baseType == eBaseTypeRaceTimer)
            {
                zRaceTimer* timer = (zRaceTimer*)b;
                const F32 before = ReadF32(sReplay.merged, bit);
                const bool down = (timer->raceTimerAsset->countDown & 1) != 0;
                if (PlausibleTime(before) && iReplayBestTimeBetter(down, timer->bestTime, before))
                {
                    WriteF32(sReplay.merged, bit, timer->bestTime);
                    if (Logging())
                    {
                        printf("tssm: replay: best time %08X %.3f -> %.3f\n", (unsigned)b->id,
                               before, timer->bestTime);
                    }
                }
            }
            else if (b->baseType == eBaseTypeTaskBox && sReplay.req.kind == iREPLAY_MINDY)
            {
                const S32 k = MindyStep(b);
                ztaskbox* box = (ztaskbox*)b;
                if (k >= 1 && k <= 4 && box->state == ztaskbox::STATE_INVALID &&
                    sReplay.chainCounters[k] != NULL &&
                    sReplay.chainCounters[k]->count >= kTokenCount &&
                    ReadU8(sReplay.merged, bit) != 0xFF)
                {
                    WriteU8(sReplay.merged, bit, 0xFF);
                    if (Logging())
                    {
                        printf("tssm: replay: task box %d newly finished, kept\n", (int)k);
                    }
                }
            }
        }
        fflush(stdout);
    }

    void End(const char* why)
    {
        if (Logging())
        {
            char name[5];
            SceneName(sReplay.req.scene, name);
            printf("tssm: replay: %s task %d ends (%s): tokens given %d, %u in all\n", name,
                   (int)sReplay.req.task, why, (int)sReplay.ledger.granted,
                   (unsigned)globals.player.InvGoofyGoober);
            fflush(stdout);
        }
        sReplay.on = false;
        sReplay.recording = false;
    }
} // namespace

bool iReplayActive()
{
    return sReplay.on;
}

void iReplayOnWarpGo(S32 world, S32 task, U32 sceneID, const char* worldName)
{
    sPending.set = false;
    const bool on = iReplayTasksOn();
    if (!on && !Detail())
    {
        return;
    }

    char scene[5];
    SceneName(sceneID, scene);
    char wname[5];
    memcpy(wname, worldName, 4);
    wname[4] = '\0';

    _xCounter* counter = FindCounter(world + 1, task + 1, wname);
    const S32 count = counter != NULL ? counter->count : -1;
    const iReplayKind kind = iReplayKindOf(scene, task + 1);
    LogCounters("warp", world + 1, wname);

    const char* what;
    if (!on)
    {
        what = "replay.tasks off";
    }
    else if (count != kTokenCount)
    {
        what = "not finished, as the original";
    }
    else if (kind == iREPLAY_NONE)
    {
        what = "this level is not replayed yet, as the original";
    }
    else
    {
        what = kind == iREPLAY_MINDY ? "replay, Mindy's chain" : "replay, first-visit level";
        sPending.set = true;
        sPending.world = world + 1;
        sPending.task = task + 1;
        sPending.scene = sceneID;
        sPending.kind = kind;
    }
    printf("tssm: replay: warp to world %d task %d (%s), counter %d: %s\n", (int)world + 1,
           (int)task + 1, scene, (int)count, what);
    fflush(stdout);
}

void iReplayBeforeSceneLoad(U32 sceneID)
{
    const Request req = sPending;
    sPending.set = false;
    if (!req.set)
    {
        return;
    }
    if (req.scene != sceneID)
    {
        if (Logging())
        {
            printf("tssm: replay: another scene was loaded instead; no replay\n");
            fflush(stdout);
        }
        return;
    }

    S32 bytes = 0;
    S32* block = xSerialClientBlock(sceneID, &bytes);
    if (block == NULL || bytes != kBlockBytes)
    {
        printf("tssm: replay: the scene's save block is not there; no replay\n");
        fflush(stdout);
        return;
    }

    memset(&sReplay, 0, sizeof(sReplay));
    sReplay.req = req;
    memcpy(sReplay.real, block, kBlockBytes);
    sReplay.realExists = BlockExists(sReplay.real);
    // An empty block: zSceneLoad builds the level from its assets, as on a first visit.
    memset(block, 0, kBlockBytes);
    sReplay.on = true;
    iReplayLedgerReset(&sReplay.ledger);
    sStartedAt = iTimeGet();

    char name[5];
    SceneName(sceneID, name);
    printf("tssm: replay: %s task %d starts from its first visit (real block held aside, %s)\n",
           name, (int)req.task, sReplay.realExists ? "visited" : "never saved");
    fflush(stdout);
}

void iReplayAfterSceneLoad()
{
    if (!sReplay.on)
    {
        if (Detail() && globals.sceneCur != NULL)
        {
            LogChain("load");
        }
        return;
    }

    CollectTaskCounters();

    char wname[5];
    SceneName(sReplay.req.scene, wname);
    LogChain("first visit");
    if (sReplay.req.kind == iREPLAY_MINDY)
    {
        // The Mindy levels are their world's first scene, which names its counters.
        for (S32 k = 1; k <= 5; k++)
        {
            sReplay.chainCounters[k] = FindCounter(sReplay.req.world, k, wname);
        }
        MindyRecipe(sReplay.req.task);
    }
    LogChain("replay");

    // A save of the fresh level finds where each race timer and task box sits in the block;
    // the real block has the same layout, so its best times are read from there.
    sReplay.recording = true;
    sReplay.nNoted = 0;
    zSceneSave(globals.sceneCur);
    sReplay.recording = false;
    sReplay.posKnown = true;
    if (Detail())
    {
        for (S32 i = 0; i < sReplay.nNoted; i++)
        {
            printf("tssm: replay: block bit %d: %s %08X\n", (int)sReplay.noted[i].bit,
                   sReplay.noted[i].b->baseType == eBaseTypeRaceTimer ? "race timer" : "task box",
                   (unsigned)sReplay.noted[i].b->id);
        }
    }

    if (sReplay.realExists)
    {
        for (S32 i = 0; i < sReplay.nNoted; i++)
        {
            xBase* b = sReplay.noted[i].b;
            if (b->baseType != eBaseTypeRaceTimer)
            {
                continue;
            }
            const F32 best = ReadF32(sReplay.real, sReplay.noted[i].bit);
            if (PlausibleTime(best))
            {
                ApplyBestTime((zRaceTimer*)b, best);
            }
            else
            {
                // A layout that does not match: keep the real block as it is.
                sReplay.posKnown = false;
                printf("tssm: replay: the real block's best time %08X does not read back; "
                       "progress other than counters and tokens is not merged\n",
                       (unsigned)b->id);
                fflush(stdout);
            }
        }
    }
}

void iReplayNoteSaved(xBase* b, const xSerial* s)
{
    if (!sReplay.recording || sReplay.nNoted >= kMaxNoted)
    {
        return;
    }
    if (b->baseType == eBaseTypeRaceTimer || b->baseType == eBaseTypeTaskBox)
    {
        sReplay.noted[sReplay.nNoted].b = b;
        sReplay.noted[sReplay.nNoted].bit = s->bittally;
        sReplay.nNoted++;
    }
}

void iReplaySceneExit()
{
    if (!sReplay.on || globals.sceneCur == NULL || globals.sceneCur->sceneID != sReplay.req.scene)
    {
        return;
    }
    S32 bytes = 0;
    S32* block = xSerialClientBlock(sReplay.req.scene, &bytes);
    if (block != NULL && bytes == kBlockBytes)
    {
        BuildMerged();
        memcpy(block, sReplay.merged, kBlockBytes);
    }
    End("left the level; its real block is back");
}

const char* iReplaySaveData(U32 idtag, const char* data, S32 size)
{
    if (!sReplay.on || idtag != sReplay.req.scene || size != kBlockBytes)
    {
        return data;
    }
    BuildMerged();
    if (Logging())
    {
        printf("tssm: replay: saved with the level as the player left it\n");
        fflush(stdout);
    }
    return (const char*)sReplay.merged;
}

bool iReplayCounterEvent(xBase* to, U32 toEvent, const F32* toParam, xBase* toParamWidget)
{
    if (!sReplay.on || !IsTaskCounter(to))
    {
        return false;
    }
    _xCounter* c = (_xCounter*)to;
    if (c->state == 1)
    {
        return false;
    }

    const S32 cur = c->count;
    S32 next;
    if (toEvent >= eEventCount1 && toEvent <= eEventCount20)
    {
        next = (S32)(toEvent - (eEventCount1 - 1));
    }
    else
    {
        switch (toEvent)
        {
        case eEventCount0:
        case eEventExpired:
            next = 0;
            break;
        case eEventDecrement:
            next = cur - 1;
            break;
        case eEventIncrement:
            next = cur + 1;
            break;
        case eEventReset:
            next = c->asset->count;
            break;
        case eEventSetCount:
            if (toParamWidget != NULL && toParamWidget->baseType == eBaseTypeCounter)
            {
                next = ((_xCounter*)toParamWidget)->count;
            }
            else
            {
                next = toParam != NULL ? (S32)toParam[0] : cur;
            }
            break;
        default:
            return false;
        }
    }

    if (next < cur)
    {
        if (Logging())
        {
            printf("tssm: replay: task counter %08X kept at %d (asked for %d)\n", (unsigned)to->id,
                   (int)cur, (int)next);
            fflush(stdout);
        }
        return true;
    }
    if (cur < kTokenCount && next >= kTokenCount)
    {
        const bool give = iReplayLedgerRise(&sReplay.ledger, Now());
        if (give)
        {
            globals.player.InvGoofyGoober++;
        }
        if (Logging())
        {
            printf("tssm: replay: task counter %08X finished for the first time%s\n",
                   (unsigned)to->id, give ? ": its token is given" : "");
            fflush(stdout);
        }
    }
    return false;
}

bool iReplayGiveToken()
{
    if (!sReplay.on)
    {
        return true;
    }
    const bool give = iReplayLedgerPickup(&sReplay.ledger, Now());
    if (Logging())
    {
        printf("tssm: replay: token picked up: %s\n",
               give ? "given (a task finished for the first time)" : "held back");
        fflush(stdout);
    }
    return give;
}

bool iReplayGiveChest()
{
    return !sReplay.on;
}

bool iReplayGiveManliness(U32 points)
{
    // A negative amount (an S32 passed through) is a cost, which still applies.
    return !sReplay.on || (S32)points <= 0;
}

// --- TSSM_TEST_REPLAY ------------------------------------------------------------------------

namespace
{
    struct TestWarp
    {
        S32 frame;
        S32 world;
        S32 task;
    };
    const S32 kMaxTestWarps = 8;
    TestWarp sTestWarps[kMaxTestWarps];
    S32 sTestWarpCount;
    S32 sTestLogEvery;
    bool sTestParsed;

    void ParseTest()
    {
        sTestParsed = true;
        const char* env = getenv("TSSM_TEST_REPLAY");
        if (env != NULL && env[0] != '\0')
        {
            char buf[256];
            snprintf(buf, sizeof(buf), "%s", env);
            for (char* tok = strtok(buf, ","); tok != NULL; tok = strtok(NULL, ","))
            {
                int frame = 0;
                int world = 0;
                int task = 0;
                char word[8] = "";
                if (sTestWarpCount < kMaxTestWarps && sscanf(tok, "%d:%7s", &frame, word) == 2 &&
                    strcmp(word, "save") == 0 && frame > 1)
                {
                    // An autosave, as a level's own (world 0).
                    sTestWarps[sTestWarpCount].frame = frame;
                    sTestWarps[sTestWarpCount].world = 0;
                    sTestWarps[sTestWarpCount].task = 0;
                    sTestWarpCount++;
                }
                else if (sTestWarpCount < kMaxTestWarps &&
                         sscanf(tok, "%d:%d:%d", &frame, &world, &task) == 3 && frame > 1)
                {
                    sTestWarps[sTestWarpCount].frame = frame;
                    sTestWarps[sTestWarpCount].world = world;
                    sTestWarps[sTestWarpCount].task = task;
                    sTestWarpCount++;
                }
            }
        }
        const char* every = getenv("TSSM_TEST_REPLAYLOG");
        sTestLogEvery = every != NULL ? atoi(every) : 0;
    }
} // namespace

void iReplayTestFrame(S32 frame)
{
    if (!sTestParsed)
    {
        ParseTest();
    }
    if (globals.sceneCur == NULL)
    {
        return;
    }
    for (S32 i = 0; i < sTestWarpCount; i++)
    {
        if (sTestWarps[i].frame != frame)
        {
            continue;
        }
        if (sTestWarps[i].world == 0)
        {
            printf("tssm: test: frame %d: autosave (TSSM_TEST_REPLAY)\n", (int)frame);
            fflush(stdout);
            zSaveLoadPreAutoSave(true);
            zSaveLoad_TriggerAutoSave();
            continue;
        }
        // What the pause menu's Transport screen sends (MN/mnui.HIP).
        xBase* disp = Find("PAUSE STATE DISP");
        printf("tssm: test: frame %d: warp to world %d task %d (TSSM_TEST_REPLAY)%s\n", (int)frame,
               (int)sTestWarps[i].world, (int)sTestWarps[i].task,
               disp != NULL ? "" : ": no PAUSE STATE DISP");
        fflush(stdout);
        if (disp != NULL)
        {
            zEntEvent(disp, eEventWarpSetWorld, (F32)sTestWarps[i].world, 0.0f, 0.0f, 0.0f);
            zEntEvent(disp, eEventWarpSetTask, (F32)sTestWarps[i].task, 0.0f, 0.0f, 0.0f);
            zEntEvent(disp, eEventWarpGo, 0.0f, 0.0f, 0.0f, 0.0f);
        }
    }
    if (sTestLogEvery > 1 && frame % sTestLogEvery == 0)
    {
        char name[5];
        SceneName(globals.sceneCur->sceneID, name);
        char at[32];
        snprintf(at, sizeof(at), "frame %d %s", (int)frame, name);
        LogChain(at);
        printf("tssm: replay: %s: tokens %u manliness %u chests %u replay %d\n", at,
               (unsigned)globals.player.InvGoofyGoober, (unsigned)globals.player.InvManlinessPoints,
               (unsigned)globals.player.InvTreasureChestTotal, (int)sReplay.on);
        fflush(stdout);
    }
}
