// The challenge options' game side (iChallenges.h). Port-only; compiled with the
// game units.

#include "iChallenges.h"

#include "iChallengeConfig.h"
#include "iCoop.h"
#include "iSaveStore.h"
#include "iScreen.h"

#include "xEvent.h"
#include "xFont.h"
#include "xGroup.h"
#include "xMath.h"
#include "xMathInlines.h"
#include "xString.h"
#include "xCounter.h"
#include "zEntCruiseBubble.h"
#include "zEntPlayer.h"
#include "zGame.h"
#include "zGameState.h"
#include "zGlobals.h"
#include "zRaceTimer.h"
#include "zRingControl.h"
#include "zSaveLoad.h"
#include "zScene.h"
#include "zTaskBox.h"
#include "zTextBox.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern F32 gRealTimeElapsed;

namespace
{
    // --- the records file ------------------------------------------------------------

    iChallengeRecords sRecords;
    char sRecordsPath[600];
    bool sRecordsLoaded;
    U32 sRecordsDropped;

    // The slot in use, as the save screens left it; "" with none (a level booted
    // straight in), when the records stay in memory.
    void SlotRecordsPath(char* out, size_t size)
    {
        out[0] = '\0';
        if (currentCard >= 0 && currentGame >= 0)
        {
            iSaveStoreRecordsPath(currentCard, currentGame, out, size);
        }
    }

    // Read again for another slot, at each level load (iRingsLoad), and once the
    // save screens have removed a slot's records (a delete, restore or import).
    iChallengeRecords& Records()
    {
        char path[600];
        SlotRecordsPath(path, sizeof(path));
        const U32 dropped = iSaveStoreRecordsDropped();
        if (!sRecordsLoaded || dropped != sRecordsDropped || strcmp(path, sRecordsPath) != 0)
        {
            snprintf(sRecordsPath, sizeof(sRecordsPath), "%s", path);
            iChallengeRecordsRead(path[0] != '\0' ? path : NULL, sRecords);
            sRecordsLoaded = true;
            sRecordsDropped = dropped;
        }
        return sRecords;
    }

    void SaveRecords()
    {
        if (sRecordsPath[0] != '\0' && !iChallengeRecordsWrite(sRecordsPath, sRecords))
        {
            printf("tssm: challenges: could not write %s\n", sRecordsPath);
            fflush(stdout);
        }
    }

    void SceneName(char* out)
    {
        const U32 id = globals.sceneCur != NULL ? globals.sceneCur->sceneID : 0;
        out[0] = (char)(id >> 24);
        out[1] = (char)(id >> 16);
        out[2] = (char)(id >> 8);
        out[3] = (char)id;
        out[4] = '\0';
    }

    iChallengeRecord* SceneRecord(bool make)
    {
        char scene[5];
        SceneName(scene);
        return iChallengeRecordFor(Records(), scene, make);
    }

    // A guest may show its finish time, but only the owner of the progress can
    // change the slot's records or redeem a mark. Check before touching the
    // cache, including while waiting for shared settings or leaving a host level.
    iChallengeRecord* OwnSceneRecord(bool make)
    {
        if (iChallengeHostDecides() || iCoopNoAutoSave())
        {
            return NULL;
        }
        return SceneRecord(make);
    }

    xBase* Find(const char* name)
    {
        return globals.sceneCur != NULL ? zSceneFindObject(xStrHash(name)) : NULL;
    }

    // Mindy's five challenges, in the order she gives them.
    const char* const kMindyTasks[5] = { "MINDY_1_MAINCHAL_TASKBOX", "MINDY_2_TIMERACE_TASKBOX",
                                         "MINDY_3_RINGRACE_TASKBOX", "MINDY_4_MANTIME_TASKBOX",
                                         "MINDY_5_BESTTIME_TASKBOX" };

    // --- the ring challenge in progress ------------------------------------------------

    const S32 kLaps = 6;
    const S32 kMaxPassed = 32;

    // rings.checkpoints: the time the first ring after a checkpoint restart gets on top
    // of its own, per level type. The ring's time runs from the challenge's run event,
    // but the player starts from a standstill there (the ring's time is set for
    // arriving at speed from the ring before). Measured with tools/challenge_runs.py's
    // restart runs (rs_*, docs/CHALLENGES.md): the time from the run event to moving,
    // plus the time lost getting back up to speed, against passing the checkpoint at
    // speed. Patty Wagon: 0.7 s (BB01, TT02; it moves at once and nears its top speed
    // of 25 units/s with a time constant of 0.7 s), plus about half a second for a
    // player who presses accelerate at the "Go", rounded up to 2 s. Sliding: 2.4 to
    // 2.6 s (DE02, SC02, TR01; 1.5 s before the slide moves after the respawn, then
    // about 4 s to reach 13 to 14 units/s), rounded up to 4 s.
    const F32 kRestartBonusPattyWagon = 2.0f;
    const F32 kRestartBonusSliding = 4.0f;

    struct Checkpoint
    {
        bool valid;
        S32 ring;
        F32 clock; // for the log: the clock is not put back at a restart
        S32 lap; // Patty Wagon: the lap trigger, 0..5
        S16 counter; // Patty Wagon: the ring challenge's lap counter there
    };

    struct Session
    {
        zRingControl* rc;
        // From the start to the success, another of Mindy's challenges or the
        // next level (EndSession).
        bool active;
        bool restart; // this start puts the checkpoint back
        S32 startRing;
        // The challenge's time while the rings run. A checkpoint restart does not
        // put it back, so a best time is always the time really taken.
        F32 clock;
        bool clockRunning;
        bool counterPending;
        Checkpoint cp;

        // Sliding: CHECKPOINT_TRIG_GRP switched back on here; the ring challenge's
        // start script had switched it off, and the end switches it off again.
        bool slideOn;

        // The checkpoint the level had before the first ring checkpoint, put back
        // when the challenge ends (the next challenge restarts from it).
        bool origValid;
        xVec3 origPos;
        F32 origRot;
        U32 origCam;

        // Sliding: the checkpoint triggers passed in this run, kept off at a restart.
        U32 passed[kMaxPassed];
        S32 passedCount;

        // Patty Wagon: the lap triggers and which were on last frame.
        xBase* laps[kLaps];
        _xCounter* lapCounter;
        U32 lapsOn;
        xGroup* cpGroup;

        S32 bubbleRing;

        // The first ring after a checkpoint restart: its extra time, given once it
        // runs, and its own time, put back once it is passed or the run ends.
        bool bonusPending;
        S32 bonusRing;
        F32 bonusOrig;

        // The finish, shown for a while.
        F32 finishShow;
        F32 finishTime;
        bool newBest;
    };

    Session s;

    // A message above the screen's middle (clear of the talk box), for a while.
    char sMessage[96];
    F32 sMessageShow;

    void Say(const char* text)
    {
        snprintf(sMessage, sizeof(sMessage), "%s", text);
        sMessageShow = 6.0f;
    }

    bool PattyWagon(const zRingControl& rc)
    {
        return rc.player == ePattyWagon && s.lapCounter != NULL && s.laps[0] != NULL;
    }

    bool Sliding(const zRingControl& rc)
    {
        return rc.player == eSpongePatSlide && s.cpGroup != NULL;
    }

    bool CheckpointsOn(const zRingControl& rc)
    {
        return iChallengeRingCheckpoints() && (PattyWagon(rc) || Sliding(rc));
    }

    void FindLevelObjects()
    {
        char name[32];
        for (S32 i = 0; i < kLaps; i++)
        {
            snprintf(name, sizeof(name), "LAPCOUNTER_TRIG_%02d", (int)(i + 1));
            s.laps[i] = Find(name);
        }
        xBase* c = Find("MINDY_3_RINGRACE_COUNTER");
        s.lapCounter = c != NULL && c->baseType == eBaseTypeCounter ? (_xCounter*)c : NULL;
        xBase* g = Find("CHECKPOINT_TRIG_GRP");
        s.cpGroup = g != NULL && g->baseType == eBaseTypeGroup ? (xGroup*)g : NULL;
    }

    U32 LapsOn()
    {
        U32 on = 0;
        for (S32 i = 0; i < kLaps; i++)
        {
            if (s.laps[i] != NULL && xBaseIsEnabled(s.laps[i]))
            {
                on |= 1u << i;
            }
        }
        return on;
    }

    void KeepOriginalCheckpoint()
    {
        if (!s.origValid)
        {
            s.origValid = true;
            s.origPos = globals.player.checkpoint.pos;
            s.origRot = globals.player.checkpoint.rot;
            s.origCam = globals.player.checkpoint.initCamID;
        }
    }

    // Whether ring `ring` is still in front of a restart at pos facing yaw: a ring
    // behind it could not be reached, so such a checkpoint is not taken.
    bool RingAhead(const zRingControl& rc, S32 ring, const xVec3& pos, F32 yaw)
    {
        if (ring < 0 || ring >= (S32)rc.ringCount)
        {
            return false;
        }
        const xVec3& r = rc.ringList[ring]->matrix.pos;
        return (r.x - pos.x) * isin(yaw) + (r.z - pos.z) * icos(yaw) > 0.0f;
    }

    bool Passed(U32 id)
    {
        for (S32 i = 0; i < s.passedCount; i++)
        {
            if (s.passed[i] == id)
            {
                return true;
            }
        }
        return false;
    }

    bool InGroup(xGroup* g, const xBase* b)
    {
        const U32 n = xGroupGetCount(g);
        for (U32 i = 0; i < n; i++)
        {
            if (xGroupGetItemPtr(g, i) == b)
            {
                return true;
            }
        }
        return false;
    }

    // The colour a ring's model instances have when it is first shown, scaled by
    // shade (the rings drawn opaque, so a later ring is darker rather than see-through).
    void NormalColour(xModelInstance* m, F32 shade)
    {
        for (; m != NULL; m = m->Next)
        {
            m->RedMultiplier = zRing::normalColor.red * shade;
            m->GreenMultiplier = zRing::normalColor.green * shade;
            m->BlueMultiplier = zRing::normalColor.blue * shade;
            m->Alpha = zRing::normalColor.alpha;
        }
    }

    // The extra time of the first ring after a restart goes again.
    void EndBonus(zRingControl& rc)
    {
        s.bonusPending = false;
        if (s.bonusRing >= 0 && s.bonusRing < (S32)rc.ringCount && rc.ringList[s.bonusRing] != NULL)
        {
            rc.ringList[s.bonusRing]->timeOut = s.bonusOrig;
        }
        s.bonusRing = -1;
    }

    F32 RestartBonus(const zRingControl& rc)
    {
        return rc.player == ePattyWagon ? kRestartBonusPattyWagon : kRestartBonusSliding;
    }

    // The challenge over: won, or left for another of Mindy's challenges. What the
    // checkpoints changed goes back to what the level had: its own checkpoint (the
    // next challenge restarts where it always did) and, sliding, the checkpoint
    // triggers off again, as the ring challenge's start script left them.
    void EndSession(zRingControl& rc)
    {
        EndBonus(rc);
        s.clockRunning = false;
        if (s.origValid)
        {
            globals.player.checkpoint.pos = s.origPos;
            globals.player.checkpoint.rot = s.origRot;
            globals.player.checkpoint.initCamID = s.origCam;
        }
        if (s.slideOn && s.cpGroup != NULL)
        {
            const U32 n = xGroupGetCount(s.cpGroup);
            for (U32 i = 0; i < n; i++)
            {
                xBase* b = xGroupGetItemPtr(s.cpGroup, i);
                if (b != NULL)
                {
                    xBaseDisable(b);
                }
            }
        }
        s.active = false;
        s.restart = false;
        s.cp.valid = false;
        s.origValid = false;
        s.slideOn = false;
        s.passedCount = 0;
    }

    void Finish(zRingControl& rc)
    {
        EndBonus(rc);
        s.clockRunning = false;
        if (iChallengeNoTimeLimit())
        {
            s.finishTime = s.clock;
            s.finishShow = 8.0f;
            s.newBest = false;
            iChallengeRecord* rec = OwnSceneRecord(true);
            if (rec != NULL && (rec->ringBest <= 0.0f || s.clock < rec->ringBest))
            {
                s.newBest = rec->ringBest > 0.0f;
                rec->ringBest = s.clock;
                SaveRecords();
            }
            char t[32];
            iChallengeFormatTime(s.clock, t, sizeof(t));
            printf("tssm: challenges: ring challenge done in %s (%.2f s)%s\n", t, s.clock,
                   s.newBest ? ", a new best" : "");
        }
        EndSession(rc);
        fflush(stdout);
    }

    void TakeCheckpoint(zRingControl& rc, S32 lap)
    {
        s.cp.valid = true;
        s.cp.ring = rc.activeRing;
        s.cp.clock = s.clock;
        s.cp.lap = lap;
        s.cp.counter = s.lapCounter != NULL ? s.lapCounter->count : 0;
        printf("tssm: challenges: checkpoint: ring %d of %u, clock %.2f s%s\n",
               (int)rc.activeRing + 1, (unsigned)rc.ringCount, s.clock,
               lap >= 0 ? ", lap trigger" : "");
        fflush(stdout);
    }

    // Patty Wagon: the lap triggers as they would be after passing lap trigger
    // cp.lap, and the lap counter, whose counts move the course on (gates, the
    // TT02 propeller), counted down to where it was.
    void RestoreLaps()
    {
        for (S32 i = 0; i < kLaps; i++)
        {
            if (s.laps[i] != NULL)
            {
                xBaseDisable(s.laps[i]);
            }
        }
        xBase* next = s.laps[(s.cp.lap + 1) % kLaps];
        if (next != NULL)
        {
            xBaseEnable(next);
        }
        s.counterPending = true;
    }

    // Sliding: the checkpoints back on (the ring challenge's start switches them
    // off), less the ones already passed.
    void RestoreSlideCheckpoints()
    {
        s.slideOn = true;
        const U32 n = xGroupGetCount(s.cpGroup);
        for (U32 i = 0; i < n; i++)
        {
            xBase* b = xGroupGetItemPtr(s.cpGroup, i);
            if (b != NULL && !Passed(b->id))
            {
                xBaseEnable(b);
            }
        }
    }

    // --- drawing ------------------------------------------------------------------------

    // Text in a copy of one of the level's race timer boxes (backdrop, font,
    // colour), moved down by dy and widened by wide (0 to 1 of the 4:3 screen).
    void DrawLikeBox(const ztextbox& style, F32 dy, F32 wide, const char* text)
    {
        // Laid out as the game does (the height grows from the asset's to fit the
        // text), then moved and widened.
        ztextbox box = style;
        box.segments[0] = text;
        box.segments_size = 1;
        ztextbox_layout_pc(box);
        xtextbox& tb = box.tb;
        const F32 more = tb.font.clip.w * (wide - 1.0f);
        tb.bounds.y += dy;
        tb.bounds.w += more;
        tb.font.clip.y += dy;
        tb.font.clip.w += more;

        if (style.flag.show_backdrop)
        {
            box.render_backdrop();
        }
        tb.render(false);
    }

    // Plain text with a shadow, centred on x (0 to 1 of the 4:3 screen).
    void DrawText(const char* text, F32 x, F32 y, F32 size)
    {
        basic_rect<F32> clip;
        clip.x = -1.0f;
        clip.y = -1.0f;
        clip.w = 3.0f;
        clip.h = 3.0f;
        iColor_tag black = { 0, 0, 0, 255 };
        iColor_tag yellow = { 255, 230, 60, 255 };
        xfont font = xfont::create(0, size * 19.0f / 640.0f, size * 22.0f / 480.0f, 0.0f, black,
                                   clip, black, 0.0f, 0.0f);
        x -= 0.5f * font.bounds(text).w;
        font.render(text, x + 0.003f, y + 0.004f);
        font.color = yellow;
        font.render(text, x, y);
    }

    ztextbox* Box(const char* name)
    {
        xBase* b = Find(name);
        return b != NULL && b->baseType == eBaseTypeTextBox ? (ztextbox*)b : NULL;
    }

    zRaceTimer* Timer(const char* name)
    {
        xBase* b = Find(name);
        return b != NULL && b->baseType == eBaseTypeRaceTimer ? (zRaceTimer*)b : NULL;
    }

    void RenderRingClock()
    {
        // The level's own control (s.rc is left over from the last level until a
        // level with rings loads).
        const bool live = s.rc != NULL && s.rc == zRingControl::ringControlForScene;
        const bool running = live && s.rc->state != eRingControlIdle && s.active;
        if (!live)
        {
            s.finishShow = 0.0f;
        }
        if (!running && s.finishShow <= 0.0f)
        {
            return;
        }

        char clock[32];
        char best[48];
        iChallengeFormatTime(running ? s.clock : s.finishTime, clock, sizeof(clock));
        best[0] = '\0';
        if (!running && s.newBest)
        {
            snprintf(best, sizeof(best), "New best!");
        }
        else
        {
            const iChallengeRecord* rec = SceneRecord(false);
            if (rec != NULL && rec->ringBest > 0.0f)
            {
                char t[32];
                iChallengeFormatTime(rec->ringBest, t, sizeof(t));
                snprintf(best, sizeof(best), "Best %s", t);
            }
        }

        // The level's own timer boxes, where it has them (the Mindy levels).
        ztextbox* top = Box("RACE_VICTORYTIME_TEXTBOX");
        ztextbox* second = Box("RACE_YOURTIME_TEXTBOX");
        if (top != NULL && second != NULL && top->asset != NULL && second->asset != NULL)
        {
            DrawLikeBox(*top, 0.0f, 1.0f, clock);
            if (best[0] != '\0')
            {
                DrawLikeBox(*second, 0.0f, 1.9f, best);
            }
            return;
        }
        DrawText(clock, 0.17f, 0.15f, 1.2f);
        if (best[0] != '\0')
        {
            DrawText(best, 0.17f, 0.22f, 0.9f);
        }
    }

    // time.show_both: below the time challenge's two boxes, the other challenge's time.
    void RenderOtherTime()
    {
        ztextbox* victory = Box("RACE_VICTORYTIME_TEXTBOX");
        ztextbox* yours = Box("RACE_YOURTIME_TEXTBOX");
        if (victory == NULL || yours == NULL || !victory->flag.active ||
            victory->segments_size == 0 || victory->segments[0] == NULL)
        {
            return;
        }

        // Which challenge is on, by the text the level put in the box.
        const char* shown = victory->segments[0];
        zRaceTimer* other = NULL;
        const char* label = NULL;
        if (strstr(shown, "TIMERACE_TIMER") != NULL)
        {
            other = Timer("MANTIME_TIMER");
            label = "Macho";
        }
        else if (strstr(shown, "MANTIME_TIMER") != NULL)
        {
            other = Timer("TIMERACE_TIMER");
            label = "Regular";
        }
        if (other == NULL)
        {
            return;
        }

        char t[32];
        char text[64];
        iChallengeFormatTime(other->totalTime, t, sizeof(t));
        snprintf(text, sizeof(text), "%s %s", label, t);
        const F32 step = yours->asset->bounds.y - victory->asset->bounds.y;
        DrawLikeBox(*yours, step, 1.9f, text);
    }
} // namespace

// --- zRingControl ------------------------------------------------------------------------

U32 iRingsShowCount(U32 assetCount)
{
    // At 1 the asset's own count, whatever it is.
    const U32 want = (U32)iChallengeNextRings();
    if (want <= 1)
    {
        return assetCount;
    }
    // Five at most: zRingControl's five model instances, one per ring shown.
    const U32 n = assetCount > want ? assetCount : want;
    return n > 5 ? 5 : n;
}

void iRingsAfterShow(const zRingControl& rc)
{
    // At 1 the original's arrays and colours stay as they are, whatever the level's
    // own count (iRingsShowCount leaves it).
    if (iChallengeNextRings() <= 1 || rc.activeRing < 0 || rc.activeRing == s.bubbleRing)
    {
        return;
    }
    s.bubbleRing = rc.activeRing;

    // The bubble arrays hold the ring shown last; the active ring's warning and
    // its burst when passed need its own.
    rc.ringList[rc.activeRing]->CalculateBubbleOffsets();

    // The ring to pass in full, the ones after it darker, each a little more. The
    // active ring may have been shown, in another instance, before it came first.
    static const F32 kShade[5] = { 1.0f, 0.6f, 0.5f, 0.42f, 0.36f };
    for (U32 i = 0; i < rc.numNextRingsToShow && rc.activeRing + i < rc.ringCount; i++)
    {
        NormalColour(rc.modelInstances[i], kShade[i]);
    }
}

S32 iRingsStartRing(const zRingControl& rc)
{
    return s.rc == &rc && s.restart ? s.startRing : 0;
}

void iRingsEvent(zRingControl& rc, U32 event)
{
    switch (event)
    {
    case eEventRingChallengeStart:
        rc.numNextRingsToShow = iRingsShowCount(
            rc.ringControlAsset->numNextRingsToShow > 5 ? 5 : rc.ringControlAsset->numNextRingsToShow);
        s.bubbleRing = -1;
        s.finishShow = 0.0f;
        if (s.rc != &rc)
        {
            s.rc = &rc;
            FindLevelObjects();
        }
        if (s.rc == &rc)
        {
            EndBonus(rc);
        }
        s.restart = s.active && s.cp.valid && CheckpointsOn(rc);
        s.startRing = s.restart ? s.cp.ring : 0;
        s.bonusPending = s.restart;
        // A restart goes on with the time taken so far (the time before the failure
        // counts), so the clock never comes out shorter than the run really was.
        if (!s.restart)
        {
            s.clock = 0.0f;
        }
        s.clockRunning = false;
        s.counterPending = false;
        if (!s.active)
        {
            s.passedCount = 0;
            s.cp.valid = false;
            s.origValid = false;
            s.slideOn = false;
        }
        s.active = true;
        if (s.restart)
        {
            printf("tssm: challenges: restart at the checkpoint: ring %d, clock %.2f s "
                   "(%.2f s at the checkpoint)\n",
                   (int)s.startRing + 1, s.clock, s.cp.clock);
            fflush(stdout);
        }
        break;
    case eEventRingChallengeRun:
        if (s.rc != &rc || !s.active)
        {
            break;
        }
        s.clockRunning = true;
        if (CheckpointsOn(rc))
        {
            if (Sliding(rc))
            {
                RestoreSlideCheckpoints();
            }
            else if (s.restart)
            {
                RestoreLaps();
            }
        }
        s.lapsOn = LapsOn();
        break;
    case eEventRingChallengeSuccess:
        if (s.rc == &rc && s.active)
        {
            Finish(rc);
        }
        break;
    case eEventRingChallengeFailed:
        if (s.rc == &rc)
        {
            EndBonus(rc);
        }
        s.clockRunning = false;
        break;
    }
}

void iRingsRunUpdate(zRingControl& rc, F32 dt)
{
    if (s.rc != &rc || !s.active)
    {
        return;
    }

    // The challenge's time, shown with rings.no_time_limit; a checkpoint restart goes on with it.
    if (s.clockRunning)
    {
        s.clock += dt;
    }

    // rings.checkpoints: the first ring after a restart, with its extra time; back to
    // its own once passed.
    if (s.bonusRing >= 0 && s.bonusRing != rc.activeRing)
    {
        EndBonus(rc);
    }
    if (s.bonusPending && rc.activeRing == s.startRing)
    {
        zRing& ring = *rc.ringList[rc.activeRing];
        s.bonusPending = false;
        s.bonusRing = rc.activeRing;
        s.bonusOrig = ring.timeOut;
        ring.timeOut += RestartBonus(rc);
        printf("tssm: challenges: ring %d gets %.1f s more after the restart (%.1f s)\n",
               (int)rc.activeRing + 1, RestartBonus(rc), ring.timeOut);
        fflush(stdout);
    }

    if (iChallengeNoTimeLimit())
    {
        if (rc.player == eCruiseBubble)
        {
            cruise_bubble::reset_life();
        }
        // Turned on while the ring was already red.
        if (rc.ringList[rc.activeRing]->state == eRingWarning)
        {
            rc.ringList[rc.activeRing]->state = eRingRun;
            NormalColour(rc.modelInstances[0], 1.0f);
        }
    }

    if (!CheckpointsOn(rc) || !PattyWagon(rc))
    {
        return;
    }

    // The lap counter is switched on by the start script beside the run.
    if (s.counterPending && xBaseIsEnabled(s.lapCounter))
    {
        s.counterPending = false;
        while (s.lapCounter->count > s.cp.counter && s.lapCounter->state != 1)
        {
            zEntEvent(s.lapCounter, eEventDecrement);
        }
    }

    // A lap trigger switches itself off as the car goes through.
    const U32 on = LapsOn();
    const U32 passed = s.lapsOn & ~on;
    s.lapsOn = on;
    for (S32 i = 0; i < kLaps; i++)
    {
        if (!(passed & (1u << i)))
        {
            continue;
        }
        const xMat4x3& m = *(xMat4x3*)xglobals->___player_ent_dont_use_directly->model->Mat;
        const F32 yaw = xatan2(m.at.x, m.at.z);
        if (!RingAhead(rc, rc.activeRing, m.pos, yaw))
        {
            continue;
        }
        KeepOriginalCheckpoint();
        zSceneStoreCheckPoint(m.pos, yaw, 0);
        TakeCheckpoint(rc, i);
    }
}

namespace
{
    // Level loads (iRingsLoad), and the last one the done-task check below saw.
    U32 sLoads;
    U32 sLoadChecked;

    // time.both_tokens: Macho Time's mark is kept until its task is seen done when a
    // level is entered, that is once the game's progress has the token. Cleared any
    // earlier (when Mindy hands it over, or when the box completes, seconds before
    // the token's pickup and the autosave), a quit in between would lose it.
    void ClearDoneMacho()
    {
        xBase* b4 = Find("MINDY_4_MANTIME_TASKBOX");
        if (b4 == NULL || b4->baseType != eBaseTypeTaskBox ||
            ((ztaskbox*)b4)->state != ztaskbox::STATE_INVALID)
        {
            return;
        }
        iChallengeRecord* rec = OwnSceneRecord(false);
        if (rec != NULL && rec->machoHeld)
        {
            rec->machoHeld = false;
            SaveRecords();
            printf("tssm: challenges: Macho Time is done; its mark goes\n");
            fflush(stdout);
        }
    }

    // Another of Mindy's challenges begins while a ring challenge is unfinished: that
    // one is over. Her talk never comes while the rings run in the game's own flow
    // (her ring challenge starts after it; a restart is the death's script), so a
    // talk ends it whatever the controller is doing (a challenge replayed from the
    // menu); a race timer's run only while the rings are not running (a level's
    // ring challenge could run a timer of its own).
    void LeaveRings(bool anyState)
    {
        zRingControl* rc = s.rc;
        if (!s.active || rc == NULL || rc != zRingControl::ringControlForScene ||
            (!anyState && rc->state != eRingControlIdle))
        {
            return;
        }
        printf("tssm: challenges: the ring challenge is left (another challenge begins)\n");
        fflush(stdout);
        EndSession(*rc);
    }
} // namespace

void iRingsLoad()
{
    memset(&s, 0, sizeof(s));
    s.bubbleRing = -1;
    s.bonusRing = -1;
    sLoads++;
    // The slot's records are read from the file again.
    if (sRecordsPath[0] != '\0')
    {
        sRecordsLoaded = false;
    }
}

bool iRingsNoTimeLimit()
{
    return iChallengeNoTimeLimit();
}

bool iRingsSkipStoreCheckPoint(const xBase* from, const xVec3& pos, F32 yaw)
{
    zRingControl* rc = s.rc;
    if (rc == NULL || rc != zRingControl::ringControlForScene || !s.active ||
        !iChallengeRingCheckpoints() || !Sliding(*rc))
    {
        return false;
    }

    if (from != NULL && InGroup(s.cpGroup, from))
    {
        // A checkpoint trigger: only the running rings' own are this code's (the
        // start script switches the group off; RestoreSlideCheckpoints on).
        if (rc->state != eRingControlRun)
        {
            return false;
        }
        if (RingAhead(*rc, rc->activeRing, pos, yaw))
        {
            KeepOriginalCheckpoint();
            if (s.passedCount < kMaxPassed)
            {
                s.passed[s.passedCount++] = from->id;
            }
            TakeCheckpoint(*rc, -1);
            return false;
        }
        // One that would leave the ring to pass behind: the last checkpoint stays.
        return true;
    }

    // The restart's own store: the ring challenge's start script, rerun by the
    // death, puts the checkpoint back where it was before the first ring
    // checkpoint (START_POINTER). Any other store goes ahead.
    return s.cp.valid && s.origValid &&
           xVec3Dist2(&pos, &s.origPos) < 0.01f * 0.01f;
}

// --- time challenges ---------------------------------------------------------------------

void iTimeRaceTimerRun(const zRaceTimer& timer)
{
    (void)timer;
    LeaveRings(false);
}

void iTimeRaceTimerStop(const zRaceTimer& timer)
{
    // A mark left from another game in the slot is checked with the option off too.
    if (timer.state == eRaceTimerIdle || timer.id != xStrHash("TIMERACE_TIMER"))
    {
        return;
    }
    const zRaceTimer* macho = Timer("MANTIME_TIMER");
    xBase* b2 = Find("MINDY_2_TIMERACE_TASKBOX");
    xBase* b4 = Find("MINDY_4_MANTIME_TASKBOX");
    if (macho == NULL || b2 == NULL || b4 == NULL || b2->baseType != eBaseTypeTaskBox ||
        b4->baseType != eBaseTypeTaskBox)
    {
        return;
    }
    const ztaskbox& task2 = *(ztaskbox*)b2;
    const ztaskbox& task4 = *(ztaskbox*)b4;
    const F32 t = timer.elapsedTime;

    // Only a won Time Challenge counts, and only while Macho Time is not done.
    if (t <= 0.0f || t >= timer.victoryTime || task4.state == ztaskbox::STATE_INVALID)
    {
        return;
    }

    const bool under = t < macho->victoryTime;
    if (under && iChallengeBothTokens())
    {
        iChallengeRecord* rec = OwnSceneRecord(true);
        if (rec != NULL)
        {
            printf("tssm: challenges: Time Challenge won in %.2f s, Macho Time's time %.0f s: "
                   "Macho Time won too\n",
                   t, macho->victoryTime);
            fflush(stdout);
            rec->machoHeld = true;
            SaveRecords();
            Say("Macho Time beaten too! Its token comes after the Ring Challenge.");
        }
        return;
    }
    if (iChallengeBothTokens())
    {
        printf("tssm: challenges: Time Challenge won in %.2f s, Macho Time's time %.0f s: "
               "not under it\n",
               t, macho->victoryTime);
        fflush(stdout);
    }

    // A first win of the Time Challenge that does not win Macho Time (or with the
    // option off): a mark left from an earlier game in this slot goes.
    iChallengeRecord* rec = OwnSceneRecord(false);
    if (rec != NULL && rec->machoHeld && task2.state != ztaskbox::STATE_INVALID)
    {
        rec->machoHeld = false;
        SaveRecords();
        printf("tssm: challenges: a first Time Challenge win clears an old Macho Time mark\n");
        fflush(stdout);
    }
}

void iChallengesTaskTalk(ztaskbox& box)
{
    // One of Mindy's talks: a ring challenge left unfinished is over.
    for (S32 i = 0; i < 5; i++)
    {
        if (box.id == xStrHash(kMindyTasks[i]))
        {
            LeaveRings(true);
            break;
        }
    }

    // A co-op joiner hands out nothing: the host's game gives the token.
    if (!iChallengeBothTokens() || box.id != xStrHash("MINDY_4_MANTIME_TASKBOX") ||
        (box.state != ztaskbox::STATE_BEGIN && box.state != ztaskbox::STATE_DESCRIPTION &&
         box.state != ztaskbox::STATE_REMINDER))
    {
        return;
    }
    const iChallengeRecord* rec = OwnSceneRecord(false);
    if (rec == NULL || !rec->machoHeld)
    {
        return;
    }

    // Mindy's "You did it!": the box's own success talk, whose signal runs the
    // task's end script (the token, the counters, the autosave). The mark stays
    // until the task is seen done at a level's start (ClearDoneMacho), so a quit
    // before the autosave gives the token again next time.
    box.succeed();
    printf("tssm: challenges: Macho Time's token, won in the Time Challenge\n");
    fflush(stdout);
}

// --- drawing -----------------------------------------------------------------------------

void iChallengesRender()
{
    if (globals.sceneCur == NULL || zGameModeGet() != eGameMode_Game)
    {
        return;
    }
    const F32 dt = gRealTimeElapsed > 0.0f && gRealTimeElapsed < 1.0f ? gRealTimeElapsed : 0.0f;

    // Once a level is in play, its task boxes hold the game's progress.
    if (sLoadChecked != sLoads)
    {
        sLoadChecked = sLoads;
        ClearDoneMacho();
    }

    if (iChallengeNoTimeLimit())
    {
        RenderRingClock();
    }
    if (s.finishShow > 0.0f)
    {
        s.finishShow -= dt;
    }
    if (iChallengeShowBoth())
    {
        RenderOtherTime();
    }
    if (sMessageShow > 0.0f)
    {
        DrawText(sMessage, 0.5f, 0.3f, 0.9f);
        sMessageShow -= dt;
    }
}

// --- unattended runs ---------------------------------------------------------------------

namespace
{
    struct TestEvent
    {
        S32 frame;
        char what[48];
    };

    const S32 kMaxTests = 160;
    TestEvent sTests[kMaxTests];
    S32 sTestCount;
    bool sTestParsed;
    S32 sLogEvery;

    // A ring passed: the player put in front of it, then behind it the next frame.
    S32 sPassFrame = -1;
    xVec3 sPassTo;
    F32 sPassYaw;

    void PutPlayer(const xVec3& pos, F32 yaw)
    {
        zPlayer* player = xglobals->___player_ent_dont_use_directly;
        if (player == NULL || player->frame == NULL || player->model == NULL)
        {
            return;
        }
        xEntFrame* f = player->frame;
        f->mat.pos = pos;
        f->rot.angle = yaw;
        f->rot.axis = xVec3::m_UnitAxisY;
        xMat3x3Euler(&f->mat, yaw, 0.0f, 0.0f);
        *(xMat4x3*)player->model->Mat = f->mat;
        f->oldmat = f->mat;
        player->SetCamera();
    }

    void TestDo(S32 frame, const char* what)
    {
        printf("tssm: test: frame %d: challenge %s\n", (int)frame, what);
        zRingControl* rc = zRingControl::ringControlForScene;
        if (strncmp(what, "task:", 5) == 0)
        {
            // Mindy's tasks before n done, then her talk for task n, as a save that
            // has them done would start it.
            const S32 n = atoi(what + 5);
            ztaskbox* first = (ztaskbox*)Find(kMindyTasks[0]);
            if (first == NULL || n < 1 || n > 5)
            {
                printf("tssm: test: no Mindy tasks here\n");
                return;
            }
            first->stop_talk();
            for (S32 i = 0; i < n - 1; i++)
            {
                ztaskbox* b = (ztaskbox*)Find(kMindyTasks[i]);
                if (b != NULL && b->state != ztaskbox::STATE_INVALID)
                {
                    b->set_state(ztaskbox::STATE_INVALID);
                }
            }
            first->start_talk(NULL);
        }
        else if (strcmp(what, "ring") == 0)
        {
            if (rc == NULL || rc->activeRing < 0 || rc->activeRing >= (S32)rc->ringCount)
            {
                printf("tssm: test: no ring to pass\n");
                return;
            }
            const xMat4x3& m = rc->ringList[rc->activeRing]->matrix;
            xVec3 at = m.at;
            const F32 len = xsqrt(at.x * at.x + at.y * at.y + at.z * at.z);
            if (len > 0.0f)
            {
                at.x /= len;
                at.y /= len;
                at.z /= len;
            }
            sPassYaw = xatan2(at.x, at.z);
            xVec3 from = m.pos;
            from.x -= 1.5f * at.x;
            from.y -= 1.5f * at.y;
            from.z -= 1.5f * at.z;
            sPassTo = m.pos;
            sPassTo.x += 1.5f * at.x;
            sPassTo.y += 1.5f * at.y;
            sPassTo.z += 1.5f * at.z;
            printf("tssm: test: ring %d at (%.1f, %.1f, %.1f), facing %.0f degrees\n",
                   (int)rc->activeRing + 1, m.pos.x, m.pos.y, m.pos.z,
                   sPassYaw * (180.0f / PI));
            PutPlayer(from, sPassYaw);
            sPassFrame = frame + 1;
        }
        else if (strncmp(what, "after:", 6) == 0)
        {
            // The ring right after a scene object (a checkpoint) becomes the one to pass,
            // the rings before it passed: the nearest ring, or the next one when the
            // object lies between the two.
            xEnt* e = (xEnt*)Find(what + 6);
            if (rc == NULL || rc->state != eRingControlRun || rc->activeRing < 0 || e == NULL ||
                e->asset == NULL)
            {
                printf("tssm: test: no running ring challenge or no %s here\n", what + 6);
                return;
            }
            const xVec3& at = e->asset->pos;
            S32 k = -1;
            F32 best = 0.0f;
            for (S32 i = rc->activeRing; i < (S32)rc->ringCount; i++)
            {
                const F32 d = xVec3Dist2(&rc->ringList[i]->matrix.pos, &at);
                if (k < 0 || d < best)
                {
                    k = i;
                    best = d;
                }
            }
            if (k + 1 < (S32)rc->ringCount &&
                xVec3Dist2(&rc->ringList[k + 1]->matrix.pos, &at) <
                    xVec3Dist2(&rc->ringList[k + 1]->matrix.pos, &rc->ringList[k]->matrix.pos))
            {
                k++;
            }
            while (rc->activeRing < k)
            {
                rc->ringList[rc->activeRing]->Hide();
                rc->activeRing++;
            }
            rc->ShowNextRings();
            printf("tssm: test: ring %d of %u to pass, after %s\n", (int)k + 1,
                   (unsigned)rc->ringCount, what + 6);
        }
        else if (strcmp(what, "fail") == 0)
        {
            // The ring challenge failed, as a ring running out sends it.
            if (rc != NULL && rc->state == eRingControlRun)
            {
                zEntEvent((xBase*)rc, eEventRingChallengeFailed);
            }
        }
        else if (strncmp(what, "slot:", 5) == 0)
        {
            // The save slot in use, as the load screen leaves it after loading one.
            int target = -1;
            int game = -1;
            if (sscanf(what + 5, "%d:%d", &target, &game) == 2)
            {
                currentCard = target;
                currentGame = game;
                char path[600];
                SlotRecordsPath(path, sizeof(path));
                printf("tssm: test: slot %d:%d in use, records %s\n", target, game, path);
            }
        }
        else if (strcmp(what, "spongebob") == 0)
        {
            // The swap stations' event: SpongeBob, who fires the Sonic Wave.
            F32 who[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
            zEntEvent(xglobals->___player_ent_dont_use_directly, eEventPlrSwitchCharacter, who);
        }
        else if (strncmp(what, "goto:", 5) == 0)
        {
            xBase* b = Find(what + 5);
            xEnt* e = (xEnt*)b;
            if (b == NULL || e->asset == NULL)
            {
                printf("tssm: test: no %s here\n", what + 5);
                return;
            }
            // Facing the ring to pass, as a player going through would, or on as before.
            const xMat4x3& m = *(xMat4x3*)xglobals->___player_ent_dont_use_directly->model->Mat;
            F32 yaw = xatan2(m.at.x, m.at.z);
            if (rc != NULL && rc->activeRing >= 0 && rc->activeRing < (S32)rc->ringCount)
            {
                const xVec3& r = rc->ringList[rc->activeRing]->matrix.pos;
                yaw = xatan2(r.x - e->asset->pos.x, r.z - e->asset->pos.z);
            }
            PutPlayer(e->asset->pos, yaw);
        }
        fflush(stdout);
    }

    void TestLog(S32 frame)
    {
        zRingControl* rc = zRingControl::ringControlForScene;
        const xVec3& p = ((xMat4x3*)xglobals->___player_ent_dont_use_directly->model->Mat)->pos;
        char tasks[8];
        for (S32 i = 0; i < 5; i++)
        {
            ztaskbox* b = (ztaskbox*)Find(kMindyTasks[i]);
            tasks[i] = b == NULL ? '-' :
                       b->state == ztaskbox::STATE_INVALID ? 'x' :
                                                              (char)('0' + (int)b->state);
        }
        tasks[5] = '\0';
        zRaceTimer* tr = Timer("TIMERACE_TIMER");
        zRaceTimer* mt = Timer("MANTIME_TIMER");
        const iChallengeRecord* rec = SceneRecord(false);
        // How fast the player goes along the ground, from the last log line's place.
        static xVec3 sLastPos;
        static S32 sLastFrame = -1;
        F32 speed = 0.0f;
        if (sLastFrame >= 0 && frame > sLastFrame)
        {
            const F32 dx = p.x - sLastPos.x;
            const F32 dz = p.z - sLastPos.z;
            speed = xsqrt(dx * dx + dz * dz) * 60.0f / (F32)(frame - sLastFrame);
        }
        sLastPos = p;
        sLastFrame = frame;
        const zRing* ring = rc != NULL && rc->activeRing >= 0 && rc->activeRing < (S32)rc->ringCount ?
                                rc->ringList[rc->activeRing] :
                                NULL;
        // Sliding: how many of the checkpoint triggers are on (-1: no such group).
        S32 cpOn = -1;
        xBase* g = Find("CHECKPOINT_TRIG_GRP");
        if (g != NULL && g->baseType == eBaseTypeGroup)
        {
            cpOn = 0;
            const U32 n = xGroupGetCount((xGroup*)g);
            for (U32 i = 0; i < n; i++)
            {
                xBase* b = xGroupGetItemPtr((xGroup*)g, i);
                cpOn += b != NULL && xBaseIsEnabled(b) ? 1 : 0;
            }
        }
        printf("tssm: test: frame %d: rings %d active %d of %u shown %u ring %s clock %.2f%s "
               "cp %d/%.2f player (%.1f, %.1f, %.1f) checkpoint (%.1f, %.1f, %.1f) laps %02X "
               "counter %d tasks %s timers %.2f/%d %.2f/%d best %.2f held %d tokens %u cruise %d char %d "
               "speed %.2f ringtime %.2f/%.2f wave %.2f cptrigs %d\n",
               (int)frame, rc != NULL ? (int)rc->state : -1, rc != NULL ? (int)rc->activeRing : -1,
               rc != NULL ? (unsigned)rc->ringCount : 0,
               rc != NULL ? (unsigned)rc->numNextRingsToShow : 0,
               rc != NULL && rc->activeRing >= 0 ?
                   (rc->ringList[rc->activeRing]->state == eRingWarning ? "warning" :
                    rc->ringList[rc->activeRing]->state == eRingRun     ? "run" :
                                                                          "idle") :
                   "-",
               s.clock, s.clockRunning ? " running" : "", s.cp.valid ? (int)s.cp.ring + 1 : 0,
               s.cp.clock, p.x, p.y, p.z, globals.player.checkpoint.pos.x,
               globals.player.checkpoint.pos.y, globals.player.checkpoint.pos.z,
               (unsigned)LapsOn(), s.lapCounter != NULL ? (int)s.lapCounter->count : -1, tasks,
               tr != NULL ? tr->elapsedTime : -1.0f, tr != NULL ? (int)tr->state : -1,
               mt != NULL ? mt->elapsedTime : -1.0f, mt != NULL ? (int)mt->state : -1,
               rec != NULL ? rec->ringBest : 0.0f, rec != NULL && rec->machoHeld ? 1 : 0,
               (unsigned)globals.player.InvGoofyGoober, (int)cruise_bubble::active(),
               (int)gCurrentPlayer, speed, ring != NULL ? ring->elapsedTime : 0.0f,
               ring != NULL ? ring->timeOut : 0.0f, cruise_bubble::flying(), (int)cpOn);
        fflush(stdout);
    }
} // namespace

void iChallengesTestFrame(S32 frame)
{
    if (!sTestParsed)
    {
        sTestParsed = true;
        const char* log = getenv("TSSM_TEST_CHALLENGELOG");
        sLogEvery = log != NULL ? atoi(log) : 0;
        const char* list = getenv("TSSM_TEST_CHALLENGE");
        if (list != NULL)
        {
            char buf[4096];
            snprintf(buf, sizeof(buf), "%s", list);
            for (char* tok = strtok(buf, ","); tok != NULL && sTestCount < kMaxTests;
                 tok = strtok(NULL, ","))
            {
                TestEvent& e = sTests[sTestCount];
                if (sscanf(tok, "%d:%47s", &e.frame, e.what) == 2 && e.frame > 1)
                {
                    sTestCount++;
                }
                else
                {
                    printf("tssm: test: TSSM_TEST_CHALLENGE: '%s' is not frame:what; ignored\n",
                           tok);
                }
            }
        }
    }

    if (globals.sceneCur == NULL || xglobals->___player_ent_dont_use_directly == NULL)
    {
        return;
    }
    if (frame == sPassFrame)
    {
        PutPlayer(sPassTo, sPassYaw);
        sPassFrame = -1;
    }
    for (S32 i = 0; i < sTestCount; i++)
    {
        if (sTests[i].frame == frame)
        {
            TestDo(frame, sTests[i].what);
        }
    }
    if (sLogEvery > 0 && frame % sLogEvery == 0)
    {
        TestLog(frame);
    }
}
