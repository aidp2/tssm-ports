// Debug events for unattended runs; see iTestEvents.h. Port-only, compiled
// with the game units.

#include "iTestEvents.h"

#include "iWindow.h"
#include "iCoop.h"
#include "gui/iGui.h"

#include "xBound.h"
#include "iCheats.h"
#include "iEnemyTest.h"
#include "iExtras.h"
#include "iHost.h"
#include "iLightVolume.h"
#include "iHudAnchor.h"
#include "iMenuMouse.h"
#include "iMouseLook.h"
#include "iPadKeyboard.h"
#include "iPadTokens.h"
#include "iReplay.h"
#include "xAnim.h"
#include "xEnt.h"
#include "xMath3.h"
#include "xScreenWarp.h"
#include "zCam.h"
#include "zCamera.h"
#include "zCam.h"
#include "zCar.h"
#include "zEntSimpleObj.h"
#include "zEntPlayer.h"
#include "xEntBoulder.h"
#include "zGlobals.h"
#include "zGame.h"
#include "zNMECommon.h"
#include "zPlayer.h"
#include "zRewards.h"
#include "zPortal.h"
#include "zTaskBox.h"
#include "zSaveLoad.h"
#include "zGameState.h"
#include "zScene.h"
#include "zEntButton.h"
#include "xsavegame.h"
#include "zScene.h"
#include "zSpotlight.h"
#include "zMusic.h"
#include "xSnd.h"
#include "zCutsceneMgr.h"
#include "zTalkBox.h"
#include "zTextBox.h"
#include "zWad2.h"

#include "iCapture.h"
#include "iLoadFrame.h"
#include "iPadBind.h"
#include "zGameState.h"
#include "zPortal.h"

extern F32 gRealTimeElapsed;

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__3DS__) || defined(__SWITCH__)
#include <limits.h>
#include <malloc.h>
#endif

#ifdef __3DS__
#include "3ds/i3DSAllocTrace.h"
#else
static inline void iAllocTraceSetEpoch(unsigned) {}
static inline void iAllocTraceDump(const char*, unsigned) {}
#endif
#include <chrono>
#include <thread>

namespace
{
    // TSSM_TEST_CHAIN: the levels to go through, how long each is played, and
    // where the run is.
    const S32 kMaxChain = 40;
    char sChain[kMaxChain][5];
    S32 sChainCount;
    S32 sChainFrames = 450;
    S32 sChainCur;
    enum ChainStage
    {
        CHAIN_WAIT, // for sChain[sChainCur] to be up
        CHAIN_PLAY,
        CHAIN_LEAVE
    };
    ChainStage sChainStage;
    S32 sChainPlayed;
    S32 sChainOther; // frames of a cutscene or a menu while playing
    S32 sChainLeaveFrames;
    U64 sChainSwitchNs;
    U64 sChainFpsNs;
    U32 sChainHeapPeak;
    _zPortal sChainPortal;
    xPortalAsset sChainPortalAsset;

    U32 ChainId(const char* id)
    {
        return ((U32)(U8)id[0] << 24) | ((U32)(U8)id[1] << 16) | ((U32)(U8)id[2] << 8) |
               (U32)(U8)id[3];
    }

    void ParseChain(const char* list)
    {
        char buf[512];
        snprintf(buf, sizeof(buf), "%s", list);
        char* at = strchr(buf, '@');
        if (at != NULL)
        {
            *at = '\0';
            // The frame rate is timed after the first 60 played frames: at least 60 more.
            sChainFrames = atoi(at + 1) > 120 ? atoi(at + 1) : 120;
        }
        for (char* id = strtok(buf, ","); id != NULL && sChainCount < kMaxChain;
             id = strtok(NULL, ","))
        {
            if (strlen(id) != 4)
            {
                printf("tssm: test: TSSM_TEST_CHAIN: '%s' is not a scene id; ignored\n", id);
                continue;
            }
            for (S32 i = 0; i < 4; i++)
            {
                sChain[sChainCount][i] = (id[i] >= 'a' && id[i] <= 'z') ? (char)(id[i] - 32) : id[i];
            }
            sChain[sChainCount][4] = '\0';
            sChainCount++;
        }
        printf("tssm: test: chain: %d level(s) from %s, %d frames each\n", (int)sChainCount,
               sChainCount > 0 ? sChain[0] : "-", (int)sChainFrames);
#if defined(__3DS__) || defined(__SWITCH__)
        // A load is one frame here, so the figures read between frames never
        // see what it takes while it runs. newlib's malloc gives the top of its
        // heap back when that much of it is free, and a load's own peak went
        // with it; kept, "obtained" is the most it has held at any moment.
        // Where blocks go is the same either way: only this process's malloc
        // draws on that heap, and the top is only ever cut off or grown.
        mallopt(M_TRIM_THRESHOLD, INT_MAX);
        printf("tssm: test: chain: the C heap keeps its top (M_TRIM_THRESHOLD), so \"obtained\" is "
               "the most it has held at any moment, loads included\n");
#endif
        fflush(stdout);
    }

    // The C heap (malloc's): in use now, and what it holds from the system (on
    // the 3DS and the Switch the most it has held so far: ParseChain). Zero
    // where the C library does not say.
    void ChainHeap(U32* inUse, U32* obtained)
    {
        // In KB from here on: a 64-bit host's heap can pass 4 GB.
        U64 used = 0;
        U64 held = 0;
        iHostHeapStats(&used, &held);
        *inUse = (U32)(used >> 10);
        *obtained = (U32)(held >> 10);
    }

    void ChainFrame(S32 frame)
    {
        // mallinfo walks the free lists: while a level is timed it is asked every 30th
        // played frame and at the last one only, so the frame rate keeps its cost out.
        static U32 inUse;
        static U32 obtained;
        if (sChainStage != CHAIN_PLAY || sChainPlayed % 30 == 0 || sChainPlayed + 1 >= sChainFrames)
        {
            ChainHeap(&inUse, &obtained);
            sChainHeapPeak = inUse > sChainHeapPeak ? inUse : sChainHeapPeak;
        }
        const U64 now = iHostMonotonicNs();
        const U32 scene = globals.sceneCur != NULL ? globals.sceneCur->sceneID : 0;
        const char* id = sChain[sChainCur];
        // MNUS, the title screen, is reached as the game's own quit to it, and
        // left by a portal, as the title's menu leaves for a level.
        const bool title = ChainId(id) == 'MNUS';
        const bool inGame = (title ? gGameMode == eGameMode_Title : gGameMode == eGameMode_Game) &&
                            !iLoadFrameDrawing();

        switch (sChainStage)
        {
        case CHAIN_WAIT:
            if (inGame && scene == ChainId(id))
            {
                iAllocTraceDump(id, 40);
                printf("tssm: test: chain %d/%d: %s up at frame %d, %.2f s after %s; C heap %u KB "
                       "in use, %u KB obtained, %u KB in use at most since the switch\n",
                       (int)sChainCur + 1, (int)sChainCount, id, (int)frame,
                       (double)(now - sChainSwitchNs) / 1e9,
                       sChainCur == 0 ? "the first frame" : "the switch", (unsigned)inUse,
                       (unsigned)obtained, (unsigned)sChainHeapPeak);
                fflush(stdout);
                sChainStage = CHAIN_PLAY;
                sChainPlayed = 0;
                sChainOther = 0;
            }
            break;

        case CHAIN_PLAY:
        {
            // Play is counted from the end of any cutscene, which X (the
            // Xbox's Y) skips.
            if (!title && (globals.cmgr != NULL || gGameState != eGameState_Play) &&
                ++sChainOther < 60 * 30)
            {
                const iPadBindButton* y = iPadBindFind("y");
                iCaptureScriptOverride(TRUE, (y != NULL && frame % 20 < 3) ? y->mask : 0);
                break;
            }
            iCaptureScriptOverride(TRUE, 0);
            sChainPlayed++;
            if (sChainPlayed == 60)
            {
                sChainFpsNs = now;
            }
            if (sChainPlayed >= sChainFrames)
            {
                printf("tssm: test: chain %d/%d: %s played %d frames, %.1f frames a second after "
                       "the first 60; C heap %u KB in use, %u KB obtained, %u KB in use at most "
                       "since the switch\n",
                       (int)sChainCur + 1, (int)sChainCount, id, (int)sChainPlayed,
                       (double)(sChainPlayed - 60) / ((double)(now - sChainFpsNs) / 1e9),
                       (unsigned)inUse, (unsigned)obtained, (unsigned)sChainHeapPeak);
                fflush(stdout);
                sChainStage = CHAIN_LEAVE;
                sChainLeaveFrames = 0;
            }
            break;
        }

        case CHAIN_LEAVE:
        {
            if (sChainCur + 1 >= sChainCount)
            {
                printf("tssm: test: chain: done\n");
                fflush(stdout);
                exit(0);
            }
            // As the 3DS spike leaves a level (iSpike.cpp): out of a cutscene or
            // a menu first, by tapping B and Y in turn, then a portal to the
            // next scene.
            sChainLeaveFrames++;
            const bool toTitle = ChainId(sChain[sChainCur + 1]) == 'MNUS';
            if (toTitle && gGameMode == eGameMode_Game && gGameState == eGameState_Play &&
                globals.cmgr == NULL && globals.sceneCur != NULL)
            {
                iCaptureScriptOverride(TRUE, 0);
                zGameStateSwitchEvent(eEventDispatcher_SetGameState_Exit);
                sChainCur++;
                iAllocTraceSetEpoch((unsigned)sChainCur);
                sChainStage = CHAIN_WAIT;
                sChainSwitchNs = now;
                sChainHeapPeak = inUse;
                break;
            }
            if (!toTitle &&
                (title ? gGameMode == eGameMode_Title
                       : gGameMode == eGameMode_Game && gGameState == eGameState_Play &&
                             globals.cmgr == NULL) &&
                globals.sceneCur != NULL)
            {
                iCaptureScriptOverride(TRUE, 0);
                memset(&sChainPortalAsset, 0, sizeof(sChainPortalAsset));
                sChainPortalAsset.sceneID = ChainId(sChain[sChainCur + 1]);
                sChainPortal.passet = &sChainPortalAsset;
                globals.sceneCur->pendingPortal = &sChainPortal;
                if (!title)
                {
                    gGameState = eGameState_SceneSwitch;
                }
                sChainCur++;
                iAllocTraceSetEpoch((unsigned)sChainCur);
                sChainStage = CHAIN_WAIT;
                sChainSwitchNs = now;
                sChainHeapPeak = inUse;
                break;
            }
            const iPadBindButton* b = iPadBindFind((sChainLeaveFrames / 20) % 2 ? "y" : "b");
            iCaptureScriptOverride(TRUE, (b != NULL && sChainLeaveFrames % 20 < 3) ? b->mask : 0);
            if (sChainLeaveFrames > 30 * 30)
            {
                printf("tssm: test: chain: could not leave %s (mode %d, state %d); stopping\n", id,
                       (int)gGameMode, (int)gGameState);
                fflush(stdout);
                exit(1);
            }
            break;
        }
        }
    }

    struct WarpEvent
    {
        S32 frame;
        xScreenWarp::type_enum type;
        F32 radius;
        F32 seconds;
        F32 intensity;
    };

    const S32 kMaxWarps = 32;

    WarpEvent sWarps[kMaxWarps];
    S32 sWarpCount;
    bool sParsed;

    // One entry of TSSM_TEST_PLACE: put the player at pos, facing yaw degrees.
    struct PlaceEvent
    {
        S32 frame;
        xVec3 pos;
        F32 yaw;
    };

    // A benchmark (tools/android_bench.py) visits a level's spots in turn.
    const S32 kMaxPlaces = 64;

    PlaceEvent sPlaces[kMaxPlaces];
    S32 sPlaceCount;

    // TSSM_TEST_PLACE_CAMERA=reset: reset the camera behind the placed player.
    bool sPlaceCamReset;

    // TSSM_TEST_SCENE=frame:SCEN: go to another level at that frame, as the
    // game's soak test does (a portal of our own, whatever the save has
    // unlocked). For tools/coop_test.py's following test.
    S32 sSceneFrame;
    U32 sSceneId;

    // TSSM_TEST_KILL=frame:radius: at that frame, defeat the nearest living
    // enemy within radius of the player, through the game's own damage
    // (an instant kill), so its own death plays out.
    S32 sKillFrame;
    F32 sKillRadius;

    // TSSM_TEST_PLACE_ON=frame:id[:dy[:yaw]]: at that frame, the player is put
    // on top of the entity with that asset ID (hex), wherever it is then:
    // above the middle of its bound, dy units over its top (1 by default).
    // For tools/coop_test.py's riding test (a moving platform).
    S32 sPlaceOnFrame;
    U32 sPlaceOnId;
    F32 sPlaceOnDy = 1.0f;
    F32 sPlaceOnYaw;

    // TSSM_TEST_COOP_GO=frame: at that frame, what the Co-op tab's "Go to the
    // host's level" button does (tools/coop_test.py, with following off).
    S32 sCoopGoFrame;

    // M5: TSSM_TEST_BLACKOUT=frame:seconds: at that frame, co-op's I/O thread
    // drops everything for that long, as a pulled cable would (the reconnect
    // tests). TSSM_TEST_COOP_KICK=frame: the Co-op tab's Kick.
    S32 sBlackoutFrame;
    F32 sBlackoutSeconds;
    S32 sKickFrame;
    // TSSM_TEST_COOP_REJOIN=frame: the Co-op tab's Rejoin (a joined guest).
    S32 sRejoinFrame;

    // TSSM_TEST_AUTOSAVE=frame[,frame...]: at each, the game's own autosave
    // as a token pickup asks for it (tools/coop_test.py: a co-op guest's
    // game must not save).
    const S32 kMaxAutoSaves = 4;
    S32 sAutoSaveFrames[kMaxAutoSaves];
    S32 sAutoSaveCount;

    // TSSM_TEST_SAVE=frame: at that frame, the save screen as the pause menu
    // opens it, saving straight into the first slot (tools/coop_test.py: a
    // co-op guest's save by hand is refused); then, once the game is back in
    // play, a log line says so.
    S32 sSaveFrame;
    bool sSaveWaiting;

    // TSSM_TEST_QUIT=frame: at that frame, the game is left for the title
    // menu, as the pause menu's quit leaves it (the game's own exit event).
    // For tools/coop_test.py's title variant: the title draws its scene
    // without co-op's frame, so nothing of the last level may be drawn there.
    S32 sQuitFrame;

    // TSSM_TEST_EVENT=frame:id:what[,...]: at that frame, the game's own event
    // to the level's object with that asset ID (hex): "teleport" (a portal's
    // eEventTeleportPlayer, as walking into it), "cutscene" (a cutscene
    // manager's start, as a trigger sends it), "run" (a fly-through's),
    // "bash" (SpongeBob's Bash from below, as zEntPlayer sends it: its hit
    // event with { 1, 9 }), "bowl" (a SpongeBowl ball's hit, as
    // xEntBoulder_Update sends it: its BubbleBowl and then its plain hit, with
    // the player's ball as the sender), "controloff" (ControlOff, as a script
    // sends it to the player), "controlon" (ControlOn, likewise), "scare" (an
    // enemy waiting to pop out does, as its trigger tells it), "talk"
    // (StartConversation, as a level's link sends it to a talk or task box),
    // "movieN" (PlayMovie with movie N, as a level's script sends it to its
    // dispatcher), "taskend" (a task box put at its end stage, enabled, as its
    // success talk's stop leaves it: no event of the game's) or "taskreminder"
    // (put at its reminder stage, as its description talk's stop leaves it).
    // For tools/coop_test.py's level change, cutscene, hit, rejoin and talk
    // tests (M4, protocol 15, 21.2, 29, 34, 35).
    const U32 kTestTaskEnd = 0xf0000001u;
    const U32 kTestTaskReminder = 0xf0000002u;
    const S32 kMaxGameEvents = 8;
    S32 sEventFrames[kMaxGameEvents];
    U32 sEventIds[kMaxGameEvents];
    U32 sEventWhat[kMaxGameEvents];
    // "movieN": PlayMovie with movie N, as a level's script sends it to its
    // dispatcher (a story movie of the player's own; co-op's movie-cut test).
    U32 sEventParam[kMaxGameEvents];
    S32 sEventCount;
    S32 sEventWaitLogged;

    // The game is in plain play: no pause, task or save screen, no level
    // change under way. Only then does the game's own scene update start a
    // level change (zSceneUpdate), so a test's level change waits for it.
    bool InPlainPlay()
    {
        return gGameMode == eGameMode_Game && gGameState == eGameState_Play && !zGameIsPaused() &&
               globals.sceneCur != NULL && globals.sceneCur->pendingPortal == NULL;
    }

    // TSSM_TEST_STALL=frame:seconds[,...]: the game thread sleeps at that
    // frame, as a held window stops it (co-op's stall tests).
    const S32 kMaxStalls = 4;
    S32 sStallFrames[kMaxStalls];
    F32 sStallSeconds[kMaxStalls];
    S32 sStallCount;

    // M5 fix round: TSSM_TEST_COOP_TAB=frame:actions[;frame:actions...]: at
    // each frame, what the Co-op tab's fields, buttons and switches do
    // (iGuiCoopTest; tools/coop_test.py's tab variant).
    const S32 kMaxTabSteps = 64;
    S32 sTabFrames[kMaxTabSteps];
    char sTabActions[kMaxTabSteps][160];
    S32 sTabCount;

    long long ClockMs()
    {
        // The clock co-op's logs use (iCoop.cpp's NowNs).
        using namespace std::chrono;
        return (long long)(duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count() / 1000000);
    }

    void Stall(S32 frame, F32 seconds)
    {
        long long from = ClockMs();
        printf("tssm: test: frame %d: the game thread stops for %.2f s (TSSM_TEST_STALL) at clock ms %lld\n",
               (int)frame, seconds, from);
        fflush(stdout);
        std::this_thread::sleep_for(std::chrono::milliseconds((long long)(seconds * 1000.0f)));
        long long to = ClockMs();
        printf("tssm: test: frame %d: the game thread runs again at clock ms %lld (stopped %lld ms)\n", (int)frame,
               to, to - from);
        fflush(stdout);
    }

    void AutoSave(S32 frame)
    {
        XSGAutoData* a = xSGAutoSave_GetCache();
        if (a == NULL)
        {
            return;
        }
        // No save slot was picked (the run booted straight into a level):
        // the first one, as if the game had been saved there.
        if (!a->IsValid() && !a->SetCache(0, 0, 0))
        {
            printf("tssm: test: frame %d: no save slot for the autosave\n", (int)frame);
            return;
        }
        globals.autoSaveFeature = 1;
        printf("tssm: test: frame %d: autosave asked (TSSM_TEST_AUTOSAVE)\n", (int)frame);
        fflush(stdout);
        zSaveLoadPreAutoSave(true);
        zSaveLoad_TriggerAutoSave();
        printf("tssm: test: frame %d: autosave done; the slot is %s\n", (int)frame,
               a->IsValid() ? "kept (saved)" : "not kept (not saved)");
        fflush(stdout);
    }

    void Kill(S32 frame)
    {
        xEnt* player = (xEnt*)xglobals->___player_ent_dont_use_directly;
        zScene* sc = globals.sceneCur;
        if (player == NULL || player->model == NULL || sc == NULL || sc->base == NULL)
        {
            return;
        }
        const xVec3& me = *(const xVec3*)&player->model->Mat->pos;
        zNMECommon* best = NULL;
        F32 bestD = sKillRadius * sKillRadius;
        for (U32 i = 0; i < sc->num_base; i++)
        {
            xBase* b = sc->base[i];
            if (b == NULL || b->baseType != eBaseTypeNPC || !(b->baseFlags & 0x1))
            {
                continue;
            }
            zNMECommon* npc = static_cast<zNMECommon*>((xEnt*)b);
            if (npc->model == NULL || !npc->IsAlive() || !xEntIsVisible(npc))
            {
                continue;
            }
            const xVec3& p = *(const xVec3*)&npc->model->Mat->pos;
            F32 d = (p.x - me.x) * (p.x - me.x) + (p.y - me.y) * (p.y - me.y) + (p.z - me.z) * (p.z - me.z);
            if (d < bestD)
            {
                bestD = d;
                best = npc;
            }
        }
        if (best == NULL)
        {
            printf("tssm: test: frame %d: TSSM_TEST_KILL found no enemy within %.1f\n", (int)frame,
                   (double)sKillRadius);
            return;
        }
        printf("tssm: test: frame %d: TSSM_TEST_KILL defeats enemy %08x (type %d)\n", (int)frame,
               (unsigned)best->id, (int)best->SelfType());
        best->Damage(DMGTYP_INSTAKILL, player, NULL, -1, ePowerupLevelNormal);
    }
    xPortalAsset sScenePortalAsset;
    _zPortal sScenePortal;

    // TSSM_TEST_CRASH as a frame number (above 1).
    S32 sCrashFrame;

    // TSSM_TEST_CLOSE: the frame the window is asked to close at.
    S32 sCloseFrame;

    // TSSM_TEST_HOLD=first-last[,first-last...]: from first to last, put the player back at the
    // latest TSSM_TEST_PLACE spot every frame (camera included), so the view stays still while the
    // world goes on: a conveyor cannot carry the player off, and two frames a few apart differ
    // only by what animates.
    const S32 kMaxWindows = 4;
    S32 sHoldFirst[kMaxWindows];
    S32 sHoldLast[kMaxWindows];
    S32 sHoldCount;

    // TSSM_TEST_SLIDE=first-last:vx:vz[,first-last:vx:vz...]: from first to last, the slide's own
    // speed (the sled's SlideTrackVel) is set to (vx, 0, vz) every frame: a placed sled goes from
    // its spot at a known speed and way (tools/coop_test.py's slide fight, into DE02's crates).
    S32 sSlideFirst[kMaxWindows];
    S32 sSlideLast[kMaxWindows];
    F32 sSlideVel[kMaxWindows][2];
    S32 sSlideCount;

    bool InWindow(S32 frame, const S32* first, const S32* last, S32 count, S32* which)
    {
        for (S32 k = 0; k < count; k++)
        {
            if (frame >= first[k] && frame <= last[k])
            {
                *which = k;
                return true;
            }
        }
        return false;
    }

    // TSSM_TEST_CRATELOG=first-last: from first to last, each frame, a line for every crate (the
    // tiki enemies) within 10 units of the player whose state changed since its last line: shown,
    // solid for players (chkby), open to hits (flg_vuln). tools/coop_test.py's slide fight reads
    // when a crate broke on each copy.
    S32 sCrateLogFirst;
    S32 sCrateLogLast;
    const S32 kCrateLogMax = 32;
    U32 sCrateLogId[kCrateLogMax];
    U32 sCrateLogState[kCrateLogMax];
    S32 sCrateLogCount;

    void LogCrates(S32 frame)
    {
        xEnt* player = (xEnt*)xglobals->___player_ent_dont_use_directly;
        zScene* sc = globals.sceneCur;
        if (player == NULL || player->model == NULL || sc == NULL || sc->base == NULL)
        {
            return;
        }
        const xVec3& me = *(const xVec3*)&player->model->Mat->pos;
        for (U32 i = 0; i < sc->num_base; i++)
        {
            xBase* b = sc->base[i];
            if (b == NULL || b->baseType != eBaseTypeNPC)
            {
                continue;
            }
            zNMECommon* npc = static_cast<zNMECommon*>((xEnt*)b);
            U32 type = (U32)npc->SelfType();
            if (type < NME_TYPE_TIKI || type > NME_TYPE_TIKI_STONE || npc->model == NULL)
            {
                continue;
            }
            const xVec3& p = *(const xVec3*)&npc->model->Mat->pos;
            F32 d2 = (p.x - me.x) * (p.x - me.x) + (p.y - me.y) * (p.y - me.y) + (p.z - me.z) * (p.z - me.z);
            S32 k = 0;
            while (k < sCrateLogCount && sCrateLogId[k] != b->id)
            {
                k++;
            }
            if (k == sCrateLogCount && (d2 > 100.0f || sCrateLogCount == kCrateLogMax))
            {
                continue;
            }
            U32 state = ((npc->flags & 0x1) ? 1u : 0u) | ((npc->chkby & XENT_COLLTYPE_PLYR) ? 2u : 0u) |
                        (npc->flg_vuln ? 4u : 0u);
            if (k == sCrateLogCount)
            {
                sCrateLogId[k] = b->id;
                sCrateLogState[k] = ~0u;
                sCrateLogCount++;
            }
            if (sCrateLogState[k] != state)
            {
                sCrateLogState[k] = state;
                printf("tssm: test: frame %d: crate %08x at (%.2f, %.2f, %.2f) shown %u solid %u vuln %u, "
                       "%.2f from the player\n",
                       (int)frame, (unsigned)b->id, p.x, p.y, p.z, state & 1u, (state >> 1) & 1u, (state >> 2) & 1u,
                       sqrtf(d2));
            }
        }
    }

    // TSSM_TEST_POWERUP=frame:level: at that frame, set every move's power-up (PowerUp[0..7])
    // to level (1 normal, 2 upgraded), e.g. for Patrick's upgraded cartwheel and its shield.
    S32 sPowerFrame;
    S32 sPowerLevel;

    // TSSM_TEST_MP=frame:points,...: manliness points given at those frames.
    struct PointsEvent
    {
        S32 frame;
        S32 points;
    };

    const S32 kMaxPoints = 16;

    PointsEvent sPoints[kMaxPoints];
    S32 sPointsCount;

    // TSSM_TEST_UPGRADE=frame:index[,frame:index]: at that frame, the pause menu's purchase of an
    // upgrade of move `index` (0-9): eEventUpgradePowerUp to the player, as the menu's dispatcher
    // sends it.
    S32 sUpgradeFrame[2];
    S32 sUpgradeIndex[2];

    // TSSM_TEST_HEALTH=frame:n: at that frame, the player's health becomes n (1 to its
    // maximum), e.g. one hit from defeat, for tools/coop_test.py's respawn test; 0 defeats it
    // (the game's own eEventKill).
    S32 sHealthFrame;
    S32 sHealthValue;
    S32 sHealthAfterTokenMs;
    S32 sPreviousTokens = -1;
    long long sHealthDueMs;
    // TSSM_TEST_HEALTH_KEEP=n: the player's health is put back to its maximum whenever it falls
    // below n (a test's bystander that must not be defeated, so its level is not reset).
    S32 sHealthKeep;
    // TSSM_TEST_RESET=frame: at that frame (or the first plain-play frame after), the level reset
    // a lost chance does, as an out-of-bounds fall ends in (tools/coop_test.py's keep-reset).
    S32 sResetFrame;
    // TSSM_TEST_OOB=frame: at that frame (or the first plain-play frame after), the player is
    // out of bounds (the game's own eEventOutOfBounds: the hand takes it), for
    // tools/coop_test.py's oob variant.
    S32 sOobFrame;

    // TSSM_TEST_FACE=first-last/every:id:dist: every `every` frames from first to last, the
    // player is put dist units from the entity with that asset ID (hex; an enemy too),
    // on its side of it, facing it, for tools/coop_test.py's fight (so a scripted attack
    // reaches an enemy that moves).
    S32 sFaceFirst, sFaceLast, sFaceEvery;
    U32 sFaceId;
    F32 sFaceDist;
    S32 sFaceCount;

    // TSSM_TEST_CAMLOG=n: every n frames, log where the game's camera is and whether a level
    // fly-through (zCameraFly) is playing, for tools/regress.py's fly-through check.
    S32 sCamLogEvery;

    // TSSM_TEST_CARLOG=first-last: from first to last, log the Patty Wagon every frame (the
    // frame's time, the car's step share, position and velocity), for the frame-rate checks of
    // the car (docs/EXTRAS.md).
    S32 sCarLogFirst;
    S32 sCarLogLast;

    // TSSM_TEST_PLAYERLOG=first-last: from first to last, log the player every frame.
    S32 sPlayerLogFirst;
    S32 sPlayerLogLast;

    // TSSM_TEST_BOWLLOG=first-last: from first to last, log the SpongeBowl's balls every frame.
    S32 sBowlLogFirst;
    S32 sBowlLogLast;

    // TSSM_TEST_BOWL_GATE=n: TSSM_TEST_SCENE and TSSM_TEST_HEALTH, when due, wait until n of the
    // SpongeBowl's balls are rolling (10 s at most), for the runs that end balls out.
    S32 sBowlGate;

    // TSSM_TEST_SPOTLOG=n: every n frames, log the scene's spotlights (which are on, which are
    // drawn, whether the camera is inside a beam), for the spotlight checks (docs/EXTRAS.md).
    S32 sSpotLogEvery;

    // TSSM_TEST_CROWDLOG=n: every n frames, log the scene's crowd objects (the Xbox's skinned
    // crowd models, iExtrasCrowdModel) and how many of them animated since the last line: the
    // crowd check of [extras] crowds where the camera is not still enough to compare frames
    // (BB01, from the Patty Wagon).
    S32 sCrowdLogEvery;
    S32 sCrowdLogLast;
    const S32 kMaxCrowd = 64;
    F32 sCrowdTime[kMaxCrowd];

    // TSSM_TEST_MOUSE: a mouse of the test's own (iMouseLook.h).
    enum MouseKind
    {
        MOUSE_MOVE,
        MOUSE_AT,
        MOUSE_CLICK,
        MOUSE_RCLICK,
        MOUSE_WHEEL,
        MOUSE_ESC
    };

    struct MouseEvent
    {
        S32 first;
        S32 last;
        MouseKind kind;
        F32 x;
        F32 y;
    };

    const S32 kMaxMouse = 128;

    MouseEvent sMouse[kMaxMouse];
    S32 sMouseCount;

    // TSSM_TEST_UILOG=n: every n frames, log the menu widgets (iMenuMouseLog).
    S32 sUILogEvery;

    // TSSM_TEST_HUDLOG=n: every n frames, log the HUD widgets drawn (iHudAnchorLog).
    S32 sHudLogEvery;

    // TSSM_TEST_LOOKLOG=1: with each TSSM_TEST_CAMLOG line, the on-foot camera's angles and
    // whether the mouse is steering it.
    bool sLookLog;

    // TSSM_TEST_MUSICLOG=n: the song's two slots (zMusic.cpp) whenever what they do changes,
    // and every n frames: whether each plays, its volume and target, the pause, whether a
    // cutscene or a talk box is up. For tools/coop_test.py's music checks.
    // TSSM_TEST_CAMLOG also logs the camera group: how many cameras it holds, the
    // priority of the one it shows, the player's place and its control-off owners; and the
    // text boxes shown, by asset ID (a talk's prompt left up shows there).
    S32 sMusicLogEvery;
    char sMusicLast[160];

    void ParseMouse(const char* list)
    {
        static char buf[4096];
        strncpy(buf, list, sizeof(buf) - 1);
        buf[sizeof(buf) - 1] = '\0';

        for (char* entry = strtok(buf, ","); entry != NULL; entry = strtok(NULL, ","))
        {
            MouseEvent e;
            e.x = 0.0f;
            e.y = 0.0f;
            int frames = 1;
            char word[16] = "";
            bool ok = sMouseCount < kMaxMouse;

            if (sscanf(entry, "%d:%15[a-z]", &e.first, word) != 2 || e.first < 1)
            {
                ok = false;
            }
            else if (strcmp(word, "move") == 0)
            {
                e.kind = MOUSE_MOVE;
                ok = ok && sscanf(entry, "%*d:move:%f:%f/%d", &e.x, &e.y, &frames) >= 2;
            }
            else if (strcmp(word, "at") == 0)
            {
                e.kind = MOUSE_AT;
                ok = ok && sscanf(entry, "%*d:at:%f:%f", &e.x, &e.y) == 2;
            }
            else if (strcmp(word, "click") == 0)
            {
                e.kind = MOUSE_CLICK;
            }
            else if (strcmp(word, "rclick") == 0)
            {
                e.kind = MOUSE_RCLICK;
            }
            else if (strcmp(word, "wheel") == 0)
            {
                e.kind = MOUSE_WHEEL;
                ok = ok && sscanf(entry, "%*d:wheel:%f", &e.x) == 1;
            }
            else if (strcmp(word, "esc") == 0)
            {
                // The Escape key itself going down, for the pointer: what it
                // is bound to (Start) is TSSM_INPUT's to press.
                e.kind = MOUSE_ESC;
            }
            else
            {
                ok = false;
            }

            if (!ok)
            {
                printf("tssm: test: TSSM_TEST_MOUSE: '%s' is not frame:move:dx:dy[/frames], "
                       "frame:at:x:y, frame:click, frame:rclick, frame:wheel:n or frame:esc (or there are "
                       "more than %d); ignored\n",
                       entry, (int)kMaxMouse);
                continue;
            }

            e.last = e.first + (frames > 1 ? frames - 1 : 0);
            sMouse[sMouseCount++] = e;
        }

        // The test's mouse from the first frame on, whatever is plugged in.
        iMouseLookTestMove(0.0f, 0.0f);
        fflush(stdout);
    }

    void MouseFrame(S32 frame)
    {
        for (S32 i = 0; i < sMouseCount; i++)
        {
            const MouseEvent& e = sMouse[i];
            if (frame < e.first || frame > e.last)
            {
                continue;
            }

            switch (e.kind)
            {
            case MOUSE_MOVE:
                iMouseLookTestMove(e.x, e.y);
                break;
            case MOUSE_AT:
            {
                F32 wx;
                F32 wy;
                iMenuMouseToWindow(e.x, e.y, &wx, &wy);
                iMouseLookTestPointer(wx, wy);
                printf("tssm: test: frame %d: pointer to %.0f %.0f\n", (int)frame, (double)e.x,
                       (double)e.y);
                break;
            }
            case MOUSE_CLICK:
                iMouseLookTestPress(1);
                printf("tssm: test: frame %d: click\n", (int)frame);
                break;
            case MOUSE_RCLICK:
                iMouseLookTestPress(2);
                printf("tssm: test: frame %d: right click\n", (int)frame);
                break;
            case MOUSE_WHEEL:
                iMouseLookTestWheel(e.x > 0.0f ? 1 : -1);
                break;
            case MOUSE_ESC:
                iMouseLookTestEscape();
                printf("tssm: test: frame %d: Escape\n", (int)frame);
                break;
            }
        }
    }

    // TSSM_TEST_KEYS: a keyboard of the test's own, iPadKeyboard.h's stand-in.
    struct KeyPress
    {
        S32 first;
        S32 last;
        S16 key[4];
        S32 count;
        char text[48];
    };

    const S32 kMaxKeys = 128;

    KeyPress sKeys[kMaxKeys];
    S32 sKeyCount;
    // The frame whose keys the polls read: set after a frame is drawn, so the
    // next frame reads it, as TSSM_INPUT's buttons are (iCapture.cpp).
    S32 sKeyFrame;
    iPadKeyboardTestSource sTestKeyboard;

    bool TestKeyDown(S32 id)
    {
        for (S32 i = 0; i < sKeyCount; i++)
        {
            const KeyPress& k = sKeys[i];
            if (sKeyFrame < k.first || sKeyFrame > k.last)
            {
                continue;
            }
            for (S32 j = 0; j < k.count; j++)
            {
                if (k.key[j] == id)
                {
                    return true;
                }
            }
        }
        return false;
    }

    // A [keyboard] key name ("tab", "space", "mouse1"), or -1.
    S32 KeyId(const char* name)
    {
        S32 count;
        const iPadBindToken* tokens = iPadKeyTokens(&count);
        for (S32 i = 0; i < count; i++)
        {
            if (iHostStrCaseCmp(tokens[i].name, name) == 0)
            {
                return tokens[i].id;
            }
        }
        return -1;
    }

    // "700:tab", "900:space+w/10": held from that frame for that many frames (6
    // when not given), as TSSM_INPUT's entries are.
    bool ParseKey(const char* text, KeyPress* out)
    {
        char buf[64];
        snprintf(buf, sizeof(buf), "%s", text);
        snprintf(out->text, sizeof(out->text), "%s", text);

        char* end;
        long at = strtol(buf, &end, 10);
        if (end == buf || at < 1 || *end != ':')
        {
            return false;
        }

        char* names = end + 1;
        long frames = 6;
        char* slash = strchr(names, '/');
        if (slash != NULL)
        {
            *slash = '\0';
            frames = strtol(slash + 1, &end, 10);
            if (end == slash + 1 || *end != '\0' || frames < 1)
            {
                return false;
            }
        }

        out->count = 0;
        for (char* name = names; name != NULL && *name != '\0';)
        {
            char* plus = strchr(name, '+');
            if (plus != NULL)
            {
                *plus = '\0';
            }
            const S32 id = KeyId(name);
            if (id < 0 || out->count == 4)
            {
                return false;
            }
            out->key[out->count++] = (S16)id;
            name = plus != NULL ? plus + 1 : NULL;
        }

        out->first = (S32)at;
        out->last = (S32)(at + frames - 1);
        return out->count > 0;
    }

    void ParseKeys(const char* list)
    {
        static char buf[4096];
        snprintf(buf, sizeof(buf), "%s", list);

        for (char* entry = strtok(buf, ","); entry != NULL; entry = strtok(NULL, ","))
        {
            if (sKeyCount == kMaxKeys || !ParseKey(entry, &sKeys[sKeyCount]))
            {
                printf("tssm: test: TSSM_TEST_KEYS: '%s' is not frame:key[+key][/frames] with "
                       "[keyboard] key names (or there are more than %d); ignored\n",
                       entry, (int)kMaxKeys);
                continue;
            }
            sKeyCount++;
        }

        // The test's keyboard from here on, whatever is plugged in and
        // whichever window has the focus.
        sTestKeyboard.down = TestKeyDown;
        sTestKeyboard.mouse_dx = 0.0f;
        sTestKeyboard.mouse_dy = 0.0f;
        iPadKeyboardSetTestSource(&sTestKeyboard);
        printf("tssm: test: a keyboard of the test's own, %d key presses\n", (int)sKeyCount);
        fflush(stdout);
    }

    void KeyFrame(S32 frame)
    {
        sKeyFrame = frame;
        for (S32 i = 0; i < sKeyCount; i++)
        {
            if (sKeys[i].first == frame)
            {
                printf("tssm: test: frame %d: keys %s\n", (int)frame, sKeys[i].text);
                fflush(stdout);
            }
        }
    }

    struct TypeName
    {
        const char* name;
        xScreenWarp::type_enum type;
    };

    const TypeName kTypes[] = {
        { "warble", xScreenWarp::TYPE_WARBLE },
        { "lens", xScreenWarp::TYPE_LENS },
        { "ripple", xScreenWarp::TYPE_RIPPLE },
        { "shockwave", xScreenWarp::TYPE_SHOCKWAVE },
        { "heat", xScreenWarp::TYPE_HEAT_SHIMMER },
        { "static", xScreenWarp::TYPE_STATIC_LENS },
    };

    void ParseWarps(const char* list)
    {
        char buf[1024];
        strncpy(buf, list, sizeof(buf) - 1);
        buf[sizeof(buf) - 1] = '\0';

        for (char* entry = strtok(buf, ","); entry != NULL; entry = strtok(NULL, ","))
        {
            if (sWarpCount == kMaxWarps)
            {
                printf("tssm: test: TSSM_TEST_WARP has more than %d entries; the rest are "
                       "ignored\n",
                       (int)kMaxWarps);
                break;
            }

            char name[32] = "";
            WarpEvent e;
            e.frame = 0;
            e.radius = 4.0f;
            e.seconds = 1.0f;
            e.intensity = 1.0f;

            const int got = sscanf(entry, "%d:%31[a-z]:%f:%f:%f", &e.frame, name, &e.radius,
                                   &e.seconds, &e.intensity);
            e.type = xScreenWarp::TYPE_INVALID;
            for (size_t i = 0; i < sizeof(kTypes) / sizeof(kTypes[0]); i++)
            {
                if (strcmp(name, kTypes[i].name) == 0)
                {
                    e.type = kTypes[i].type;
                }
            }

            if (got < 2 || e.frame < 1 || e.type == xScreenWarp::TYPE_INVALID || e.radius <= 0.0f ||
                e.seconds <= 0.0f)
            {
                printf("tssm: test: TSSM_TEST_WARP: '%s' is not "
                       "frame:type[:radius[:seconds[:intensity]]]; ignored\n",
                       entry);
                continue;
            }

            sWarps[sWarpCount++] = e;
        }
        fflush(stdout);
    }

    void ParsePlaces(const char* list)
    {
        static char buf[4096];
        strncpy(buf, list, sizeof(buf) - 1);
        buf[sizeof(buf) - 1] = '\0';

        for (char* entry = strtok(buf, ","); entry != NULL; entry = strtok(NULL, ","))
        {
            if (sPlaceCount == kMaxPlaces)
            {
                printf("tssm: test: TSSM_TEST_PLACE has more than %d entries; the rest are "
                       "ignored\n",
                       (int)kMaxPlaces);
                break;
            }

            PlaceEvent e;
            e.yaw = 0.0f;
            const int got =
                sscanf(entry, "%d:%f:%f:%f:%f", &e.frame, &e.pos.x, &e.pos.y, &e.pos.z, &e.yaw);
            if (got < 4 || e.frame < 1)
            {
                printf("tssm: test: TSSM_TEST_PLACE: '%s' is not frame:x:y:z[:yaw]; ignored\n",
                       entry);
                continue;
            }

            sPlaces[sPlaceCount++] = e;
        }
        fflush(stdout);
    }

    // As the game's own checkpoint restore (zScene.cpp's zEntPlayer_LoadCheckPoint) puts the
    // player down: the frame, its rotation, the model matrix and the camera.
    void Place(S32 frame, const PlaceEvent& e, bool quiet = false)
    {
        zPlayer* player = xglobals->___player_ent_dont_use_directly;
        if (player == NULL || player->frame == NULL || player->model == NULL)
        {
            printf("tssm: test: frame %d: no player to place\n", (int)frame);
            return;
        }

        xEntFrame* f = player->frame;
        const xVec3 was = f->mat.pos;
        const F32 yaw = e.yaw * (3.14159265f / 180.0f);

        f->mat.pos = e.pos;
        f->rot.angle = yaw;
        f->rot.axis = xVec3::m_UnitAxisY;
        xMat3x3Euler(&f->mat, yaw, 0.0f, 0.0f);
        *(xMat4x3*)player->model->Mat = f->mat;
        f->oldmat = f->mat;
        // TSSM_TEST_PLACE_CAMERA=reset: as the game's own same-level teleport
        // (zSceneSwitch), the camera is put behind the player; without it a
        // long move can leave the camera where it was. Off by default, so
        // regress's placed runs keep their reference frames.
        if (sPlaceCamReset)
        {
            zCamReset(f->mat);
        }
        player->SetCamera();

        if (quiet)
        {
            return;
        }
        printf("tssm: test: frame %d: player moved from (%.1f, %.1f, %.1f) to (%.1f, %.1f, %.1f), "
               "facing %.0f degrees\n",
               (int)frame, was.x, was.y, was.z, e.pos.x, e.pos.y, e.pos.z, e.yaw);
        fflush(stdout);
    }

    // One line: how many of the scene's spotlights are on (flag 1), how many of those are in
    // view and drawn (flag 0x100 clear), how many of those have a flare that shows with
    // spotlights = xbox (add_flare's alpha above 0: the lamp faces the camera, zSpotlight.cpp),
    // how many light volumes have the camera inside, how far
    // the camera is from the nearest beam it is beside (outside the cone's side, in units; below
    // 0 inside it), and the IDs of the lights that are on ("+" after one the camera is inside).
    void LogSpotlights(S32 frame)
    {
        zScene& s = *globals.sceneCur;
        const S32 count = s.baseCount[eBaseTypeSpotlight];
        zSpotlight* lights = (zSpotlight*)s.baseList[eBaseTypeSpotlight];
        const xMat4x3& camMat = zCamGetMatrix();
        const xVec3 cam = camMat.pos;
        S32 on = 0;
        S32 drawn = 0;
        S32 flares = 0;
        S32 inside = 0;
        F32 nearest = 1e9f;
        char ids[512];
        size_t len = 0;
        ids[0] = '\0';
        for (S32 i = 0; i < count; i++)
        {
            const zSpotlight& l = lights[i];
            if (!(l.flags & 0x1))
            {
                continue;
            }
            on++;
            const bool in = l.light_volume != NULL && l.light_volume->active() &&
                            l.light_volume->inside;
            if (!(l.flags & 0x100))
            {
                drawn++;
                // add_flare's alpha, before it is stored into a byte.
                F32 mag = l.mat.at.dot(camMat.at);
                F32 alpha = l.asset->flare.glow_min;
                if (mag < 0.0f)
                {
                    mag *= mag;
                    mag *= mag;
                    alpha = 0.5f + ((l.asset->flare.glow_max - l.asset->flare.glow_min) * mag +
                                    l.asset->flare.glow_min);
                }
                if (alpha >= 1.0f && l.asset->flare.size_max > 0.0f)
                {
                    flares++;
                }
            }
            if (in)
            {
                inside++;
            }
            // The camera against the beam: its distance along the axis, and from the axis less
            // the cone's radius there.
            const xVec3 d = cam - l.mat.pos;
            const F32 along = d.dot(l.mat.at);
            if (along >= 0.0f && along <= l.asset->max_dist)
            {
                const xVec3 off = d - l.mat.at * along;
                const F32 out = off.length() - (l.asset->radius + along * l.slope);
                if (out < nearest)
                {
                    nearest = out;
                }
            }
            if (len + 12 < sizeof(ids))
            {
                len += (size_t)snprintf(ids + len, sizeof(ids) - len, " %08X%s", (unsigned)l.id,
                                        in ? "+" : "");
            }
        }
        char near[48] = "";
        if (nearest < 1e9f)
        {
            snprintf(near, sizeof(near), ", nearest beam %.2f", nearest);
        }
        printf("tssm: test: frame %d: spotlights %d on of %d, %d drawn, %d flares, camera inside "
               "%d%s;%s\n",
               (int)frame, (int)on, (int)count, (int)drawn, (int)flares, (int)inside, near,
               on > 0 ? ids : " none");

        // The Xbox light volumes' remembered cone colours (iLightVolumeForgetCones), when the
        // count changes: no more than the level's cone shapes.
        static S32 sCones = -1;
        const S32 cones = iLightVolumeConeCount();
        if (cones != sCones)
        {
            sCones = cones;
            printf("tssm: test: frame %d: light volumes: %d cone colours kept\n", (int)frame,
                   (int)cones);
        }
        fflush(stdout);
    }

    // One line: the crowd objects (simple objects with one of the Xbox's skinned crowd models and
    // an animation), the speed of their idle cycle, and how many of them have moved on in it
    // since the line before.
    void LogCrowd(S32 frame)
    {
        zScene& s = *globals.sceneCur;
        const S32 count = s.baseCount[eBaseTypeStatic];
        zEntSimpleObj* simps = (zEntSimpleObj*)s.baseList[eBaseTypeStatic];
        S32 crowd = 0;
        S32 moved = 0;
        F32 speed = 0.0f;
        for (S32 i = 0; i < count; i++)
        {
            const zEntSimpleObj& e = simps[i];
            if (e.asset == NULL || !iExtrasCrowdModel(e.asset->modelInfoID) || e.model == NULL ||
                e.model->Anim == NULL || e.model->Anim->Single == NULL)
            {
                continue;
            }
            const xAnimSingle& single = *e.model->Anim->Single;
            if (crowd < kMaxCrowd)
            {
                if (sCrowdLogLast > 0 && single.Time != sCrowdTime[crowd])
                {
                    moved++;
                }
                sCrowdTime[crowd] = single.Time;
            }
            speed = single.CurrentSpeed;
            crowd++;
        }
        if (sCrowdLogLast > 0)
        {
            printf("tssm: test: frame %d: crowd %d objects, speed %.2f, %d moved since frame %d\n",
                   (int)frame, (int)crowd, speed, (int)moved, (int)sCrowdLogLast);
        }
        else
        {
            printf("tssm: test: frame %d: crowd %d objects, speed %.2f\n", (int)frame, (int)crowd,
                   speed);
        }
        fflush(stdout);
        sCrowdLogLast = frame;
    }
} // namespace

// Tests (co-op's one world, docs/MULTIPLAYER.md 15.9): TSSM_TEST_WATCH=
// first-last/every:id,id,... logs, every `every` frames from first to last,
// the player's place, health and control and the camera's place, and each
// listed object's state (at most 48).
namespace
{
    S32 sWatchFirst, sWatchLast, sWatchEvery;
    U32 sWatchIds[48];
    S32 sWatchCount;
    bool sWatchParsed;

    void WatchFrame(S32 frame)
    {
        if (!sWatchParsed)
        {
            sWatchParsed = true;
            const char* w = getenv("TSSM_TEST_WATCH");
            char list[1024];
            if (w != NULL && sscanf(w, "%d-%d/%d:%1023s", &sWatchFirst, &sWatchLast, &sWatchEvery, list) == 4 &&
                sWatchEvery > 0)
            {
                for (char* t = strtok(list, ","); t != NULL && sWatchCount < 48; t = strtok(NULL, ","))
                {
                    sWatchIds[sWatchCount++] = (U32)strtoul(t, NULL, 16);
                }
                printf("tssm: watch: %d objects, frames %d-%d every %d\n", (int)sWatchCount, (int)sWatchFirst,
                       (int)sWatchLast, (int)sWatchEvery);
            }
        }
        if (sWatchCount == 0 || frame < sWatchFirst || frame > sWatchLast || (frame - sWatchFirst) % sWatchEvery)
        {
            return;
        }
        if (globals.sceneCur == NULL || globals.sceneCur->base == NULL)
        {
            return;
        }
        zPlayer* player = xglobals->___player_ent_dont_use_directly;
        if (player != NULL && player->model != NULL && globals.player.s != NULL)
        {
            const xVec3& pp = *(const xVec3*)&player->model->Mat->pos;
            const xVec3& cp = globals.oldSkoolCamera.mat.pos;
            // `view`: the camera the frame is drawn from (a camera marker's in a
            // talk or a scripted show); `camera`: the game's own follow camera.
            xVec3 vp = globals.cam != NULL ? globals.cam->mat.pos : cp;
            printf("tssm: watch: frame %d player %.2f %.2f %.2f health %u control off %x camera %.2f %.2f %.2f "
                   "view %.2f %.2f %.2f\n",
                   (int)frame, pp.x, pp.y, pp.z, (unsigned)globals.player.s->Health, (unsigned)globals.player.ControlOff,
                   cp.x, cp.y, cp.z, vp.x, vp.y, vp.z);
        }
        for (S32 i = 0; i < sWatchCount; i++)
        {
            xBase* b = zSceneFindObject(sWatchIds[i]);
            if (b == NULL)
            {
                printf("tssm: watch: frame %d %08x none\n", (int)frame, (unsigned)sWatchIds[i]);
                continue;
            }
            if (!xEntValidType(b->baseType))
            {
                printf("tssm: watch: frame %d %08x type %u enabled %d\n", (int)frame, (unsigned)sWatchIds[i],
                       (unsigned)b->baseType, (int)(b->baseFlags & 1));
                continue;
            }
            xEnt* e = (xEnt*)b;
            xVec3 p = { 0, 0, 0 };
            xVec3 up = { 0, 0, 0 };
            if (e->model != NULL && e->model->Mat != NULL)
            {
                p = *(const xVec3*)&e->model->Mat->pos;
                const xVec3& u = *(const xVec3*)&e->model->Mat->up;
                F32 l = sqrtf(u.x * u.x + u.y * u.y + u.z * u.z);
                if (l > 1e-4f)
                {
                    up.assign(u.x / l, u.y / l, u.z / l);
                }
            }
            else
            {
                p = e->bound.sph.center;
            }
            S32 bstate = -1;
            if (b->baseType == eBaseTypeButton)
            {
                bstate = (S32)((_zEntButton*)e)->state;
            }
            printf("tssm: watch: frame %d %08x type %u enabled %d visible %d coll %u chkby %02x penby %02x misc %02x "
                   "pos %.2f %.2f %.2f driver %08x button %d up %.2f %.2f %.2f\n",
                   (int)frame, (unsigned)sWatchIds[i], (unsigned)b->baseType, (int)(b->baseFlags & 1),
                   (int)(e->flags & 1), (unsigned)e->collType, (unsigned)e->chkby, (unsigned)e->penby,
                   (unsigned)e->miscflags, p.x, p.y, p.z, e->driver != NULL ? (unsigned)e->driver->id : 0u,
                   (int)bstate, up.x, up.y, up.z);
        }
        fflush(stdout);
    }
} // namespace

// TSSM_TEST_BOWL_GATE: an event due on this frame (*due) moves to the next while fewer of the
// SpongeBowl's balls than the gate are rolling, up to 10 s past the frame it was asked for.
static void BowlGateHold(S32 frame, S32* due, S32* asked)
{
    if (sBowlGate <= 0 || *due == 0 || frame != *due)
    {
        return;
    }
    if (*asked == 0)
    {
        *asked = *due;
    }
    S32 rolling, older;
    U32 released, hits;
    F32 farthest;
    zEntPlayerPcBowlCounts(&rolling, &older, &released, &hits, &farthest);
    if (rolling < sBowlGate && frame < *asked + 600)
    {
        *due = frame + 1;
    }
    else
    {
        printf("tssm: test: frame %d: %d SpongeBowl balls rolling (TSSM_TEST_BOWL_GATE)\n",
               (int)frame, (int)rolling);
    }
}

void iTestEventsFrame(S32 frame)
{
    WatchFrame(frame);
    if (!sParsed)
    {
        sParsed = true;
        const char* warps = getenv("TSSM_TEST_WARP");
        if (warps != NULL && warps[0] != '\0')
        {
            ParseWarps(warps);
        }
        const char* places = getenv("TSSM_TEST_PLACE");
        if (places != NULL && places[0] != '\0')
        {
            ParsePlaces(places);
        }
        const char* scene = getenv("TSSM_TEST_SCENE");
        char sceneName[8] = "";
        if (scene != NULL && sscanf(scene, "%d:%4[A-Z0-9]", &sSceneFrame, sceneName) == 2 &&
            strlen(sceneName) == 4 && sSceneFrame > 1)
        {
            sSceneId = ((U32)sceneName[0] << 24) | ((U32)sceneName[1] << 16) | ((U32)sceneName[2] << 8) |
                       (U32)sceneName[3];
        }
        else
        {
            sSceneFrame = 0;
        }
        const char* kill = getenv("TSSM_TEST_KILL");
        if (kill == NULL || sscanf(kill, "%d:%f", &sKillFrame, &sKillRadius) != 2 || sKillFrame < 2 ||
            !(sKillRadius > 0.0f))
        {
            sKillFrame = 0;
        }
        const char* placeOn = getenv("TSSM_TEST_PLACE_ON");
        unsigned placeId = 0;
        if (placeOn != NULL &&
            sscanf(placeOn, "%d:%x:%f:%f", &sPlaceOnFrame, &placeId, &sPlaceOnDy, &sPlaceOnYaw) >= 2 &&
            sPlaceOnFrame > 1)
        {
            sPlaceOnId = placeId;
        }
        else
        {
            sPlaceOnFrame = 0;
        }
        const char* face = getenv("TSSM_TEST_FACE");
        unsigned faceId = 0;
        if (face != NULL && sscanf(face, "%d-%d/%d:%x:%f", &sFaceFirst, &sFaceLast, &sFaceEvery, &faceId,
                                   &sFaceDist) == 5 &&
            sFaceFirst > 1 && sFaceLast >= sFaceFirst && sFaceEvery > 0 && sFaceDist > 0.0f)
        {
            sFaceId = faceId;
        }
        else
        {
            sFaceFirst = 0;
        }
        const char* coopGo = getenv("TSSM_TEST_COOP_GO");
        if (coopGo != NULL && atoi(coopGo) > 1)
        {
            sCoopGoFrame = atoi(coopGo);
        }
        const char* blackout = getenv("TSSM_TEST_BLACKOUT");
        if (blackout != NULL && (sscanf(blackout, "%d:%f", &sBlackoutFrame, &sBlackoutSeconds) != 2 ||
                                 sBlackoutFrame < 2 || !(sBlackoutSeconds > 0.0f) || sBlackoutSeconds > 300.0f))
        {
            printf("tssm: test: TSSM_TEST_BLACKOUT is not frame:seconds (up to 300); ignored\n");
            sBlackoutFrame = 0;
        }
        const char* kick = getenv("TSSM_TEST_COOP_KICK");
        if (kick != NULL && atoi(kick) > 1)
        {
            sKickFrame = atoi(kick);
        }
        const char* rejoin = getenv("TSSM_TEST_COOP_REJOIN");
        if (rejoin != NULL && atoi(rejoin) > 1)
        {
            sRejoinFrame = atoi(rejoin);
        }
        const char* autoSave = getenv("TSSM_TEST_AUTOSAVE");
        if (autoSave != NULL)
        {
            char buf[128];
            strncpy(buf, autoSave, sizeof(buf) - 1);
            buf[sizeof(buf) - 1] = '\0';
            for (char* entry = strtok(buf, ","); entry != NULL && sAutoSaveCount < kMaxAutoSaves;
                 entry = strtok(NULL, ","))
            {
                S32 f = atoi(entry);
                if (f > 1)
                {
                    sAutoSaveFrames[sAutoSaveCount++] = f;
                }
            }
        }
        const char* save = getenv("TSSM_TEST_SAVE");
        if (save != NULL && atoi(save) > 1)
        {
            sSaveFrame = atoi(save);
        }
        const char* quit = getenv("TSSM_TEST_QUIT");
        if (quit != NULL && atoi(quit) > 1)
        {
            sQuitFrame = atoi(quit);
        }
        const char* gameEvents = getenv("TSSM_TEST_EVENT");
        if (gameEvents != NULL)
        {
            char buf[256];
            strncpy(buf, gameEvents, sizeof(buf) - 1);
            buf[sizeof(buf) - 1] = '\0';
            for (char* entry = strtok(buf, ","); entry != NULL && sEventCount < kMaxGameEvents;
                 entry = strtok(NULL, ","))
            {
                int f = 0;
                unsigned id = 0;
                char what[16] = "";
                U32 ev = 0;
                unsigned param = 0;
                if (sscanf(entry, "%d:%x:%15[a-z]%u", &f, &id, what, &param) >= 3 && f > 1)
                {
                    ev = strcmp(what, "teleport") == 0 ? (U32)eEventTeleportPlayer
                                                       : (strcmp(what, "cutscene") == 0
                                                              ? 0xbeu
                                                              : (strcmp(what, "run") == 0
                                                                     ? (U32)eEventRun
                                                                     : (strcmp(what, "scare") == 0
                                                                            ? (U32)eEventNMEScareBegin
                                                                            : 0u)));
                    if (strcmp(what, "bash") == 0)
                    {
                        ev = eEventHit_BubbleBash;
                    }
                    if (strcmp(what, "bowl") == 0)
                    {
                        ev = eEventHit_BubbleBowl;
                    }
                    if (strcmp(what, "controloff") == 0)
                    {
                        ev = eEventControlOff;
                    }
                    if (strcmp(what, "talk") == 0)
                    {
                        ev = eEventStartConversation;
                    }
                    if (strcmp(what, "movie") == 0 && param > 0)
                    {
                        ev = eEventPlayMovie;
                    }
                    if (strcmp(what, "controlon") == 0)
                    {
                        ev = eEventControlOn;
                    }
                    if (strcmp(what, "taskend") == 0)
                    {
                        ev = kTestTaskEnd;
                    }
                    if (strcmp(what, "taskreminder") == 0)
                    {
                        ev = kTestTaskReminder;
                    }
                }
                if (ev != 0)
                {
                    sEventFrames[sEventCount] = f;
                    sEventIds[sEventCount] = id;
                    sEventWhat[sEventCount] = ev;
                    sEventParam[sEventCount] = param;
                    sEventCount++;
                }
                else
                {
                    printf("tssm: test: TSSM_TEST_EVENT entry '%s' is not "
                           "frame:id:teleport|cutscene|run|bash|bowl|controloff|controlon|scare|talk|movieN|taskend|"
                           "taskreminder; ignored\n",
                           entry);
                }
            }
        }
        const char* stall = getenv("TSSM_TEST_STALL");
        if (stall != NULL)
        {
            char buf[128];
            strncpy(buf, stall, sizeof(buf) - 1);
            buf[sizeof(buf) - 1] = '\0';
            for (char* entry = strtok(buf, ","); entry != NULL && sStallCount < kMaxStalls; entry = strtok(NULL, ","))
            {
                int f = 0;
                float sec = 0.0f;
                if (sscanf(entry, "%d:%f", &f, &sec) == 2 && f > 1 && sec >= 0.05f && sec <= 120.0f)
                {
                    sStallFrames[sStallCount] = f;
                    sStallSeconds[sStallCount] = sec;
                    sStallCount++;
                }
                else
                {
                    printf("tssm: test: TSSM_TEST_STALL entry '%s' is not frame:seconds (0.05-120); ignored\n", entry);
                }
            }
        }
        const char* tab = getenv("TSSM_TEST_COOP_TAB");
        if (tab != NULL)
        {
            char buf[4096];
            strncpy(buf, tab, sizeof(buf) - 1);
            buf[sizeof(buf) - 1] = '\0';
            for (char* entry = strtok(buf, ";"); entry != NULL; entry = strtok(NULL, ";"))
            {
                if (sTabCount == kMaxTabSteps)
                {
                    printf("tssm: test: TSSM_TEST_COOP_TAB has more than %d entries; the rest are ignored\n",
                           (int)kMaxTabSteps);
                    break;
                }
                char* colon = strchr(entry, ':');
                int f = atoi(entry);
                if (colon != NULL && f > 1 && strlen(colon + 1) < sizeof(sTabActions[0]))
                {
                    sTabFrames[sTabCount] = f;
                    snprintf(sTabActions[sTabCount], sizeof(sTabActions[0]), "%s", colon + 1);
                    sTabCount++;
                }
                else
                {
                    printf("tssm: test: a TSSM_TEST_COOP_TAB entry is not frame:actions; ignored\n");
                }
            }
        }
        const char* placeCam = getenv("TSSM_TEST_PLACE_CAMERA");
        sPlaceCamReset = placeCam != NULL && strcmp(placeCam, "reset") == 0;
        const char* crash = getenv("TSSM_TEST_CRASH");
        if (crash != NULL && atoi(crash) > 1)
        {
            sCrashFrame = atoi(crash);
        }
        const char* close = getenv("TSSM_TEST_CLOSE");
        if (close != NULL && atoi(close) > 0)
        {
            sCloseFrame = atoi(close);
        }
        const char* health = getenv("TSSM_TEST_HEALTH");
        if (health != NULL && strncmp(health, "token+", 6) == 0)
        {
            if (sscanf(health + 6, "%d:%d", &sHealthAfterTokenMs, &sHealthValue) != 2 ||
                sHealthAfterTokenMs < 1 || sHealthValue < 0)
            {
                sHealthAfterTokenMs = 0;
            }
        }
        else if (health != NULL && (sscanf(health, "%d:%d", &sHealthFrame, &sHealthValue) != 2 ||
                                    sHealthFrame < 2 || sHealthValue < 0))
        {
            sHealthFrame = 0;
        }
        const char* power = getenv("TSSM_TEST_POWERUP");
        if (power != NULL && sscanf(power, "%d:%d", &sPowerFrame, &sPowerLevel) != 2)
        {
            sPowerFrame = 0;
        }
        const char* mp = getenv("TSSM_TEST_MP");
        if (mp != NULL && mp[0] != '\0')
        {
            char buf[512];
            snprintf(buf, sizeof(buf), "%s", mp);
            for (char* e = strtok(buf, ","); e != NULL && sPointsCount < kMaxPoints;
                 e = strtok(NULL, ","))
            {
                PointsEvent p;
                if (sscanf(e, "%d:%d", &p.frame, &p.points) == 2 && p.frame > 0 && p.points > 0)
                {
                    sPoints[sPointsCount++] = p;
                }
                else
                {
                    printf("tssm: test: TSSM_TEST_MP: '%s' is not frame:points; ignored\n", e);
                }
            }
        }
        const char* reset = getenv("TSSM_TEST_RESET");
        sResetFrame = reset != NULL && atoi(reset) > 1 ? atoi(reset) : 0;
        const char* oob = getenv("TSSM_TEST_OOB");
        sOobFrame = oob != NULL && atoi(oob) > 1 ? atoi(oob) : 0;
        const char* keep = getenv("TSSM_TEST_HEALTH_KEEP");
        sHealthKeep = keep != NULL ? atoi(keep) : 0;
        const char* upgrade = getenv("TSSM_TEST_UPGRADE");
        S32 got = upgrade != NULL ?
                      sscanf(upgrade, "%d:%d,%d:%d", &sUpgradeFrame[0], &sUpgradeIndex[0],
                             &sUpgradeFrame[1], &sUpgradeIndex[1]) :
                      0;
        for (S32 i = 0; i < 2; i++)
        {
            if (got < 2 * (i + 1) || sUpgradeIndex[i] < 0 || sUpgradeIndex[i] > 9)
            {
                sUpgradeFrame[i] = 0;
            }
        }
        const char* camLog = getenv("TSSM_TEST_CAMLOG");
        if (camLog != NULL && atoi(camLog) > 0)
        {
            sCamLogEvery = atoi(camLog);
        }
        const char* musicLog = getenv("TSSM_TEST_MUSICLOG");
        if (musicLog != NULL && atoi(musicLog) > 0)
        {
            sMusicLogEvery = atoi(musicLog);
        }
        const char* crateLog = getenv("TSSM_TEST_CRATELOG");
        if (crateLog == NULL || sscanf(crateLog, "%d-%d", &sCrateLogFirst, &sCrateLogLast) != 2)
        {
            sCrateLogFirst = sCrateLogLast = 0;
        }
        sSlideCount = 0;
        for (const char* slide = getenv("TSSM_TEST_SLIDE"); slide != NULL && sSlideCount < kMaxWindows;)
        {
            S32 k = sSlideCount;
            if (sscanf(slide, "%d-%d:%f:%f", &sSlideFirst[k], &sSlideLast[k], &sSlideVel[k][0],
                       &sSlideVel[k][1]) != 4)
            {
                break;
            }
            printf("tssm: test: the slide's speed set to (%.2f, %.2f) from frame %d to %d\n",
                   sSlideVel[k][0], sSlideVel[k][1], (int)sSlideFirst[k], (int)sSlideLast[k]);
            sSlideCount++;
            slide = strchr(slide, ',');
            slide = slide != NULL ? slide + 1 : NULL;
        }
        sHoldCount = 0;
        for (const char* hold = getenv("TSSM_TEST_HOLD"); hold != NULL && sHoldCount < kMaxWindows;)
        {
            S32 k = sHoldCount;
            if (sscanf(hold, "%d-%d", &sHoldFirst[k], &sHoldLast[k]) != 2)
            {
                break;
            }
            printf("tssm: test: holding the player still from frame %d to %d\n", (int)sHoldFirst[k],
                   (int)sHoldLast[k]);
            sHoldCount++;
            hold = strchr(hold, ',');
            hold = hold != NULL ? hold + 1 : NULL;
        }
        const char* carLog = getenv("TSSM_TEST_CARLOG");
        if (carLog != NULL && sscanf(carLog, "%d-%d", &sCarLogFirst, &sCarLogLast) != 2)
        {
            sCarLogFirst = sCarLogLast = 0;
        }
        const char* playerLog = getenv("TSSM_TEST_PLAYERLOG");
        if (playerLog != NULL &&
            sscanf(playerLog, "%d-%d", &sPlayerLogFirst, &sPlayerLogLast) != 2)
        {
            sPlayerLogFirst = sPlayerLogLast = 0;
        }
        const char* bowlGate = getenv("TSSM_TEST_BOWL_GATE");
        sBowlGate = bowlGate != NULL ? atoi(bowlGate) : 0;
        const char* bowlLog = getenv("TSSM_TEST_BOWLLOG");
        if (bowlLog != NULL && sscanf(bowlLog, "%d-%d", &sBowlLogFirst, &sBowlLogLast) != 2)
        {
            sBowlLogFirst = sBowlLogLast = 0;
        }
        const char* spotLog = getenv("TSSM_TEST_SPOTLOG");
        if (spotLog != NULL && atoi(spotLog) > 0)
        {
            sSpotLogEvery = atoi(spotLog);
        }
        const char* crowdLog = getenv("TSSM_TEST_CROWDLOG");
        if (crowdLog != NULL && atoi(crowdLog) > 0)
        {
            sCrowdLogEvery = atoi(crowdLog);
        }
        const char* mouse = getenv("TSSM_TEST_MOUSE");
        if (mouse != NULL && mouse[0] != '\0')
        {
            ParseMouse(mouse);
        }
        const char* keys = getenv("TSSM_TEST_KEYS");
        if (keys != NULL && keys[0] != '\0')
        {
            ParseKeys(keys);
        }
        const char* lookLog = getenv("TSSM_TEST_LOOKLOG");
        sLookLog = lookLog != NULL && atoi(lookLog) != 0;
        const char* uiLog = getenv("TSSM_TEST_UILOG");
        if (uiLog != NULL && atoi(uiLog) > 0)
        {
            sUILogEvery = atoi(uiLog);
        }
        const char* hudLog = getenv("TSSM_TEST_HUDLOG");
        if (hudLog != NULL && atoi(hudLog) > 0)
        {
            sHudLogEvery = atoi(hudLog);
        }
        const char* chain = getenv("TSSM_TEST_CHAIN");
        if (chain != NULL && chain[0] != '\0')
        {
            ParseChain(chain);
            sChainSwitchNs = iHostMonotonicNs();
        }
    }

    if (sChainCount > 0)
    {
        ChainFrame(frame);
    }

    MouseFrame(frame);
    if (sKeyCount > 0)
    {
        KeyFrame(frame);
    }

    // TSSM_TEST_CHEAT, TSSM_TEST_CHEATLOG (iCheats.h).
    iCheatsTestFrame(frame);
    // TSSM_TEST_REPLAY, TSSM_TEST_REPLAYLOG (iReplay.h).
    iReplayTestFrame(frame);

    // TSSM_TEST_NMELOG (iEnemyTest.h).
    iEnemyTestFrame(frame);

    if (sUILogEvery > 0 && frame % sUILogEvery == 0)
    {
        iMenuMouseLog(frame);
    }

    // The log is of the frame drawn next; 0 when that is not a frame to log.
    iHudAnchorLog(sHudLogEvery > 0 && (frame + 1) % sHudLogEvery == 0 ? frame + 1 : 0);

    if (sCarLogLast > 0 && frame >= sCarLogFirst && frame <= sCarLogLast)
    {
        // The car as zEntPlayerCarUpdate left it this frame; gRealTimeElapsed is the frame's
        // measured time (zGameLoop), before any slowdown.
        const zCar* car = zEntPlayerCarGetCar();
        const xVec3 pos = car->mat.pos;
        printf("tssm: test: frame %d: car dt %.6f share %.4f at (%.4f, %.4f, %.4f) vel (%.4f, "
               "%.4f, %.4f)\n",
               (int)frame, gRealTimeElapsed, zCarGetStepShare(), pos.x, pos.y, pos.z,
               car->velocity.x, car->velocity.y, car->velocity.z);
    }

    if (sPlayerLogLast > 0 && frame >= sPlayerLogFirst && frame <= sPlayerLogLast)
    {
        zPlayer* player = xglobals->___player_ent_dont_use_directly;
        if (player != NULL && player->frame != NULL && player->model != NULL &&
            player->model->Anim != NULL && player->model->Anim->Single->State != NULL)
        {
            const xVec3& pos = player->frame->mat.pos;
            // The slide's own speed and state after the anim name, and the frame's time
            // (tools/coop_test.py's slide fight).
            printf("tssm: test: frame %d: player at (%.3f, %.3f, %.3f) vel y %.3f jump %d anim "
                   "%s slide %.3f %.3f sliding %u dt %.4f\n",
                   (int)frame, pos.x, pos.y, pos.z, player->frame->vel.y,
                   (int)globals.player.JumpState, player->model->Anim->Single->State->Name,
                   globals.player.SlideTrackVel.x, globals.player.SlideTrackVel.z,
                   (unsigned)globals.player.SlideTrackSliding, gRealTimeElapsed);
        }
    }

    if (sBowlLogLast > 0 && frame >= sBowlLogFirst && frame <= sBowlLogLast &&
        globals.sceneCur != NULL)
    {
        S32 rolling, older;
        U32 released, hits;
        F32 farthest;
        zEntPlayerPcBowlCounts(&rolling, &older, &released, &hits, &farthest);
        printf("tssm: test: frame %d: bowl rolling %d older %d released %u hits %u farthest "
               "%.2f power %.3f deflects %u any %u setoff %u\n",
               (int)frame, (int)rolling, (int)older, (unsigned)released, (unsigned)hits,
               farthest, gPcBowlLastPower, (unsigned)gPcBowlDeflects,
               (unsigned)gPcBowlDeflectsAny, (unsigned)gPcBowlSetOffs);
        static bool sBowlFlagsLogged;
        xEntBoulder* const* balls = globals.player.bubblebowl;
        if (!sBowlFlagsLogged && balls[0] != NULL && balls[0]->basset != NULL &&
            balls[1] != NULL && balls[1]->basset != NULL)
        {
            // Once: whether a ball can be struck by another (xEntBoulder_Update's flag 0x100).
            sBowlFlagsLogged = true;
            printf("tssm: test: bowl ball asset flags 0x%x and 0x%x\n",
                   (unsigned)balls[0]->basset->flags, (unsigned)balls[1]->basset->flags);
        }
    }

    if (sSpotLogEvery > 0 && frame % sSpotLogEvery == 0 && globals.sceneCur != NULL)
    {
        LogSpotlights(frame);
    }

    if (sCrowdLogEvery > 0 && frame % sCrowdLogEvery == 0 && globals.sceneCur != NULL)
    {
        LogCrowd(frame);
    }

    if (sCrashFrame != 0 && frame == sCrashFrame)
    {
        printf("tssm: test: frame %d: TSSM_TEST_CRASH, a write through a null pointer\n",
               (int)frame);
        *(volatile int*)0 = 1;
    }

    if (sCloseFrame != 0 && frame == sCloseFrame)
    {
        printf("tssm: test: frame %d: TSSM_TEST_CLOSE, the window is asked to close\n", (int)frame);
        fflush(stdout);
        iWindowRequestClose();
    }

    // In plain play only, as TSSM_TEST_EVENT's teleport (below): a level
    // change asked for while the game is paused never starts. Or at the
    // title screen itself (none of its menus open), which turns a portal into
    // play (zMenuLoop): tools/coop_test.py's join-title host goes from its
    // title into a level so.
    bool title = gGameMode == eGameMode_Title && globals.sceneCur != NULL && globals.sceneCur->pendingPortal == NULL;
    static S32 sSceneAsked;
    BowlGateHold(frame, &sSceneFrame, &sSceneAsked);
    if (sSceneFrame != 0 && frame >= sSceneFrame && (InPlainPlay() || title))
    {
        sSceneFrame = 0;
        memset(&sScenePortalAsset, 0, sizeof(sScenePortalAsset));
        sScenePortalAsset.sceneID = sSceneId;
        memset(&sScenePortal, 0, sizeof(sScenePortal));
        sScenePortal.passet = &sScenePortalAsset;
        gLevelChanged = (U8)(globals.sceneCur->sceneID >> 24) != (U8)(sSceneId >> 24);
        globals.sceneCur->pendingPortal = &sScenePortal;
        printf("tssm: test: frame %d: going to another level (TSSM_TEST_SCENE)\n", (int)frame);
        fflush(stdout);
    }

    if (sPlaceOnFrame != 0 && frame == sPlaceOnFrame)
    {
        xBase* b = zSceneFindObject(sPlaceOnId);
        xEnt* ent = b != NULL && (b->baseType == eBaseTypePlatform || b->baseType == eBaseTypePendulum ||
                                  b->baseType == eBaseTypeStatic)
                        ? (xEnt*)b
                        : NULL;
        if (ent == NULL || ent->model == NULL)
        {
            printf("tssm: test: frame %d: TSSM_TEST_PLACE_ON: no entity %08x\n", (int)frame,
                   (unsigned)sPlaceOnId);
        }
        else
        {
            xBox box;
            xBoundGetBox(box, ent->bound);
            PlaceEvent e;
            e.frame = frame;
            e.pos.x = 0.5f * (box.lower.x + box.upper.x);
            e.pos.y = box.upper.y + sPlaceOnDy;
            e.pos.z = 0.5f * (box.lower.z + box.upper.z);
            e.yaw = sPlaceOnYaw;
            printf("tssm: test: frame %d: on entity %08x (its bound %.2f %.2f %.2f to %.2f %.2f %.2f)\n",
                   (int)frame, (unsigned)sPlaceOnId, box.lower.x, box.lower.y, box.lower.z, box.upper.x,
                   box.upper.y, box.upper.z);
            Place(frame, e);
        }
        fflush(stdout);
    }

    if (sFaceFirst != 0 && frame >= sFaceFirst && frame <= sFaceLast && (frame - sFaceFirst) % sFaceEvery == 0)
    {
        xBase* b = zSceneFindObject(sFaceId);
        xEnt* ent = b != NULL ? (xEnt*)b : NULL;
        zPlayer* player = xglobals->___player_ent_dont_use_directly;
        if (ent != NULL && ent->model != NULL && ent->model->Mat != NULL && player != NULL && player->model != NULL &&
            xEntIsVisible(ent))
        {
            const xVec3& at = *(const xVec3*)&ent->model->Mat->pos;
            const xVec3& me = *(const xVec3*)&player->model->Mat->pos;
            F32 dx = me.x - at.x, dz = me.z - at.z;
            F32 len = xsqrt(dx * dx + dz * dz);
            if (len < 0.01f)
            {
                dx = 0.0f;
                dz = 1.0f;
                len = 1.0f;
            }
            PlaceEvent e;
            e.frame = frame;
            e.pos.x = at.x + dx / len * sFaceDist;
            e.pos.y = (me.y > at.y ? me.y : at.y) + 0.25f;
            e.pos.z = at.z + dz / len * sFaceDist;
            e.yaw = xatan2(-dx, -dz) * (180.0f / 3.14159265f);
            if (sFaceCount++ < 3)
            {
                printf("tssm: test: frame %d: facing entity %08x from %.1f units (TSSM_TEST_FACE)\n", (int)frame,
                       (unsigned)sFaceId, sFaceDist);
            }
            Place(frame, e, true);
        }
    }

    if (sCoopGoFrame != 0 && frame == sCoopGoFrame)
    {
        printf("tssm: test: frame %d: the Co-op tab's \"Go to the host's level\" (TSSM_TEST_COOP_GO)\n",
               (int)frame);
        fflush(stdout);
        iCoopGoToHost();
    }

    if (sBlackoutFrame != 0 && frame == sBlackoutFrame)
    {
        printf("tssm: test: frame %d: co-op's connection is cut for %.1f s (TSSM_TEST_BLACKOUT) at clock ms %lld\n",
               (int)frame, sBlackoutSeconds, ClockMs());
        fflush(stdout);
        iCoopTestBlackout(sBlackoutSeconds);
    }

    for (S32 i = 0; i < sTabCount; i++)
    {
        if (sTabFrames[i] == frame)
        {
            printf("tssm: test: frame %d: the Co-op tab (TSSM_TEST_COOP_TAB)\n", (int)frame);
            iGuiCoopTest(sTabActions[i]);
        }
    }

    if (sKickFrame != 0 && frame == sKickFrame)
    {
        printf("tssm: test: frame %d: the Co-op tab's Kick (TSSM_TEST_COOP_KICK)\n", (int)frame);
        fflush(stdout);
        iCoopKick();
    }

    if (sRejoinFrame != 0 && frame == sRejoinFrame)
    {
        printf("tssm: test: frame %d: the Co-op tab's Rejoin (TSSM_TEST_COOP_REJOIN)\n", (int)frame);
        fflush(stdout);
        iCoopRejoin();
    }

    for (S32 i = 0; i < sStallCount; i++)
    {
        if (sStallFrames[i] == frame)
        {
            Stall(frame, sStallSeconds[i]);
        }
    }

    for (S32 i = 0; i < sEventCount; i++)
    {
        if (sEventFrames[i] == 0 || frame < sEventFrames[i] || globals.sceneCur == NULL)
        {
            continue;
        }
        // A teleport is sent only in plain play, as walking into a portal
        // sends it: sent while the game is paused (a pause or task screen),
        // the level change waits for an unpaused update while no frame is
        // shown, so the frame-counted script that would close the screen
        // never runs on, and the game spins without a picture. It waits.
        if (sEventWhat[i] == (U32)eEventTeleportPlayer && !InPlainPlay())
        {
            if (sEventWaitLogged == 0)
            {
                sEventWaitLogged = frame;
                printf("tssm: test: frame %d: event to %08x waits: the game is not in plain play "
                       "(mode %d, state %d)\n",
                       (int)frame, (unsigned)sEventIds[i], (int)gGameMode, (int)gGameState);
                fflush(stdout);
            }
            continue;
        }
        sEventFrames[i] = 0;
        sEventWaitLogged = 0;
        xBase* b = zSceneFindObject(sEventIds[i]);
        printf("tssm: test: frame %d: event %u to %08x (TSSM_TEST_EVENT)%s\n", (int)frame,
               (unsigned)sEventWhat[i], (unsigned)sEventIds[i],
               b != NULL ? "" : ": no such object in this level");
        fflush(stdout);
        if (b != NULL && sEventWhat[i] == (U32)eEventHit_BubbleBash)
        {
            F32 hitParams[4] = { 1.0f, 9.0f, 0.0f, 0.0f };
            zEntEvent(b, sEventWhat[i], hitParams);
        }
        else if (b != NULL && sEventWhat[i] == (U32)eEventHit_BubbleBowl)
        {
            // As xEntBoulder_Update's hit: the ball is the sender.
            xEnt* ball = (xEnt*)zEntPlayerGetBBowl();
            printf("tssm: test: frame %d: the SpongeBowl ball %08x hits %08x (TSSM_TEST_EVENT bowl)\n", (int)frame,
                   ball != NULL ? (unsigned)ball->id : 0u, (unsigned)b->id);
            fflush(stdout);
            if (ball != NULL)
            {
                F32 hitParams[4] = { 1.0f, 9.0f, 0.0f, 0.0f };
                zEntEvent(ball, b, eEventHit_BubbleBowl, hitParams, NULL, 0);
                zEntEvent(ball, b, eEventHit, hitParams, NULL, 0);
            }
        }
        else if (b != NULL && sEventWhat[i] == (U32)eEventPlayMovie)
        {
            F32 movieParams[4] = { (F32)sEventParam[i], 0.0f, 0.0f, 0.0f };
            zEntEvent(b, sEventWhat[i], movieParams);
        }
        else if (b != NULL && (sEventWhat[i] == kTestTaskEnd || sEventWhat[i] == kTestTaskReminder))
        {
            if (b->baseType == eBaseTypeTaskBox)
            {
                ztaskbox* k = (ztaskbox*)b;
                bool end = sEventWhat[i] == kTestTaskEnd;
                k->enable();
                k->set_state(end ? ztaskbox::STATE_END : ztaskbox::STATE_REMINDER);
                printf("tssm: test: frame %d: task box %08x put at its %s stage (state %d, talk box %08x)\n",
                       (int)frame, (unsigned)b->id, end ? "end" : "reminder", (int)k->state,
                       k->asset != NULL ? (unsigned)k->asset->talk_box : 0u);
            }
            else
            {
                printf("tssm: test: frame %d: %08x is not a task box; ignored\n", (int)frame, (unsigned)b->id);
            }
            fflush(stdout);
        }
        else if (b != NULL)
        {
            zEntEvent(b, sEventWhat[i]);
        }
    }

    for (S32 i = 0; i < sAutoSaveCount; i++)
    {
        if (sAutoSaveFrames[i] == frame)
        {
            AutoSave(frame);
        }
    }

    if (sSaveFrame != 0 && frame == sSaveFrame)
    {
        if (gGameMode == eGameMode_Game && gGameState == eGameState_Play && globals.sceneCur != NULL)
        {
            printf("tssm: test: frame %d: a save by hand into the first slot (TSSM_TEST_SAVE)\n", (int)frame);
            zSaveLoad_PcTestSaveByHand(0);
            zGameStateSwitchEvent(eEventDispatcher_SetSaveState_Saving);
            sSaveWaiting = true;
        }
        else
        {
            printf("tssm: test: frame %d: no save by hand: the game is not in plain play\n", (int)frame);
        }
        fflush(stdout);
    }
    else if (sSaveWaiting && gGameMode == eGameMode_Game && gGameState == eGameState_Play)
    {
        sSaveWaiting = false;
        printf("tssm: test: frame %d: back in play after the save screen\n", (int)frame);
        fflush(stdout);
    }

    if (sQuitFrame != 0 && frame == sQuitFrame)
    {
        if (gGameMode == eGameMode_Game && gGameState == eGameState_Play && globals.sceneCur != NULL)
        {
            printf("tssm: test: frame %d: leaving the game for the title (TSSM_TEST_QUIT)\n", (int)frame);
            zGameStateSwitchEvent(eEventDispatcher_SetGameState_Exit);
        }
        else
        {
            printf("tssm: test: frame %d: no quit: the game is not in plain play\n", (int)frame);
        }
        fflush(stdout);
    }

    if (sKillFrame != 0 && frame == sKillFrame)
    {
        Kill(frame);
        fflush(stdout);
    }

    if (sHealthAfterTokenMs > 0 && globals.player.s != NULL && gGameState == eGameState_Play)
    {
        S32 tokens = globals.player.InvGoofyGoober;
        if (sPreviousTokens >= 0 && tokens > sPreviousTokens)
        {
            sHealthDueMs = ClockMs() + sHealthAfterTokenMs;
            printf("tssm: test: frame %d: tokens %d -> %d, health event due at clock ms %lld\n",
                   (int)frame, (int)sPreviousTokens, (int)tokens, sHealthDueMs);
            sHealthAfterTokenMs = 0;
        }
        sPreviousTokens = tokens;
    }
    if (sHealthDueMs != 0 && ClockMs() >= sHealthDueMs)
    {
        sHealthFrame = frame;
        sHealthDueMs = 0;
    }
    static S32 sHealthAsked;
    BowlGateHold(frame, &sHealthFrame, &sHealthAsked);
    if (sHealthFrame != 0 && frame == sHealthFrame && globals.player.s != NULL &&
        gCurrentPlayer == eCurrentPlayerCar && xglobals->___player_ent_dont_use_directly != NULL)
    {
        // The Patty Wagon: its own hit points (the meter reads them each frame); 0 is one hit
        // at one hit point, so the game's own wreck plays out (tools/coop_test.py's car-wreck).
        zCar* car = zEntPlayerCarGetCar();
        zCarPcTestSetHealth(car, sHealthValue > 0 ? (U32)sHealthValue : 1);
        printf("tssm: test: frame %d: the Patty Wagon's hit points set to %u (TSSM_TEST_HEALTH)\n", (int)frame,
               (unsigned)car->GetHealth());
        if (sHealthValue == 0)
        {
            printf("tssm: test: frame %d: the Patty Wagon is hit (TSSM_TEST_HEALTH)\n", (int)frame);
            zEntEvent(xglobals->___player_ent_dont_use_directly, eEventHit);
        }
        fflush(stdout);
    }
    else if (sHealthFrame != 0 && frame == sHealthFrame && globals.player.s != NULL &&
        sHealthValue == 0 && xglobals->___player_ent_dont_use_directly != NULL)
    {
        printf("tssm: test: frame %d: the player is defeated (TSSM_TEST_HEALTH)\n", (int)frame);
        fflush(stdout);
        zEntEvent(xglobals->___player_ent_dont_use_directly, eEventKill);
    }
    else if (sHealthFrame != 0 && frame == sHealthFrame && globals.player.s != NULL)
    {
        U32 v = (U32)sHealthValue;
        if (v > globals.player.s->MaxHealth)
        {
            v = globals.player.s->MaxHealth;
        }
        printf("tssm: test: frame %d: health %u set to %u\n", (int)frame, (unsigned)globals.player.s->Health,
               (unsigned)v);
        globals.player.s->Health = v;
        fflush(stdout);
    }

    if (sHealthKeep > 0 && globals.player.s != NULL && globals.player.s->Health > 0 &&
        globals.player.s->Health < (U32)sHealthKeep)
    {
        globals.player.s->Health = globals.player.s->MaxHealth;
        printf("tssm: test: frame %d: health back to %u (TSSM_TEST_HEALTH_KEEP)\n", (int)frame,
               (unsigned)globals.player.s->Health);
        fflush(stdout);
    }

    if (sOobFrame != 0 && frame >= sOobFrame && InPlainPlay() &&
        xglobals->___player_ent_dont_use_directly != NULL)
    {
        sOobFrame = 0;
        printf("tssm: test: frame %d: the player is out of bounds (TSSM_TEST_OOB)\n", (int)frame);
        fflush(stdout);
        zEntEvent(xglobals->___player_ent_dont_use_directly, eEventOutOfBounds);
    }

    if (sResetFrame != 0 && frame >= sResetFrame && InPlainPlay())
    {
        sResetFrame = 0;
        printf(
            "tssm: test: frame %d: the level is reset as after a lost chance (TSSM_TEST_RESET)\n",
            (int)frame);
        fflush(stdout);
        zGameStateSwitch(eGameState_LoseChance);
    }

    if (sPowerFrame != 0 && frame == sPowerFrame)
    {
        for (S32 i = 0; i < 8; i++)
        {
            globals.player.g.PowerUp[i] = (U8)sPowerLevel;
        }
        printf("tssm: test: frame %d: every move's power-up set to %d\n", (int)frame,
               (int)sPowerLevel);
        fflush(stdout);
    }

    for (S32 i = 0; i < sPointsCount; i++)
    {
        if (sPoints[i].frame == frame && globals.player.rewardsMgr != NULL)
        {
            globals.player.rewardsMgr->IncManlinessPoints((U32)sPoints[i].points, false);
            printf("tssm: test: frame %d: %d manliness points given; now %d, %d upgrade points "
                   "unused\n",
                   (int)frame, (int)sPoints[i].points, (int)globals.player.InvManlinessPoints,
                   (int)globals.player.CurrentUnusedSkillPoints);
            fflush(stdout);
        }
    }

    for (S32 i = 0; i < 2; i++)
    {
        if (sUpgradeFrame[i] != 0 && frame == sUpgradeFrame[i] &&
            xglobals->___player_ent_dont_use_directly != NULL)
        {
            printf(
                "tssm: test: frame %d: the pause menu's upgrade of move %d (TSSM_TEST_UPGRADE); upgrade points "
                "%d%s\n",
                (int)frame, (int)sUpgradeIndex[i], (int)globals.player.CurrentUnusedSkillPoints,
                zGameIsPaused() ? "" : " (the pause menu is not open)");
            fflush(stdout);
            F32 param[4] = { (F32)sUpgradeIndex[i], 0.0f, 0.0f, 0.0f };
            zEntEvent(xglobals->___player_ent_dont_use_directly, eEventUpgradePowerUp, param);
        }
    }

    S32 latest = -1;
    for (S32 i = 0; i < sPlaceCount; i++)
    {
        if (sPlaces[i].frame == frame)
        {
            Place(frame, sPlaces[i]);
        }
        if (sPlaces[i].frame <= frame && (latest < 0 || sPlaces[i].frame >= sPlaces[latest].frame))
        {
            latest = i;
        }
    }
    S32 window;
    if (latest >= 0 && InWindow(frame, sHoldFirst, sHoldLast, sHoldCount, &window) &&
        sPlaces[latest].frame != frame)
    {
        Place(frame, sPlaces[latest], true);
    }

    if (sCrateLogLast > 0 && frame >= sCrateLogFirst && frame <= sCrateLogLast)
    {
        LogCrates(frame);
    }

    if (InWindow(frame, sSlideFirst, sSlideLast, sSlideCount, &window))
    {
        // After any TSSM_TEST_PLACE of the same frame: the sled leaves the spot at this speed (each
        // frame of the window, so landing on a slide, which takes the speed the player really
        // moved at, does not undo it).
        globals.player.SlideTrackVel.x = sSlideVel[window][0];
        globals.player.SlideTrackVel.y = 0.0f;
        globals.player.SlideTrackVel.z = sSlideVel[window][1];
    }

    if (sCamLogEvery > 0 && frame % sCamLogEvery == 0)
    {
        // The camera the game draws with (zCamSB.cpp updates it through zCameraUpdate). %g, so
        // that a camera thrown far out of the world shows as such, and a NaN as nan.
        const xVec3& pos = globals.oldSkoolCamera.mat.pos;
        printf("tssm: test: frame %d: camera at (%g, %g, %g), fly-through %s\n", (int)frame,
               (double)pos.x, (double)pos.y, (double)pos.z, zcam_fly != 0 ? "on" : "off");
        if (sLookLog)
        {
            // For the mouse look checks: where the on-foot camera sits around the player
            // (its orbit angle), how it is aimed, and who is steering it.
            const xCamera& cam = globals.oldSkoolCamera;
            printf("tssm: test: frame %d: look orbit %.4f yaw %.4f pitch %.4f at (%.3f, %.3f, "
                   "%.3f) right (%.3f, %.3f, %.3f) mouse %s\n",
                   (int)frame, (double)cam.pcur, (double)cam.yaw_cur, (double)cam.pitch_cur,
                   (double)cam.mat.at.x, (double)cam.mat.at.y, (double)cam.mat.at.z,
                   (double)cam.mat.right.x, (double)cam.mat.right.y, (double)cam.mat.right.z,
                   iMouseLookSteering() ? "steering" : "off");
            fflush(stdout);
        }
        const xCamGroup* group = globals.cam;
        const xEnt* pl = (const xEnt*)xglobals->___player_ent_dont_use_directly;
        if (group != NULL && pl != NULL && pl->model != NULL && pl->model->Mat != NULL)
        {
            const xVec3& at = *(const xVec3*)&pl->model->Mat->pos;
            printf("tssm: test: frame %d: camera group: %d cameras, showing priority %d; player at (%.2f, %.2f, "
                   "%.2f), control off %08x\n",
                   (int)frame, (int)group->size, group->primary != NULL ? (int)group->primary->cfg_common.priority : -1,
                   (double)at.x, (double)at.y, (double)at.z, (unsigned)globals.player.ControlOff);
            // And the text boxes shown (a talk's prompt and quit boxes among them), by asset ID.
            char ids[160];
            S32 n = 0, len = 0;
            ids[0] = 0;
            for (const ztextbox* t = ztextbox_shown_pc(); t != NULL; t = t->next, n++)
            {
                if (len < (S32)sizeof(ids) - 12)
                {
                    len += snprintf(ids + len, sizeof(ids) - len, " %08x", (unsigned)t->id);
                }
            }
            printf("tssm: test: frame %d: text boxes shown: %d%s\n", (int)frame, (int)n, ids);
        }
        fflush(stdout);
    }

    if (sMusicLogEvery > 0)
    {
        extern zMusicTrackInfo sMusicTrack[2];
        extern zMusicState sMusic;
        char now[160];
        snprintf(now, sizeof(now), "slot 0 %s %s vol %.2f target %.2f, slot 1 %s kind %d vol %.2f, paused %d, cutscene %s, talk %s",
                 sMusicTrack[0].sndHandle == (iSndHandle)-1 ? "none" : "has a song",
                 sMusicTrack[0].sndHandle != (iSndHandle)-1 && xSndMgrIsPlaying(sMusicTrack[0].sndHandle) ? "playing"
                                                                                                         : "silent",
                 (double)sMusicTrack[0].volume, (double)sMusicTrack[0].targetVolume,
                 sMusicTrack[1].sndHandle == (iSndHandle)-1 ? "none" : "has a song", (int)sMusicTrack[1].trackDesc,
                 (double)sMusicTrack[1].volume, (int)sMusic.bPaused,
                 globals.cmgr == NULL ? "none" : (globals.cmgr->csn != NULL ? "plays" : "set"),
                 ztalkbox::get_active() != NULL ? "open" : "none");
        if (strcmp(now, sMusicLast) != 0 || frame % sMusicLogEvery == 0)
        {
            printf("tssm: test: frame %d: music %s%s\n", (int)frame, now, strcmp(now, sMusicLast) != 0 ? " (changed)" : "");
            fflush(stdout);
            snprintf(sMusicLast, sizeof(sMusicLast), "%s", now);
        }
    }

    for (S32 i = 0; i < sWarpCount; i++)
    {
        const WarpEvent& e = sWarps[i];
        if (e.frame != frame)
        {
            continue;
        }

        xEnt* player = (xEnt*)xglobals->___player_ent_dont_use_directly;
        if (player == NULL || player->frame == NULL)
        {
            printf("tssm: test: frame %d: no player for the screen warp\n", (int)frame);
            continue;
        }

        // The player's position, as the game's own player warp (zEntPlayerFX's
        // slam) uses.
        xVec3 at = *xEntGetPos(player);
        xScreenWarp::warper* w =
            xScreenWarp::emit(at, e.radius, e.seconds, e.type, e.intensity, 1.0f, 0);
        (void)w;

        printf("tssm: test: frame %d: screen warp %s at the player (%.1f, %.1f, %.1f), radius "
               "%.1f, %.1f s, intensity %.1f\n",
               (int)frame, xScreenWarp::common_warp_names[e.type], at.x, at.y, at.z, e.radius,
               e.seconds, e.intensity);
        fflush(stdout);
    }
}
