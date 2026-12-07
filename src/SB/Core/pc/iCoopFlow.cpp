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
#include "zTalkBox.h"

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

    void BuildShows()
    {
        zScene* sc = globals.sceneCur;
        if (sc == sShowScene && sc != NULL && sc->sceneID == sShowSceneId)
        {
            return;
        }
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
    U8 sHostAnswers[64];
    bool sHostTalkStopped;
    U64 sHostTalkAt;
    // Guest: the talk box here that follows the host's (the same one), and
    // the steps it took; a talk of its own that started a moment ago.
    xBase* sFollowTalk;
    U32 sFollowSteps;
    xBase* sOwnTalk;
    U64 sOwnTalkAt;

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

    bool PartnerHereNow(U64 now)
    {
        return iCoopConnected() && sHavePartner && globals.sceneCur != NULL &&
               sPartner.scene == globals.sceneCur->sceneID && iCoopAge(now, sPartnerAt) < 3000 * kNsPerMs;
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

    // The host: the guest is in this level, or arriving with it.
    bool HostTells(U64 now)
    {
        if (Guest() || !iCoopConnected() || globals.sceneCur == NULL || !scene_valid(globals.sceneCur->sceneID))
        {
            return false;
        }
        bool arriving = globals.sceneCur->sceneID == sTogetherScene && now - sTogetherAt < 15000 * kNsPerMs;
        return PartnerHereNow(now) || arriving;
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

    void PushTalk(S32 idx, U8 kind, U32 step, U8 answer)
    {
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

    void Follow(xBase* talk, S32 idx, const char* how)
    {
        sFollowTalk = talk;
        sFollowSteps = 0;
        sOwnTalk = NULL;
        printf("tssm: coop: talk: the host's talk %d (%08x) %s; its pace is the host's\n", (int)idx,
               (unsigned)talk->id, how);
        fflush(stdout);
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
            sHostTalk = (S32)e.id;
            sHostSteps = 0;
            sHostTalkStopped = false;
            sHostTalkAt = iCoopNowNs();
            memset(sHostAnswers, 0, sizeof(sHostAnswers));
            if (sFollowTalk != NULL && sFollowTalk != talk)
            {
                sFollowTalk = NULL; // the host's last one is over there
            }
            if ((ztalkbox*)talk == ztalkbox::get_active())
            {
                Follow(talk, (int)e.id, "plays here too");
            }
            else
            {
                printf("tssm: coop: talk: the host's talk %d (%08x) started; not here (yet)\n", (int)e.id,
                       (unsigned)talk->id);
                fflush(stdout);
            }
            break;
        case TALK_STEP:
            if (sHostTalk == (S32)e.id && !sHostTalkStopped && e.bits > sHostSteps)
            {
                // Steps the host folded into this one had no answer.
                for (U32 s = sHostSteps + 1; s < e.bits && s < sHostSteps + 64; s++)
                {
                    sHostAnswers[s & 63] = 0;
                }
                sHostSteps = e.bits;
                sHostAnswers[e.bits & 63] = e.level;
            }
            break;
        case TALK_STOP:
            if (sHostTalk == (S32)e.id)
            {
                sHostTalkStopped = true;
                if (e.bits > sHostSteps)
                {
                    for (U32 s = sHostSteps + 1; s <= e.bits && s < sHostSteps + 64; s++)
                    {
                        sHostAnswers[s & 63] = 0;
                    }
                    sHostSteps = e.bits;
                }
                printf("tssm: coop: talk: the host's talk %d stopped there after %u steps\n", (int)e.id,
                       (unsigned)e.bits);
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
    sToldTalk = NULL;
    sHostTalk = -1;
    sFollowTalk = NULL;
    sOwnTalk = NULL;
    sToldMovie = 0;
    sTalkBacklog.clear();
    sTalkBacklogLogged = false;
}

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
    // Protocol 16 (21.3): the host's talk that this game follows.
    if (Guest() && sFollowTalk != NULL)
    {
        bool hostGone = !PartnerHereNow(now);
        if ((ztalkbox*)sFollowTalk != ztalkbox::get_active())
        {
            sFollowTalk = NULL; // over here
        }
        else if (hostGone)
        {
            printf("tssm: coop: talk: the host is gone; this player's talk goes on at its own pace\n");
            fflush(stdout);
            sFollowTalk = NULL;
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
        }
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

void iCoopTalkStarted(xBase* talk)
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
        sToldTalk = NULL;
        if (HostTells(now))
        {
            sToldTalk = talk;
            sToldSteps = 0;
            PushTalk(idx, TALK_START, 0, 0);
            printf("tssm: coop: talk: talk %d (%08x) sent to the guest (clock ms %llu)\n", (int)idx,
                   (unsigned)talk->id, (unsigned long long)(now / kNsPerMs));
            fflush(stdout);
        }
        return;
    }
    sFollowTalk = NULL;
    sOwnTalk = NULL;
    if (!iCoopConnected())
    {
        return;
    }
    if (sHostTalk == idx && !sHostTalkStopped)
    {
        Follow(talk, (int)idx, sHostSteps > 0 ? "started here late; it catches up" : "started here too");
        return;
    }
    // Maybe the host's: its word may still be on its way (a level's opening
    // starts the same talk on both).
    sOwnTalk = talk;
    sOwnTalkAt = now;
}

void iCoopTalkStopped(xBase* talk)
{
    if (!iCoopRunning() || talk == NULL)
    {
        return;
    }
    if (!Guest())
    {
        if (talk == sToldTalk)
        {
            S32 idx = TalkIndex(talk);
            if (idx >= 0 && iCoopConnected())
            {
                PushTalk(idx, TALK_STOP, sToldSteps, 0);
                printf("tssm: coop: talk: talk %d stopped after %u steps; the guest is told (clock ms %llu)\n",
                       (int)idx, (unsigned)sToldSteps, (unsigned long long)(iCoopNowNs() / kNsPerMs));
                fflush(stdout);
            }
            sToldTalk = NULL;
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
}

S32 iCoopTalkHold(xBase* talk, U8* answer)
{
    if (!iCoopRunning() || !Guest() || talk == NULL)
    {
        return 0;
    }
    U64 now = iCoopNowNs();
    if (talk == sFollowTalk)
    {
        if (sFollowSteps < sHostSteps)
        {
            sFollowSteps++;
            *answer = sHostAnswers[sFollowSteps & 63];
            return 2;
        }
        return 1;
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
    if (!iCoopRunning() || Guest() || talk == NULL || talk != sToldTalk)
    {
        return;
    }
    S32 idx = TalkIndex(talk);
    if (idx < 0 || sToldSteps >= kMaxTalkSteps || !iCoopConnected())
    {
        return;
    }
    sToldSteps++;
    PushTalk(idx, TALK_STEP, sToldSteps, (U8)((yes ? TALKF_YES : 0) | (quit ? TALKF_QUIT : 0)));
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
    sPlayingMovie = movie;
    sPlayingSeq = 0;
    sPlayingAt = now;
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

bool iCoopMovieCut()
{
    if (!HostsMovie())
    {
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
