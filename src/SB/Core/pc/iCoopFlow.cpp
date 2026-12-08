// PC-only: co-op's playing through together (docs/MULTIPLAYER.md 7.1-7.3 and
// 7.6). Compiled with the game units.
//
//   - Level changes. The host leads: when its game leaves a level through a
//     portal, the guest is told at once (EV_LEVEL) and its game goes there too
//     (iCoopWorld.cpp's following, without M2's wait). Both games then load the
//     level, and each waits for the other between the load and the level's
//     start (EV_READY, EV_GO; at most 10 s), so its opening fly-through starts
//     on both at the same moment. A portal the guest walks into while the host
//     is in its level does nothing (the host decides when both leave).
//   - Cutscenes and fly-throughs. When one starts or ends on the host, the
//     guest is told (EV_SHOW: which one of the level's own, by its place in
//     the level) and its game starts or ends its own copy of it, with the
//     game's own events. While the host watches one, only the host can skip
//     it; the guest's skip button does nothing.
//   - Saving. The host's save is the only one written while a guest is in the
//     session (iCoopNoAutoSave, and a guest's save by hand is refused).
//   - Protocol 9 (docs/MULTIPLAYER.md 15.2): at its level-start barrier the
//     guest's game loads a level the host is in, or goes to, from the host's
//     save block (iCoopState.cpp), before it tells the host it has loaded.
//
// Network values: the scene of EV_LEVEL (A-Z 0-9 by the parser, and a level
// of the game's own world table before anything goes there), and EV_SHOW's
// index, checked against this level's own table of cutscenes and fly-throughs
// whose hash must match the host's.

#include "iCoop.h"
#include "iCoopInternal.h"
#include "iCoopLocal.h"
#include "iCoopTalkAnswers.h"
#include "iCoopWorldInternal.h"
#include "iWindow.h"

#include "xBase.h"
#include "xEvent.h"
#include "xGroup.h"
#include "xScreenFade.h"
#include "xString.h"
#include "zBase.h"
#include "zCamera.h"
#include "zCameraFly.h"
#include "zCutsceneMgr.h"
#include "zDispatcher.h"
#include "zFMV.h"
#include "zEntPlayer.h"
#include "zGame.h"
#include "zGameState.h"
#include "zGlobals.h"
#include "zMusic.h"
#include "zPortal.h"
#include "zScene.h"
#include "zScript.h"
#include "xTextAsset.h"
#include "xpkrsvc.h"
#include "xstransvc.h"
#include "zTalkBox.h"
#include "zTaskBox.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <chrono>
#include <thread>
#include <vector>

// zCamera.cpp (PLATFORM_PC): ends the running fly-through as the game's own
// skip does, so it stops the game's own way.
void zCameraFlyFinishPC();

using namespace iNet;

namespace
{
    const U64 kNsPerMs = 1000000ull;
    const U64 kWaitMax = 10000 * kNsPerMs;      // a level's start waits at most this long for the other game
    const U64 kLeadFresh = 60000 * kNsPerMs;    // an EV_LEVEL is acted on this long
    const U64 kRefuseNoticeEvery = 5000 * kNsPerMs;
    // The host's own state has said this long, fresh, that it is in no show
    // while its show still plays here: it ended there without its end.
    const U64 kHostOutOfShow = 1000 * kNsPerMs;
    const U64 kStateFresh = 500 * kNsPerMs;
    const S32 kShowsPerSecond = 20;             // EV_SHOW taken at most this often (more are logged and dropped)
    const S32 kLevelsPerSecond = 4;             // EV_LEVEL likewise

    void SceneText(U32 id, char out[5])
    {
        for (int i = 0; i < 4; i++)
        {
            char c = (char)(id >> (24 - 8 * i));
            out[i] = ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) ? c : '?';
        }
        out[4] = '\0';
    }

    bool Guest()
    {
        return iCoopLocalSlot() == 1;
    }

    // --- the level's shows: its cutscene managers and camera fly-throughs ---------------

    zScene* sShowScene;
    U32 sShowSceneId;
    std::vector<xBase*> sShows;
    U32 sShowHash;
    // Protocol 16 (21.3): the level's talk boxes, in its own entity order.
    std::vector<xBase*> sTalks;
    U32 sTalkHash;

    void TalksSceneChanged();

    void BuildShows()
    {
        zScene* sc = globals.sceneCur;
        if (sc == sShowScene && sc != NULL && sc->sceneID == sShowSceneId)
        {
            return;
        }
        // Protocol 20 (29): the talks held by place belong to the level that went.
        TalksSceneChanged();
        sShowScene = sc;
        sShowSceneId = sc != NULL ? sc->sceneID : 0;
        sShows.clear();
        sTalks.clear();
        U32 h = 2166136261u;
        U32 th = 2166136261u;
        if (sc != NULL)
        {
            for (U16 i = 0; i < sc->num_base; i++)
            {
                xBase* b = sc->base[i];
                if (b != NULL && b->baseType == eBaseTypeTalkBox && sTalks.size() < kMaxTalks)
                {
                    sTalks.push_back(b);
                    for (int j = 0; j < 4; j++)
                    {
                        th ^= (b->id >> (8 * j)) & 0xFF;
                        th *= 16777619u;
                    }
                }
                if (sShows.size() >= kMaxShows)
                {
                    continue;
                }
                if (b != NULL && (b->baseType == eBaseTypeCutsceneMgr || b->baseType == eBaseTypeCameraFly))
                {
                    sShows.push_back(b);
                    U32 v[2] = { (U32)b->baseType, b->id };
                    for (int k = 0; k < 2; k++)
                    {
                        for (int j = 0; j < 4; j++)
                        {
                            h ^= (v[k] >> (8 * j)) & 0xFF;
                            h *= 16777619u;
                        }
                    }
                }
            }
        }
        sShowHash = h;
        sTalkHash = th;
    }

    S32 TalkIndex(const xBase* b)
    {
        BuildShows();
        for (size_t i = 0; i < sTalks.size(); i++)
        {
            if (sTalks[i] == b)
            {
                return (S32)i;
            }
        }
        return -1;
    }

    S32 ShowIndex(const xBase* b)
    {
        BuildShows();
        for (size_t i = 0; i < sShows.size(); i++)
        {
            if (sShows[i] == b)
            {
                return (S32)i;
            }
        }
        return -1;
    }

    xBase* FlyRunning()
    {
        if (!zCameraIsFlyCamRunning())
        {
            return NULL;
        }
        BuildShows();
        for (size_t i = 0; i < sShows.size(); i++)
        {
            xBase* b = sShows[i];
            if (b->baseType == eBaseTypeCameraFly && ((zCameraFly*)b)->casset->flyID == zcam_flyasset_current)
            {
                return b;
            }
        }
        return NULL;
    }

    // --- state ------------------------------------------------------------------------------

    // Host: the level it went to while the guest was in its level, and when.
    U32 sLeftTo;
    U64 sLeftAt;
    bool sLeftWithGuest;
    // Guest: the host's newest EV_LEVEL, and the load following it.
    U32 sHostLeftTo;
    U64 sHostLeftAt;
    // Guest: an EV_LEVEL that named the level this game was in when it came
    // (the host loads it again: a new visit of the same level), until this
    // game loads it again too.
    U32 sHostAgain;
    U64 sHostAgainAt;
    U32 sFollowLoad;
    // Guest: a load this game started to go where the host is (following it,
    // or loading its own level again to match it).
    U32 sArriveLoad;
    // Guest: the show the host started here, or found already playing here
    // when it said it started it (only the host skips it). Cleared when the
    // host says it ended, when it ends here (iCoopShowCutsceneEnd,
    // iCoopShowFlyStop) and at the first frame it no longer plays here, so a
    // later replay of the same show by this game's own trigger is this
    // player's.
    xBase* sHostShow;
    // Guest: the show this game started by itself (its own trigger, or the
    // level's opening), and when: the host's word on it may still be coming.
    xBase* sLocalShow;
    U64 sLocalShowAt;
    // The newest partner state (game thread), for the hooks.
    PlayerState sPartner;
    bool sHavePartner;
    U64 sPartnerAt;
    U64 sRefuseNoticeAt;
    U64 sSkipRefusedAt;
    // Host: the level both just started together (the barrier), and when:
    // its opening shows go to the guest although its state still says the
    // last level.
    U32 sTogetherScene;
    U64 sTogetherAt;
    // Guest: a show ended here because the host left the level (logged once
    // per EV_LEVEL).
    bool sEndedForLead;
    bool sEndedForLeadLogged;
    // Guest: since when the host's fresh state has said it is in no show
    // while its show plays here (0: not so).
    U64 sHostOutSince;
    // Rate limits on the host's events.
    U64 sRateAt;
    S32 sShowsThisSecond;
    S32 sLevelsThisSecond;
    S32 sTalksThisSecond;
    S32 sDroppedLogged;

    // --- protocol 16: talks (21.3) -----------------------------------------------------------
    const S32 kTalksPerSecond = 120;          // EV_TALK taken at most this often (a quit runs through pages)
    const U64 kOwnTalkWait = 1500 * kNsPerMs; // a talk of the guest's own waits this long for the host's word
    // Host: the talk it told the guest of, and its steps so far.
    xBase* sToldTalk;
    U32 sToldSteps;
    // Host: talk events that did not fit in the queue to the guest yet, in
    // order; sent again each frame. The guest holds its copy of the talk
    // until it sees the host's later steps and its stop, so none is dropped.
    const size_t kMaxTalkBacklog = 256;
    std::vector<GameEvent> sTalkBacklog;
    bool sTalkBacklogLogged;
    // Guest: the host's newest talk (its place in the talk table, -1 none),
    // its steps so far with their answers, and whether it stopped there.
    S32 sHostTalk = -1;
    U32 sHostSteps;
    U8 sHostAnswers[kTalkAnswerRing];
    bool sHostTalkStopped;
    U64 sHostTalkAt;
    // Guest: the talk box here that follows the host's (the same one), and
    // the steps it took; a talk of its own that started a moment ago.
    xBase* sFollowTalk;
    U32 sFollowSteps;
    xBase* sOwnTalk;
    U64 sOwnTalkAt;

    // --- protocol 20: which talks the guest sees (29) --------------------------------------
    const U64 kShowWait = 500 * kNsPerMs;     // the host's talk waits this long for the guest's own copy
    const U64 kHostNoTalk = 1500 * kNsPerMs;  // the host's state has said this long that it runs none
    const U64 kCatchUpMax = 3000 * kNsPerMs;  // a copy that has not taken the host's steps this long after its stop
    // Host: its talk that does something, running now (NULL: none), and its
    // steps so far; whether the partner was in this level last frame.
    xBase* sSyncedTalk;
    U32 sSyncedText;
    U32 sSyncedSteps;
    // Host: sSyncedTalk's steps that carried an answer (TALKF_*), in order:
    // told again with its start, a guest that starts its copy over (it joined
    // or came back) still gets every answer.
    struct AnsweredStep
    {
        U32 step;
        U8 flags;
    };
    std::vector<AnsweredStep> sSyncedAnswers;
    bool sPartnerWasHere;
    // Host: sSyncedTalk's start went to the guest in this session. Its steps
    // and its stop then always go too (the queue is reliable), whether or
    // not the guest is heard from just now; only telling it again
    // (sToldTalk) waits for the guest's presence.
    bool sStartSent;
    // Guest: the text of the host's newest talk (0: none said), when its
    // stop came; the host's talk waiting to be shown here (its own copy may
    // still start); the host's talk shown here (the copy here sends only its
    // look and sound, takes the player's control and does not move it), and
    // while it is being started; the text of this game's own talk.
    U32 sHostText;
    U64 sHostStopAt;
    xBase* sPendingShow;
    U64 sPendingAt;
    xBase* sShownTalk;
    bool sStartingShown;
    U32 sOwnText;
    U64 sHostNoTalkSince;
    S32 sNotRunLogged;
    // What the shown copy opened (a camera's talk, Mindy's, the world hidden
    // around it), closed when the copy ends before its own links close it.
    struct Opened
    {
        U32 id;
        U32 close;
        U32 widget; // the link's param widget (an Env's JSP: which part of the world)
    };
    const S32 kMaxOpened = 16;
    Opened sOpened[16];
    S32 sOpenedCount;

    // --- protocol 21: the guest's task talks that only repeat the task (35) ------------------
    // Host: the guest's newest ask (TALK_ASK) to lead its talk on box sAskTalk
    // with the text sAskText, and when it came (acted on for kAskFresh: the
    // guest's own copy waits kOwnTalkWait for the host's word); the host's copy
    // of the guest's talk, which it leads (its pace is the host's; it sends
    // only its look and sound, takes the host's control and does not move the
    // host's player), and while it is being started. sOpened holds what it
    // opened (only one of sShownTalk, a guest's, and sLeadTalk, a host's, is
    // ever set).
    // The host leads within this of the ask's arrival, well inside the
    // guest's wait (kOwnTalkWait, from its talk's start: the ask's way there
    // and the start's way back come out of it).
    const U64 kAskFresh = 500 * kNsPerMs;
    const S32 kAsksPerSecond = 4;
    xBase* sAskTalk;
    U32 sAskText;
    U64 sAskAt;
    U64 sAskRateAt;
    S32 sAsksThisSecond;
    xBase* sLeadTalk;
    // Guest: the host's newest talk only repeats a task (35): it waits to be
    // shown here while this player is busy (a talk of its own, not on foot,
    // its control held, defeated), and the wait was logged.
    bool sHostRepeats;
    bool sBusyLogged;
    // Guest: its own talk it asked the host to lead (TALK_ASK), with its text,
    // when, and when it stopped (0: still runs). The host's start of it that
    // comes after this copy went its own way (its wait of kOwnTalkWait over) is
    // not followed nor shown again here.
    xBase* sAskedTalk;
    U32 sAskedText;
    U64 sAskedAt;
    U64 sAskedEndAt;
    const U64 kLateLeadWindow = 3000 * kNsPerMs;
    bool sStartingLead;

    // --- protocol 16: story movies (21.4) ----------------------------------------------------
    // Host: the movie it told the guest of. Guest: the dispatcher movie that
    // plays here, the host's start it is (0: this game's own, not the
    // host's yet), when it started; the last one played as the host's.
    U32 sToldMovie;
    U32 sPlayingMovie;
    U32 sPlayingSeq;
    U64 sPlayingAt;
    U32 sPlayedSeq;
    U32 sPlayedMovie;
    U64 sPlayedAt;
    U64 sMovieRefusedAt;
    // Protocol 20 (29): the guest's own movie ends when the host's talk or
    // another movie of the host's starts after it: their counts at its start.
    U32 sOwnMovieTalks;
    U32 sOwnMovieSeq;

    bool PartnerHereNow(U64 now)
    {
        return iCoopConnected() && sHavePartner && globals.sceneCur != NULL &&
               sPartner.scene == globals.sceneCur->sceneID && iCoopAge(now, sPartnerAt) < 3000 * kNsPerMs;
    }

    // As PartnerHereNow, and also while the partner's game is stalled (a hitch,
    // or a movie of its own: its I/O thread says so four times a second and it
    // sends no state meanwhile, iCoopPartnerStalled), its last state in this
    // level. For what lasts through a stall: the talk shown on the guest, and
    // what the host tells the guest. PartnerHereNow stays the "came in" test.
    bool PartnerPresent(U64 now)
    {
        return iCoopConnected() && sHavePartner && globals.sceneCur != NULL &&
               sPartner.scene == globals.sceneCur->sceneID &&
               (iCoopAge(now, sPartnerAt) < 3000 * kNsPerMs || iCoopPartnerStalled(NULL));
    }

    bool RateOk(U64 now, S32* counter, S32 limit)
    {
        if (now - sRateAt >= 1000 * kNsPerMs)
        {
            sRateAt = now;
            sShowsThisSecond = 0;
            sLevelsThisSecond = 0;
            sTalksThisSecond = 0;
        }
        if (*counter >= limit)
        {
            if (sDroppedLogged < 8)
            {
                sDroppedLogged++;
                printf("tssm: coop: too many level or show events from the host this second; one was dropped\n");
                fflush(stdout);
            }
            return false;
        }
        (*counter)++;
        return true;
    }

    void PushShow(xBase* b, U8 kind, U8 flags)
    {
        S32 idx = ShowIndex(b);
        if (idx < 0 || globals.sceneCur == NULL || !scene_valid(globals.sceneCur->sceneID))
        {
            return;
        }
        GameEvent e;
        memset(&e, 0, sizeof(e));
        e.type = EV_SHOW;
        e.scene = globals.sceneCur->sceneID;
        e.table = sShowHash;
        e.id = (U16)idx;
        e.kind = kind;
        e.level = kind == SHOW_CUTSCENE_START ? flags : 0;
        if (iCoopPushEvent(e))
        {
            static const char* const kText[SHOW_END] = { "", "cutscene start", "cutscene end", "fly-through start",
                                                         "fly-through end" };
            printf("tssm: coop: show %d (%s) sent to the guest\n", (int)idx, kText[kind]);
            fflush(stdout);
        }
    }

    void HostShow(U64 now, xBase* b, U8 kind, U8 flags)
    {
        if (Guest() || !iCoopConnected())
        {
            return;
        }
        bool arriving = globals.sceneCur != NULL && globals.sceneCur->sceneID == sTogetherScene &&
                        now - sTogetherAt < 15000 * kNsPerMs;
        if (!PartnerHereNow(now) && !arriving)
        {
            return;
        }
        PushShow(b, kind, flags);
    }

    // Waits up to kWaitMax for `done`, keeping the window answering. TRUE
    // when it came.
    template <class F> bool Wait(F done, U64* waited)
    {
        U64 from = iCoopNowNs();
        U64 lastPump = 0;
        for (;;)
        {
            U64 now = iCoopNowNs();
            *waited = now - from;
            if (done())
            {
                return true;
            }
            if (!iCoopConnected() || now - from >= kWaitMax)
            {
                return false;
            }
            if (now - lastPump >= 16 * kNsPerMs)
            {
                lastPump = now;
                iWindowPump();
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    }

    // --- protocol 16: talks (docs/MULTIPLAYER.md 21.3) -----------------------------------------

    // The host: the guest is in this level, or arriving with it. A guest whose
    // game is stalled there counts (a movie of its own sends no state while it
    // plays): the host's talk or movie then still reaches it, and ends that
    // movie (iCoopMovieCut), unless the talk only repeats a task there (35:
    // it waits for the movie's end). Its "came in" afterwards still tells the
    // talk again.
    bool HostTells(U64 now)
    {
        if (Guest() || !iCoopConnected() || globals.sceneCur == NULL || !scene_valid(globals.sceneCur->sceneID))
        {
            return false;
        }
        bool arriving = globals.sceneCur->sceneID == sTogetherScene && now - sTogetherAt < 15000 * kNsPerMs;
        return PartnerPresent(now) || arriving;
    }

    // A talk event into the queue to the guest. TSSM_TEST_COOP_TALK_FULL=n
    // (tools/coop_test.py talk-full): the first n tries with a step or a stop
    // find the queue full, as a lagging guest's would be.
    bool PushTalkEvent(const GameEvent& e)
    {
        static S32 full = -1;
        if (full < 0)
        {
            const char* v = getenv("TSSM_TEST_COOP_TALK_FULL");
            full = v != NULL && atoi(v) > 0 ? atoi(v) : 0;
        }
        if (full > 0 && e.kind != TALK_START)
        {
            full--;
            printf("tssm: coop: talk (test): the queue to the guest is full (TSSM_TEST_COOP_TALK_FULL, %d more)\n",
                   (int)full);
            fflush(stdout);
            return false;
        }
        return iCoopPushEvent(e);
    }

    // TSSM_TEST_COOP_TALK_DROPSTOP=n (tools/coop_test.py talk-lost): the
    // host's first n talk stops are not sent, as a stop that never reaches
    // the guest would be.
    bool DropStopTest()
    {
        static S32 drop = -1;
        if (drop < 0)
        {
            const char* v = getenv("TSSM_TEST_COOP_TALK_DROPSTOP");
            drop = v != NULL && atoi(v) > 0 ? atoi(v) : 0;
        }
        if (drop <= 0)
        {
            return false;
        }
        drop--;
        printf("tssm: coop: talk (test): a stop for the guest is dropped (TSSM_TEST_COOP_TALK_DROPSTOP, %d more)\n",
               (int)drop);
        fflush(stdout);
        return true;
    }

    void PushTalk(S32 idx, U8 kind, U32 step, U8 answer)
    {
        if (kind == TALK_STOP && DropStopTest())
        {
            return;
        }
        GameEvent e;
        memset(&e, 0, sizeof(e));
        e.type = EV_TALK;
        e.scene = globals.sceneCur->sceneID;
        e.table = sTalkHash;
        e.id = (U16)idx;
        e.kind = kind;
        e.level = answer;
        e.bits = step;
        if (sTalkBacklog.empty() && PushTalkEvent(e))
        {
            return;
        }
        // Kept, in order, until it fits. A step without an answer may take
        // the place of the step before it (steps count up from the start, so
        // the later one says as much); the guest clears the answers of steps
        // it did not hear.
        if (!sTalkBacklog.empty() && kind == TALK_STEP && answer == 0)
        {
            GameEvent& last = sTalkBacklog.back();
            if (last.type == EV_TALK && last.kind == TALK_STEP && last.id == e.id && last.level == 0 &&
                last.scene == e.scene && last.table == e.table)
            {
                last.bits = step;
                return;
            }
        }
        if (sTalkBacklog.size() >= kMaxTalkBacklog)
        {
            // Never seen in play: the queue to the guest has not moved for a
            // long while (it will time out). The newest step or the stop
            // stands in for the last step kept, so the count still reaches
            // the guest.
            GameEvent& last = sTalkBacklog.back();
            if (kind != TALK_START && last.kind == TALK_STEP && last.id == e.id && last.scene == e.scene)
            {
                last = e;
            }
            printf("tssm: coop: talk: the talk events kept for the guest are full; one was folded or dropped\n");
            fflush(stdout);
            return;
        }
        sTalkBacklog.push_back(e);
        if (!sTalkBacklogLogged)
        {
            sTalkBacklogLogged = true;
            printf("tssm: coop: talk: an event for the guest did not fit; it is kept and sent again next frame\n");
            fflush(stdout);
        }
    }

    // Host, each frame: the kept talk events go out in order, as many as fit.
    void FlushTalkBacklog()
    {
        if (sTalkBacklog.empty())
        {
            return;
        }
        if (!iCoopConnected())
        {
            sTalkBacklog.clear();
            return;
        }
        size_t sent = 0;
        while (sent < sTalkBacklog.size() && PushTalkEvent(sTalkBacklog[sent]))
        {
            sent++;
        }
        sTalkBacklog.erase(sTalkBacklog.begin(), sTalkBacklog.begin() + sent);
        if (sTalkBacklog.empty() && sTalkBacklogLogged)
        {
            sTalkBacklogLogged = false;
            printf("tssm: coop: talk: the kept talk events reached the queue to the guest\n");
            fflush(stdout);
        }
    }

    void Follow(xBase* talk, S32 idx, const char* how, U32 text)
    {
        sFollowTalk = talk;
        sFollowSteps = 0;
        sOwnTalk = NULL;
        printf("tssm: coop: talk: the host's talk %d (%08x) %s; its pace is the host's (text %08x)\n", (int)idx,
               (unsigned)talk->id, how, (unsigned)text);
        fflush(stdout);
    }

    // --- protocol 20: which talks the guest sees (docs/MULTIPLAYER.md 29) ----------------------
    //
    // A host's talk that does something goes to the guest whatever the
    // distance; one that only chats stays the game's own that starts it. The
    // rule reads the talk's own data at its start: what its links send on the
    // events its text can send (its start and stop, a yes-or-no's answers,
    // the signals in its text), through the scripts, timers, triggers,
    // counters, conditions and groups they run or switch (a few steps, as
    // LeadsAway). The look and sound of a talk (TalkLooks) and what only
    // frames it (TalkFrames: the player's control, a teleport within the
    // level, a fade, another talk, the task screen) are chat; anything else
    // does something. A task box's talk whose end moves the task on (its
    // description, success or failure) does something too. tools/coop_talks.py
    // has a copy of the rule and lists every level's talks.

    // A talk's look and sound: all a guest's copy of the host's talk sends.
    bool TalkLooks(const xBase* to, U32 ev)
    {
        switch (to->baseType)
        {
        case eBaseTypeCamera:
        case eBaseTypeSFX:
        case eBaseTypeSoundGroup:
        case eBaseTypeSoundFX:
        case eBaseTypeTextBox:
        case eBaseTypeHUD_model:
        case eBaseTypeHUD_font_meter:
        case eBaseTypeHUD_unit_meter:
        case eBaseTypeHUD_text:
        case eBaseTypeHUD_image:
        case eBaseTypeUIText:
        case eBaseTypeUIImage:
            return true;
        case eBaseTypeNPC:
            return ev == eEventMindyStart || ev == eEventMindyEnd || ev == eEventStartConversation ||
                   ev == eEventEndConversation || ev == eEventVisible || ev == eEventInvisible ||
                   ev == eEventFastVisible || ev == eEventFastInvisible;
        case eBaseTypeEnv:
            return ev == eEventJSPVisibilityIncrement || ev == eEventJSPVisibilityDecrement;
        case eBaseTypeDispatcher:
            return ev == eEventMusicNewSong || ev == eEventMusicTempSong || ev == eEventMusicTempSongStop;
        default:
            return false;
        }
    }

    // What only frames a talk, for the rule (a guest's copy does not send it).
    bool TalkFrames(const xBase* to, U32 ev)
    {
        if (TalkLooks(to, ev))
        {
            return true;
        }
        switch (to->baseType)
        {
        case eBaseTypePlayer:
            return ev == eEventControlOn || ev == eEventControlOff;
        case eBaseTypePortal:
        {
            const _zPortal* p = (const _zPortal*)to;
            return ev == eEventTeleportPlayer && p->passet != NULL && globals.sceneCur != NULL &&
                   p->passet->sceneID == globals.sceneCur->sceneID;
        }
        case eBaseTypeScreenFade:
        case eBaseTypeTalkBox:
        case eBaseTypeParticleEmitter:
        case eBaseTypeParticleSystem:
        case eBaseTypeVFX:
        case eBaseTypeFFX:
            return true;
        case eBaseTypeTaskBox:
            return ev == eEventStartConversation || ev == eEventEndConversation;
        case eBaseTypeDispatcher:
            return ev == eEventDispatcher_SetPauseState_Pause || ev == eEventDispatcher_SetPauseState_Options ||
                   ev == eEventDispatcher_SetPauseState_Count || ev == eEventDispatcher_ShowHud ||
                   ev == eEventDispatcher_HideHud || ev == eEventDispatcher_FadeOut || ev == eEventCameraFXShake ||
                   ev == eEventDispatcherScreenAdjustON || ev == eEventDispatcherScreenAdjustOFF;
        default:
            return ev == eEventVisible || ev == eEventInvisible || ev == eEventFastVisible || ev == eEventFastInvisible;
        }
    }

    const U32 kSignalEvents[20] = {
        eEventTalkBox_OnSignal0,  eEventTalkBox_OnSignal1,  eEventTalkBox_OnSignal2,  eEventTalkBox_OnSignal3,
        eEventTalkBox_OnSignal4,  eEventTalkBox_OnSignal5,  eEventTalkBox_OnSignal6,  eEventTalkBox_OnSignal7,
        eEventTalkBox_OnSignal8,  eEventTalkBox_OnSignal9,  eEventTalkBox_OnSignal10, eEventTalkBox_OnSignal11,
        eEventTalkBox_OnSignal12, eEventTalkBox_OnSignal13, eEventTalkBox_OnSignal14, eEventTalkBox_OnSignal15,
        eEventTalkBox_OnSignal16, eEventTalkBox_OnSignal17, eEventTalkBox_OnSignal18, eEventTalkBox_OnSignal19,
    };

    // Whether a talk with `text` (NULL: whatever the box holds, so any) can
    // send the talk box's own event `ev`.
    bool TalkSends(const char* text, U32 ev)
    {
        if (ev == eEventTalkBox_OnStart || ev == eEventTalkBox_OnStop)
        {
            return true;
        }
        if (ev == eEventTalkBox_OnYes || ev == eEventTalkBox_OnNo)
        {
            return text == NULL || strstr(text, "yesno") != NULL;
        }
        S32 sig = -1;
        for (S32 i = 0; i < 20; i++)
        {
            if (kSignalEvents[i] == ev)
            {
                sig = i;
            }
        }
        if (sig < 0)
        {
            return false; // a pad's press: the one who pressed it decides what follows
        }
        if (text == NULL)
        {
            return true;
        }
        // {signal}, {signal:N}, {signal:N,M;need}
        for (const char* p = strstr(text, "{signal"); p != NULL; p = strstr(p + 7, "{signal"))
        {
            const char* q = p + 7;
            if (*q != ':')
            {
                return true;
            }
            q++;
            while (*q != '\0' && *q != '}' && *q != ';')
            {
                if (*q >= '0' && *q <= '9')
                {
                    S32 n = 0;
                    while (*q >= '0' && *q <= '9' && n < 1000)
                    {
                        n = n * 10 + (*q - '0');
                        q++;
                    }
                    if (n == sig)
                    {
                        return true;
                    }
                }
                else
                {
                    q++;
                }
            }
        }
        return false;
    }

    const char* const kStageNames[] = { "begin", "description", "reminder", "success", "failure", "end" };

    // Whether a talk does something (the host's goes to the guest): `why`
    // says what, for the log.
    bool TalkDoesSomething(xBase* talk, const char* text, const ztaskbox* task, char* why, size_t whyLen)
    {
        if (task != NULL && (task->state == ztaskbox::STATE_DESCRIPTION || task->state == ztaskbox::STATE_SUCCESS ||
                             task->state == ztaskbox::STATE_FAILURE))
        {
            snprintf(why, whyLen, "its task's %s stage moves the task on", kStageNames[task->state]);
            return true;
        }
        const S32 kMaxNodes = 32;
        const S32 kMaxDepth = 4;
        struct Node
        {
            xBase* b;
            U32 ev;     // the event it got
            bool every; // switched, reset or stopped: what all its links do
            S32 depth;
        };
        Node node[kMaxNodes];
        S32 count = 1;
        node[0].b = talk;
        node[0].ev = 0;
        node[0].every = false;
        node[0].depth = 0;
        for (S32 n = 0; n < count; n++)
        {
            xBase* b = node[n].b;
            struct Send
            {
                U32 id;
                U32 ev;
            };
            Send sends[128];
            S32 ns = 0;
            if (n == 0)
            {
                for (S32 i = 0; i < b->linkCount && ns < 128; i++)
                {
                    if (TalkSends(text, b->link[i].srcEvent))
                    {
                        sends[ns].id = b->link[i].dstAssetID;
                        sends[ns].ev = b->link[i].dstEvent;
                        ns++;
                    }
                }
            }
            else
            {
                if (b->baseType == eBaseTypeScript && ((_zScript*)b)->tasset != NULL)
                {
                    const xScriptAsset* sa = ((_zScript*)b)->tasset;
                    const xScriptEventAsset* se = (const xScriptEventAsset*)(sa + 1);
                    for (U32 i = 0; i < sa->eventCount && i < 64 && ns < 128; i++)
                    {
                        sends[ns].id = se[i].widget;
                        sends[ns].ev = se[i].paramEvent;
                        ns++;
                    }
                }
                if (b->baseType == eBaseTypeGroup)
                {
                    xGroup* g = (xGroup*)b;
                    U32 items = xGroupGetCount(g);
                    for (U32 i = 0; i < items && ns < 128; i++)
                    {
                        xBase* m = xGroupGetItemPtr(g, i);
                        if (m != NULL)
                        {
                            sends[ns].id = m->id;
                            sends[ns].ev = node[n].ev;
                            ns++;
                        }
                    }
                }
                for (S32 i = 0; i < b->linkCount && ns < 128; i++)
                {
                    U32 src = b->link[i].srcEvent;
                    bool take = node[n].every || (b->baseType == eBaseTypeTimer && src == eEventExpired) ||
                                (b->baseType == eBaseTypeCond && (src == eEventTrue || src == eEventFalse));
                    if (take)
                    {
                        sends[ns].id = b->link[i].dstAssetID;
                        sends[ns].ev = b->link[i].dstEvent;
                        ns++;
                    }
                }
            }
            for (S32 i = 0; i < ns; i++)
            {
                xBase* to = zSceneFindObject(sends[i].id);
                U32 ev = sends[i].ev;
                if (to == NULL || to == talk || TalkFrames(to, ev))
                {
                    continue;
                }
                U8 t = to->baseType;
                // A script, timer, trigger, counter, condition or group it
                // runs, counts, switches, resets or stops does what its own
                // links and events do; a dispatcher switched on or off
                // likewise (any other event to one is its own action: a
                // movie, a level reset).
                bool runs = ((t == eBaseTypeScript || t == eBaseTypeTimer) && ev == eEventRun) ||
                            (t == eBaseTypeCond && ev == eEventEvaluate) || t == eBaseTypeGroup;
                bool walked = t == eBaseTypeTrigger || t == eBaseTypeTimer || t == eBaseTypeScript ||
                              t == eBaseTypeCounter || t == eBaseTypeCond || t == eBaseTypeGroup;
                bool switched = !runs && (walked || (t == eBaseTypeDispatcher &&
                                                     (ev == eEventEnable || ev == eEventDisable)));
                if (runs || switched)
                {
                    bool seen = false;
                    for (S32 k = 0; k < count && !seen; k++)
                    {
                        seen = node[k].b == to;
                    }
                    if (!seen && node[n].depth < kMaxDepth && count < kMaxNodes)
                    {
                        node[count].b = to;
                        node[count].ev = ev;
                        node[count].every = switched;
                        node[count].depth = node[n].depth + 1;
                        count++;
                    }
                    continue;
                }
                snprintf(why, whyLen, "event %u to %08x (base type %u)", (unsigned)ev, (unsigned)to->id,
                         (unsigned)t);
                return true;
            }
        }
        return false;
    }

    // Protocol 21 (35): how a talk is shared. The owner's answer of
    // 2026-12-08, "Share reminder talks": a task's talk that only repeats the
    // task (its reminder or end stage: Mindy's when she is spoken to again, a
    // challenge's when it is done) goes to the other player too,
    // whoever starts it. The host's goes to the guest as a talk that does
    // something does; the guest's is led by the host (TALK_ASK).
    enum TalkShare
    {
        SHARE_NONE, // only chats: the game's own that starts it
        SHARE_DOES, // does something (29)
        SHARE_TASK, // a task's talk that only repeats the task (35)
    };

    TalkShare TalkSharing(xBase* talk, const char* text, const ztaskbox* task, char* why, size_t whyLen)
    {
        if (TalkDoesSomething(talk, text, task, why, whyLen))
        {
            return SHARE_DOES;
        }
        // Its begin stage is not: in the game's data it is only Mindy's line
        // for the wrong character, which speaks to the one who walked up.
        if (task != NULL && (task->state == ztaskbox::STATE_REMINDER || task->state == ztaskbox::STATE_END))
        {
            snprintf(why, whyLen, "its task's %s stage, a task's talk that only repeats it",
                     (U32)task->state < 6 ? kStageNames[task->state] : "?");
            return SHARE_TASK;
        }
        return SHARE_NONE;
    }

    // The text asset `text` is (0: none, or not a level's text).
    U32 TextIdOf(const char* text)
    {
        if (text == NULL)
        {
            return 0;
        }
        S32 n = xSTAssetCountByType('TEXT');
        for (S32 i = 0; i < n; i++)
        {
            U32 size = 0;
            const xTextAsset* t = (const xTextAsset*)xSTFindAssetByType('TEXT', i, &size);
            if (t != NULL && xTextAssetGetText(t) == text)
            {
                PKRAssetTOCInfo info;
                memset(&info, 0, sizeof(info));
                return xSTGetAssetInfoByType('TEXT', i, &info) ? info.aid : 0;
            }
        }
        return 0;
    }

    // Whether `id` is one of the loaded TEXT assets (the guest checks the
    // host's TALK_START text with it: xTextFindString takes an asset of any
    // type, and would read a texture's or a model's bytes as text).
    bool IsTextAsset(U32 id)
    {
        if (id == 0)
        {
            return false;
        }
        S32 n = xSTAssetCountByType('TEXT');
        for (S32 i = 0; i < n; i++)
        {
            PKRAssetTOCInfo info;
            memset(&info, 0, sizeof(info));
            if (xSTGetAssetInfoByType('TEXT', i, &info) && info.aid == id)
            {
                return true;
            }
        }
        return false;
    }

    // The task box whose talk this is (it set the talk's callback and runs).
    const ztaskbox* RunningTask(const xBase* talk, const void* cb)
    {
        zScene* sc = globals.sceneCur;
        if (cb == NULL || cb != (const void*)ztaskbox::tcb || sc == NULL)
        {
            return NULL;
        }
        for (U16 i = 0; i < sc->num_base; i++)
        {
            xBase* b = sc->base[i];
            if (b != NULL && b->baseType == eBaseTypeTaskBox)
            {
                const ztaskbox* k = (const ztaskbox*)b;
                if (k->flag.running && k->asset != NULL && k->asset->talk_box == talk->id)
                {
                    return k;
                }
            }
        }
        return NULL;
    }

    // The guest: the host's talk shown here ended before its own links
    // closed what it opened (the host left, its state says it runs no talk):
    // those are closed now.
    void CloseOpened()
    {
        for (S32 i = sOpenedCount - 1; i >= 0; i--)
        {
            xBase* b = zSceneFindObject(sOpened[i].id);
            if (b != NULL)
            {
                // With the opening link's param widget, as the link's own
                // close would send it: an Env's JSPVisibilityIncrement needs
                // its JSP (zEnvEventCB), or it does nothing.
                U32 wid = sOpened[i].widget;
                xBase* w = NULL;
                if (wid != 0)
                {
                    w = zSceneFindObject(wid);
                    if (w == NULL)
                    {
                        w = (xBase*)xSTFindAsset(wid, NULL);
                    }
                }
                printf("tssm: coop: talk: event %u to %08x (widget %08x) closes what the host's talk opened here\n",
                       (unsigned)sOpened[i].close, (unsigned)sOpened[i].id, (unsigned)wid);
                zEntEvent(NULL, 0, b, sOpened[i].close, NULL, w, wid, FE_NO);
            }
        }
        sOpenedCount = 0;
        fflush(stdout);
    }

    void NoteOpened(const xBase* to, U32 ev, U32 widget)
    {
        U32 close = 0;
        U32 opens = 0;
        if (to->baseType == eBaseTypeCamera || to->baseType == eBaseTypeNPC)
        {
            opens = eEventStartConversation;
            close = eEventEndConversation;
            if (ev == eEventMindyStart || ev == eEventMindyEnd)
            {
                opens = eEventMindyStart;
                close = eEventMindyEnd;
            }
        }
        else if (to->baseType == eBaseTypeEnv)
        {
            opens = eEventJSPVisibilityDecrement;
            close = eEventJSPVisibilityIncrement;
        }
        if (close == 0)
        {
            return;
        }
        if (ev == opens && sOpenedCount < kMaxOpened)
        {
            sOpened[sOpenedCount].id = to->id;
            sOpened[sOpenedCount].close = close;
            sOpened[sOpenedCount].widget = widget;
            sOpenedCount++;
        }
        else if (ev == close)
        {
            for (S32 i = sOpenedCount - 1; i >= 0; i--)
            {
                // An Env's JSPs are told apart by the widget; a camera's or an
                // NPC's close is its own whatever its link's widget.
                if (sOpened[i].id == to->id && sOpened[i].close == close &&
                    (to->baseType != eBaseTypeEnv || sOpened[i].widget == widget))
                {
                    sOpened[i] = sOpened[--sOpenedCount];
                    break;
                }
            }
        }
    }

    bool ShownRunning()
    {
        return sShownTalk != NULL && (ztalkbox*)sShownTalk == ztalkbox::get_active();
    }

    // The guest: the host's talk shown here ends (the host left, its stop or
    // its state says so); what it opened is closed.
    void EndShown(const char* why)
    {
        if (!ShownRunning())
        {
            return;
        }
        xBase* t = sShownTalk;
        printf("tssm: coop: talk: the host's talk %d shown here ends: %s (clock ms %llu)\n", (int)TalkIndex(t), why,
               (unsigned long long)(iCoopNowNs() / kNsPerMs));
        fflush(stdout);
        sFollowTalk = NULL;
        // Its own stop (OnStop, and a yes-or-no's answer) still sends only
        // the talk's look: sShownTalk goes only after it, also when co-op
        // has stopped by now (iCoopTalkShownEvent).
        ((ztalkbox*)t)->stop_talk();
        CloseOpened();
        sShownTalk = NULL;
    }

    U32 TaskStagesOf(const xBase* talk, U32 text, const ztaskbox** box);

    // The guest: this game's own copy of the task whose reminder the host's
    // talk on `talk` with the text asset `id` is, when that talk does
    // something (a race's start again), this game's player races (drives or
    // slides) and this game's copy of the task is at its reminder too (it
    // runs that race itself); else NULL. The owner, 2026-12-08: "Yes let it
    // restart the race for both" (docs/MULTIPLAYER.md 35). A challenge on
    // foot (a ring pad's) stays shown, as in 29.
    ztaskbox* OwnTaskRestarts(xBase* talk, U32 id, const char* text)
    {
        if (!iCoopLocalRaces())
        {
            return NULL;
        }
        const ztaskbox* box = NULL;
        U32 stages = text != NULL ? TaskStagesOf(talk, id, &box) : 0;
        if ((stages & (1u << ztaskbox::STATE_REMINDER)) == 0 || box == NULL || !box->flag.enabled ||
            box->current != box || box->state != ztaskbox::STATE_REMINDER ||
            box->asset->stages[ztaskbox::STATE_REMINDER] != id)
        {
            return NULL;
        }
        char why[96];
        return TalkDoesSomething(talk, text, NULL, why, sizeof(why)) ? (ztaskbox*)box : NULL;
    }

    // The guest: the host's talk, which no copy here runs, starts here as a
    // shown copy. A talk of this game's own that runs closes first: the
    // host's wins.
    void StartShown(U64 now)
    {
        xBase* talk = sPendingShow;
        sPendingShow = NULL;
        ztalkbox* act = ztalkbox::get_active();
        if (act != NULL)
        {
            printf("tssm: coop: talk: this player's own talk %d (%08x) closes: the host's talk %d wins\n",
                   (int)TalkIndex(act), (unsigned)act->id, (int)TalkIndex(talk));
            fflush(stdout);
            sFollowTalk = NULL;
            sOwnTalk = NULL;
            act->stop_talk();
            if (ztalkbox::get_active() != NULL)
            {
                // Its stop started another of its own: tried again next frame.
                sPendingShow = talk;
                return;
            }
        }
        if (sHostText != 0 && !IsTextAsset(sHostText))
        {
            printf("tssm: coop: talk: the host's text %08x is not a text asset of this game's files; its talk is not "
                   "shown\n",
                   (unsigned)sHostText);
            fflush(stdout);
            return;
        }
        const char* text = sHostText != 0 ? xTextFindString(sHostText, NULL) : NULL;
        if (sHostText != 0 && text == NULL)
        {
            printf("tssm: coop: talk: the host's text %08x is not in this game's files; its talk is not shown\n",
                   (unsigned)sHostText);
            fflush(stdout);
            return;
        }
        // What an earlier copy opened and never closed (it went without its
        // stop: a level reset, or a start of this game's own) is closed
        // first, or this start opens it a second time and one close later
        // leaves it open (a JSP's count one too low: its part of the world
        // stays hidden).
        if (sOpenedCount > 0)
        {
            CloseOpened();
        }
        // Protocol 21 (35): a race's reminder that starts it again, while
        // this game runs that race too: this game's own task
        // talks here, as if its player had spoken to Mindy, and follows the
        // host's pace; its links run here, so this game's race starts again
        // with the host's.
        ztaskbox* own = sHostText != 0 ? OwnTaskRestarts(talk, sHostText, text) : NULL;
        if (own != NULL)
        {
            printf("tssm: coop: talk: the host's talk %d starts its task again, which this game runs too (task %08x "
                   "at its reminder): it runs here as this game's own task talk\n",
                   (int)TalkIndex(talk), (unsigned)own->id);
            fflush(stdout);
            own->start_talk(NULL);
            if ((ztalkbox*)talk == ztalkbox::get_active() && sFollowTalk == talk)
            {
                return;
            }
            printf("tssm: coop: talk: this game's own task talk did not start or follow; the host's talk %d is shown\n",
                   (int)TalkIndex(talk));
            fflush(stdout);
            ztalkbox* act = ztalkbox::get_active();
            if (act != NULL)
            {
                sFollowTalk = NULL;
                sOwnTalk = NULL;
                act->stop_talk();
            }
        }
        sShownTalk = talk;
        sNotRunLogged = 0;
        sStartingShown = true;
        ((ztalkbox*)talk)->start_talk(text, NULL, NULL);
        sStartingShown = false;
        if (!ShownRunning())
        {
            sShownTalk = NULL;
            printf("tssm: coop: talk: the host's talk %d did not start here\n", (int)TalkIndex(talk));
            fflush(stdout);
            return;
        }
        (void)now;
    }

    // --- protocol 21: the host leads the guest's task talk that only repeats it (35) -----------

    bool LeadRunning()
    {
        return sLeadTalk != NULL && (ztalkbox*)sLeadTalk == ztalkbox::get_active();
    }

    // The host: its copy of the guest's talk ends before its own stop (co-op
    // stopped, the session went); what it opened is closed.
    void EndLead(const char* why)
    {
        if (!LeadRunning())
        {
            if (sLeadTalk != NULL && sOpenedCount > 0)
            {
                CloseOpened();
            }
            sLeadTalk = NULL;
            return;
        }
        xBase* t = sLeadTalk;
        printf("tssm: coop: talk: the guest's talk %d led here ends: %s (clock ms %llu)\n", (int)TalkIndex(t), why,
               (unsigned long long)(iCoopNowNs() / kNsPerMs));
        fflush(stdout);
        // Its own stop still sends only the talk's look: sLeadTalk goes after it.
        ((ztalkbox*)t)->stop_talk();
        CloseOpened();
        sLeadTalk = NULL;
    }

    // The stages (a bit for each, 1 << ztaskbox::STATE_*) at which a task of
    // this level whose talk box is `talk` names the text `text` (its own text
    // or one of its group's), 0: none. One text can be two stages of one task
    // (DE01's mainchallenge_success_text is its success and its end text; TR02's
    // and TT01's secondary_success_text too), so every stage is looked at, not
    // only the first that names it. `box`: the first such task, if asked.
    U32 TaskStagesOf(const xBase* talk, U32 text, const ztaskbox** box)
    {
        zScene* sc = globals.sceneCur;
        if (box != NULL)
        {
            *box = NULL;
        }
        if (sc == NULL || text == 0)
        {
            return 0;
        }
        U32 stages = 0;
        for (U16 i = 0; i < sc->num_base; i++)
        {
            xBase* b = sc->base[i];
            if (b == NULL || b->baseType != eBaseTypeTaskBox)
            {
                continue;
            }
            const ztaskbox* k = (const ztaskbox*)b;
            if (k->asset == NULL || k->asset->talk_box != talk->id)
            {
                continue;
            }
            for (S32 st = 0; st < 6; st++)
            {
                U32 id = k->asset->stages[st];
                if (id == 0)
                {
                    continue;
                }
                bool names = id == text;
                xBase* g = names ? NULL : zSceneFindObject(id);
                if (g != NULL && g->baseType == eBaseTypeGroup)
                {
                    U32 n = xGroupGetCount((xGroup*)g);
                    for (U32 m = 0; m < n && m < 64 && !names; m++)
                    {
                        names = xGroupGetItem((xGroup*)g, m) == text;
                    }
                }
                if (names)
                {
                    stages |= 1u << st;
                    if (box != NULL && *box == NULL)
                    {
                        *box = k;
                    }
                }
            }
        }
        return stages;
    }

    const U32 kRepeatStages = (1u << ztaskbox::STATE_REMINDER) | (1u << ztaskbox::STATE_END);
    const U32 kMovingStages = (1u << ztaskbox::STATE_DESCRIPTION) | (1u << ztaskbox::STATE_SUCCESS) |
                              (1u << ztaskbox::STATE_FAILURE);

    // The guest: whether the host's talk on `talk` with the text asset `id`
    // only repeats a task (35: its reminder or end stage, with links that do
    // nothing). A text that is also a stage that moves the task on counts only
    // when this game's own copy of that task is at its reminder or end (the
    // two games share one progress); else it is taken as one that does
    // something (29).
    bool HostTalkOnlyRepeats(xBase* talk, U32 id)
    {
        if (!IsTextAsset(id))
        {
            return false;
        }
        const char* text = xTextFindString(id, NULL);
        const ztaskbox* box = NULL;
        U32 stages = text != NULL ? TaskStagesOf(talk, id, &box) : 0;
        if ((stages & kRepeatStages) == 0)
        {
            return false;
        }
        if ((stages & kMovingStages) != 0 &&
            (box == NULL || (box->state != ztaskbox::STATE_REMINDER && box->state != ztaskbox::STATE_END)))
        {
            return false;
        }
        char why[96];
        return !TalkDoesSomething(talk, text, NULL, why, sizeof(why));
    }

    // Why the host cannot lead the guest's talk now (NULL: it can): it plays
    // on foot, nothing else holds it. A talk of its own wins (the guest's then
    // is its own, as before 35); a cutscene, a movie, a pause, a level change,
    // a defeat, a car, a slide or the ball, or a script's or the game's hold on
    // its control (a hit's knock-back, a bowl, a challenge's countdown) would
    // be cut into.
    const char* HostBusyForAsk()
    {
        zScene* sc = globals.sceneCur;
        if (ztalkbox::get_active() != NULL)
        {
            return "it runs a talk of its own";
        }
        if (sc == NULL || gGameState != eGameState_Play || zGameIsPaused() || sc->pendingPortal != NULL)
        {
            return "it is paused or out of play";
        }
        if (globals.cmgr != NULL || zCameraIsFlyCamRunning())
        {
            return "a cutscene or fly-through runs";
        }
        if (globals.player.s == NULL || globals.player.s->Health == 0)
        {
            return "its player is defeated";
        }
        if (iCoopLocalNotOnFoot())
        {
            return "its player is not on foot (a car, a slide, the ball or the like)";
        }
        if (globals.player.ControlOff != 0)
        {
            return "something holds its player's control";
        }
        return NULL;
    }

    // Why the guest's game does not show the host's talk that only repeats a
    // task now (NULL: it can): as HostBusyForAsk, for this player. A talk of
    // its own (a sign's, an NPC's, its own task talk), a car, a slide, the
    // ball, a defeat or a hold on its control (a knock-back, a bowl, a
    // countdown) is not cut into for a reminder. A pause, a cutscene and a
    // fly-through already make every host's talk wait (GuestTalkFrame).
    const char* GuestBusyForShow()
    {
        if (ztalkbox::get_active() != NULL)
        {
            return "a talk of this player's own runs";
        }
        if (globals.player.s == NULL || globals.player.s->Health == 0)
        {
            return "its player is defeated";
        }
        if (iCoopLocalNotOnFoot())
        {
            return "its player is not on foot (a car, a slide, the ball or the like)";
        }
        if (globals.player.ControlOff != 0)
        {
            return "something holds its player's control";
        }
        return NULL;
    }

    // The host, each frame: the guest's ask, while fresh, is led as soon as
    // the host is free; else it lapses and the guest's talk is its own.
    void HostAskFrame(U64 now)
    {
        if (sAskTalk == NULL)
        {
            return;
        }
        xBase* talk = sAskTalk;
        S32 idx = TalkIndex(talk);
        const char* busy = HostBusyForAsk();
        if (!PartnerHereNow(now) || idx < 0)
        {
            busy = "the guest is not in this level";
        }
        if (busy != NULL)
        {
            if (now - sAskAt >= kAskFresh)
            {
                printf("tssm: coop: talk: the guest's talk %d (%08x, text %08x) is not led here: %s; it stays the "
                       "guest's own\n",
                       (int)idx, (unsigned)talk->id, (unsigned)sAskText, busy);
                fflush(stdout);
                sAskTalk = NULL;
            }
            return;
        }
        sAskTalk = NULL;
        const char* text = xTextFindString(sAskText, NULL);
        if (text == NULL)
        {
            return;
        }
        if (sOpenedCount > 0)
        {
            CloseOpened();
        }
        sLeadTalk = talk;
        sNotRunLogged = 0;
        sStartingLead = true;
        ((ztalkbox*)talk)->start_talk(text, NULL, NULL);
        sStartingLead = false;
        if (!LeadRunning())
        {
            sLeadTalk = NULL;
            printf("tssm: coop: talk: the guest's talk %d did not start here\n", (int)idx);
            fflush(stdout);
        }
    }

    // The host: the guest's ask (its game started a task's talk that only
    // repeats the task). Taken only for a task of this level whose talk box
    // it is, at its reminder or end stage, with one of that stage's
    // texts, and only when the talk does nothing (a hostile guest cannot make
    // the host's game run a link, nor show a text of another kind).
    void HostTalkAsk(const GameEvent& e, U64 now)
    {
        BuildShows();
        if (now - sAskRateAt >= 1000 * kNsPerMs)
        {
            sAskRateAt = now;
            sAsksThisSecond = 0;
        }
        if (++sAsksThisSecond > kAsksPerSecond)
        {
            return;
        }
        if (globals.sceneCur == NULL || e.scene != globals.sceneCur->sceneID || e.table != sTalkHash ||
            e.id >= sTalks.size())
        {
            printf("tssm: coop: talk: the guest's ask for another level or talk table was ignored\n");
            fflush(stdout);
            return;
        }
        xBase* talk = sTalks[e.id];
        // Any of the text's stages may be the reminder or the end: one text
        // can be a task's success and its end, and the guest's game asks at
        // the end.
        U32 stages = IsTextAsset(e.bits) ? TaskStagesOf(talk, e.bits, NULL) : 0;
        const char* text = (stages & kRepeatStages) != 0 ? xTextFindString(e.bits, NULL) : NULL;
        char why[96];
        why[0] = '\0';
        bool ok = text != NULL && !TalkDoesSomething(talk, text, NULL, why, sizeof(why));
        printf("tssm: coop: talk: the guest asks to lead its talk %d (%08x, text %08x)%s (clock ms %llu)\n",
               (int)e.id, (unsigned)talk->id, (unsigned)e.bits,
               ok ? "" : "; refused: not a task's text that only repeats it", (unsigned long long)(now / kNsPerMs));
        fflush(stdout);
        if (ok)
        {
            sAskTalk = talk;
            sAskText = e.bits;
            sAskAt = now;
            HostAskFrame(now);
        }
    }

    void TalksSceneChanged()
    {
        sSyncedTalk = NULL;
        sToldTalk = NULL;
        sStartSent = false;
        sFollowTalk = NULL;
        sOwnTalk = NULL;
        sPendingShow = NULL;
        sShownTalk = NULL;
        sOpenedCount = 0;
        sHostTalk = -1;
        sHostNoTalkSince = 0;
        sAskTalk = NULL;
        sLeadTalk = NULL;
        sHostRepeats = false;
        sBusyLogged = false;
        sAskedTalk = NULL;
    }

    // TSSM_TEST_COOP_DEFEAT_ON_TALK=<talk box ID, hex> (tools/coop_test.py
    // talk-defeat): this player is defeated (the game's own eEventKill) as the
    // host's start of that talk comes, as an enemy's hit a moment before would.
    void DefeatOnTalkTest(xBase* talk)
    {
        static U32 id = 1;
        if (id == 1)
        {
            const char* v = getenv("TSSM_TEST_COOP_DEFEAT_ON_TALK");
            id = v != NULL ? (U32)strtoul(v, NULL, 16) : 0;
        }
        if (id == 0 || talk->id != id || xglobals->___player_ent_dont_use_directly == NULL)
        {
            return;
        }
        id = 0;
        printf("tssm: coop: talk (test): this player is defeated as the host's talk %08x starts "
               "(TSSM_TEST_COOP_DEFEAT_ON_TALK)\n",
               (unsigned)talk->id);
        fflush(stdout);
        zEntEvent(xglobals->___player_ent_dont_use_directly, eEventKill);
    }

    void GuestTalkEvent(const GameEvent& e, U64)
    {
        BuildShows();
        if (globals.sceneCur == NULL || e.scene != globals.sceneCur->sceneID || e.table != sTalkHash ||
            e.id >= sTalks.size())
        {
            printf("tssm: coop: talk: an event for another level or talk table was ignored\n");
            fflush(stdout);
            return;
        }
        xBase* talk = sTalks[e.id];
        switch (e.kind)
        {
        case TALK_START:
        {
            // Protocol 20 (29): only a talk that does something comes, with
            // its text (`bits`); told again when this game comes into the
            // level while it runs there.
            const S32 wasTalk = sHostTalk;
            const bool wasStopped = sHostTalkStopped;
            const U32 wasText = sHostText;
            sHostTalkAt = iCoopNowNs();
            sHostNoTalkSince = 0;
            if (sFollowTalk == talk && wasTalk == (S32)e.id && !wasStopped && wasText == e.bits)
            {
                // Told again (this game came back into the level): the copy
                // here keeps the steps it took and catches up, and the host's
                // steps and answers that came before stay: one that came just
                // before the re-tell is not yet taken by the copy. A re-tell
                // never follows a stop.
                printf("tssm: coop: talk: the host's talk %d (%08x) is told again; it is followed here already\n",
                       (int)e.id, (unsigned)talk->id);
                fflush(stdout);
                break;
            }
            sHostTalk = (S32)e.id;
            sHostSteps = 0;
            sHostTalkStopped = false;
            sHostText = e.bits;
            memset(sHostAnswers, 0, sizeof(sHostAnswers));
            DefeatOnTalkTest(talk);
            sHostRepeats = HostTalkOnlyRepeats(talk, e.bits);
            sBusyLogged = false;
            if (sAskedTalk == talk)
            {
                // Protocol 21 (35): the host's lead of this game's own talk it
                // asked for. In time (the copy here still waits) it is followed
                // below. Late (the copy here went its own way: the host was
                // busy, or the way was slow) it is neither followed, which
                // would start its count of steps again while the copy here is
                // pages on, nor shown again after it.
                const U64 at = iCoopNowNs();
                bool active = (ztalkbox*)talk == ztalkbox::get_active();
                bool late = e.bits == sAskedText && sOwnTalk != talk && sFollowTalk != talk &&
                            (active ? sAskedEndAt == 0 : (sAskedEndAt != 0 && at - sAskedEndAt < kLateLeadWindow));
                sAskedTalk = NULL;
                if (late)
                {
                    printf("tssm: coop: talk: the host's lead of this player's talk %d (%08x, text %08x) came %llu ms "
                           "after it was asked, when the copy here had gone its own way; not followed or shown "
                           "here\n",
                           (int)e.id, (unsigned)talk->id, (unsigned)e.bits,
                           (unsigned long long)((at - sAskedAt) / kNsPerMs));
                    fflush(stdout);
                    break;
                }
            }
            if (sFollowTalk == talk)
            {
                // A new talk of the host's on the box this game still follows
                // (its last one stopped there, or has another text): the copy
                // here is the last one's, with its text and its steps. It ends
                // (as the catch-up's time limit would end it), and the new
                // one starts here as any start does.
                printf("tssm: coop: talk: the host's talk %d (%08x, text %08x) starts again on the box followed "
                       "here; the copy here (text %08x%s) ends\n",
                       (int)e.id, (unsigned)talk->id, (unsigned)e.bits, (unsigned)wasText,
                       wasStopped ? ", stopped there" : "");
                fflush(stdout);
                if (talk == sShownTalk)
                {
                    EndShown("the host started a new talk on its box");
                    sFollowTalk = NULL;
                }
                else
                {
                    sFollowTalk = NULL;
                    ((ztalkbox*)talk)->stop_talk();
                }
                if (sFollowTalk == talk)
                {
                    break; // the copy's own stop started the new talk here, which follows the host's
                }
            }
            if (sFollowTalk != NULL)
            {
                sFollowTalk = NULL; // the host's last one is over there
            }
            if ((ztalkbox*)talk == ztalkbox::get_active() && (e.bits == 0 || e.bits == sOwnText))
            {
                Follow(talk, (int)e.id, "plays here too", sOwnText);
                sPendingShow = NULL;
            }
            else
            {
                // This game's own copy may still start (a level's opening
                // starts it on both); else it is shown here.
                sPendingShow = talk;
                sPendingAt = iCoopNowNs();
                printf("tssm: coop: talk: the host's talk %d (%08x, text %08x) started; not here (yet)\n", (int)e.id,
                       (unsigned)talk->id, (unsigned)e.bits);
                fflush(stdout);
            }
            break;
        }
        case TALK_STEP:
            if (sHostTalk == (S32)e.id && !sHostTalkStopped && e.bits > sHostSteps)
            {
                // Steps the host folded into this one had no answer.
                TalkAnswersStep(sHostAnswers, &sHostSteps, e.bits, e.level);
            }
            break;
        case TALK_STOP:
            if (sHostTalk == (S32)e.id)
            {
                sHostTalkStopped = true;
                TalkAnswersStop(sHostAnswers, &sHostSteps, e.bits);
                sHostStopAt = iCoopNowNs();
                printf("tssm: coop: talk: the host's talk %d stopped there after %u steps\n", (int)e.id,
                       (unsigned)e.bits);
                if (sPendingShow == talk)
                {
                    sPendingShow = NULL;
                    printf("tssm: coop: talk: the host's talk %d ended before it was shown here\n", (int)e.id);
                }
                fflush(stdout);
            }
            break;
        }
    }

    // --- protocol 16: story movies (docs/MULTIPLAYER.md 21.4) ----------------------------------

    void GuestMovieEvent(const GameEvent& e, U64 now)
    {
        // Only its start comes here (the I/O thread keeps its end for the
        // movie loop), numbered by that thread in `bits`.
        if (e.kind != MOVIE_START || globals.sceneCur == NULL || e.scene != globals.sceneCur->sceneID)
        {
            return;
        }
        zFMVFile* file = zFMVFileGetFile((eFMVFile)e.id);
        if (file == NULL || file->fileName == NULL || file->fileName[0] == '\0')
        {
            printf("tssm: coop: movie: the host's movie %u is not one of this game's; not played\n", (unsigned)e.id);
            fflush(stdout);
            return;
        }
        U32 id = 0, seq = 0;
        bool playing = false;
        iCoopHostMovie(&id, &seq, &playing);
        if (e.bits == sPlayedSeq)
        {
            printf("tssm: coop: movie: the host's movie %u already played here with the host's\n", (unsigned)e.id);
        }
        else if (!playing || seq != e.bits)
        {
            printf("tssm: coop: movie: the host's movie %u ended there before it could start here\n",
                   (unsigned)e.id);
        }
        else
        {
            printf("tssm: coop: movie: the host's movie %u (%s) plays here too; only the host skips it\n",
                   (unsigned)e.id, file->fileName);
            fflush(stdout);
            // Protocol 20 (29): a talk of this game's own closes first (the
            // host's wins); the host's talk followed here goes on after it.
            ztalkbox* act = ztalkbox::get_active();
            if (act != NULL && (xBase*)act != sFollowTalk)
            {
                printf("tssm: coop: talk: this player's own talk %d (%08x) closes: the host's movie %u wins\n",
                       (int)TalkIndex(act), (unsigned)act->id, (unsigned)e.id);
                fflush(stdout);
                sOwnTalk = NULL;
                act->stop_talk();
            }
            sPlayingMovie = e.id;
            sPlayingSeq = e.bits;
            sPlayingAt = now;
            zFMVPlay(file->fileName, 0x90001, 0.1f, 0, true, true);
            sPlayedSeq = e.bits;
            sPlayedMovie = e.id;
            sPlayedAt = iCoopNowNs();
            sPlayingMovie = 0;
            printf("tssm: coop: movie: the host's movie %u is over here (clock ms %llu)\n", (unsigned)e.id,
                   (unsigned long long)(sPlayedAt / kNsPerMs));
        }
        fflush(stdout);
    }
} // namespace

// --- for iCoopWorld.cpp ----------------------------------------------------------------------

void iCoopFlowReset()
{
    sLeftTo = 0;
    sLeftWithGuest = false;
    sHostLeftTo = 0;
    sHostAgain = 0;
    sFollowLoad = 0;
    sArriveLoad = 0;
    sHostShow = NULL;
    sLocalShow = NULL;
    sHostOutSince = 0;
    sHavePartner = false;
    // A host's talk shown here ends with the session (its look only: its
    // links would not run at this player's own pace).
    EndShown("co-op stopped");
    // Protocol 21 (35): the host's copy of the guest's talk ends with the
    // session too (it is the guest's talk); an ask waiting lapses.
    EndLead("co-op stopped");
    sAskTalk = NULL;
    sToldTalk = NULL;
    sStartSent = false;
    sHostTalk = -1;
    sFollowTalk = NULL;
    sOwnTalk = NULL;
    // The host's talk that does something stays its own while it runs: a
    // new session's guest is told of it (HostTalkFrame).
    sPendingShow = NULL;
    sShownTalk = NULL;
    sOpenedCount = 0;
    sHostNoTalkSince = 0;
    sToldMovie = 0;
    sTalkBacklog.clear();
    sTalkBacklogLogged = false;
}

void iCoopFlowOffline()
{
    // No session (it may come back): the host's talk shown here ends, and a
    // copy of this game's own that followed the host's goes on at its own
    // pace (iCoopTalkHold), so nothing waits for the host meanwhile.
    EndShown("the session is gone");
    EndLead("the session is gone");
    sAskTalk = NULL;
    sPendingShow = NULL;
    sShownTalk = NULL;
    sFollowTalk = NULL;
    sOwnTalk = NULL;
    // The host tells its talk that runs again when the guest is back (the
    // queue it went into is gone).
    sToldTalk = NULL;
    sStartSent = false;
}

namespace
{
    // The host: its talk that does something is over. Its stop goes to the
    // guest whenever its start went (sStartSent), even while the guest is not
    // heard from: the guest's copy, and its count of the host's talk, end
    // with it.
    void HostSyncedEnded(const char* how)
    {
        if (sSyncedTalk != NULL && sStartSent && iCoopConnected())
        {
            S32 idx = TalkIndex(sSyncedTalk);
            if (idx >= 0)
            {
                PushTalk(idx, TALK_STOP, sSyncedSteps, 0);
                printf("tssm: coop: talk: talk %d stopped after %u steps; the guest is told (clock ms %llu)%s\n",
                       (int)idx, (unsigned)sSyncedSteps, (unsigned long long)(iCoopNowNs() / kNsPerMs), how);
                fflush(stdout);
            }
        }
        sSyncedTalk = NULL;
        sToldTalk = NULL;
        sStartSent = false;
    }

    // The host: its talk that does something goes to the guest (again, when
    // the guest comes back into the level): its start and its steps so far.
    void TellSynced(U64 now, const char* how)
    {
        S32 idx = TalkIndex(sSyncedTalk);
        if (idx < 0)
        {
            return;
        }
        sToldTalk = sSyncedTalk;
        sStartSent = true;
        PushTalk(idx, TALK_START, sSyncedText, 0);
        // Its answered steps, then the count: steps count up, so the guest
        // clears the answers of the ones between.
        U32 last = 0;
        for (const AnsweredStep& a : sSyncedAnswers)
        {
            PushTalk(idx, TALK_STEP, a.step, a.flags);
            last = a.step;
        }
        if (sSyncedSteps > last)
        {
            PushTalk(idx, TALK_STEP, sSyncedSteps, 0);
        }
        printf("tssm: coop: talk: talk %d (%08x) sent to the guest (clock ms %llu)%s", (int)idx,
               (unsigned)sSyncedTalk->id, (unsigned long long)(now / kNsPerMs), how);
        if (!sSyncedAnswers.empty())
        {
            printf("; with its %u answered step(s), the last %u", (unsigned)sSyncedAnswers.size(), (unsigned)last);
        }
        printf("\n");
        fflush(stdout);
    }

    // TSSM_TEST_COOP_TALK_RETELL=n (tools/coop_test.py talk-retell): the
    // host's first n steps answered yes are each followed at once by the talk
    // told again, as to a guest that comes back into the level while it runs.
    bool RetellTest()
    {
        static S32 left = -1;
        if (left < 0)
        {
            const char* v = getenv("TSSM_TEST_COOP_TALK_RETELL");
            left = v != NULL && atoi(v) > 0 ? atoi(v) : 0;
        }
        if (left <= 0)
        {
            return false;
        }
        left--;
        return true;
    }

    // The host, each frame: its talk that does something ended without its
    // stop (a level reset ends a talk past the stop's hook): the guest is
    // told now. It is told of a talk that runs when it comes into the level
    // (or back into it) after its start.
    void HostTalkFrame(U64 now)
    {
        if (sSyncedTalk != NULL && (ztalkbox*)sSyncedTalk != ztalkbox::get_active())
        {
            HostSyncedEnded(" (it ended without its stop: a level reset)");
        }
        // Protocol 21 (35): the host's copy of the guest's talk is over (its
        // own stop, or a level reset dropped it): what it opened and did not
        // close is closed. Then the guest's newest ask, if the host is free.
        if (sLeadTalk != NULL && !LeadRunning())
        {
            printf("tssm: coop: talk: the guest's talk %d led here is over (clock ms %llu)\n",
                   (int)TalkIndex(sLeadTalk), (unsigned long long)(now / kNsPerMs));
            fflush(stdout);
            if (sOpenedCount > 0)
            {
                CloseOpened();
            }
            sLeadTalk = NULL;
        }
        HostAskFrame(now);
        bool here = PartnerHereNow(now);
        bool cameIn = here && !sPartnerWasHere;
        sPartnerWasHere = here;
        if (sSyncedTalk == NULL || !HostTells(now))
        {
            sToldTalk = NULL; // told again when the guest is back
            return;
        }
        if (sToldTalk == sSyncedTalk && !cameIn)
        {
            return;
        }
        TellSynced(now, cameIn ? " as it comes into the level" : "");
    }

    // The guest: the host's own state has said for a while that it runs no
    // talk this game sees, while its stop never came here (a lost one): the
    // host's talk is over. Else it would stay open here (iCoopFlowTalkBusy
    // for up to 120 s, and a later talk of this game's own on that box with
    // that text taken for the host's).
    void HostTalkOver(bool noTalk, U64 now)
    {
        if (!noTalk || sHostTalk < 0 || sHostTalkStopped)
        {
            return;
        }
        sHostTalkStopped = true;
        sHostStopAt = now;
        printf("tssm: coop: talk: the host's talk %d is over there: its state says it runs no talk (its stop did "
               "not come)\n",
               (int)sHostTalk);
        fflush(stdout);
        if (sPendingShow != NULL && (size_t)sHostTalk < sTalks.size() && sTalks[sHostTalk] == sPendingShow)
        {
            sPendingShow = NULL;
        }
    }

    // The guest, each frame: the host's talk waiting to be shown here, and
    // the host's talk this game follows.
    void GuestTalkFrame(U64 now)
    {
        if (sPendingShow != NULL)
        {
            bool still = sHostTalk >= 0 && (size_t)sHostTalk < sTalks.size() && sTalks[sHostTalk] == sPendingShow &&
                         !sHostTalkStopped && PartnerPresent(now);
            if (!still || sFollowTalk == sPendingShow)
            {
                sPendingShow = NULL;
            }
            else if (now - sPendingAt >= kShowWait && !zGameIsPaused() && globals.cmgr == NULL &&
                     !zCameraIsFlyCamRunning() && globals.player.s != NULL && globals.player.s->Health != 0 &&
                     !iCoopCombatRespawning())
            {
                // Not while this player is down (above): its respawn gives the
                // control back and resets the camera, which would cut into the talk.
                // Protocol 21 (35): a host's talk that only repeats a task does not
                // cut into what this player does either: it also waits while the
                // player is busy, and is not shown here if it ends meanwhile. One
                // that does something wins, as in 29.
                const char* busy = sHostRepeats ? GuestBusyForShow() : NULL;
                if (busy == NULL)
                {
                    StartShown(now);
                }
                else if (!sBusyLogged)
                {
                    sBusyLogged = true;
                    printf("tssm: coop: talk: the host's talk %d only repeats its task; it waits to be shown here: %s\n",
                           (int)sHostTalk, busy);
                    fflush(stdout);
                }
            }
        }
        // The host's own state says, fresh and in this level, whether it runs
        // a talk this game sees (PS_TALK): a stop that never came ends the
        // copy here a moment later, and the host's talk counts as over here
        // (HostTalkOver), whether or not a copy runs here.
        bool fresh = sHavePartner && iCoopAge(now, sPartnerAt) < kStateFresh && globals.sceneCur != NULL &&
                     sPartner.scene == globals.sceneCur->sceneID;
        if (sHostTalk >= 0 && fresh && !(sPartner.flags & PS_TALK))
        {
            if (sHostNoTalkSince == 0)
            {
                sHostNoTalkSince = now;
            }
        }
        else
        {
            sHostNoTalkSince = 0;
        }
        bool noTalk = sHostNoTalkSince != 0 && now - sHostNoTalkSince >= kHostNoTalk && now - sHostTalkAt >= kHostNoTalk;
        if (sFollowTalk == NULL)
        {
            if (ShownRunning() && sPendingShow == NULL)
            {
                EndShown("it is not the host's talk any more");
            }
            HostTalkOver(noTalk, now);
            return;
        }
        bool shown = sFollowTalk == sShownTalk;
        if ((ztalkbox*)sFollowTalk != ztalkbox::get_active())
        {
            // Over here. The host's talk shown here can go without its stop
            // while the host's still runs: this game's level reset
            // (ztalkbox::reset_all, from its own ForceSceneReset or a lost
            // chance with no host to come back beside) drops it past stop().
            // It is shown again (StartShown waits for plain play, closes what
            // the copy opened, and the copy catches up to the host's steps).
            if (shown && !sHostTalkStopped && sPendingShow == NULL && sHostTalk >= 0 &&
                (size_t)sHostTalk < sTalks.size() && sTalks[sHostTalk] == sFollowTalk && PartnerPresent(now))
            {
                printf("tssm: coop: talk: the host's talk %d shown here went without its stop (this game's level "
                       "reset); it is shown again\n",
                       (int)sHostTalk);
                fflush(stdout);
                sPendingShow = sFollowTalk;
                sPendingAt = now;
            }
            sFollowTalk = NULL;
        }
        else if (!PartnerPresent(now))
        {
            if (shown)
            {
                EndShown("the host is gone");
            }
            else
            {
                printf("tssm: coop: talk: the host is gone; this player's talk goes on at its own pace\n");
                fflush(stdout);
                sFollowTalk = NULL;
            }
        }
        else if (sHostTalkStopped && sFollowSteps >= sHostSteps)
        {
            S32 idx = TalkIndex(sFollowTalk);
            xBase* t = sFollowTalk;
            sFollowTalk = NULL;
            printf("tssm: coop: talk: the host's talk %d stopped after %u steps; it stops here too (clock ms "
                   "%llu)\n",
                   (int)idx, (unsigned)sHostSteps, (unsigned long long)(now / kNsPerMs));
            fflush(stdout);
            ((ztalkbox*)t)->stop_talk();
            if (shown)
            {
                CloseOpened();
            }
        }
        else if ((sHostTalkStopped && now - sHostStopAt >= kCatchUpMax) || noTalk)
        {
            const char* why = sHostTalkStopped ? "it did not take the host's steps after its stop"
                                               : "the host's state says it runs no talk";
            if (shown)
            {
                EndShown(why);
            }
            else
            {
                xBase* t = sFollowTalk;
                sFollowTalk = NULL;
                printf("tssm: coop: talk: the host's talk %d followed here ends: %s (clock ms %llu)\n",
                       (int)TalkIndex(t), why, (unsigned long long)(now / kNsPerMs));
                fflush(stdout);
                ((ztalkbox*)t)->stop_talk();
            }
            sHostNoTalkSince = 0;
        }
        HostTalkOver(noTalk, now);
    }
} // namespace

void iCoopFlowFrame(U64 now, const PlayerState* partner, U64 partnerAt)
{
    if (!Guest())
    {
        FlushTalkBacklog();
    }
    if (partner != NULL)
    {
        sPartner = *partner;
        sHavePartner = true;
        sPartnerAt = partnerAt;
    }
    BuildShows();
    // Protocol 20 (29): talks.
    if (Guest())
    {
        GuestTalkFrame(now);
    }
    else
    {
        HostTalkFrame(now);
    }
    if (sHostShow != NULL && globals.cmgr != (zCutsceneMgr*)sHostShow && FlyRunning() != sHostShow)
    {
        sHostShow = NULL; // over
    }
    // The host's show can end there without its end: a level reset (the
    // host's defeat) ends a cutscene the game's own way, past the hook that
    // sends it. The guest cannot skip the host's show, so it would watch it
    // to its end alone. Once the host's own state, fresh (not a stalled host:
    // its state goes stale and this waits), has said for a second that it is
    // in no show, the copy here ends as the host's end would end it.
    if (Guest() && sHostShow != NULL && globals.sceneCur != NULL && sHavePartner &&
        iCoopAge(now, sPartnerAt) < kStateFresh && sPartner.scene == globals.sceneCur->sceneID &&
        !(sPartner.flags & PS_CUTSCENE))
    {
        if (sHostOutSince == 0)
        {
            sHostOutSince = now;
        }
        else if (now - sHostOutSince >= kHostOutOfShow)
        {
            S32 idx = ShowIndex(sHostShow);
            if (globals.cmgr == (zCutsceneMgr*)sHostShow)
            {
                globals.cmgr->stop = 1;
            }
            else if (FlyRunning() == sHostShow)
            {
                zCameraFlyFinishPC();
            }
            printf("tssm: coop: the host's show %d ended there without its end (the host is in no show); it ends "
                   "here too\n",
                   (int)idx);
            fflush(stdout);
            sHostShow = NULL;
            sHostOutSince = 0;
        }
    }
    else
    {
        sHostOutSince = 0;
    }
    // The lead goes stale once the guest is there (or after a while).
    if (sHostLeftTo != 0 && (now - sHostLeftAt > kLeadFresh ||
                             (globals.sceneCur != NULL && globals.sceneCur->sceneID == sHostLeftTo)))
    {
        sHostLeftTo = 0;
        sEndedForLead = false;
        sEndedForLeadLogged = false;
    }
    if (sHostAgain != 0 && (now - sHostAgainAt > kLeadFresh || globals.sceneCur == NULL ||
                            globals.sceneCur->sceneID != sHostAgain))
    {
        sHostAgain = 0;
    }
    // The host has left this level (or loads it again): a cutscene or
    // fly-through playing here ends (as a skip ends it), so this game can go
    // along.
    if (Guest() && (sHostLeftTo != 0 || sHostAgain != 0) && iCoopFollowEnabled())
    {
        if (globals.cmgr != NULL && !globals.cmgr->stop)
        {
            globals.cmgr->stop = 1;
            sEndedForLead = true;
        }
        if (zCameraIsFlyCamRunning())
        {
            zCameraFlyFinishPC();
            sEndedForLead = true;
        }
        if (sEndedForLead && !sEndedForLeadLogged)
        {
            sEndedForLeadLogged = true;
            printf("tssm: coop: the host left the level during a cutscene or fly-through; it ends here too\n");
            fflush(stdout);
        }
    }
}

void iCoopFlowEvent(const GameEvent& e, U64 now)
{
    if (!Guest())
    {
        // Protocol 21 (35): the guest's only flow event, its ask to lead its
        // task talk (the parser takes no other EV_TALK from the guest).
        if (e.type == EV_TALK && e.kind == TALK_ASK)
        {
            HostTalkAsk(e, now);
        }
        return;
    }
    char scene[5];
    SceneText(e.scene, scene);
    if (e.type == EV_LEVEL)
    {
        if (!RateOk(now, &sLevelsThisSecond, kLevelsPerSecond))
        {
            return;
        }
        sHostLeftTo = e.scene;
        sHostLeftAt = now;
        bool again = globals.sceneCur != NULL && globals.sceneCur->sceneID == e.scene;
        if (again)
        {
            sHostAgain = e.scene;
            sHostAgainAt = now;
        }
        printf("tssm: coop: the host is going to %s (EV_LEVEL)%s\n", scene,
               again ? ": it loads this level again" : "");
        fflush(stdout);
        S32 world = 0, task = 0;
        zDispatcher_FindWorldTask(e.scene, world, task);
        if (!iCoopFollowEnabled() || world <= 0)
        {
            // Not going along (following is off in the Co-op tab, or no such
            // level here): the host is told at once, so it does not wait.
            GameEvent r;
            memset(&r, 0, sizeof(r));
            r.type = EV_READY;
            r.scene = globals.sceneCur != NULL && scene_valid(globals.sceneCur->sceneID) ? globals.sceneCur->sceneID
                                                                                          : 0;
            if (r.scene != 0)
            {
                // Another level: the host does not wait for this game. This
                // level (the host loads it again): this game stays as it is,
                // and the host starts at once as if it had loaded it too.
                iCoopPushEvent(r);
            }
            sHostLeftTo = 0;
            sHostAgain = 0;
            printf("tssm: coop: not going along (%s); the host is told\n",
                   world <= 0 ? "not a level of this game" : "following is off");
            fflush(stdout);
        }
        return;
    }
    if (e.type == EV_TALK)
    {
        // A talk's stop always counts: without it the copy here would wait
        // for the host's talk until the host left the level.
        if (e.kind == TALK_STOP || RateOk(now, &sTalksThisSecond, kTalksPerSecond))
        {
            GuestTalkEvent(e, now);
        }
        return;
    }
    if (e.type == EV_MOVIE)
    {
        GuestMovieEvent(e, now);
        return;
    }
    if (e.type != EV_SHOW || !RateOk(now, &sShowsThisSecond, kShowsPerSecond))
    {
        return;
    }
    BuildShows();
    if (globals.sceneCur == NULL || e.scene != globals.sceneCur->sceneID || e.table != sShowHash ||
        e.id >= sShows.size())
    {
        printf("tssm: coop: a show of %s for another level or table was ignored\n", scene);
        fflush(stdout);
        return;
    }
    xBase* b = sShows[e.id];
    bool cutscene = e.kind == SHOW_CUTSCENE_START || e.kind == SHOW_CUTSCENE_END;
    if (cutscene != (b->baseType == eBaseTypeCutsceneMgr))
    {
        printf("tssm: coop: show %d is not a %s here; ignored\n", (int)e.id, cutscene ? "cutscene" : "fly-through");
        fflush(stdout);
        return;
    }
    switch (e.kind)
    {
    case SHOW_CUTSCENE_START:
        if (globals.cmgr == (zCutsceneMgr*)b)
        {
            // The same one already plays here (both games' triggers started
            // it): it is the host's now, so only the host skips it.
            sHostShow = b;
            printf("tssm: coop: the host's cutscene %d: it already plays here\n", (int)e.id);
        }
        else if (globals.cmgr != NULL)
        {
            printf("tssm: coop: the host's cutscene %d starts while one plays here; not started\n", (int)e.id);
        }
        else
        {
            // As the host's game started it (the game's own start event).
            F32 param[4] = { (e.level & SHOWF_PAUSE_MUSIC) ? 0.0f : 1.0f, (e.level & SHOWF_LOAD_NOW) ? 1.0f : 0.0f,
                             0.0f, 0.0f };
            zEntEvent(b, 0xbe, param);
            if (globals.cmgr == (zCutsceneMgr*)b)
            {
                sHostShow = b;
                printf("tssm: coop: the host's cutscene %d plays here too\n", (int)e.id);
            }
            else
            {
                printf("tssm: coop: the host's cutscene %d did not start here\n", (int)e.id);
                // Its start event paused the music before it found it could
                // not play (zCutsceneMgrEventCB), and no end will unpause it.
                if (((zCutsceneMgr*)b)->pausedMusic && globals.cmgr == NULL)
                {
                    ((zCutsceneMgr*)b)->pausedMusic = 0;
                    zMusicUnpause();
                    printf("tssm: coop: the music its start paused plays again\n");
                }
            }
        }
        break;
    case SHOW_CUTSCENE_END:
        // The host's show is over: a later replay of it here that this
        // game's own trigger starts is this player's to skip.
        if (sHostShow == b)
        {
            sHostShow = NULL;
        }
        if (globals.cmgr == (zCutsceneMgr*)b)
        {
            ((zCutsceneMgr*)b)->stop = 1;
            printf("tssm: coop: the host's cutscene %d ended; it ends here too\n", (int)e.id);
        }
        break;
    case SHOW_FLY_START:
        if (FlyRunning() == b)
        {
            // The same one already plays here (a level's opening starts on
            // both together): it is the host's now, so only the host skips it.
            sHostShow = b;
            printf("tssm: coop: the host's fly-through %d: one already plays here\n", (int)e.id);
        }
        else if (zCameraIsFlyCamRunning() || globals.cmgr != NULL)
        {
            printf("tssm: coop: the host's fly-through %d: another show plays here; not started\n", (int)e.id);
        }
        else
        {
            zEntEvent(b, eEventRun);
            if (FlyRunning() == b)
            {
                sHostShow = b;
                printf("tssm: coop: the host's fly-through %d plays here too\n", (int)e.id);
            }
        }
        break;
    case SHOW_FLY_END:
        if (sHostShow == b)
        {
            sHostShow = NULL;
        }
        if (FlyRunning() == b)
        {
            zCameraFlyFinishPC();
            printf("tssm: coop: the host's fly-through %d ended; it ends here too\n", (int)e.id);
        }
        break;
    }
    fflush(stdout);
}

void iCoopFlowSceneExit()
{
    zScene* sc = globals.sceneCur;
    U64 now = iCoopNowNs();
    if (!Guest())
    {
        // What is kept for this level goes before the level change, or not
        // at all (the guest's copy then ends as the host leaves).
        FlushTalkBacklog();
        sTalkBacklog.clear();
        sTalkBacklogLogged = false;
    }
    if (!Guest() && iCoopConnected() && sc != NULL && sc->pendingPortal != NULL && sc->pendingPortal->passet != NULL)
    {
        // The same level too: a task's transport to it, a replay of it or a
        // forced reload is a new visit, and the guest loads it again with it.
        U32 to = sc->pendingPortal->passet->sceneID;
        S32 world = 0, task = 0;
        if (scene_valid(to))
        {
            zDispatcher_FindWorldTask(to, world, task);
        }
        if (world > 0)
        {
            GameEvent e;
            memset(&e, 0, sizeof(e));
            e.type = EV_LEVEL;
            e.scene = to;
            bool here = PartnerHereNow(now);
            if (iCoopPushEvent(e))
            {
                sLeftTo = to;
                sLeftAt = now;
                sLeftWithGuest = here;
                iCoopClearLevelSignal(EV_READY);
                char t[5];
                SceneText(to, t);
                printf("tssm: coop: going to %s; the guest is told (EV_LEVEL)%s\n", t,
                       here ? " and its arrival will be waited for" : "");
                fflush(stdout);
            }
        }
    }
    sShowScene = NULL;
    sShows.clear();
    sTalks.clear();
    sHostShow = NULL;
    sLocalShow = NULL;
    sToldTalk = NULL;
    sStartSent = false;
    sHostTalk = -1;
    sFollowTalk = NULL;
    sOwnTalk = NULL;
}

U32 iCoopFlowHostReloads(U64 now)
{
    if (sHostAgain != 0 && now - sHostAgainAt <= kLeadFresh && globals.sceneCur != NULL &&
        globals.sceneCur->sceneID == sHostAgain)
    {
        return sHostAgain;
    }
    return 0;
}

U32 iCoopFlowHostLeftTo(U64 now)
{
    if (sHostLeftTo != 0 && now - sHostLeftAt <= kLeadFresh)
    {
        return sHostLeftTo;
    }
    return 0;
}

void iCoopFlowFollowIssued(U32 scene, bool lead)
{
    // The host's EV_GO for this level may have come already (it waited for
    // this game no longer): it is kept, the newest wins.
    sFollowLoad = lead ? scene : 0;
    sArriveLoad = scene;
    if (sHostAgain == scene)
    {
        sHostAgain = 0; // this game loads it again now
    }
}

// --- the game's hooks ------------------------------------------------------------------------

void iCoopLevelStartBarrier(U32 scene)
{
    if (!iCoopRunning() || !iCoopConnected())
    {
        sLeftTo = sFollowLoad = sArriveLoad = 0;
        return;
    }
    char t[5];
    SceneText(scene, t);
    U64 waited = 0;
    U64 now = iCoopNowNs();
    if (!Guest())
    {
        if (sLeftTo != scene || now - sLeftAt > kLeadFresh)
        {
            sLeftTo = 0;
            return;
        }
        if (!sLeftWithGuest)
        {
            // The guest was elsewhere (still on its way here, or stalled):
            // not waited for. Its game still follows the EV_LEVEL and then
            // waits for this level's start, so the start is said at once
            // (else it would wait its whole 10 s for an EV_GO never sent).
            sLeftTo = 0;
            GameEvent go;
            memset(&go, 0, sizeof(go));
            go.type = EV_GO;
            go.scene = scene;
            iCoopPushEvent(go);
            printf("tssm: coop: %s is loaded; the guest was not in the last level, so it starts now (EV_GO)\n", t);
            fflush(stdout);
            return;
        }
        sLeftTo = 0;
        printf("tssm: coop: %s is loaded; waiting for the guest's game to load it too\n", t);
        fflush(stdout);
        // Done when the guest has loaded this level, or says it stays where it
        // is (its EV_READY names another level). Meanwhile its game asks for
        // this level's block (protocol 9): the one this game's load reads.
        bool ok = Wait(
            [scene]()
            {
                iCoopStateHostBarrier(scene);
                return iCoopPeerLevelScene(EV_READY) != 0;
            },
            &waited);
        bool stays = ok && iCoopPeerLevelScene(EV_READY) != scene;
        ok = ok && !stays;
        GameEvent e;
        memset(&e, 0, sizeof(e));
        e.type = EV_GO;
        e.scene = scene;
        iCoopPushEvent(e);
        sTogetherScene = scene;
        sTogetherAt = iCoopNowNs();
        if (ok)
        {
            printf("tssm: coop: the guest has loaded %s (waited %d ms); both start it now (EV_GO) at clock ms %llu\n",
                   t, (int)(waited / kNsPerMs), (unsigned long long)(iCoopNowNs() / kNsPerMs));
        }
        else if (stays)
        {
            printf("tssm: coop: the guest stays in its level (following is off); %s starts now\n", t);
        }
        else
        {
            printf("tssm: coop: the guest has not loaded %s after %d ms; starting without waiting longer\n", t,
                   (int)(waited / kNsPerMs));
            iCoopAddNotice("started the level without waiting longer for the other player");
        }
        fflush(stdout);
        return;
    }
    // Protocol 9: a level the host is in, or goes to, starts as the host has
    // it (its level block, iCoopState.cpp): a level change the host leads, a
    // load to follow it or to match it, or a portal of this game's own into
    // the level the host's newest state is in.
    bool lead = sFollowLoad == scene;
    PlayerState host;
    U64 hostAt = 0;
    bool hostThere = lead || sArriveLoad == scene ||
                     (iCoopPeekPartner(&host, &hostAt) && host.scene == scene &&
                      iCoopAge(iCoopNowNs(), hostAt) < 3000 * kNsPerMs);
    sArriveLoad = 0;
    iCoopStateGuestLoad(scene, hostThere, lead);
    if (!lead)
    {
        sFollowLoad = 0;
        return;
    }
    sFollowLoad = 0;
    GameEvent e;
    memset(&e, 0, sizeof(e));
    e.type = EV_READY;
    e.scene = scene;
    iCoopPushEvent(e);
    printf("tssm: coop: %s is loaded; told the host (EV_READY), waiting for its start\n", t);
    fflush(stdout);
    bool ok = Wait([scene]() { return iCoopPeerLevelSignal(EV_GO, scene); }, &waited);
    printf(ok ? "tssm: coop: the host starts %s (EV_GO, waited %d ms) at clock ms %llu\n"
              : "tssm: coop: no start from the host for %s after %d ms; starting anyway at clock ms %llu\n",
           t, (int)(waited / kNsPerMs), (unsigned long long)(iCoopNowNs() / kNsPerMs));
    fflush(stdout);
}

bool iCoopRefusePortal(U32 toScene)
{
    if (!iCoopRunning() || !Guest() || globals.sceneCur == NULL || toScene == globals.sceneCur->sceneID)
    {
        return false;
    }
    U64 now = iCoopNowNs();
    if (!PartnerHereNow(now))
    {
        return false;
    }
    if (now - sRefuseNoticeAt >= kRefuseNoticeEvery)
    {
        sRefuseNoticeAt = now;
        char t[5];
        SceneText(toScene, t);
        printf("tssm: coop: a portal to %s was not taken: the host leads the way to other levels\n", t);
        fflush(stdout);
        iCoopAddNotice("the host leads the way to other levels; this exit is theirs to take");
    }
    // What led here may have taken this player's control for the trip (a
    // challenge pad's warp timer sends ControlOff first and counts on the
    // level change to end it): the trip is not taken, so control comes back.
    if (globals.player.ControlOff & CONTROL_OWNER_EVENT)
    {
        zEntPlayerControlOn(CONTROL_OWNER_EVENT);
        printf("tssm: coop: the control the trip took is given back\n");
        fflush(stdout);
    }
    // The level's own end faded the screen down for this portal (a main
    // task's token: its fade's end sends the player through) and waits
    // there: it comes up now, and the host's level end takes this player
    // along when it comes.
    zScene* sc = globals.sceneCur;
    xScreenFade* fade = (xScreenFade*)sc->baseList[eBaseTypeScreenFade];
    for (U32 i = 0; fade != NULL && i < sc->baseCount[eBaseTypeScreenFade]; i++)
    {
        if (fade[i].state == eScreenFadeStateWait && fade[i].asset != NULL)
        {
            printf(
                "tssm: coop: the screen this exit faded down comes up again (its own wait was %.1f s)\n",
                fade[i].asset->waitTime);
            fflush(stdout);
            fade[i].state = eScreenFadeStateFadeUp;
            fade[i].time_passed = 0.0f;
        }
    }
    return true;
}

namespace
{
    // Whether `event` on `from` leads, through a few of the level's links
    // (timers, scripts, groups, dispatchers, counters, conditions, talk and
    // task boxes), to a TeleportPlayer to a portal into another level. The
    // first step takes only `from`'s links on `event`; later ones every
    // link of what was reached, and a script's timed events.
    bool LeadsAway(xBase* from, U32 event, U32* toScene)
    {
        const S32 kMaxNodes = 32;
        const S32 kMaxDepth = 4;
        xBase* node[kMaxNodes];
        S32 depth[kMaxNodes];
        S32 count = 1;
        node[0] = from;
        depth[0] = 0;
        U32 here = globals.sceneCur->sceneID;
        for (S32 n = 0; n < count; n++)
        {
            xBase* b = node[n];
            // (target, event) pairs this node sends on.
            struct Send
            {
                U32 id;
                U32 ev;
            };
            Send sends[96];
            S32 ns = 0;
            for (S32 i = 0; i < b->linkCount && ns < 96; i++)
            {
                if (n == 0 && b->link[i].srcEvent != event)
                {
                    continue;
                }
                sends[ns].id = b->link[i].dstAssetID;
                sends[ns].ev = b->link[i].dstEvent;
                ns++;
            }
            if (n > 0 && b->baseType == eBaseTypeScript && ((_zScript*)b)->tasset != NULL)
            {
                const xScriptAsset* sa = ((_zScript*)b)->tasset;
                const xScriptEventAsset* se = (const xScriptEventAsset*)(sa + 1);
                for (U32 i = 0; i < sa->eventCount && i < 64 && ns < 96; i++)
                {
                    sends[ns].id = se[i].widget;
                    sends[ns].ev = se[i].paramEvent;
                    ns++;
                }
            }
            if (n > 0 && b->baseType == eBaseTypeGroup && ((xGroup*)b)->asset != NULL)
            {
                xGroup* g = (xGroup*)b;
                for (U32 i = 0; i < g->asset->itemCount && ns < 96; i++)
                {
                    if (g->item != NULL && g->item[i] != NULL)
                    {
                        sends[ns].id = g->item[i]->id;
                        sends[ns].ev = 0;
                        ns++;
                    }
                }
            }
            for (S32 i = 0; i < ns; i++)
            {
                xBase* to = zSceneFindObject(sends[i].id);
                if (to == NULL)
                {
                    continue;
                }
                if (to->baseType == eBaseTypePortal && sends[i].ev == eEventTeleportPlayer &&
                    ((_zPortal*)to)->passet != NULL && ((_zPortal*)to)->passet->sceneID != here)
                {
                    *toScene = ((_zPortal*)to)->passet->sceneID;
                    return true;
                }
                bool carries = to->baseType == eBaseTypeTimer || to->baseType == eBaseTypeScript ||
                               to->baseType == eBaseTypeGroup || to->baseType == eBaseTypeDispatcher ||
                               to->baseType == eBaseTypeCounter || to->baseType == eBaseTypeCond ||
                               to->baseType == eBaseTypeTalkBox || to->baseType == eBaseTypeTaskBox;
                if (!carries || depth[n] + 1 > kMaxDepth || count == kMaxNodes)
                {
                    continue;
                }
                bool seen = false;
                for (S32 k = 0; k < count && !seen; k++)
                {
                    seen = node[k] == to;
                }
                if (!seen)
                {
                    node[count] = to;
                    depth[count] = depth[n] + 1;
                    count++;
                }
            }
        }
        return false;
    }
} // namespace

bool iCoopRefusePadPress(xBase* talk, U32 event)
{
    if (!iCoopRunning() || !Guest() || talk == NULL || globals.sceneCur == NULL)
    {
        return false;
    }
    U64 now = iCoopNowNs();
    U32 to = 0;
    if (!PartnerHereNow(now) || !LeadsAway(talk, event, &to))
    {
        return false;
    }
    if (now - sRefuseNoticeAt >= kRefuseNoticeEvery)
    {
        sRefuseNoticeAt = now;
        char t[5];
        SceneText(to, t);
        printf("tssm: coop: a press on %08x (event %u) that leads to %s was not taken: the host starts other "
               "levels and challenges\n",
               (unsigned)talk->id, (unsigned)event, t);
        fflush(stdout);
        iCoopAddNotice("the host starts challenges and other levels; this pad is theirs to use");
    }
    return true;
}

void iCoopShowCutsceneStart(xBase* mgr, const F32* param)
{
    if (!iCoopRunning())
    {
        return;
    }
    if (Guest() && sHostShow != mgr)
    {
        sLocalShow = mgr;
        sLocalShowAt = iCoopNowNs();
    }
    U8 flags = 0;
    if (param != NULL && param[0] == 0.0f)
    {
        flags |= SHOWF_PAUSE_MUSIC;
    }
    if (param == NULL || param[1] != 0.0f)
    {
        flags |= SHOWF_LOAD_NOW;
    }
    HostShow(iCoopNowNs(), mgr, SHOW_CUTSCENE_START, flags);
}

void iCoopShowCutsceneEnd(xBase* mgr)
{
    if (!iCoopRunning())
    {
        return;
    }
    if (sHostShow == mgr)
    {
        sHostShow = NULL;
    }
    HostShow(iCoopNowNs(), mgr, SHOW_CUTSCENE_END, 0);
}

void iCoopShowFlyStart(xBase* fly)
{
    if (!iCoopRunning() || !zCameraIsFlyCamRunning())
    {
        return;
    }
    if (Guest() && sHostShow != fly)
    {
        sLocalShow = fly;
        sLocalShowAt = iCoopNowNs();
    }
    HostShow(iCoopNowNs(), fly, SHOW_FLY_START, 0);
}

void iCoopShowFlyStop()
{
    if (!iCoopRunning())
    {
        return;
    }
    xBase* fly = FlyRunning();
    if (fly == NULL)
    {
        return;
    }
    if (sHostShow == fly)
    {
        sHostShow = NULL;
    }
    HostShow(iCoopNowNs(), fly, SHOW_FLY_END, 0);
}

bool iCoopMaySkipShow()
{
    if (!iCoopRunning() || !Guest())
    {
        return true;
    }
    U64 now = iCoopNowNs();
    // The show playing here: the host's (it said it started it, and that one
    // plays here), or this game's own.
    xBase* playing = globals.cmgr != NULL ? (xBase*)globals.cmgr : FlyRunning();
    bool hosts = playing != NULL && playing == sHostShow;
    // One this game started by itself a moment ago while the host watches
    // one too (a level's opening, which both start together): the host's
    // word on it may still be on its way, so for that long it counts as the
    // host's.
    bool soon = playing != NULL && playing == sLocalShow && now - sLocalShowAt < 1500 * kNsPerMs &&
                PartnerHereNow(now) && (sPartner.flags & PS_CUTSCENE);
    // Only the host's show is the host's to skip: one that only this game's
    // own trigger started is this player's (the host's skip would not end it).
    if (hosts || soon)
    {
        if (now - sSkipRefusedAt >= 1000 * kNsPerMs)
        {
            sSkipRefusedAt = now;
            printf("tssm: coop: a skip by this player was not taken: the host is watching too and skips for both\n");
            fflush(stdout);
        }
        return false;
    }
    if (playing != NULL && iCoopConnected() && now - sSkipRefusedAt >= 1000 * kNsPerMs)
    {
        sSkipRefusedAt = now;
        printf("tssm: coop: a skip by this player was taken: the show is this game's own\n");
        fflush(stdout);
    }
    return true;
}

bool iCoopNoSave()
{
    if (!iCoopNoAutoSave())
    {
        return false;
    }
    if (iCoopLocalPlayer2())
    {
        printf("tssm: coop: local: a save by hand was refused: Player 2's game does not save\n");
        fflush(stdout);
        iCoopAddNotice("Player 2's game does not save; Player 1's game saves for both");
        return true;
    }
    if (iCoopJoinFromTitle())
    {
        printf("tssm: coop: a save by hand was refused: this game joined from the title, without a save\n");
        fflush(stdout);
        iCoopAddNotice("you joined without a save: this game does not save; the host's game saves for both");
        return true;
    }
    if (iCoopCombatEndPending())
    {
        printf("tssm: coop: a save by hand was refused: the level goes back to this game's own first\n");
        fflush(stdout);
        iCoopAddNotice("the session is over: your level goes back to your own game's first; save again then");
        return true;
    }
    printf("tssm: coop: a save by hand was refused: in co-op only the host's game saves\n");
    fflush(stdout);
    iCoopAddNotice("in co-op only the host's game saves; your save was not written");
    return true;
}

// --- protocol 16: talks (docs/MULTIPLAYER.md 21.3) ---------------------------------------------

void iCoopTalkStarting(xBase* talk)
{
    if (talk == NULL || sStartingShown || sStartingLead)
    {
        return;
    }
    // Protocol 21 (35), the host: a start of its own ends its copy of the
    // guest's talk likewise (its look closed; the new talk is the host's own).
    if (sLeadTalk != NULL && (talk == sLeadTalk || (xBase*)ztalkbox::get_active() == sLeadTalk))
    {
        if (sOpenedCount > 0)
        {
            CloseOpened();
        }
        printf("tssm: coop: talk: the guest's talk %d led here ends: a talk of this game's own starts\n",
               (int)TalkIndex(sLeadTalk));
        fflush(stdout);
        sLeadTalk = NULL;
    }
    // A start of this game's own ends the host's talk shown here: on the
    // same box its stop just ran; another box's start drops it past its stop
    // (activate). What it opened and did not close is closed now, before the
    // new talk opens its own (StartShown opens it again if the host's talk
    // comes back).
    if (sShownTalk != NULL && sOpenedCount > 0 &&
        (talk == sShownTalk || (xBase*)ztalkbox::get_active() == sShownTalk))
    {
        CloseOpened();
    }
    // Protocol 20 (29): a start of this game's own on the box the host's
    // talk was shown on: its links are this game's own again.
    if (talk == sShownTalk)
    {
        sShownTalk = NULL;
        sOpenedCount = 0;
    }
}

void iCoopTalkStarted(xBase* talk, const char* text, const void* cb)
{
    if (!iCoopRunning() || talk == NULL)
    {
        return;
    }
    U64 now = iCoopNowNs();
    S32 idx = TalkIndex(talk);
    if (idx < 0)
    {
        return;
    }
    if (!Guest())
    {
        // The talk the guest sees is still the synced one: this start took
        // its place without its stop (start_talk's activate drops another
        // box's talk past stop()). Its stop goes now, before anything of the
        // new one.
        if (sSyncedTalk != NULL)
        {
            HostSyncedEnded(" (another talk took its place)");
        }
        // Protocol 20 (29): only a talk that does something goes to the
        // guest (HostTalkFrame tells it, now or when the guest comes in).
        sToldTalk = NULL;
        sSyncedTalk = NULL;
        sStartSent = false;
        sSyncedSteps = 0;
        sSyncedAnswers.clear();
        char why[96];
        U32 tid = TextIdOf(text);
        if (sStartingLead && talk == sLeadTalk)
        {
            // Protocol 21 (35): the guest's task talk, led here: the guest's
            // own copy follows this one's pace.
            printf("tssm: coop: talk: talk %d (%08x, text %08x) is the guest's task talk, led here; the guest sees "
                   "it\n",
                   (int)idx, (unsigned)talk->id, (unsigned)tid);
            fflush(stdout);
            sSyncedTalk = talk;
            sSyncedText = tid;
            sPartnerWasHere = PartnerHereNow(now);
            HostTalkFrame(now);
            return;
        }
        // Protocol 21 (35): a task's talk that only repeats the task goes to
        // the guest too (the owner, 2026-12-08: "Share reminder talks").
        TalkShare share = TalkSharing(talk, text, RunningTask(talk, cb), why, sizeof(why));
        if (share == SHARE_NONE)
        {
            printf("tssm: coop: talk: talk %d (%08x, text %08x) only chats; it stays this game's own\n", (int)idx,
                   (unsigned)talk->id, (unsigned)tid);
            fflush(stdout);
            return;
        }
        printf("tssm: coop: talk: talk %d (%08x, text %08x) %s (%s); the guest sees it\n", (int)idx,
               (unsigned)talk->id, (unsigned)tid, share == SHARE_DOES ? "does something" : "is shared", why);
        fflush(stdout);
        sSyncedTalk = talk;
        sSyncedText = tid;
        sPartnerWasHere = PartnerHereNow(now);
        HostTalkFrame(now);
        return;
    }
    sOwnTalk = NULL;
    if (sStartingShown && talk == sShownTalk)
    {
        Follow(talk, (int)idx,
               sHostSteps > 0 ? "is shown here (no copy of its own ran); it catches up"
                              : "is shown here (no copy of its own ran)",
               sHostText);
        return;
    }
    sFollowTalk = NULL;
    sOwnText = TextIdOf(text);
    if (!iCoopConnected())
    {
        return;
    }
    if (sHostTalk == idx && !sHostTalkStopped && (sHostText == 0 || sHostText == sOwnText))
    {
        Follow(talk, (int)idx, sHostSteps > 0 ? "started here late; it catches up" : "started here too", sOwnText);
        sPendingShow = NULL;
        return;
    }
    if (sHostTalk >= 0 && (size_t)sHostTalk < sTalks.size() && !sHostTalkStopped && PartnerHereNow(now) &&
        sPendingShow == NULL && sShownTalk != NULL && sTalks[sHostTalk] == sShownTalk && talk != sShownTalk)
    {
        // This game's own talk took the place of the host's shown here: the
        // host's comes back (its own closes then).
        sPendingShow = sShownTalk;
        sPendingAt = now - kShowWait;
    }
    // A talk of this game's own that does something may be the host's: its
    // word may still be on its way (a level's opening starts the same talk on
    // both), so it waits a moment. One that only chats is this game's own.
    char why[96];
    TalkShare share = TalkSharing(talk, text, RunningTask(talk, cb), why, sizeof(why));
    if (share != SHARE_NONE)
    {
        sOwnTalk = talk;
        sOwnTalkAt = now;
    }
    // Protocol 21 (35): a task's talk of this game's own that only repeats
    // the task is shared too: the host is asked to lead it, and its start
    // (TALK_START, within the wait above) makes this copy follow its pace. A
    // host that is busy leaves it this game's own, as before.
    if (share == SHARE_TASK && sOwnText != 0 && PartnerHereNow(now) && globals.sceneCur != NULL &&
        scene_valid(globals.sceneCur->sceneID))
    {
        GameEvent e;
        memset(&e, 0, sizeof(e));
        e.type = EV_TALK;
        e.scene = globals.sceneCur->sceneID;
        e.table = sTalkHash;
        e.id = (U16)idx;
        e.kind = TALK_ASK;
        e.bits = sOwnText;
        bool sent = iCoopPushEvent(e);
        if (sent)
        {
            sAskedTalk = talk;
            sAskedText = sOwnText;
            sAskedAt = now;
            sAskedEndAt = 0;
        }
        printf("tssm: coop: talk: talk %d (%08x, text %08x) is shared (%s); the host is asked to lead it%s (clock "
               "ms %llu)\n",
               (int)idx, (unsigned)talk->id, (unsigned)sOwnText, why, sent ? "" : ": the queue is full, not sent",
               (unsigned long long)(now / kNsPerMs));
        fflush(stdout);
    }
}

void iCoopTalkStopped(xBase* talk)
{
    if (!iCoopRunning() || talk == NULL)
    {
        return;
    }
    if (!Guest())
    {
        if (talk == sSyncedTalk)
        {
            HostSyncedEnded("");
        }
        return;
    }
    if (talk == sFollowTalk)
    {
        printf("tssm: coop: talk: the host's talk %d ended here after %u steps (clock ms %llu)\n",
               (int)TalkIndex(talk), (unsigned)sFollowSteps, (unsigned long long)(iCoopNowNs() / kNsPerMs));
        fflush(stdout);
        sFollowTalk = NULL;
    }
    if (talk == sOwnTalk)
    {
        sOwnTalk = NULL;
    }
    if (talk == sAskedTalk && sAskedEndAt == 0)
    {
        sAskedEndAt = iCoopNowNs() | 1;
    }
}

S32 iCoopTalkHold(xBase* talk, U8* answer)
{
    if (talk == NULL)
    {
        return 0;
    }
    if (!iCoopRunning() || !Guest() || !iCoopConnected())
    {
        // The host's talk shown here (only a guest's game shows one) stays
        // held until co-op's frame ends it (EndShown): the guest's own
        // buttons do not move it on meanwhile.
        return talk == sShownTalk ? 1 : 0;
    }
    U64 now = iCoopNowNs();
    if (talk == sFollowTalk)
    {
        if (sFollowSteps < sHostSteps)
        {
            sFollowSteps++;
            *answer = TalkAnswerOf(sHostAnswers, sFollowSteps);
            return 2;
        }
        return 1;
    }
    if (talk == sShownTalk)
    {
        return 1; // the host's, between its steps and its end here
    }
    if (talk == sOwnTalk)
    {
        if (now - sOwnTalkAt < kOwnTalkWait && PartnerHereNow(now))
        {
            return 1;
        }
        sOwnTalk = NULL; // this player's own
    }
    return 0;
}

void iCoopTalkStepped(xBase* talk, bool yes, bool quit)
{
    if (!iCoopRunning() || Guest() || talk == NULL || talk != sSyncedTalk || sSyncedSteps >= kMaxTalkSteps)
    {
        return;
    }
    sSyncedSteps++;
    const U8 flags = (U8)((yes ? TALKF_YES : 0) | (quit ? TALKF_QUIT : 0));
    if (flags != 0)
    {
        sSyncedAnswers.push_back({ sSyncedSteps, flags }); // also before the guest is told
    }
    S32 idx = TalkIndex(talk);
    if (!sStartSent || idx < 0 || !iCoopConnected())
    {
        return;
    }
    PushTalk(idx, TALK_STEP, sSyncedSteps, flags);
    if (yes && RetellTest())
    {
        printf("tssm: coop: talk (test): talk %d is told again at once after its step %u answered yes "
               "(TSSM_TEST_COOP_TALK_RETELL)\n",
               (int)idx, (unsigned)sSyncedSteps);
        fflush(stdout);
        TellSynced(iCoopNowNs(), " again (test)");
    }
}

// sShownTalk is only ever set on a guest (StartShown), and it stays set
// until its copy has ended (EndShown, a start of this game's own on the box,
// a level change, co-op's reset): so a copy that ends because co-op stopped
// or the session went still sends only its look, in its own stop too.
//
// Protocol 21 (35): the host's copy of the guest's task talk (sLeadTalk, only
// ever set on the host) is held and filtered the same way.
bool iCoopTalkShown(xBase* talk)
{
    return talk != NULL && (talk == sShownTalk || talk == sLeadTalk);
}

bool iCoopTalkShownEvent(xBase* origin, U32 event)
{
    if (origin == NULL || (origin != sShownTalk && origin != sLeadTalk))
    {
        return false;
    }
    // Its own handler does nothing for these (TalkBox_On*, pad presses); its
    // links: only its look and sound. What else it does comes from the host
    // (its world through the state table, moves and tokens with its
    // progress, its movies and cutscenes).
    if (!xBaseIsEnabled(origin))
    {
        return true;
    }
    for (S32 i = 0; i < origin->linkCount; i++)
    {
        const xLinkAsset& l = origin->link[i];
        if (l.srcEvent != event || (l.chkAssetID != 0 && l.chkAssetID != origin->id))
        {
            continue;
        }
        xBase* to = zSceneFindObject(l.dstAssetID);
        if (to == NULL)
        {
            continue;
        }
        if (!TalkLooks(to, l.dstEvent))
        {
            if (sNotRunLogged < 16)
            {
                sNotRunLogged++;
                printf("tssm: coop: talk: %s does not send event %u to %08x here (event %u)\n",
                       origin == sLeadTalk ? "the guest's talk led here" : "the host's talk shown here",
                       (unsigned)l.dstEvent, (unsigned)l.dstAssetID, (unsigned)event);
                fflush(stdout);
            }
            continue;
        }
        NoteOpened(to, l.dstEvent, l.paramWidgetAssetID);
        xBase* w = NULL;
        if (l.paramWidgetAssetID)
        {
            w = zSceneFindObject(l.paramWidgetAssetID);
            if (w == NULL)
            {
                w = (xBase*)xSTFindAsset(l.paramWidgetAssetID, NULL);
            }
        }
        zEntEvent(origin, event, to, l.dstEvent, l.param, w, l.paramWidgetAssetID, FE_NO);
    }
    return true;
}

bool iCoopFlowHostTalkShown()
{
    // PS_TALK: also while the guest is not heard from for a moment (its copy
    // there keeps going; the start and stop it gets are sStartSent's).
    return !Guest() && sStartSent && sSyncedTalk != NULL && (ztalkbox*)sSyncedTalk == ztalkbox::get_active() &&
           iCoopConnected();
}

bool iCoopFlowTalkBusy(U64 now)
{
    if (ztalkbox::get_active() != NULL)
    {
        return true;
    }
    return Guest() && sHostTalk >= 0 && !sHostTalkStopped && PartnerHereNow(now) &&
           now - sHostTalkAt < 120000 * kNsPerMs;
}

// --- protocol 16: story movies (docs/MULTIPLAYER.md 21.4) --------------------------------------

bool iCoopMovieSkipStart(U32 movie)
{
    if (!iCoopRunning())
    {
        return false;
    }
    U64 now = iCoopNowNs();
    if (!Guest())
    {
        sToldMovie = 0;
        if (HostTells(now) && movie != 0 && movie < kMaxMovies)
        {
            GameEvent e;
            memset(&e, 0, sizeof(e));
            e.type = EV_MOVIE;
            e.scene = globals.sceneCur->sceneID;
            e.id = (U16)movie;
            e.kind = MOVIE_START;
            if (iCoopPushEvent(e))
            {
                sToldMovie = movie;
                printf("tssm: coop: movie: movie %u sent to the guest\n", (unsigned)movie);
                fflush(stdout);
            }
        }
        return false;
    }
    // A guest's own script starts the movie it just watched as the host's
    // (both levels run the same scripts; the host's word came first).
    if (iCoopConnected() && movie == sPlayedMovie && sPlayedAt != 0 && now - sPlayedAt < 10000 * kNsPerMs)
    {
        printf("tssm: coop: movie: this game's own start of movie %u was not played: it just played with the "
               "host's\n",
               (unsigned)movie);
        fflush(stdout);
        sPlayedAt = 0;
        return true;
    }
    printf("tssm: coop: movie: this player's own start of movie %u plays (clock ms %llu)\n", (unsigned)movie,
           (unsigned long long)(now / kNsPerMs));
    fflush(stdout);
    sPlayingMovie = movie;
    sPlayingSeq = 0;
    sPlayingAt = now;
    sOwnMovieTalks = iCoopHostTalkStarts();
    U32 id = 0;
    bool playing = false;
    iCoopHostMovie(&id, &sOwnMovieSeq, &playing);
    return false;
}

void iCoopMovieStopped(U32 movie)
{
    if (!iCoopRunning())
    {
        return;
    }
    if (!Guest())
    {
        if (sToldMovie == movie && movie != 0 && iCoopConnected() && globals.sceneCur != NULL &&
            scene_valid(globals.sceneCur->sceneID))
        {
            GameEvent e;
            memset(&e, 0, sizeof(e));
            e.type = EV_MOVIE;
            e.scene = globals.sceneCur->sceneID;
            e.id = (U16)movie;
            e.kind = MOVIE_STOP;
            iCoopPushEvent(e);
            printf("tssm: coop: movie: movie %u is over; the guest is told (clock ms %llu)\n", (unsigned)movie,
                   (unsigned long long)(iCoopNowNs() / kNsPerMs));
            fflush(stdout);
        }
        sToldMovie = 0;
        return;
    }
    if (sPlayingMovie == movie && sPlayingSeq != 0)
    {
        // This game's own start turned out to be the host's movie.
        sPlayedSeq = sPlayingSeq;
        sPlayedMovie = movie;
        sPlayedAt = iCoopNowNs();
    }
    else if (sPlayingMovie == movie && movie != 0)
    {
        printf("tssm: coop: movie: this player's own movie %u is over (clock ms %llu)\n", (unsigned)movie,
               (unsigned long long)(iCoopNowNs() / kNsPerMs));
        fflush(stdout);
    }
    sPlayingMovie = 0;
    sPlayingSeq = 0;
}

namespace
{
    // The guest: whether the dispatcher movie playing here is the host's,
    // taking this game's own start as the host's once the host's word for the
    // same movie comes.
    bool HostsMovie()
    {
        if (!iCoopRunning() || !Guest() || sPlayingMovie == 0)
        {
            return false;
        }
        U32 id = 0, seq = 0;
        bool playing = false;
        iCoopHostMovie(&id, &seq, &playing);
        if (sPlayingSeq == 0 && playing && id == sPlayingMovie && seq != sPlayedSeq)
        {
            sPlayingSeq = seq;
            printf("tssm: coop: movie: movie %u playing here is the host's too; only the host skips it\n",
                   (unsigned)id);
            fflush(stdout);
        }
        return sPlayingSeq != 0;
    }
} // namespace

bool iCoopMovieSkipRefused()
{
    if (!iCoopRunning() || !Guest() || sPlayingMovie == 0)
    {
        return false;
    }
    U64 now = iCoopNowNs();
    // This game's own start a moment ago while the host is in this level:
    // the host's word on the same movie may still be coming.
    bool soon = sPlayingSeq == 0 && now - sPlayingAt < 1500 * kNsPerMs && PartnerHereNow(now);
    if (HostsMovie() || soon)
    {
        if (now - sMovieRefusedAt >= 1000 * kNsPerMs)
        {
            sMovieRefusedAt = now;
            printf("tssm: coop: movie: a skip by this player was not taken: the host skips the movie for both\n");
            fflush(stdout);
        }
        return true;
    }
    return false;
}

bool iCoopMovieFollowsHost()
{
    return HostsMovie();
}

namespace
{
    // The guest's own movie: whether the host's talk start `e` only repeats
    // a task here (as GuestTalkEvent finds it), so does not end the movie.
    bool MovieTalkOnlyRepeats(const GameEvent& e)
    {
        BuildShows();
        if (globals.sceneCur == NULL || e.scene != globals.sceneCur->sceneID || e.table != sTalkHash ||
            e.id >= sTalks.size() || !HostTalkOnlyRepeats(sTalks[e.id], e.bits))
        {
            return false;
        }
        printf("tssm: coop: movie: the host's talk %d (%08x, text %08x) only repeats its task: this player's own "
               "movie %u plays on (clock ms %llu)\n",
               (int)e.id, (unsigned)sTalks[e.id]->id, (unsigned)e.bits, (unsigned)sPlayingMovie,
               (unsigned long long)(iCoopNowNs() / kNsPerMs));
        fflush(stdout);
        return true;
    }
} // namespace

bool iCoopMovieCut()
{
    if (!HostsMovie())
    {
        // Protocol 20 (29): this game's own movie ends when the host's talk
        // that does something, or another movie of the host's, starts after
        // it (the host's wins; it plays here next). Protocol 21 (35): a
        // host's talk that only repeats a task does not cut into it; it waits
        // (GuestTalkFrame) and is shown after the movie if it still runs.
        if (iCoopRunning() && Guest() && sPlayingMovie != 0 && iCoopConnected())
        {
            U32 id = 0, seq = 0;
            bool playing = false;
            iCoopHostMovie(&id, &seq, &playing);
            bool talk = false;
            const U32 starts = iCoopHostTalkStarts();
            while (sOwnMovieTalks != starts && !talk)
            {
                GameEvent e;
                talk = !iCoopHostTalkStart(sOwnMovieTalks, &e) || !MovieTalkOnlyRepeats(e);
                if (!talk)
                {
                    sOwnMovieTalks++;
                }
            }
            bool movie = playing && seq != sOwnMovieSeq && id != sPlayingMovie;
            if (talk || movie)
            {
                printf("tssm: coop: movie: this player's own movie %u ends: the host's %s wins (clock ms %llu)\n",
                       (unsigned)sPlayingMovie, talk ? "talk" : "movie",
                       (unsigned long long)(iCoopNowNs() / kNsPerMs));
                fflush(stdout);
                return true;
            }
        }
        return false;
    }
    if (!iCoopConnected())
    {
        // The session went: the movie plays on as this player's own.
        sPlayingSeq = 0;
        return false;
    }
    U32 id = 0, seq = 0;
    bool playing = false;
    iCoopHostMovie(&id, &seq, &playing);
    if (playing && seq == sPlayingSeq)
    {
        return false;
    }
    printf("tssm: coop: movie: the host's movie %u ended there (played out or skipped); it ends here too (clock ms "
           "%llu)\n",
           (unsigned)sPlayingMovie, (unsigned long long)(iCoopNowNs() / kNsPerMs));
    fflush(stdout);
    return true;
}
