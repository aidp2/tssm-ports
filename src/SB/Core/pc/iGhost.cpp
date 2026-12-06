// The time trial ghost, game side (iGhost.h, docs/GHOST.md): when a challenge
// starts and ends, the player's run on a fixed clock, the best run's file, and
// the see-through copy of the player's model that plays it back.

#include "iGhost.h"

#include "iFile.h"
#include "iGhostData.h"
#include "iGhostNet.h"
#include "iGhostSettings.h"
#include "iTime.h"

#include "xAnim.h"
#include "xDebug.h"
#include "xEnt.h"
#include "xLightKit.h"
#include "xMath3.h"
#include "xModel.h"
#include "xString.h"
#include "zEntPlayer.h"
#include "zGlobals.h"
#include "zRenderState.h"
#include "zScene.h"

#include <rwcore.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <vector>

// A build with co-op (IGHOST_COOP, iGhost.h): the session's state comes from co-op
// itself. A build without it (TSSM_NO_COOP, iCoopNull.cpp) has no iCoopGetStatus.
#ifdef IGHOST_COOP
#include "iCoop.h"
#endif

// zEntPlayer.cpp: the player's root as it is drawn this frame.
extern xMat4x3 rendermat;

// rw/renderstate.cpp: librw's colour write mask (a set bit is a channel written).
void rwSetColorWriteMask(U32 mask);
U32 rwGetColorWriteMask();

namespace
{
    // librw's ColorWriteMask bits.
    const U32 kWriteRGB = 1 | 2 | 4;
    const U32 kWriteAlpha = 8;

    // How the ghost looks: see-through, a little blue.
    const F32 kAlpha = 0.5f;
    const F32 kTint[3] = { 0.70f, 0.85f, 1.0f };
    // Drawn this long after its own finish, and after the player's.
    const F32 kLinger = 1.0f;
    const F32 kFadeOut = 0.5f;
    const S32 kMaxParts = 32;

    // --- the challenges' scripts, by name ----------------------------------------------

    struct ScriptIds
    {
        U32 start[6];
        U32 cont[6];
        U32 end[6][3];
        U32 lose[6];
        U32 fail[6];
        bool ready;
    } sIds;

    void InitIds()
    {
        if (sIds.ready)
        {
            return;
        }
        char name[48];
        for (int n = 1; n <= 5; n++)
        {
            snprintf(name, sizeof(name), "MINDY_%d_START_SCRIPT", n);
            sIds.start[n] = xStrHash(name);
            snprintf(name, sizeof(name), "MINDY_%d_CONTINUE_SCRIPT", n);
            sIds.cont[n] = xStrHash(name);
            snprintf(name, sizeof(name), "RACE_%d_END_SCRIPT", n);
            sIds.end[n][0] = xStrHash(name);
            // The sliding levels' win (_W, beside the lose script _L), and
            // GG02's time race.
            snprintf(name, sizeof(name), "RACE_%d_END_SCRIPT_W", n);
            sIds.end[n][1] = xStrHash(name);
            snprintf(name, sizeof(name), "RACE_%d_END_SCRIPT_01", n);
            sIds.end[n][2] = xStrHash(name);
            snprintf(name, sizeof(name), "RACE_%d_END_SCRIPT_L", n);
            sIds.lose[n] = xStrHash(name);
        }
        // MUSIC_FAIL_SCRIPT: in all seven levels only the failures run it (the
        // fail scripts, the sliding levels' _L finishes, SC02's ring race).
        static const char* const kFail[6] = { "CHALLENGE_FAIL_SCRIPT", "PLAYERDEATH_FAIL_SCRIPT",
                                              "GOOFY_CLOSE_FAIL_SCRIPT",
                                              "MAINCHALLENGE_FAIL_SCRIPT_1",
                                              "MAINCHALLENGE_FAIL_SCRIPT_2",
                                              "MUSIC_FAIL_SCRIPT" };
        for (int i = 0; i < 6; i++)
        {
            sIds.fail[i] = xStrHash(kFail[i]);
        }
        sIds.ready = true;
    }

    bool ChallengeScene(U32 scene)
    {
        for (int i = 0; i < IGHOST_SCENES; i++)
        {
            if (kGhostScenes[i] == scene)
            {
                return true;
            }
        }
        return false;
    }

    U32 CurrentScene()
    {
        return globals.sceneCur != NULL ? globals.sceneCur->sceneID : 0;
    }

    // --- the bests: this session's, for the save in use -----------------------------------

    struct Stored
    {
        bool used;
        U32 scene;
        U8 task;
        bool looked;  // the file was looked for
        bool have;
        bool onDisk;  // what `run` is, is in the file
        bool writeDue; // a new best not yet written (written after the race)
        iGhost::Run run;
        std::vector<U8> blob;

        void Reset()
        {
            used = false;
            looked = false;
            have = false;
            onDisk = false;
            writeDue = false;
            run.Clear();
            blob.clear();
        }
    };

    // One per challenge, at fixed places: the ghost drawn may point into one.
    Stored sStored[IGHOST_SCENES][IGHOST_TASKS];
    S32 sStoredTarget = -2;
    S32 sStoredGame = -2;
    U32 sStoredGen;

    void ResetStored()
    {
        for (int i = 0; i < IGHOST_SCENES; i++)
        {
            for (int t = 0; t < IGHOST_TASKS; t++)
            {
                sStored[i][t].Reset();
            }
        }
    }

    U32 FilesTag()
    {
        static U32 tag;
        static bool done;
        if (!done)
        {
            done = true;
            tag = iGhost::FilesTag(iFileAssetPlatform(NULL));
        }
        return tag;
    }

    // The challenge's entry (NULL for a level that has none).
    Stored* Slot(U32 scene, U8 task)
    {
        if (task < 1 || task > IGHOST_TASKS)
        {
            return NULL;
        }
        for (int i = 0; i < IGHOST_SCENES; i++)
        {
            if (kGhostScenes[i] == scene)
            {
                return &sStored[i][task - 1];
            }
        }
        return NULL;
    }

    // The entry in use, or NULL.
    Stored* FindStored(U32 scene, U8 task)
    {
        Stored* s = Slot(scene, task);
        return (s != NULL && s->used) ? s : NULL;
    }

    bool ReadStored(Stored* s, S32 target, S32 game)
    {
        std::vector<U8> blob;
        if (!iGhostReadFile(target, game, s->scene, s->task, blob) || blob.empty())
        {
            return false;
        }
        iGhost::Run run;
        const char* why = NULL;
        char path[600];
        iGhostFilePath(target, game, s->scene, s->task, path, sizeof(path));
        if (!iGhost::Decode(blob.data(), blob.size(), &run, &why) || run.scene != s->scene ||
            run.task != s->task)
        {
            printf("tssm: ghost: %s is not used: %s\n", path,
                   why != NULL ? why : "another challenge's ghost");
            return false;
        }
        char files[8];
        iGhost::FilesName(run.files, files);
        printf("tssm: ghost: read %s (%.3f s, %u samples, %s files)\n", path, run.finish,
               (unsigned)run.samples.size(), files[0] ? files : "unknown");
        s->run = run;
        s->blob.swap(blob);
        s->have = true;
        s->onDisk = true;
        return true;
    }

    void WriteStored(Stored* s, S32 target, S32 game)
    {
        char err[256] = "";
        char path[600];
        iGhostFilePath(target, game, s->scene, s->task, path, sizeof(path));
        s->writeDue = false;
        if (iGhostWriteFile(target, game, s->scene, s->task, s->blob, err, sizeof(err)))
        {
            s->onDisk = true;
            printf("tssm: ghost: saved %s (%.3f s, %u bytes)\n", path, s->run.finish,
                   (unsigned)s->blob.size());
        }
        else
        {
            printf("tssm: ghost: could not save %s: %s\n", path, err);
        }
    }

    // The new bests not yet written, to the save in use (none yet: kept for the
    // session, written beside the first save as SyncSlot does).
    void FlushWrites()
    {
        if (sStoredTarget < 0)
        {
            return;
        }
        for (int i = 0; i < IGHOST_SCENES * IGHOST_TASKS; i++)
        {
            Stored& s = sStored[i / IGHOST_TASKS][i % IGHOST_TASKS];
            if (s.used && s.have && s.writeDue)
            {
                WriteStored(&s, sStoredTarget, sStoredGame);
            }
        }
    }

    // Keeps sStored for the save the game uses now: another save drops it;
    // the first save of a session keeps what was recorded before it, unless
    // the save's own file is better.
    void SyncSlot()
    {
        S32 target = -1;
        S32 game = -1;
        if (!iGhostSlot(&target, &game))
        {
            target = game = -1;
        }
        const U32 gen = iGhostClearGeneration();
        if (gen != sStoredGen)
        {
            sStoredGen = gen;
            ResetStored();
        }
        if (target == sStoredTarget && game == sStoredGame)
        {
            return;
        }
        // What the old save's runs left unwritten goes beside it first.
        FlushWrites();
        const bool firstSave = sStoredTarget == -1 && target >= 0;
        sStoredTarget = target;
        sStoredGame = game;
        if (!firstSave)
        {
            ResetStored();
            return;
        }
        for (int i = 0; i < IGHOST_SCENES * IGHOST_TASKS; i++)
        {
            Stored& s = sStored[i / IGHOST_TASKS][i % IGHOST_TASKS];
            if (!s.used)
            {
                continue;
            }
            if (!s.have)
            {
                s.looked = false;
                continue;
            }
            static Stored file;
            file.Reset();
            file.scene = s.scene;
            file.task = s.task;
            if (ReadStored(&file, target, game) && file.run.finish <= s.run.finish)
            {
                s.run = file.run;
                s.blob.swap(file.blob);
                s.onDisk = true;
                s.writeDue = false;
            }
            else
            {
                WriteStored(&s, target, game);
            }
            s.looked = true;
        }
    }

    Stored* Best(U32 scene, U8 task)
    {
        SyncSlot();
        Stored* s = Slot(scene, task);
        if (s == NULL)
        {
            return NULL;
        }
        if (!s->used)
        {
            s->Reset();
            s->used = true;
            s->scene = scene;
            s->task = task;
        }
        if (!s->looked && sStoredTarget >= 0)
        {
            s->looked = true;
            ReadStored(s, sStoredTarget, sStoredGame);
        }
        return s;
    }

    // --- the challenge running now ----------------------------------------------------------

    struct Challenge
    {
        U32 scene;
        U8 task;
        bool racing;        // started, not yet finished or failed: recording
        bool shown;         // the clock runs and a ghost may be drawn
        bool justStarted;
        bool finishPending;
        bool resetPending;  // a life lost; no continue or start ran yet
        F32 finishAt;
        F32 clock;
        F32 showUntil;      // after the player's finish
        F32 scale;
    } sRun;

    iGhost::Recorder sRec;
    // Seconds until a new best is written (0: none due).
    F32 sWriteWait;
    const iGhost::Run* sPlay;
    bool sPlayPartner;
    U32 sLogEvery;
    bool sLogRead;
    U32 sDrawnFrame;
    S32 sDrawnParts;
    F32 sDrawnAlpha;
    bool sDepthPass;
    // The drawing's CPU cost (the pose and both passes), for the log.
    F32 sDrawSecs;
    U32 sDraws;

    U32 LogEvery()
    {
        if (!sLogRead)
        {
            sLogRead = true;
            const char* v = getenv("TSSM_TEST_GHOSTLOG");
            sLogEvery = v != NULL ? (U32)atoi(v) : 0;
        }
        return sLogEvery;
    }

    // --- co-op --------------------------------------------------------------------------------

    iGhostNet::Exchange sEx;
    iGhostCoopSendFn sSend;
    void* sSendCtx;
    bool sSession;
    bool sIsHost;
    bool sManualSession;
    bool sManualHost;
    U64 sNowMs;
    iGhost::Run sPartnerRun;
    U32 sPartnerCrc;
    U32 sPartnerScene;
    U8 sPartnerTask;

    // This player's best for (scene, task), told to the partner (`reply`: as
    // the answer to theirs).
    void AnnounceOf(U32 scene, U8 task, bool reply)
    {
        Stored* s = FindStored(scene, task);
        if (s != NULL && s->have && !s->blob.empty())
        {
            sEx.LocalBest(scene, task, s->run.finish, s->blob.data(), s->blob.size(), reply);
        }
        else
        {
            sEx.LocalBest(scene, task, 0.0f, NULL, 0, reply);
        }
    }

    void Announce()
    {
        if (sSession && sRun.task != 0)
        {
            AnnounceOf(sRun.scene, sRun.task, false);
        }
    }

    // The exchange's clock (ms, never 0): the port's monotonic clock, so the
    // transfer's rate and time limits are real time at any frame rate (a sum
    // of each frame's rounded milliseconds ran 1-4% off at 30, 60 or 120 fps).
    // The race itself stays on game time (sRun.clock).
    U64 TransportMs()
    {
        const iTime t = iTimeGet();
        return 1 + (U64)(t > 0 ? t : 0) / (ITIME_TICKS_PER_SECOND / 1000);
    }

    // Whether a session is up and who hosts, from co-op (or by hand). Asked
    // every frame and as a message comes in, so a message that arrives before
    // the first frame of a session is not lost.
    void RefreshSession()
    {
        // Only the levels with a ghost: a partner's BEST for any other is
        // dropped, so it cannot fill the table of the partner's bests.
        sEx.SetSceneFilter(ChallengeScene);
        bool connected = sManualSession;
        bool host = sManualHost;
        U32 session = 0;
#ifdef IGHOST_COOP
        if (!connected)
        {
            static iCoopStatus st; // 1 KB, not on the stack every frame
            iCoopGetStatus(&st);
            connected = st.connected;
            host = st.role == ICOOP_ROLE_HOST;
            session = st.session;
        }
#endif
        // A new session (co-op's number changed, a rejoin between two frames
        // included) starts the exchange over, as both ends' links do.
        static U32 sSessionId;
        const bool fresh = connected && sSession && session != sSessionId;
        sSessionId = session;
        if (connected != sSession || (connected && host != sIsHost) || fresh)
        {
            sSession = connected;
            sIsHost = host;
            sEx.Reset(host);
            sPartnerCrc = 0;
            printf("tssm: ghost: co-op session %s%s\n", connected ? "on" : "off",
                   connected ? (host ? " (host)" : " (guest)") : "");
            Announce();
        }
    }

    // The session's choice: a guest follows the host's.
    iGhost::CoopMode CoopMode()
    {
        if (!sIsHost && sEx.HostModeKnown())
        {
            return sEx.HostModeMine() ? iGhost::kCoopMine : iGhost::kCoopFastest;
        }
        return iGhostCoopSetting();
    }

    // The partner told a best: this player answers with their own for that
    // challenge (only one of them may have started it), and asks for the
    // partner's ghost at once when it will be the one drawn.
    void AnswerNews()
    {
        U32 scene = 0;
        U8 task = 0;
        bool answer = false;
        while (sEx.TakeNews(&scene, &task, &answer))
        {
            if (!ChallengeScene(scene) || task < 1 || task > IGHOST_TASKS)
            {
                continue;
            }
            Stored* s = Best(scene, task);
            if (answer)
            {
                AnnounceOf(scene, task, true);
            }
            F32 theirs = 0.0f;
            if (sEx.PartnerBest(scene, task, &theirs, NULL) &&
                iGhost::UsePartnerGhost(CoopMode(), (s != NULL && s->have) ? s->run.finish : 0.0f,
                                        theirs))
            {
                sEx.Request(scene, task);
            }
        }
    }

    void CoopUpdate(F32 dt)
    {
        RefreshSession();
        if (!sSession)
        {
            return;
        }
        sEx.SetHostMode(iGhostCoopSetting() == iGhost::kCoopMine);
        AnswerNews();
        (void)dt;
        sNowMs = TransportMs();
        if (sSend != NULL)
        {
            sEx.Pump(sNowMs, sSend, sSendCtx);
        }
    }

    // With the ghost off: only the host's choice goes out (MODE), so a guest's
    // "Co-op ghost" shows the session's whatever either player races with.
    void CoopModeOnly()
    {
        RefreshSession();
        if (!sSession || !sIsHost)
        {
            return;
        }
        sEx.SetHostMode(iGhostCoopSetting() == iGhost::kCoopMine);
        sEx.PumpMode(sSend, sSendCtx);
    }

    F32 ControlAt(U32 scene)
    {
        // kGhostScenes: the four Patty Wagon levels, then the three slides.
        for (int i = 0; i < IGHOST_SCENES; i++)
        {
            if (kGhostScenes[i] == scene)
            {
                return i < 4 ? iGhost::kControlCar : iGhost::kControlSlide;
            }
        }
        return 0.0f;
    }

    // Which run is drawn: this player's best, or in co-op the partner's when
    // that is the one the session's choice says (and it has come). Decided
    // until the player has control, then kept (iGhost::PickGhost).
    void ChooseGhost()
    {
        Stored* s = FindStored(sRun.scene, sRun.task);
        const iGhost::Run* mine = (s != NULL && s->have) ? &s->run : NULL;
        const iGhost::Run* was = sPlay;
        const iGhost::GhostPick current =
            sPlay == NULL ? iGhost::kPickNone
                          : (sPlayPartner ? iGhost::kPickPartner : iGhost::kPickMine);
        const bool locked = sRun.clock >= ControlAt(sRun.scene);

        bool wanted = false;
        bool ready = false;
        F32 theirs = 0.0f;
        U32 crc = 0;
        if (sSession && sEx.PartnerBest(sRun.scene, sRun.task, &theirs, &crc) &&
            iGhost::UsePartnerGhost(CoopMode(), mine != NULL ? mine->finish : 0.0f, theirs))
        {
            wanted = true;
            sEx.Request(sRun.scene, sRun.task);
            const std::vector<U8>* blob = sEx.PartnerGhost(sRun.scene, sRun.task);
            const bool drawing = current == iGhost::kPickPartner;
            // A newer ghost of the partner's replaces the one drawn only before the lock.
            if (blob != NULL && !blob->empty() && (!drawing || !locked) &&
                (sPartnerCrc != crc || sPartnerScene != sRun.scene || sPartnerTask != sRun.task))
            {
                const char* why = NULL;
                static iGhost::Run sDecoded;
                if (iGhost::Decode(blob->data(), blob->size(), &sDecoded, &why))
                {
                    sPartnerRun = sDecoded;
                    sPartnerCrc = crc;
                    sPartnerScene = sRun.scene;
                    sPartnerTask = sRun.task;
                }
            }
            ready = sPartnerCrc == crc && sPartnerScene == sRun.scene &&
                    sPartnerTask == sRun.task;
        }

        switch (iGhost::PickGhost(current, locked, mine != NULL, wanted, ready))
        {
        case iGhost::kPickPartner:
            if (current != iGhost::kPickPartner)
            {
                sPlay = &sPartnerRun;
                sPlayPartner = true;
            }
            break;
        case iGhost::kPickMine:
            if (current != iGhost::kPickMine)
            {
                sPlay = mine;
                sPlayPartner = false;
            }
            break;
        default:
            sPlay = NULL;
            sPlayPartner = false;
            break;
        }
        if (sPlay != was && sPlay != NULL)
        {
            printf("tssm: ghost: drawing %s best (%.3f s) at %.3f s\n",
                   sPlayPartner ? "the partner's" : "this player's", sPlay->finish, sRun.clock);
        }
    }

    // --- the player, sampled ----------------------------------------------------------------

    U8 ModelKind(const xModelInstance* m)
    {
        if (m == NULL)
        {
            return iGhost::kModelOther;
        }
        if (m == globals.player.model_spongebob)
        {
            return iGhost::kModelSpongeBob;
        }
        if (m == globals.player.model_patrick)
        {
            return iGhost::kModelPatrick;
        }
        if (m == globals.player.model_spongepat)
        {
            return iGhost::kModelSpongePat;
        }
        if (m == globals.player.model_car)
        {
            return iGhost::kModelCar;
        }
        return iGhost::kModelOther;
    }

    bool ReadPlayer(iGhost::Frame* f)
    {
        xEnt* ent = xglobals->___player_ent_dont_use_directly;
        if (ent == NULL || ent->model == NULL)
        {
            return false;
        }
        xModelInstance* m = ent->model;
        memset(f, 0, sizeof(*f));
        const xMat4x3& r = rendermat;
        f->pos[0] = r.pos.x;
        f->pos[1] = r.pos.y;
        f->pos[2] = r.pos.z;
        const F32 right[3] = { r.right.x, r.right.y, r.right.z };
        const F32 up[3] = { r.up.x, r.up.y, r.up.z };
        const F32 at[3] = { r.at.x, r.at.y, r.at.z };
        iGhost::QuatFromRows(right, up, at, f->quat);
        f->modelId = m->modelID;
        f->modelKind = ModelKind(m);
        // Not drawn, or no root yet (a slide's frozen start leaves it all zero).
        f->hidden = !globals.player.Visible ||
                    (right[0] == 0.0f && right[1] == 0.0f && right[2] == 0.0f && up[1] == 0.0f &&
                     at[2] == 0.0f);
        xAnimPlay* play = m->Anim;
        if (play != NULL && play->Single != NULL && play->Single->State != NULL)
        {
            xAnimSingle* s = play->Single;
            f->anim = s->State->ID;
            f->animTime = s->Time;
            if (s->Blend != NULL && s->Blend->State != NULL && s->Tran != NULL)
            {
                f->blendAnim = s->Blend->State->ID;
                f->blendTime = s->Blend->Time;
                F32 w = 1.0f - s->BlendFactor * s->Tran->BlendRecip;
                f->blendWeight = w < 0.0f ? 0.0f : (w > 1.0f ? 1.0f : w);
            }
        }
        return true;
    }

    void Drop(const char* why)
    {
        if (sRun.racing || sRun.shown)
        {
            char name[8];
            iGhostSceneName(sRun.scene, name);
            printf("tssm: ghost: %s task %d: %s\n", name, (int)sRun.task, why);
        }
        sRec.Stop();
        memset(&sRun, 0, sizeof(sRun));
        sPlay = NULL;
        sPlayPartner = false;
    }

    void Start(U32 scene, U8 task)
    {
        Drop("started again");
        sWriteWait = 0.0f;
        FlushWrites();
        sRun.scene = scene;
        sRun.task = task;
        sRun.racing = true;
        sRun.shown = true;
        sRun.justStarted = true;
        sRec.Begin(scene, task, iGhost::kDefaultHz, FilesTag());

        Stored* s = Best(scene, task);
        char name[8];
        iGhostSceneName(scene, name);
        if (s != NULL && s->have)
        {
            printf("tssm: ghost: %s task %d starts; best %.3f s\n", name, (int)task,
                   s->run.finish);
        }
        else
        {
            printf("tssm: ghost: %s task %d starts; no best yet\n", name, (int)task);
        }
        Announce();
        ChooseGhost();
    }

    void Finished()
    {
        iGhost::Run run;
        char name[8];
        iGhostSceneName(sRun.scene, name);
        sRun.racing = false;
        sRun.showUntil = sRun.clock + kLinger;
        if (!sRec.Finish(sRun.finishAt, &run, sRun.scale))
        {
            printf("tssm: ghost: %s task %d finished in %.3f s; not kept (%s)\n", name,
                   (int)sRun.task, sRun.finishAt,
                   sRec.Overflowed() ? "longer than a ghost can be" : "too short");
            return;
        }

        Stored* s = Best(sRun.scene, sRun.task);
        if (s == NULL)
        {
            return;
        }
        if (s->have && s->run.finish <= run.finish)
        {
            printf("tssm: ghost: %s task %d finished in %.3f s; the best stays %.3f s\n", name,
                   (int)sRun.task, run.finish, s->run.finish);
            return;
        }

        std::vector<U8> blob;
        if (!iGhost::Encode(run, blob))
        {
            printf("tssm: ghost: %s task %d finished in %.3f s; not kept (not encodable)\n", name,
                   (int)sRun.task, run.finish);
            return;
        }
        printf("tssm: ghost: %s task %d finished in %.3f s: a new best (%u samples, %u bytes)\n",
               name, (int)sRun.task, run.finish, (unsigned)run.samples.size(),
               (unsigned)blob.size());
        // The ghost drawn now may be the old best: keep drawing a copy of it.
        const bool drawingMine = sPlay == &s->run;
        static iGhost::Run sOld;
        if (drawingMine)
        {
            sOld = s->run;
            sPlay = &sOld;
        }
        s->run = run;
        s->blob.swap(blob);
        s->have = true;
        s->onDisk = false;
        s->looked = true;
        // Written once the ghost is no longer shown (iGhostFrame), not on the
        // finish frame: a slow card's write does not hitch the finish.
        s->writeDue = true;
        sWriteWait = kLinger + kFadeOut;
        if (sStoredTarget < 0)
        {
            printf("tssm: ghost: no save yet: the ghost is kept for this session\n");
        }
        Announce();
    }

    // --- drawing ----------------------------------------------------------------------------

    xModelInstance* GhostModel(const iGhost::Run& run, U8 index)
    {
        xModelInstance* slots[4] = { globals.player.model_spongebob, globals.player.model_patrick,
                                     globals.player.model_spongepat, globals.player.model_car };
        if (index < run.models.size())
        {
            const iGhost::Model& want = run.models[index];
            for (int i = 0; i < 4; i++)
            {
                if (slots[i] != NULL && slots[i]->modelID == want.id)
                {
                    return slots[i];
                }
            }
            // Another costume or other game files: the same character.
            if (want.kind < 4 && slots[want.kind] != NULL)
            {
                return slots[want.kind];
            }
        }
        xEnt* ent = xglobals->___player_ent_dont_use_directly;
        return ent != NULL ? ent->model : NULL;
    }

    struct PartSave
    {
        xModelInstance* p;
        U16 flags;
        xLightKit* kit;
        F32 alpha;
        F32 mul[3];
        xBox animBound;
        xBox combinedAnimBound;
        U32 mats;
        size_t matAt;
    };

    PartSave sParts[kMaxParts];
    std::vector<RwMatrixTag> sMatSave;

    // The state `id` of `play`'s table that can be posed (its data is there).
    xAnimState* PoseState(xAnimPlay* play, U32 id)
    {
        if (id == 0 || play == NULL || play->Table == NULL)
        {
            return NULL;
        }
        xAnimState* st = xAnimTableGetStateID(play->Table, id);
        return (st != NULL && st->Data != NULL) ? st : NULL;
    }

    F32 ClampTime(const xAnimState* st, F32 t)
    {
        F32 d = st->Data->Duration;
        t = t < 0.0f ? 0.0f : t;
        return (d > 0.0f && t > d) ? d : t;
    }

    void DrawParts(S32 count, bool depthOnly, F32 alpha)
    {
        for (S32 i = 0; i < count; i++)
        {
            xModelInstance* p = sParts[i].p;
            if (!(p->Flags & 0x1))
            {
                continue;
            }
            p->Alpha = depthOnly ? 1.0f : alpha;
            p->RedMultiplier = depthOnly ? 1.0f : kTint[0];
            p->GreenMultiplier = depthOnly ? 1.0f : kTint[1];
            p->BlueMultiplier = depthOnly ? 1.0f : kTint[2];
            xModelRenderSingle(p);
            if (!depthOnly)
            {
                sDrawnParts++;
            }
        }
    }

    void Draw(xModelInstance* m, const iGhost::Run& run, const iGhost::Pose& pose, F32 alpha)
    {
        // A model the run's state cannot pose and that has no animation of its
        // own (a loaded player model never used, for another costume or the
        // partner's character): its bones were never evaluated, so it is not
        // drawn.
        xAnimPlay* play = m->Anim;
        const bool posed = PoseState(play, pose.anim) != NULL && play->NumSingle <= 8;
        if (!posed && play != NULL && (play->Single == NULL || play->Single->State == NULL))
        {
            return;
        }

        // Everything the pose touches, kept to put back. A model of more parts
        // than that is not drawn (no player model comes near).
        S32 count = 0;
        size_t mats = 0;
        for (xModelInstance* p = m; p != NULL; p = p->Next, count++)
        {
            if (count >= kMaxParts || p->Mat == NULL)
            {
                return;
            }
            mats += (size_t)p->BoneCount + 1 + ((p->Flags >> 6) & 1);
        }
        if (sMatSave.size() < mats)
        {
            sMatSave.resize(mats);
        }
        size_t at = 0;
        count = 0;
        for (xModelInstance* p = m; p != NULL && count < kMaxParts; p = p->Next, count++)
        {
            PartSave& s = sParts[count];
            s.p = p;
            s.flags = p->Flags;
            s.kit = p->LightKit;
            s.alpha = p->Alpha;
            s.mul[0] = p->RedMultiplier;
            s.mul[1] = p->GreenMultiplier;
            s.mul[2] = p->BlueMultiplier;
            s.animBound = p->animBound;
            s.combinedAnimBound = p->combinedAnimBound;
            s.mats = p->BoneCount + 1 + ((p->Flags >> 6) & 1);
            s.matAt = at;
            memcpy(&sMatSave[at], p->Mat, s.mats * sizeof(RwMatrixTag));
            at += s.mats;
            p->LightKit = globals.player.pPlayerLightKit;
        }

        xAnimSingle singles[8];
        xAnimSingle blends[8];
        U16 nsingle = 0;
        xAnimStateBeforeAnimMatricesCallback stateCb = NULL;
        xAnimState* cbState = NULL;
        void (*playCb)(xAnimPlay*, xQuat*, xVec3*, S32) = NULL;
        static xAnimTransition sTran;
        xAnimState* st = posed ? PoseState(play, pose.anim) : NULL;
        if (st != NULL)
        {
            nsingle = play->NumSingle;
            for (U16 i = 0; i < nsingle; i++)
            {
                singles[i] = play->Single[i];
                if (play->Single[i].Blend != NULL)
                {
                    blends[i] = *play->Single[i].Blend;
                }
            }
            xAnimSingle* s = play->Single;
            s->State = st;
            s->Time = ClampTime(st, pose.animTime);
            xAnimState* bs = PoseState(play, pose.blendAnim);
            if (bs != NULL && s->Blend != NULL && pose.blendWeight > 0.0f)
            {
                memset(&sTran, 0, sizeof(sTran));
                sTran.BlendRecip = 1.0f;
                s->Blend->State = bs;
                s->Blend->Time = ClampTime(bs, pose.blendTime);
                s->Tran = &sTran;
                s->BlendFactor = 1.0f - pose.blendWeight;
            }
            else if (s->Blend != NULL)
            {
                s->Blend->State = NULL;
            }
            // Layers on top (a face, a carried thing) are the player's now, not the run's.
            for (U16 i = 1; i < nsingle; i++)
            {
                play->Single[i].State = NULL;
            }
            cbState = st;
            stateCb = st->BeforeAnimMatrices;
            st->BeforeAnimMatrices = NULL;
            playCb = play->BeforeAnimMatrices;
            play->BeforeAnimMatrices = NULL;
        }

        // The root: the run's position and rotation, at the run's scale.
        xMat4x3& root = *(xMat4x3*)m->Mat;
        F32 right[3];
        F32 up[3];
        F32 atv[3];
        iGhost::RowsFromQuat(pose.quat, right, up, atv);
        const F32 sc = run.scale;
        root.right.x = right[0] * sc;
        root.right.y = right[1] * sc;
        root.right.z = right[2] * sc;
        root.up.x = up[0] * sc;
        root.up.y = up[1] * sc;
        root.up.z = up[2] * sc;
        root.at.x = atv[0] * sc;
        root.at.y = atv[1] * sc;
        root.at.z = atv[2] * sc;
        root.pos.x = pose.pos[0];
        root.pos.y = pose.pos[1];
        root.pos.z = pose.pos[2];
        xModelEval(m);

        // Two passes where the colour write mask works: the nearest surfaces'
        // depth, then those surfaces see-through, so the ghost does not show
        // its own insides. Alpha (the glow's channel) is never written.
        void* zwrite = NULL;
        RwRenderStateGet(rwRENDERSTATEZWRITEENABLE, &zwrite);
        xLightKit* kitBefore = xLightKit_GetCurrent(globals.currWorld);
        const U32 mask = rwGetColorWriteMask();
        bool depthPass = false;
#ifndef __3DS__
        rwSetColorWriteMask(kWriteRGB);
        if (rwGetColorWriteMask() == kWriteRGB)
        {
            rwSetColorWriteMask(0);
            depthPass = rwGetColorWriteMask() == 0;
        }
#endif
        sDepthPass = depthPass;
        if (depthPass)
        {
            RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void*)TRUE);
            DrawParts(count, true, 1.0f);
        }
        rwSetColorWriteMask(mask & ~kWriteAlpha);
        RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void*)FALSE);
        DrawParts(count, false, alpha);
        rwSetColorWriteMask(mask);
        RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, zwrite);
        // As zSceneRender leaves it after the player.
        xLightKit_Enable(kitBefore, globals.currWorld);

        // Everything back as it was.
        if (nsingle != 0)
        {
            for (U16 i = 0; i < nsingle; i++)
            {
                xAnimSingle* blend = play->Single[i].Blend;
                play->Single[i] = singles[i];
                if (blend != NULL)
                {
                    *blend = blends[i];
                }
            }
            cbState->BeforeAnimMatrices = stateCb;
            play->BeforeAnimMatrices = playCb;
        }
        for (S32 i = count - 1; i >= 0; i--)
        {
            PartSave& s = sParts[i];
            xModelInstance* p = s.p;
            memcpy(p->Mat, &sMatSave[s.matAt], s.mats * sizeof(RwMatrixTag));
            p->Flags = s.flags;
            p->LightKit = s.kit;
            p->Alpha = s.alpha;
            p->RedMultiplier = s.mul[0];
            p->GreenMultiplier = s.mul[1];
            p->BlueMultiplier = s.mul[2];
            p->animBound = s.animBound;
            p->combinedAnimBound = s.combinedAnimBound;
        }
    }
} // namespace

void iGhostScriptRun(U32 scriptId, bool fresh)
{
    if (!iGhostEnabled())
    {
        return;
    }
    const U32 scene = CurrentScene();
    if (!ChallengeScene(scene))
    {
        return;
    }
    InitIds();

    for (int n = 1; n <= 5; n++)
    {
        if (scriptId == sIds.start[n])
        {
            if (fresh)
            {
                Start(scene, (U8)n);
            }
            return;
        }
        if (scriptId == sIds.cont[n])
        {
            // The sliding levels' continue after a fall: the run goes on.
            if (sRun.task == n && sRun.scene == scene)
            {
                sRun.resetPending = false;
            }
            return;
        }
        if (!sRun.racing || sRun.task != n || sRun.scene != scene)
        {
            continue;
        }
        if (scriptId == sIds.end[n][0] || scriptId == sIds.end[n][1] ||
            scriptId == sIds.end[n][2])
        {
            if (!sRun.finishPending)
            {
                // The trigger fired during this frame's update; the clock gets
                // this frame's time in iGhostFrame.
                sRun.finishPending = true;
                sRun.finishAt = sRun.clock + (sRun.justStarted ? 0.0f : xglobals->update_dt);
            }
            return;
        }
        if (scriptId == sIds.lose[n])
        {
            Drop("lost");
            return;
        }
    }
    if (sRun.racing)
    {
        for (int i = 0; i < 6; i++)
        {
            if (scriptId == sIds.fail[i])
            {
                Drop("failed");
                return;
            }
        }
    }
}

void iGhostFrame(F32 dt)
{
    if (!iGhostEnabled())
    {
        CoopModeOnly();
        if (sRun.racing || sRun.shown)
        {
            Drop("the setting was turned off");
        }
        if (sWriteWait > 0.0f)
        {
            // A best set while it was on is kept.
            sWriteWait = 0.0f;
            FlushWrites();
        }
        return;
    }

    CoopUpdate(dt);

    if (sWriteWait > 0.0f)
    {
        sWriteWait -= dt;
        if (sWriteWait <= 0.0f)
        {
            sWriteWait = 0.0f;
            FlushWrites();
        }
    }

    if (!sRun.shown)
    {
        return;
    }
    if (CurrentScene() != sRun.scene)
    {
        Drop("left the level");
        return;
    }

    if (sRun.justStarted)
    {
        sRun.justStarted = false;
        // The model's scale as drawn (the rows' length), kept with the run.
        const xVec3& right = rendermat.right;
        const F32 scale = sqrtf(right.x * right.x + right.y * right.y + right.z * right.z);
        sRun.scale = (scale > 0.01f && scale < 100.0f) ? scale : 1.0f;
    }
    else
    {
        sRun.clock += dt;
    }

    if (sRun.racing)
    {
        iGhost::Frame f;
        if (ReadPlayer(&f))
        {
            sRec.Push(sRun.clock, f);
        }
        if (sRun.finishPending && sRun.clock >= sRun.finishAt - 1e-4f)
        {
            Finished();
        }
    }

    // After the finish the ghost drawn stays the one raced against.
    if (sRun.racing)
    {
        ChooseGhost();
    }

    // Shown until its own finish (and a moment), or a moment after the player's.
    const F32 end = sPlay != NULL ? sPlay->finish + kLinger : 0.0f;
    if (!sRun.racing && (sPlay == NULL || sRun.clock > sRun.showUntil || sRun.clock > end))
    {
        sRun.shown = false;
        sPlay = NULL;
    }

    const U32 every = LogEvery();
    if (every != 0 && gFrameCount % every == 0)
    {
        iGhost::Pose pose;
        bool have = sPlay != NULL;
        if (have)
        {
            iGhost::PoseAt(*sPlay, sRun.clock, &pose);
        }
        const xVec3& pp = rendermat.pos;
        printf("tssm: ghost: frame %u clock %.3f%s samples %u player (%.2f, %.2f, %.2f) ghost ",
               (unsigned)gFrameCount, sRun.clock, sRun.racing ? " racing" : "",
               (unsigned)sRec.SampleCount(), pp.x, pp.y, pp.z);
        if (have)
        {
            printf("(%.2f, %.2f, %.2f) %s%s drawn %u parts %d alpha %.2f%s cpu %.1f us\n",
                   pose.pos[0], pose.pos[1], pose.pos[2], sPlayPartner ? "partner" : "own",
                   pose.hidden ? " hidden" : "", (unsigned)sDrawnFrame, (int)sDrawnParts,
                   sDrawnAlpha, sDepthPass ? " depth" : "",
                   sDraws ? 1e6f * sDrawSecs / sDraws : 0.0f);
            sDrawSecs = 0.0f;
            sDraws = 0;
        }
        else
        {
            printf("none\n");
        }
    }
}

void iGhostRender()
{
    if (sPlay == NULL || !sRun.shown || !iGhostEnabled() || CurrentScene() != sRun.scene)
    {
        return;
    }
    iGhost::Pose pose;
    iGhost::PoseAt(*sPlay, sRun.clock, &pose);
    if (pose.hidden)
    {
        return;
    }
    xModelInstance* m = GhostModel(*sPlay, pose.model);
    if (m == NULL || m->Mat == NULL)
    {
        return;
    }

    // Fainter when it is right on the player, and fading out at its end.
    F32 alpha = kAlpha;
    const xVec3& pp = rendermat.pos;
    const F32 dx = pose.pos[0] - pp.x;
    const F32 dy = pose.pos[1] - pp.y;
    const F32 dz = pose.pos[2] - pp.z;
    const F32 d = sqrtf(dx * dx + dy * dy + dz * dz);
    F32 near = (d - 0.5f) / 2.5f;
    near = near < 0.3f ? 0.3f : (near > 1.0f ? 1.0f : near);
    alpha *= near;
    F32 left = sPlay->finish + kLinger - sRun.clock;
    if (!sRun.racing)
    {
        const F32 afterMine = sRun.showUntil - sRun.clock;
        left = afterMine < left ? afterMine : left;
    }
    if (left < kFadeOut)
    {
        alpha *= left > 0.0f ? left / kFadeOut : 0.0f;
    }
    if (alpha <= 0.01f)
    {
        return;
    }

    sDrawnParts = 0;
    const iTime t0 = iTimeGet();
    zRenderState(SDRS_AlphaModels);
    Draw(m, *sPlay, pose, alpha);
    sDrawSecs += iTimeDiffSec(t0, iTimeGet());
    sDraws++;
    sDrawnFrame = gFrameCount;
    sDrawnAlpha = alpha;
}

void iGhostSceneExit()
{
    if (sRun.racing || sRun.shown)
    {
        Drop("left the level");
    }
    sWriteWait = 0.0f;
    FlushWrites();
}

void iGhostSceneReset(bool done)
{
    if (!iGhostEnabled() || !(sRun.racing || sRun.shown))
    {
        return;
    }
    if (!done)
    {
        // Cleared by the continue or start script the reset runs.
        sRun.resetPending = true;
        return;
    }
    if (sRun.resetPending)
    {
        Drop("a life was lost");
    }
}

S32 iGhostClearSaved()
{
    S32 target = -1;
    S32 game = -1;
    S32 n = -1;
    if (iGhostSlot(&target, &game))
    {
        n = iGhostClearFiles(target, game);
    }
    // Forget this session's too, the one drawn now included, and tell a
    // partner this player has no bests now.
    ResetStored();
    sWriteWait = 0.0f;
    if (!sPlayPartner)
    {
        sPlay = NULL;
    }
    if (sSession)
    {
        sEx.ClearLocal();
    }
    return n;
}

S32 iGhostSavedCount()
{
    S32 target = -1;
    S32 game = -1;
    if (!iGhostSlot(&target, &game))
    {
        return -1;
    }
    return iGhostCountFiles(target, game);
}

void iGhostCoopSetTransport(iGhostCoopSendFn send, void* ctx)
{
    sSend = send;
    sSendCtx = ctx;
}

void iGhostCoopReceive(const U8* data, size_t n)
{
    // With the ghost off only the host's choice is taken (MODE): bests and
    // ghosts are not kept.
    const bool modeOnly = !iGhostEnabled();
    if (modeOnly && (data == NULL || n == 0 || data[0] != iGhostNet::MSG_MODE))
    {
        return;
    }
    // The session as co-op has it now: CoopUpdate may not have run since it
    // began (a pause), and a message dropped here would not come again.
    RefreshSession();
    if (!sSession)
    {
        return;
    }
    sNowMs = TransportMs();
    const bool wasKnown = sEx.HostModeKnown();
    const bool wasMine = sEx.HostModeMine();
    const bool taken = sEx.Receive(data, n, sNowMs);
    if (taken && data[0] == iGhostNet::MSG_MODE)
    {
        if (wasKnown && wasMine == sEx.HostModeMine())
        {
            return; // said once (a host repeating itself does not fill the log)
        }
        printf("tssm: ghost: the host's Co-op ghost is %s (this game follows it)\n",
               sEx.HostModeMine() ? "My own" : "Fastest player");
        fflush(stdout);
        return;
    }
    if (!taken)
    {
        // Rationed: a partner that keeps sending bad data cannot fill the log.
        static U32 sLogged;
        if (sLogged < 8)
        {
            sLogged++;
            printf("tssm: ghost: a co-op message was dropped (%u so far)\n",
                   (unsigned)sEx.Dropped());
        }
    }
}

void iGhostCoopIdle()
{
    CoopModeOnly();
}

bool iGhostCoopHostChoice(bool* mine, bool* known)
{
    // As co-op has it now (the GUI may ask before the ghost's frame has run).
    RefreshSession();
    if (!sSession || sIsHost)
    {
        return false;
    }
    if (known != NULL)
    {
        *known = sEx.HostModeKnown();
    }
    if (mine != NULL)
    {
        *mine = sEx.HostModeKnown() && sEx.HostModeMine();
    }
    return true;
}

void iGhostCoopSession(bool connected, bool isHost)
{
    sManualSession = connected;
    sManualHost = isHost;
}
