// PC-only: Join level from the title (docs/MULTIPLAYER.md 15.6). Compiled
// with the game units.
//
// A guest at the title screen, in a session with a host that plays a level,
// presses Join level in the Co-op tab. It has no save of its own in the
// session:
//   1. it asks the host (EV_JOIN_REQ) for two parts of its save as it is
//      now: the progress ('PLYR': tokens, shiny objects, chests, moves) and
//      the menu counters ('CNTR': the task list). The host's game thread
//      makes them with the game's own save into its buffer, the buffer put
//      back as it was after, and its I/O thread sends them (SAVE_PART) until
//      the guest says they came; it answers only while the guest's newest
//      state says it is at its title, at most one request a quarter second.
//      The guest waits 5 s at most (10 while the host's game reports a
//      stall), and a request left behind (the title left another way) is
//      dropped;
//   2. it checks them (every value in the game's ranges, the task counters
//      laid out as this game's, the host's cheats left out) and leaves the
//      title the way the game's New Game does when the player picks not to
//      save: no save slot, autosave off and its slot forgotten, the save
//      buffer as empty as the title left it. A portal of co-op's own takes it
//      to the host's level (zMenuLoop turns a portal into play);
//   3. between the level's load and its start (iCoopGameStart) the two parts
//      go into the buffer, and the level's block comes from the host as at
//      every arrival (iCoopLevelStartBarrier), so zSceneLoad loads the host's
//      progress, task list and level;
//   4. the arrival is a follow's: put beside the host, nothing of it kept.
//      The run is marked "joined from the title": until the game is back at
//      the title it never saves or autosaves, connected or not;
//   5. when the session is over for good (the minute of joining again gone
//      by, the host gone, a kick, Leave), the game goes back to the title,
//      and the tab says why.
//
// Network values: the parts' request number (only the one this game waits
// on is taken, by the I/O thread), their scene (A-Z 0-9 by the parser, and a
// level of this game's own), the progress's every value and the counters'
// every state and count (plyr_check, cntr_check), and the counters' layout
// hash (this game's own). The host's state's scene and its title flag
// (checked by the parser) only choose what the button says. Nothing from the
// network is a pointer, a size or an index.

#include "iCoop.h"
#include "iCoopInternal.h"
#include "iCoopWorldInternal.h"

#include "xsavegame.h"
#include "zDispatcher.h"
#include "zGame.h"
#include "zGameState.h"
#include "zGlobals.h"
#include "zPortal.h"
#include "zSaveLoad.h"
#include "zScene.h"

#include <stdio.h>
#include <string.h>

using namespace iNet;

namespace
{
    const U64 kNsPerMs = 1000000ull;
    const U64 kAskWait = 5000 * kNsPerMs; // the guest waits this long for the parts
    const U64 kAskWaitStalled = 10000 * kNsPerMs; // and this long while the host's game reports a stall
    const U64 kHostFresh = 3000 * kNsPerMs; // the host's newest state says where it is for this long
    const U64 kServeEvery = 250 * kNsPerMs; // the host makes the parts at most this often
    const U64 kRequestFor = 10000 * kNsPerMs; // an older request is not answered: the guest gave up on it
    const U64 kBackEvery = 2000 * kNsPerMs; // back to the title: asked again this often until it happens
    const S32 kJoinLogged = 24; // the host's lines about the guest's requests, a session

    // The tab's words (constant text).
    const char* const kHostAtTitle = "The host is at the title. This lights up when they are in a level.";
    const char* const kHostWaiting = "Waiting for the host's game...";
    const char* const kHostUnknown = "The host's level can't be loaded by this game.";
    const char* const kNoReach = "Couldn't reach the host's game. Try again.";
    const char* const kRefused = "The host's game sent progress this game can't use (its log says why). Try again.";
    const char* const kStopped = "Join level stopped: a menu of the title was opened. Try again.";
    const char* const kEnded = "The session ended. Your game wasn't saved (you joined without a save).";

    enum JoinState
    {
        JS_IDLE,
        JS_ASKING, // the request is out; the parts are awaited
        JS_LEAVING, // the parts were taken and the portal is set; until the level's load
    };

    // Guest.
    JoinState sState;
    U16 sNextReq;
    U16 sReq;
    U64 sAskAt;
    SavePart sPlyr, sCntr; // the parts taken (the progress checked and cleaned), for iCoopGameStart
    U32 sScene; // the level the portal goes to
    bool sFromTitle; // the run joined from the title
    bool sBackDue; // its session is over: back to the title
    U64 sBackAskedAt;
    bool sArrived; // its first frame in the host's level was logged
    const char* sNote; // the tab's line: the last try's or session's outcome
    xPortalAsset sPortalAsset;
    _zPortal sPortal;
    // Host: the guest's newest request not answered yet.
    U32 sReqScene;
    U16 sReqId;
    U64 sReqAt;
    bool sReqPending;
    U64 sServedAt;
    S32 sJoinLogged;

    void SceneText(U32 id, char out[5])
    {
        for (int i = 0; i < 4; i++)
        {
            char c = (char)(id >> (24 - 8 * i));
            out[i] = ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) ? c : '?';
        }
        out[4] = '\0';
    }

    bool KnownLevel(U32 scene)
    {
        if (!scene_valid(scene))
        {
            return false;
        }
        S32 world = 0, task = 0;
        zDispatcher_FindWorldTask(scene, world, task);
        return world > 0;
    }

    // The title screen itself: none of its load, save or options screens
    // open, and no way out of it under way.
    bool AtTitle()
    {
        zScene* sc = globals.sceneCur;
        return gGameMode == eGameMode_Title && sc != NULL && sc->pendingPortal == NULL;
    }

    bool Guest()
    {
        return iCoopRunning() && iCoopLocalSlot() == 1;
    }

    void LogMoves(const char* what, const PlyrValues& v)
    {
        printf("%s: tokens %u, shiny objects %u, chests %u, upgrade points spent %d, moves %u %u %u %u %u %u %u %u, "
               "health %u %u\n",
               what, (unsigned)v.tokens, (unsigned)v.shiny, (unsigned)v.chest_total, (int)v.spent,
               (unsigned)v.powerup[0], (unsigned)v.powerup[1], (unsigned)v.powerup[2], (unsigned)v.powerup[3],
               (unsigned)v.powerup[4], (unsigned)v.powerup[5], (unsigned)v.powerup[6], (unsigned)v.powerup[7],
               (unsigned)v.powerup[8], (unsigned)v.powerup[9]);
        fflush(stdout);
    }

    void Answer(U32 scene, U16 req, U8 kind)
    {
        GameEvent e;
        memset(&e, 0, sizeof(e));
        e.type = EV_JOIN_ACK;
        e.scene = scene;
        e.id = req;
        e.kind = kind;
        iCoopPushEvent(e);
    }

    void GiveUp(const char* note, const char* why)
    {
        iCoopExpectSaveParts(0);
        sState = JS_IDLE;
        sNote = note;
        printf("tssm: coop: Join level: %s; this game stays at the title\n", why);
        fflush(stdout);
    }

    // The game's New Game when the player picks not to save (zSaveLoad.cpp's
    // state 11: no slot, `currentGame` -1), with autosave off and its slot
    // forgotten; the save buffer is as the title left it (zMain.cpp wipes it
    // before the title). The portal takes the menu into play (zMenuLoop).
    void Leave(U32 scene)
    {
        currentGame = -1;
        globals.autoSaveFeature = 0;
        XSGAutoData* a = xSGAutoSave_GetCache();
        if (a != NULL)
        {
            a->Discard();
        }
        memset(&sPortalAsset, 0, sizeof(sPortalAsset));
        sPortalAsset.sceneID = scene;
        memset(&sPortal, 0, sizeof(sPortal));
        sPortal.passet = &sPortalAsset;
        globals.sceneCur->pendingPortal = &sPortal;
        sScene = scene;
        sState = JS_LEAVING;
        sFromTitle = true;
        sBackDue = false;
        sArrived = false;
        sNote = NULL;
        iCoopWorldArriveFromTitle(scene);
        iCoopAddNotice("joining the host's level...");
    }

    // The two parts came: checked, then the title is left.
    void Took(SavePart& plyr, SavePart& cntr)
    {
        char t[5];
        SceneText(plyr.scene, t);
        if (plyr.scene != cntr.scene || !KnownLevel(plyr.scene))
        {
            Answer(plyr.scene, sReq, LBA_REFUSED);
            GiveUp(kRefused, "the host's save parts were refused: not a level this game has");
            return;
        }
        PlyrValues v;
        size_t at = 0, bits = 0;
        U8 fault = plyr_check(plyr.w, &v, &at, &bits);
        if (fault != PF_OK)
        {
            printf("tssm: coop: Join level: the host's progress was refused: %s (value %d)\n", part_fault_text(fault),
                   (int)at);
            Answer(plyr.scene, sReq, LBA_REFUSED);
            GiveUp(kRefused, "the host's progress was refused");
            return;
        }
        // The task list: checked here when the title has the menu's task
        // counters, and at the level's load in any case.
        size_t tasks = 0;
        U32 hash = 0;
        if (iCoopStateTaskCounters(&tasks, &hash))
        {
            static U32 w[kCntrWords];
            memcpy(w, cntr.w, sizeof(w));
            U8 cf = hash != cntr.layout ? (U8)PF_END : cntr_check(w, tasks, &at, NULL);
            if (cf != PF_OK)
            {
                printf("tssm: coop: Join level: the host's task list was refused: %s\n",
                       cf == PF_END ? "its task counters are laid out differently" : part_fault_text(cf));
                Answer(plyr.scene, sReq, LBA_REFUSED);
                GiveUp(kRefused, "the host's task list was refused");
                return;
            }
        }
        if (!AtTitle())
        {
            Answer(plyr.scene, sReq, LBA_REFUSED);
            GiveUp(kStopped, "the title is no longer up (a menu of it was opened)");
            return;
        }
        Answer(plyr.scene, sReq, LBA_TAKEN);
        sPlyr = plyr;
        sCntr = cntr;
        printf("tssm: coop: Join level: the host's save parts taken (request %u, waited %d ms, %d bits of progress); "
               "leaving the title for %s as a new game without saving: no save slot, autosave off\n",
               (unsigned)sReq, (int)((iCoopNowNs() - sAskAt) / kNsPerMs), (int)bits, t);
        LogMoves("tssm: coop: Join level: the host's progress", v);
        Leave(plyr.scene);
    }

    void PutHostParts(U32 scene)
    {
        char t[5];
        SceneText(scene, t);
        size_t tasks = 0, at = 0;
        U32 hash = 0;
        bool have = iCoopStateTaskCounters(&tasks, &hash);
        static U32 w[kCntrWords];
        memcpy(w, sCntr.w, sizeof(w));
        U8 fault = !have ? (U8)PF_EXISTS : hash != sCntr.layout ? (U8)PF_END : cntr_check(w, tasks, &at, NULL);
        bool counters = fault == PF_OK;
        if (!iCoopStatePutParts(sPlyr.w, counters ? w : NULL))
        {
            printf("tssm: coop: Join level: %s: this game's save has no room for the host's progress; it starts as a "
                   "new game\n",
                   t);
            fflush(stdout);
            return;
        }
        printf("tssm: coop: Join level: %s: the host's progress is in this game's save buffer, and its task list %s "
               "(%d task counters)\n",
               t,
               counters ? "too" :
               !have    ? "not (this level has no task counters)" :
               fault == PF_END ? "not (laid out differently)" :
                                 "not (a value out of range)",
               (int)tasks);
        fflush(stdout);
    }
} // namespace

// --- iCoopWorldInternal.h ---------------------------------------------------------------------

bool iCoopJoinFromTitle()
{
    return sFromTitle;
}

void iCoopJoinAtTitle()
{
    if (sFromTitle)
    {
        sFromTitle = false;
        sBackDue = false;
        printf("tssm: coop: back at the title: the run that joined from it is over (it saved nothing)\n");
        fflush(stdout);
    }
    if (sState == JS_LEAVING)
    {
        sState = JS_IDLE; // the level never loaded
    }
}

void iCoopJoinMenuFrame(U64 now, const PlayerState* partner, U64 partnerAt)
{
    (void)partner;
    (void)partnerAt;
    if (sState != JS_ASKING)
    {
        return;
    }
    if (!Guest())
    {
        GiveUp(kNoReach, "co-op stopped");
        return;
    }
    // The time limit first: parts that come after it are not taken.
    U64 limit = iCoopPartnerStalled(NULL) ? kAskWaitStalled : kAskWait;
    if (!iCoopConnected())
    {
        GiveUp(kNoReach, "the session ended before the host's save parts came");
        return;
    }
    if (now - sAskAt >= limit)
    {
        GiveUp(kNoReach, "no save parts from the host in time");
        return;
    }
    static SavePart plyr, cntr;
    if (iCoopTakeSaveParts(&plyr, &cntr))
    {
        Took(plyr, cntr);
    }
}

void iCoopJoinReset()
{
    sJoinLogged = 0;
}

void iCoopJoinHostFrame(U64 now, const PlayerState* partner, U64 partnerAt)
{
    U32 scene = 0;
    U16 req = 0;
    U64 at = 0;
    while (iCoopTakeJoinRequest(&scene, &req, &at))
    {
        sReqScene = scene;
        sReqId = req;
        sReqAt = at;
        sReqPending = true;
    }
    if (!sReqPending)
    {
        return;
    }
    if (sServedAt != 0 && now - sServedAt < kServeEvery)
    {
        return; // in a moment (a newer request replaces this one meanwhile)
    }
    // Every request handled counts against kServeEvery, answered or not,
    // and the lines about them are capped.
    sReqPending = false;
    sServedAt = now;
    bool log = sJoinLogged < kJoinLogged;
    sJoinLogged += log ? 1 : 0;
    const char* more = sJoinLogged == kJoinLogged ? " (more lines of this kind are not logged this session)" : "";
    char t[5], here[5];
    SceneText(sReqScene, t);
    if (iCoopAge(now, sReqAt) > kRequestFor)
    {
        if (log)
        {
            printf("tssm: coop: the guest's request to join (%u) is older than 10 s; not answered%s\n",
                   (unsigned)sReqId, more);
            fflush(stdout);
        }
        return;
    }
    // Only a guest at its title joins this way (its newest state says so).
    bool atTitle = partner != NULL && (partner->flags & PS_TITLE) && iCoopAge(now, partnerAt) <= kHostFresh;
    if (!atTitle)
    {
        if (log)
        {
            printf("tssm: coop: the guest asked to join (%u), but its newest state does not say it is at its title; "
                   "not answered%s\n",
                   (unsigned)sReqId, more);
            fflush(stdout);
        }
        return;
    }
    zScene* sc = globals.sceneCur;
    if (sc == NULL || !scene_valid(sc->sceneID))
    {
        return;
    }
    SceneText(sc->sceneID, here);
    static SavePart plyr, cntr;
    memset(&plyr, 0, sizeof(plyr));
    memset(&cntr, 0, sizeof(cntr));
    if (!iCoopStateLiveParts(&plyr, &cntr))
    {
        if (log)
        {
            printf("tssm: coop: the guest asked to join; this game's save has no room for its progress (not "
                   "answered)%s\n",
                   more);
            fflush(stdout);
        }
        return;
    }
    plyr.req = cntr.req = sReqId;
    // What the guest's check will find, for this log.
    static U32 w[kPlyrWords];
    memcpy(w, plyr.w, sizeof(w));
    PlyrValues v;
    U8 fault = plyr_check(w, &v, NULL, NULL);
    iCoopPostSaveParts(plyr, cntr);
    if (log)
    {
        printf("tssm: coop: the guest asked to join this game from its title (request %u, it saw %s); sent this "
               "game's progress and task list for %s%s%s%s\n",
               (unsigned)sReqId, t, here, fault == PF_OK ? "" : "; its check will refuse them: ",
               fault == PF_OK ? "" : part_fault_text(fault), more);
        fflush(stdout);
        if (fault == PF_OK)
        {
            LogMoves("tssm: coop: this game's progress sent", v);
        }
    }
}

void iCoopJoinGameFrame()
{
    if (!sFromTitle)
    {
        return;
    }
    zScene* sc = globals.sceneCur;
    if (!sArrived && sc != NULL && sc->sceneID == sScene)
    {
        // The first frame there, before anything of the session's changes
        // it: the progress as the game's own load read it.
        sArrived = true;
        const zPlayerGlobals& g = globals.player;
        PlyrValues v;
        memset(&v, 0, sizeof(v));
        v.tokens = g.InvGoofyGoober;
        v.shiny = g.InvManlinessPoints;
        v.chest_total = g.InvTreasureChestTotal;
        v.spent = g.CurrentSpentSkillPoints;
        memcpy(v.powerup, g.g.PowerUp, sizeof(v.powerup));
        char t[5];
        SceneText(sScene, t);
        char what[96];
        snprintf(what, sizeof(what), "tssm: coop: arrived in %s from the title; its progress as loaded", t);
        LogMoves(what, v);
    }
    // Joining again counts as in the session (8.3): the minute it tries.
    if (Guest() && (iCoopConnected() || iCoopJoiningAgain()))
    {
        sBackDue = false;
        return;
    }
    U64 now = iCoopNowNs();
    if (!sBackDue)
    {
        sBackDue = true;
        sBackAskedAt = 0;
        printf("tssm: coop: the session is over; this game joined from the title, without a save, so it goes back "
               "to the title\n");
        fflush(stdout);
    }
    bool plain = gGameMode == eGameMode_Game && gGameState == eGameState_Play && !zGameIsPaused() &&
                 globals.cmgr == NULL && sc != NULL && sc->pendingPortal == NULL;
    if (!plain || (sBackAskedAt != 0 && now - sBackAskedAt < kBackEvery))
    {
        return; // not in the middle of a cutscene, a pause or a level change
    }
    sBackAskedAt = now;
    sNote = kEnded;
    printf("tssm: coop: going back to the title (the game's own exit)\n");
    fflush(stdout);
    zGameStateSwitchEvent(eEventDispatcher_SetGameState_Exit);
}

// --- iCoop.h ----------------------------------------------------------------------------------

void iCoopGameStart(U32 scene)
{
    sNote = NULL; // the title's line is about the title
    if (sState == JS_LEAVING)
    {
        sState = JS_IDLE;
        if (scene == sScene)
        {
            PutHostParts(scene);
        }
    }
    else if (sState == JS_ASKING)
    {
        // The title was left another way (the player's own save, New Game)
        // while the request was out: it is over, and parts that come later
        // are not taken.
        iCoopExpectSaveParts(0);
        sState = JS_IDLE;
        printf("tssm: coop: Join level: the title was left another way while the host was asked; that request is "
               "dropped\n");
        fflush(stdout);
    }
    iCoopLevelStartBarrier(scene);
}

void iCoopGetJoinView(iCoopJoinView* out)
{
    memset(out, 0, sizeof(*out));
    out->note = sNote;
    if (!Guest() || !iCoopConnected() || !AtTitle())
    {
        return;
    }
    out->shown = true;
    iCoopStatus st;
    iCoopGetStatus(&st);
    if (sState != JS_IDLE)
    {
        out->asking = true;
        snprintf(out->label, sizeof(out->label), "%s", "Getting the host's game...");
        return;
    }
    PlayerState host;
    U64 at = 0;
    bool have = iCoopPeekPartner(&host, &at);
    bool title = have && (host.flags & PS_TITLE);
    // Protocol 10: not before the host's Xbox extras came, which its level is
    // to load with here (iCoopExtras.cpp).
    if (!have || iCoopPartnerStalled(NULL) || iCoopAge(iCoopNowNs(), at) > kHostFresh || !iCoopExtrasHeard())
    {
        out->why = kHostWaiting;
    }
    else if (title)
    {
        out->why = kHostAtTitle;
    }
    else if (!KnownLevel(host.scene))
    {
        out->why = kHostUnknown;
    }
    else
    {
        out->enabled = true;
    }
    if (have && !title && scene_valid(host.scene))
    {
        char level[64];
        iCoopSceneName(host.scene, level, sizeof(level));
        snprintf(out->label, sizeof(out->label), "Join %s in %s", st.partnerName, level);
    }
    else
    {
        snprintf(out->label, sizeof(out->label), "Join %s", st.partnerName);
    }
}

bool iCoopJoinLevel()
{
    iCoopJoinView v;
    iCoopGetJoinView(&v);
    if (!v.enabled)
    {
        printf("tssm: coop: Join level: not now (%s)\n",
               v.why != NULL ? v.why : (v.asking ? "asked already" : "not shown"));
        fflush(stdout);
        return false;
    }
    PlayerState host;
    U64 at = 0;
    if (!iCoopPeekPartner(&host, &at))
    {
        return false;
    }
    sNextReq++;
    if (sNextReq == 0)
    {
        sNextReq = 1;
    }
    sReq = sNextReq;
    iCoopExpectSaveParts(sReq);
    GameEvent e;
    memset(&e, 0, sizeof(e));
    e.type = EV_JOIN_REQ;
    e.scene = host.scene;
    e.id = sReq;
    if (!iCoopPushEvent(e))
    {
        GiveUp(kNoReach, "the request could not be sent");
        return false;
    }
    sState = JS_ASKING;
    sAskAt = iCoopNowNs();
    sNote = NULL;
    char t[5];
    SceneText(host.scene, t);
    printf("tssm: coop: Join level pressed: asked the host for its game (request %u; it is in %s)\n", (unsigned)sReq,
           t);
    fflush(stdout);
    return true;
}
