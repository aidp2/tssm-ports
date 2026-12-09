// PC-only: one world for host and guest (docs/MULTIPLAYER.md 15). Compiled
// with the game units.
//
// The host's level block (15.2). A level's save block holds its switches
// (dispatchers, triggers, buttons, timers, counters, pickups), and the
// level's own links read them as it starts: a dispatcher switched on hides a
// wall and turns its collision off. So the guest's game loads every level the
// host is in, or goes to, from the HOST's block, and the level starts as it
// is on the host:
//   - the guest asks at its level-start barrier (EV_LEVEL_STATE_REQ); the
//     host's game thread answers: at its own barrier with the block its own
//     load is about to read, in a level it plays with a live block (the
//     game's own save into its buffer, with the buffer put back as it was);
//     the I/O threads carry it (LEVEL_BLOCK, again every 100 ms until the
//     guest's EV_LEVEL_STATE_ACK, 5 s at most);
//   - the guest checks it against its own list of the level's persistent
//     things (the layout hash, and every value field: block_check), keeps its
//     own block aside (put back when it leaves the level: its save never
//     keeps anything of a session) and writes the host's in, before zSceneLoad
//     reads it;
//   - no block within 5 s (10 while the host's game reports a stall, as its
//     own load does), or a refused one: its own block, and the level is not
//     synced. Nor is a level the guest was already in when the host came or
//     the session started. In such a level the guest compares the persistent
//     dispatchers' switches in the host's first state table message (below)
//     with its own; when one differs, the level loads again once through the
//     barrier (at most once per visit).
//
// The level's state table (15.4). While both play the level, what the
// host's game changes reaches the guest's at once: both games list the
// level's switchable things (buttons, triggers, dispatchers, scripts,
// timers, counters, conditionals, generators, hangables, vents, and the
// platforms and plain objects the shared table does not take) that a link or
// a script points at, or that are persistent, and every button, by asset ID,
// and hash the list.
// Five fields each (on, shown, solid, active: a button pressed or a
// generator running, a vent off). The host checks them once a frame and
// sends a part of the table (LEVEL_STATE) when it changed, and every part
// every half second. The guest sets every field that differs at its first
// message after arriving, a reload, a reset of its own or a reconnect, and
// after that only those the host changed, so a change of its own stays
// until the host changes the same thing. It sets them quietly, with each
// thing's own handler and without its links (their results come from the
// host too): Enable and Disable, Visible and Invisible, CollisionOn and
// CollisionOff, a button's own Press and Unpress handlers (down and showing
// pressed, or back up), a generator's On and Off, a vent's SetStateOff and
// SetStateIdle.
//   - A field a camera's trigger writes (a link sent on EnterCamera or
//     ExitCamera: PT01's goo, BB02's crowd) follows each game's own camera:
//     both games leave it out of the table (and a thing with no field left).
//   - A generator the host's game switched in this visit runs as on the
//     host every frame (a looping script of the level switches it on both
//     games: this game's own switching is undone at once).
//   - A press of this game's the host refused: every part is applied in
//     full for 10 s, so its button and what its links and scripts switched
//     here go back to the host's.
//
// Network values: the scene (A-Z 0-9 by the parser, and this game's own
// current level before anything is done for it), the request number (only
// the one this game waits on is taken), the layout hash (this game's own
// must be the same) and the block's every value field (block_check); a
// state table message's scene, table hash and length (this game's own), its
// part (the parser bounds it) and its bits (only the fields that mean
// something for a thing's kind are read). Nothing from the network is a
// pointer, a size, or an index into anything but this game's own lists.

#include "iCoop.h"
#include "iCoopInternal.h"
#include "iCoopWorldInternal.h"
#include "iWindow.h"

#include "xBase.h"
#include "xEnv.h"
#include "xEvent.h"
#include "xGroup.h"
#include "xTimer.h"
#include "xserializer.h"
#include "xString.h"
#include "xstransvc.h"
#include "zBase.h"
#include "zEGenerator.h"
#include "zEntButton.h"
#include "zEntSimpleObj.h"
#include "zGame.h"
#include "zGameState.h"
#include "zGlobals.h"
#include "zPlatform.h"
#include "zPortal.h"
#include "zScene.h"
#include "zScript.h"
#include "zVent.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <chrono>
#include <thread>
#include <vector>

using namespace iNet;

namespace
{
    const U64 kNsPerMs = 1000000ull;
    const U64 kBlockWait = 5000 * kNsPerMs; // the guest waits this long for a block
    const U64 kBlockWaitStalled = 10000 * kNsPerMs; // and this long while the host's game reports a stall
    const U64 kServeEvery = 250 * kNsPerMs; // the host makes at most one block this often
    const U64 kHostFresh = 3000 * kNsPerMs; // a player's newest state says where it is for this long
    const S32 kSceneBlockBytes = 4 * (S32)kBlockWords;
    // The state table (15.4).
    const U64 kStateGap = 50 * kNsPerMs; // a part that changed goes out at most this often
    const U64 kStateRefresh = 500 * kNsPerMs; // and every part this often anyway
    const S32 kSetPerFrame = 256; // fields the guest sets in one frame at most (the rest the next)
    const S32 kStateLogged = 64; // changes logged per visit (TSSM_COOP_LOG)
    const S32 kServeLogged = 24; // the host's lines about the guest's block requests, a session
    const U64 kStateCheckEvery = 2000 * kNsPerMs; // the guest's check line (TSSM_COOP_LOG)

    void SceneText(U32 id, char out[5])
    {
        for (int i = 0; i < 4; i++)
        {
            char c = (char)(id >> (24 - 8 * i));
            out[i] = ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) ? c : '?';
        }
        out[4] = '\0';
    }

    // --- the level's persistent things, as zSceneLoad reads them -----------------------------

    struct Layout
    {
        std::vector<PersistThing> t;
        std::vector<xBase*> b;
        U32 hash;
    };

    // zSceneLoad's switch (zScene.cpp), type by type.
    U8 KindOf(const xBase* b, F32* most)
    {
        *most = 0.0f;
        switch (b->baseType)
        {
        case eBaseTypeTrigger:
        case eBaseTypePlatform:
        case eBaseTypeStatic:
        case eBaseTypePendulum:
        case eBaseTypeHangable:
        case eBaseTypeEGenerator:
            return PK_ENT;
        case eBaseTypePickup:
            return PK_PICKUP;
        case eBaseTypeEnv:
        case eBaseTypeFog:
        case eBaseTypeLight:
        case eBaseTypeCamera:
        case eBaseTypeMovePoint:
        case eBaseTypePortal:
        case eBaseTypeGroup:
        case eBaseTypeSurface:
        case eBaseTypeScript:
        case eBaseTypeVolume:
        case eBaseTypeCond:
        case eBaseTypeTaxi:
        case eBaseTypeCameraFly:
        case eBaseTypeCameraTweak:
            return PK_BASE;
        case eBaseTypeDispatcher:
            return PK_DISPATCHER;
        case eBaseTypeTimer:
        {
            const xTimerAsset* a = ((const xTimer*)b)->tasset;
            if (a != NULL)
            {
                F32 m = a->seconds + fabsf(a->randomRange);
                *most = (m == m && m > 0.0f) ? m : 0.0f;
            }
            return PK_TIMER;
        }
        case eBaseTypeCounter:
            return PK_COUNTER;
        case eBaseTypeButton:
            return PK_BUTTON;
        case eBaseTypeTaskBox:
            return PK_TASKBOX;
        case eBaseTypeTeleportBox:
            return PK_TELEBOX;
        case eBaseTypeRaceTimer:
            return PK_RACETIMER;
        default:
            return PK_NONE;
        }
    }

    // The things whose state the level's block holds, in the level's own
    // order. `beforeSetup`: between zGameInit and zGameSetup, where camera
    // fly-throughs and taxis are not marked persistent yet (zSceneSetup marks
    // them, before zSceneLoad reads the block).
    void BuildLayout(zScene* sc, bool beforeSetup, Layout* out)
    {
        out->t.clear();
        out->b.clear();
        for (U32 i = 0; sc != NULL && sc->base != NULL && i < sc->num_base; i++)
        {
            xBase* b = sc->base[i];
            if (b == NULL)
            {
                continue;
            }
            bool persistent = (b->baseFlags & 0x2) != 0 ||
                              (beforeSetup && (b->baseType == eBaseTypeCameraFly || b->baseType == eBaseTypeTaxi));
            if (!persistent)
            {
                continue;
            }
            PersistThing t;
            t.kind = KindOf(b, &t.most);
            t.type = b->baseType;
            t.id = b->id;
            out->t.push_back(t);
            out->b.push_back(b);
        }
        out->hash = layout_hash(out->t.data(), out->t.size());
    }

    // --- the save buffer -------------------------------------------------------------------

    st_SERIAL_CLIENTINFO* Client(U32 tag)
    {
        xSerial s;
        s.setClient(tag);
        return s.ctxtdata;
    }

    // The buffer's block of `scene` into `b` (none when its first bit says so).
    bool CopyClient(U32 scene, LevelBlock* b)
    {
        const st_SERIAL_CLIENTINFO* c = Client(scene);
        if (c == NULL || c->membuf == NULL || c->actsize != kSceneBlockBytes)
        {
            return false;
        }
        memset(b->w, 0, sizeof(b->w));
        b->flags = 0;
        if (c->membuf[0] & 1)
        {
            for (size_t i = 0; i < kBlockWords; i++)
            {
                b->w[i] = (U32)c->membuf[i];
            }
            b->flags = LB_HAS;
        }
        return true;
    }

    struct Kept
    {
        st_SERIAL_CLIENTINFO* c;
        std::vector<S32> w;
    };

    void Keep(U32 tag, Kept* k)
    {
        k->c = Client(tag);
        k->w.clear();
        if (k->c != NULL && k->c->membuf != NULL && k->c->actsize > 0)
        {
            k->w.assign(k->c->membuf, k->c->membuf + k->c->actsize / 4);
        }
    }

    void Put(const Kept& k)
    {
        if (k.c != NULL && k.c->membuf != NULL && (size_t)(k.c->actsize / 4) == k.w.size())
        {
            memcpy(k.c->membuf, k.w.data(), k.w.size() * sizeof(S32));
        }
    }

    // Host: this level as it is now, by the game's own save (zSceneSave
    // writes the player's block, the counters' and the level's): the three
    // are copied aside first and put back after, so this game's buffer is as
    // it was.
    bool LiveBlock(zScene* sc, LevelBlock* b)
    {
        Kept plyr, cntr, lvl;
        Keep('PLYR', &plyr);
        Keep('CNTR', &cntr);
        Keep(sc->sceneID, &lvl);
        zSceneSave(sc);
        bool ok = CopyClient(sc->sceneID, b);
        Put(plyr);
        Put(cntr);
        Put(lvl);
        return ok;
    }

    // --- state --------------------------------------------------------------------------------

    // Host: the guest's newest request not answered yet.
    U32 sReqScene;
    U16 sReqId;
    bool sReqPending;
    U64 sServedAt;
    S32 sServeLogged;
    // Guest: this game's request numbers (never 0).
    U16 sNextReq;
    // Guest: the level loaded from the host's block in this visit, or 0; the
    // level loaded again to match (at most once a visit: kept across that
    // reload), and the one due to.
    U32 sSynced;
    U32 sReloaded;
    U32 sReloadDue;
    // The session sSynced belongs to: in a new one (a join, or joining again)
    // the level is checked again, the host's may have changed since this
    // game's load.
    U32 sMarkEpoch;

    U16 NextReq()
    {
        sNextReq++;
        if (sNextReq == 0)
        {
            sNextReq = 1;
        }
        return sNextReq;
    }

    void Ask(U32 scene, U16 req)
    {
        iCoopExpectLevelBlock(scene, req);
        GameEvent e;
        memset(&e, 0, sizeof(e));
        e.type = EV_LEVEL_STATE_REQ;
        e.scene = scene;
        e.id = req;
        iCoopPushEvent(e);
    }

    void Answer(const LevelBlock& b, U8 kind)
    {
        GameEvent e;
        memset(&e, 0, sizeof(e));
        e.type = EV_LEVEL_STATE_ACK;
        e.scene = b.scene;
        e.id = b.req;
        e.kind = kind;
        iCoopPushEvent(e);
    }

    // Guest: the checks every block from the host passes before any of it is
    // used. `w` gets the block to load (the teleport boxes' player state
    // cleared). FALSE, logged, when it fails one.
    bool CheckBlock(const LevelBlock& b, const Layout& L, U32 w[kBlockWords], size_t* bits)
    {
        char t[5];
        SceneText(b.scene, t);
        if (b.layout != L.hash)
        {
            printf("tssm: coop: %s: the host's level block was refused: its level is laid out differently (layout "
                   "%08x, here %08x)\n",
                   t, (unsigned)b.layout, (unsigned)L.hash);
            fflush(stdout);
            return false;
        }
        memcpy(w, b.w, sizeof(b.w));
        *bits = 0;
        if (!(b.flags & LB_HAS))
        {
            return true; // no block: the level as it starts without one (memset by the parser's rule)
        }
        size_t at = 0;
        U8 fault = block_check(w, L.t.data(), L.t.size(), NULL, &at, bits);
        if (fault != BF_OK)
        {
            printf("tssm: coop: %s: the host's level block was refused: %s (thing %d of %d, id %08x)\n", t,
                   block_fault_text(fault), (int)at, (int)L.t.size(),
                   at < L.t.size() ? (unsigned)L.t[at].id : 0u);
            fflush(stdout);
            return false;
        }
        return true;
    }

    bool PlainPlay()
    {
        zScene* sc = globals.sceneCur;
        return sc != NULL && gGameState == eGameState_Play && !zGameIsPaused() && globals.cmgr == NULL &&
               sc->pendingPortal == NULL && globals.player.s != NULL && globals.player.s->Health != 0 &&
               !iCoopFlowTalkBusy(iCoopNowNs()); // protocol 16: not in the middle of a talk (21.3)
    }

    // --- the host ------------------------------------------------------------------------------

    void HostServe(bool atBarrier)
    {
        U32 scene = 0;
        U16 req = 0;
        while (iCoopTakeBlockRequest(&scene, &req))
        {
            sReqScene = scene;
            sReqId = req;
            sReqPending = true;
        }
        if (!sReqPending)
        {
            return;
        }
        U64 now = iCoopNowNs();
        if (sServedAt != 0 && now - sServedAt < kServeEvery)
        {
            return; // in a moment (a newer request replaces this one meanwhile)
        }
        // Every request handled counts against kServeEvery, answered or not
        // (a guest asking for another level as fast as it can gets one
        // look a quarter second), and the lines about them are capped.
        sReqPending = false;
        sServedAt = now;
        bool log = sServeLogged < kServeLogged;
        sServeLogged += log ? 1 : 0;
        const char* more = sServeLogged == kServeLogged ? " (more lines of this kind are not logged this session)" : "";
        zScene* sc = globals.sceneCur;
        char t[5], here[5];
        SceneText(sReqScene, t);
        SceneText(sc != NULL ? sc->sceneID : 0, here);
        if (sc == NULL || sc->sceneID != sReqScene)
        {
            if (log)
            {
                printf("tssm: coop: the guest asked for the level block of %s (request %u), but this game is in %s; "
                       "not answered%s\n",
                       t, (unsigned)sReqId, here, more);
                fflush(stdout);
            }
            return;
        }
        static LevelBlock b;
        memset(&b, 0, sizeof(b));
        b.scene = sReqScene;
        b.req = sReqId;
        Layout L;
        BuildLayout(sc, atBarrier, &L);
        b.layout = L.hash;
        bool ok = atBarrier ? CopyClient(sReqScene, &b) : LiveBlock(sc, &b);
        if (!ok)
        {
            if (log)
            {
                printf("tssm: coop: the guest asked for the level block of %s; this game's save has no room for it "
                       "(not answered)%s\n",
                       t, more);
                fflush(stdout);
            }
            return;
        }
        iCoopPostLevelBlock(b);
        if (log)
        {
            printf("tssm: coop: the guest asked for the level block of %s (request %u); sent %s (%s, layout %08x, %d "
                   "persistent things)%s\n",
                   t, (unsigned)b.req, (b.flags & LB_HAS) ? "it" : "\"none\"",
                   atBarrier ? "the one this game's load reads" : "this level as it is now", (unsigned)b.layout,
                   (int)L.t.size(), more);
            fflush(stdout);
        }
    }

    // --- the guest -----------------------------------------------------------------------------

    // Waits for the block of request `req` of `scene`, keeping the window
    // answering: kBlockWait, or kBlockWaitStalled while the host's game
    // reports a stall (its own load).
    bool WaitBlock(LevelBlock* out, U64* waited)
    {
        U64 from = iCoopNowNs();
        U64 lastPump = 0;
        for (;;)
        {
            U64 now = iCoopNowNs();
            *waited = now - from;
            if (iCoopTakeLevelBlock(out))
            {
                return true;
            }
            if (!iCoopConnected())
            {
                return false;
            }
            U64 limit = iCoopPartnerStalled(NULL) ? kBlockWaitStalled : kBlockWait;
            if (now - from >= limit)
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

    // The host's block into this game's buffer for `scene`, its own kept
    // aside first.
    void LoadHostBlock(U32 scene, const U32 w[kBlockWords], bool has)
    {
        iCoopCombatKeepOwnBlock(scene);
        st_SERIAL_CLIENTINFO* c = Client(scene);
        if (c == NULL || c->membuf == NULL || c->actsize != kSceneBlockBytes)
        {
            return; // CheckClient said there is room before the request
        }
        for (size_t i = 0; i < kBlockWords; i++)
        {
            c->membuf[i] = has ? (S32)w[i] : 0;
        }
        iCoopWorldHostBlockLoaded(scene);
    }

    // --- the level's state table (15.4) ------------------------------------------------------

    enum
    {
        ST_ON = 1 << SF_ON,
        ST_SHOWN = 1 << SF_SHOWN,
        ST_SOLID = 1 << SF_SOLID,
        ST_ACTIVE = 1 << SF_ACTIVE,
        ST_VENT = 1 << SF_VENT_OFF,
    };

    struct SThing
    {
        xBase* b;
        U32 id;
        U8 type;
    };

    // The table, in asset ID order, and per thing the fields that mean
    // something for its kind.
    std::vector<SThing> sT;
    std::vector<U8> sTUse;
    zScene* sTScene;
    U32 sTSceneId;
    U32 sTHash;
    bool sTBuilt;
    // Host: the fields as last sent, and when each part went.
    std::vector<U8> sTSent;
    U64 sTPostedAt[kStateParts];
    bool sTGuestHere;
    U32 sTSeq;
    // Guest: the host's fields as last seen, the fields due to be set to
    // them, how many things have one; the parts whose next message is
    // applied in full; the session that was for.
    std::vector<U8> sTSeen;
    std::vector<U8> sTDue;
    S32 sTDueThings;
    bool sTFull[kStateParts];
    U32 sTEpoch;
    // Guest: the check against the host's dispatchers (a level not loaded
    // from its block), one per visit and session, part by part.
    bool sTCheckWanted;
    bool sTCheckPart[kStateParts];
    S32 sTCheckDisp, sTCheckDiffer;
    U32 sTCheckFirst;
    // Guest: messages for another table (counted for the Co-op tab's "level
    // differs" line), the log's limits and its check line.
    S32 sTMismatch;
    bool sTMismatchLogged;
    S32 sTLogged;
    S32 sTSetCount;
    S32 sTUnset;
    U64 sTCheckLogAt;
    // Guest: a part of the host's state for this table came this visit (its
    // button presses go to the host only then, 15.5), and when the newest did.
    bool sTHeard;
    U64 sTHeardAt;
    // Guest: until when every part is applied in full (a refused press).
    U64 sTFullUntil;
    const U64 kResyncFor = 10000 * kNsPerMs;
    // Guest: per thing, the fields set as the host has them every frame,
    // not only when the host's change: a generator's running once the host's
    // game switched it this visit (a looping script of the level switches it
    // on both games; this game's own switching is undone at once, so it
    // runs the host's cycle only). sTOwnedList: the things with any.
    std::vector<U8> sTOwned;
    std::vector<U16> sTOwnedList;

    const char* FieldName(U8 f)
    {
        switch (f)
        {
        case ST_ON: return "on";
        case ST_SHOWN: return "shown";
        case ST_SOLID: return "solid";
        case ST_ACTIVE: return "active";
        case ST_VENT: return "vent off";
        default: return "?";
        }
    }

    bool HasModel(const xBase* b)
    {
        const xEnt* e = (const xEnt*)b;
        return e->model != NULL && e->model->Mat != NULL;
    }

    // Whether `b` belongs in the table, and its fields. The handlers the
    // guest calls for a field need what is checked here (a model for
    // Visible and CollisionOn).
    bool Use(xBase* b, U8* use)
    {
        switch (b->baseType)
        {
        case eBaseTypePlatform:
            if (!HasModel(b) || iCoopWorldLookup(b) >= 0)
            {
                return false; // a shared one goes with the snapshot (15.3)
            }
            *use = ST_ON | ST_SHOWN | ST_SOLID;
            return true;
        case eBaseTypeStatic:
            // Not a breakable (the snapshot), nor a thing to throw (each
            // player's own: picked up, thrown, back).
            if (!HasModel(b) || iCoopWorldLookup(b) >= 0 || (((zEntSimpleObj*)b)->moreFlags & 0x8))
            {
                return false;
            }
            *use = ST_ON | ST_SHOWN | ST_SOLID;
            return true;
        case eBaseTypeButton:
        {
            const _zEntButton* t = (const _zEntButton*)b;
            if (!HasModel(b) || t->basset == NULL)
            {
                return false;
            }
            // A pressure plate (actMethod 1) is pressed while a player
            // stands on it: each player's own (a later step).
            *use = ST_ON | ST_SHOWN | ST_SOLID | (t->basset->actMethod == 1 ? 0 : ST_ACTIVE);
            return true;
        }
        case eBaseTypeTrigger:
        case eBaseTypeDispatcher:
        case eBaseTypeScript:
        case eBaseTypeTimer:
        case eBaseTypeCounter:
        case eBaseTypeCond:
            *use = ST_ON;
            return true;
        case eBaseTypeEGenerator:
            if (!HasModel(b))
            {
                return false;
            }
            *use = ST_ON | ST_SHOWN | ST_SOLID | ST_ACTIVE;
            return true;
        case eBaseTypeHangable:
            if (!HasModel(b))
            {
                return false;
            }
            *use = ST_ON | ST_SHOWN;
            return true;
        case eBaseTypeVent:
            *use = ST_ON | ST_VENT;
            return true;
        default:
            return false;
        }
    }

    // A thing's fields as its game has them now.
    U8 Fields(const SThing& t, U8 use)
    {
        const xBase* b = t.b;
        U8 v = (b->baseFlags & 0x1) ? ST_ON : 0;
        switch (t.type)
        {
        case eBaseTypePlatform:
        {
            const zPlatform* p = (const zPlatform*)b;
            v |= (p->flags & 0x1) ? ST_SHOWN : 0;
            // A breakaway platform drops its collision while it breaks under
            // a player and takes it back after: each game's own, so it reads
            // solid then; only an event's CollisionOff, at rest, counts.
            if (p->chkby != XENT_COLLTYPE_NONE || (p->subType == ZPLATFORM_SUBTYPE_BREAKAWAY && p->state != 0))
            {
                v |= ST_SOLID;
            }
            break;
        }
        case eBaseTypeStatic:
        {
            const xEnt* e = (const xEnt*)b;
            v |= (e->flags & 0x1) ? ST_SHOWN : 0;
            v |= (e->collType != XENT_COLLTYPE_NONE && (e->chkby & XENT_COLLTYPE_PLYR)) ? ST_SOLID : 0;
            break;
        }
        case eBaseTypeButton:
        {
            const _zEntButton* e = (const _zEntButton*)b;
            v |= (e->flags & 0x1) ? ST_SHOWN : 0;
            v |= (e->chkby & XENT_COLLTYPE_PLYR) ? ST_SOLID : 0;
            v |= (e->state == 1 || e->state == 3) ? ST_ACTIVE : 0;
            break;
        }
        case eBaseTypeEGenerator:
        {
            const xEnt* e = (const xEnt*)b;
            v |= (e->flags & 0x1) ? ST_SHOWN : 0;
            v |= (e->chkby != XENT_COLLTYPE_NONE) ? ST_SOLID : 0;
            v |= (((const zEGenerator*)b)->flags & 0x1) ? ST_ACTIVE : 0; // its own flags: running
            break;
        }
        case eBaseTypeHangable:
            v |= (((const xEnt*)b)->flags & 0x1) ? ST_SHOWN : 0;
            break;
        case eBaseTypeVent:
            v |= ((const zVent*)b)->state == eVentStateOff ? ST_VENT : 0;
            break;
        default:
            break;
        }
        return (U8)(v & use);
    }

    void ClearStateTable()
    {
        sT.clear();
        sTUse.clear();
        sTSent.clear();
        sTSeen.clear();
        sTDue.clear();
        sTDueThings = 0;
        sTScene = NULL;
        sTSceneId = 0;
        sTHash = 0;
        sTBuilt = false;
        sTGuestHere = false;
        for (size_t p = 0; p < kStateParts; p++)
        {
            sTPostedAt[p] = 0;
            sTFull[p] = true;
            sTCheckPart[p] = false;
        }
        sTCheckWanted = false;
        sTCheckDisp = sTCheckDiffer = 0;
        sTCheckFirst = 0;
        sTLogged = 0;
        sTSetCount = 0;
        sTUnset = 0;
        sTCheckLogAt = 0;
        sTHeard = false;
        sTHeardAt = 0;
        sTFullUntil = 0;
        sTOwned.clear();
        sTOwnedList.clear();
    }

    // The fields a link with these events writes when it is sent because a
    // camera came into or left a trigger (EnterCamera, ExitCamera): each
    // game's own camera, so each game's own (PT01's goo, BB02's crowd and
    // water, 15.4). 0 for any other link.
    U8 CameraFields(U16 srcEvent, U16 dstEvent)
    {
        if (srcEvent != eEventEnterCamera && srcEvent != eEventExitCamera)
        {
            return 0;
        }
        switch (dstEvent)
        {
        case eEventVisible:
        case eEventInvisible:
        case eEventFastVisible:
        case eEventFastInvisible:
            return ST_SHOWN;
        case eEventCollision_Visible_On:
        case eEventCollision_Visible_Off:
            return ST_SHOWN | ST_SOLID;
        case eEventCollisionOn:
        case eEventCollisionOff:
            return ST_SOLID;
        case eEventEnable:
        case eEventDisable:
            return ST_ON;
        case eEventOn:
        case eEventOff:
        case eEventToggle:
        case eEventPress:
        case eEventUnpress:
            return ST_ACTIVE;
        case eEventVentSetStateIdle:
        case eEventVentSetStateWarn:
        case eEventVentSetStateDamage:
        case eEventVentSetStateOff:
            return ST_VENT;
        default:
            return 0; // culling (VisibilityCullOn/Off: not a field), sounds, a script's Run or Reset
        }
    }

    bool StateTableCurrent()
    {
        zScene* sc = globals.sceneCur;
        return sTBuilt && sc != NULL && sc == sTScene && sc->sceneID == sTSceneId;
    }

    // Both games make it the same way from the level's own data: the things
    // a link or a script's event points at (a group's things, its groups'
    // too), the persistent ones and every button, of the kinds Use takes, by
    // asset ID.
    void BuildStateTable()
    {
        ClearStateTable();
        zScene* sc = globals.sceneCur;
        if (sc == NULL || sc->base == NULL)
        {
            return;
        }
        // Each thing with the fields a camera's links write to it
        // (CameraFields): those stay each game's own.
        typedef std::pair<xBase*, U8> Found;
        std::vector<Found> found;
        std::vector<std::pair<U32, U8> > ids; // a link's or a script event's target, and its camera fields
        for (U32 i = 0; i < sc->num_base; i++)
        {
            xBase* b = sc->base[i];
            if (b == NULL)
            {
                continue;
            }
            // Every button too: a guest's press of one goes to the host by
            // its place in the table (15.5), and a quarter of the levels'
            // buttons are neither persistent nor pointed at.
            if ((b->baseFlags & 0x2) || b->baseType == eBaseTypeButton)
            {
                found.push_back(Found(b, 0));
            }
            for (S32 k = 0; b->link != NULL && k < (S32)b->linkCount; k++)
            {
                const xLinkAsset& l = b->link[k];
                ids.push_back(std::make_pair(l.dstAssetID, CameraFields(l.srcEvent, l.dstEvent)));
            }
            if (b->baseType == eBaseTypeScript)
            {
                const _zScript* s = (const _zScript*)b;
                if (s->tasset != NULL)
                {
                    const xScriptEventAsset* ev = (const xScriptEventAsset*)(s->tasset + 1);
                    for (U32 k = 0; k < s->tasset->eventCount; k++)
                    {
                        ids.push_back(std::make_pair(ev[k].widget, (U8)0));
                    }
                }
            }
        }
        // A group opens once for each set of camera fields it is sent with
        // (a group in itself, or twice, opens once each).
        std::vector<Found> groups;
        for (size_t k = 0; k < ids.size(); k++)
        {
            xBase* b = zSceneFindObject(ids[k].first);
            U8 cam = ids[k].second;
            if (b == NULL)
            {
                continue;
            }
            if (b->baseType != eBaseTypeGroup)
            {
                found.push_back(Found(b, cam));
                continue;
            }
            if (std::find(groups.begin(), groups.end(), Found(b, cam)) != groups.end())
            {
                continue;
            }
            groups.push_back(Found(b, cam));
            xGroup* g = (xGroup*)b;
            U32 n = g->asset != NULL ? xGroupGetCount(g) : 0;
            for (U32 j = 0; j < n; j++)
            {
                ids.push_back(std::make_pair(xGroupGetItem(g, j), cam));
            }
        }
        // Once each, with every camera field any of its links writes.
        std::sort(found.begin(), found.end());
        size_t kept = 0;
        for (size_t i = 0; i < found.size(); i++)
        {
            if (kept > 0 && found[kept - 1].first == found[i].first)
            {
                found[kept - 1].second |= found[i].second;
            }
            else
            {
                found[kept++] = found[i];
            }
        }
        found.resize(kept);
        // Only the level's own things: the scene holds the in-game menu's
        // (its counters, conditionals, timers, dispatchers) too, and those
        // stay each game's own. The level's file is the one that holds its
        // ENV.
        char t[5];
        SceneText(sc->sceneID, t);
        const char* own = sc->zen != NULL ? xST_xAssetID_HIPFullPath(sc->zen->id) : NULL;
        if (own == NULL)
        {
            printf("tssm: coop: level %s has no ENV to tell its own things by; no state table\n", t);
            fflush(stdout);
            return;
        }
        std::vector<std::pair<SThing, U8> > list;
        S32 camOnly = 0, camSome = 0;
        for (size_t i = 0; i < found.size(); i++)
        {
            xBase* b = found[i].first;
            U8 use = 0;
            if (!Use(b, &use) || xST_xAssetID_HIPFullPath(b->id) != own)
            {
                continue;
            }
            U8 cam = (U8)(use & found[i].second);
            if (cam != 0)
            {
                use &= (U8)~cam;
                if (use == 0 && b->baseType != eBaseTypeButton)
                {
                    camOnly++;
                    continue; // nothing of it left to share
                }
                camSome++;
            }
            SThing t;
            t.b = b;
            t.id = b->id;
            t.type = b->baseType;
            list.push_back(std::make_pair(t, use));
        }
        std::sort(list.begin(), list.end(), [](const std::pair<SThing, U8>& a, const std::pair<SThing, U8>& b) {
            return a.first.id != b.first.id ? a.first.id < b.first.id : a.first.type < b.first.type;
        });
        if (list.size() > kMaxStateThings)
        {
            printf("tssm: coop: level %s has %d things for its state table; the %d past %d stay each game's own\n",
                   t, (int)list.size(), (int)(list.size() - kMaxStateThings), (int)kMaxStateThings);
            list.resize(kMaxStateThings);
        }
        std::vector<PersistThing> h(list.size());
        // How many of each kind, for the log (in the order the scans name them).
        static const struct
        {
            U8 type;
            const char* name;
        } kKinds[12] = { { eBaseTypeButton, "BUTN" },     { eBaseTypeTrigger, "TRIG" }, { eBaseTypeDispatcher, "DPAT" },
                         { eBaseTypePlatform, "PLAT" },   { eBaseTypeStatic, "SIMP" },  { eBaseTypeScript, "SCRP" },
                         { eBaseTypeTimer, "TIMR" },      { eBaseTypeCounter, "CNTR" }, { eBaseTypeCond, "COND" },
                         { eBaseTypeEGenerator, "EGEN" }, { eBaseTypeHangable, "HANG" }, { eBaseTypeVent, "VENT" } };
        S32 count[12] = {};
        for (size_t i = 0; i < list.size(); i++)
        {
            sT.push_back(list[i].first);
            sTUse.push_back(list[i].second);
            h[i].kind = PK_NONE;
            h[i].type = list[i].first.type;
            h[i].id = list[i].first.id;
            h[i].most = 0.0f;
            for (S32 k = 0; k < 12; k++)
            {
                count[k] += kKinds[k].type == list[i].first.type ? 1 : 0;
            }
        }
        // FNV-1a over (type, ID), as the layout's, then over each thing's
        // fields: two games that would share different fields of a thing
        // do not take each other's messages.
        sTHash = layout_hash(h.data(), h.size());
        for (size_t i = 0; i < sTUse.size(); i++)
        {
            sTHash = (sTHash ^ sTUse[i]) * 16777619u;
        }
        sTScene = sc;
        sTSceneId = sc->sceneID;
        sTBuilt = true;
        sTSent.assign(sT.size(), 0);
        sTSeen.assign(sT.size(), 0);
        sTDue.assign(sT.size(), 0);
        sTOwned.assign(sT.size(), 0);
        sTOwnedList.clear();
        char kinds[160] = "";
        size_t len = 0;
        for (S32 k = 0; k < 12 && len < sizeof(kinds) - 12; k++)
        {
            if (count[k] > 0)
            {
                len += (size_t)snprintf(kinds + len, sizeof(kinds) - len, "%s%s %d", len > 0 ? ", " : "",
                                        kKinds[k].name, (int)count[k]);
            }
        }
        printf("tssm: coop: level %s state table: %d things (%s), table %08x\n", t, (int)sT.size(), kinds,
               (unsigned)sTHash);
        if (camOnly + camSome > 0)
        {
            printf("tssm: coop: level %s: %d things a camera's trigger shows, hides or switches stay each game's own "
                   "in that (%d of them left out of the table)\n",
                   t, (int)(camOnly + camSome), (int)camOnly);
        }
        // Tests (TSSM_TEST_STATE_LIST=1): every thing, to compare two games'
        // tables and levels.
        const char* dump = getenv("TSSM_TEST_STATE_LIST");
        if (dump != NULL && dump[0] == '1')
        {
            for (size_t i = 0; i < sT.size(); i++)
            {
                printf("tssm: coop: state thing %d %08x type %u fields %02x now %02x\n", (int)i, (unsigned)sT[i].id,
                       (unsigned)sT[i].type, (unsigned)sTUse[i], (unsigned)Fields(sT[i], sTUse[i]));
            }
        }
        fflush(stdout);
    }

    void StateTableCheck()
    {
        if (!StateTableCurrent())
        {
            BuildStateTable();
        }
    }

    // Host, once a frame while the guest is in this level: each part that
    // changed (at most every kStateGap) and each part every kStateRefresh.
    void HostState(U64 now, const PlayerState* partner, U64 partnerAt)
    {
        zScene* sc = globals.sceneCur;
        bool here = sTBuilt && !sT.empty() && sc != NULL && partner != NULL && partner->scene == sc->sceneID &&
                    iCoopAge(now, partnerAt) < kHostFresh;
        if (!here)
        {
            sTGuestHere = false;
            return;
        }
        if (!sTGuestHere)
        {
            sTGuestHere = true; // just come: every part at once
            for (size_t p = 0; p < kStateParts; p++)
            {
                sTPostedAt[p] = 0;
            }
        }
        unsigned things = (unsigned)sT.size();
        unsigned parts = level_state_parts(things);
        static LevelState out;
        bool logged = false;
        for (unsigned p = 0; p < parts; p++)
        {
            unsigned n = level_state_part_size(things, p), from = p * (unsigned)kStatePartThings;
            bool first = sTPostedAt[p] == 0;
            bool due = first || now - sTPostedAt[p] >= kStateRefresh;
            if (!due && now - sTPostedAt[p] >= kStateGap)
            {
                for (unsigned i = 0; i < n && !due; i++)
                {
                    due = Fields(sT[from + i], sTUse[from + i]) != sTSent[from + i];
                }
            }
            if (!due)
            {
                continue; // nothing changed, or it did within kStateGap of the last: in a moment
            }
            memset(&out, 0, sizeof(out));
            out.scene = sc->sceneID;
            out.table = sTHash;
            out.things = (U16)things;
            out.part = (U8)p;
            if (++sTSeq == 0)
            {
                sTSeq = 1;
            }
            out.seq = sTSeq;
            for (unsigned i = 0; i < n; i++)
            {
                U8 v = Fields(sT[from + i], sTUse[from + i]);
                U8 d = (U8)(v ^ sTSent[from + i]);
                if (d != 0 && !first && iCoopLogEvery() > 0 && sTLogged < kStateLogged)
                {
                    sTLogged++;
                    logged = true;
                    printf("tssm: coop: state: the host's thing %d (%08x, type %u) changed:", (int)(from + i),
                           (unsigned)sT[from + i].id, (unsigned)sT[from + i].type);
                    for (U8 f = 1; f <= ST_VENT; f = (U8)(f << 1))
                    {
                        if (d & f)
                        {
                            printf(" %s %d", FieldName(f), (v & f) ? 1 : 0);
                        }
                    }
                    printf("\n");
                }
                sTSent[from + i] = v;
                level_state_put(&out, i, v);
            }
            iCoopPostLevelState(out);
            sTPostedAt[p] = now;
        }
        if (logged)
        {
            fflush(stdout);
        }
    }

    // Guest: one field of a thing set as the host has it, quietly. FALSE: not
    // now (a button on its way back up is pressed once it is up).
    bool SetField(const SThing& t, U8 f, bool want)
    {
        xBase* b = t.b;
        switch (f)
        {
        case ST_ON:
            if (want)
            {
                xBaseEnable(b);
                iCoopWorldQuietEvent(b, eEventEnable); // as zEntEvent: the handler sees it once enabled
            }
            else
            {
                xBaseDisable(b); // and not this one
            }
            return true;
        case ST_SHOWN:
            iCoopWorldQuietEvent(b, want ? eEventVisible : eEventInvisible);
            return true;
        case ST_SOLID:
            iCoopWorldQuietEvent(b, want ? eEventCollisionOn : eEventCollisionOff);
            return true;
        case ST_ACTIVE:
            if (t.type == eBaseTypeButton)
            {
                // Its own Press handler: down from ready, showing pressed
                // (its reset delay from now); its own Unpress handler: back
                // up. The links the game runs with them are not run.
                const _zEntButton* bt = (const _zEntButton*)b;
                if (want && bt->state == 4)
                {
                    return false;
                }
                iCoopWorldQuietEvent(b, want ? eEventPress : eEventUnpress);
                return true;
            }
            iCoopWorldQuietEvent(b, want ? eEventOn : eEventOff); // a generator
            return true;
        case ST_VENT:
            iCoopWorldQuietEvent(b, want ? eEventVentSetStateOff : eEventVentSetStateIdle);
            return true;
        default:
            return true;
        }
    }

    // Guest: the fields due, set (kSetPerFrame at most a frame).
    void GuestSet()
    {
        if (sTDueThings == 0)
        {
            return;
        }
        S32 budget = kSetPerFrame;
        S32 left = 0;
        bool logged = false;
        // Switched on first, off last: a thing's handlers run while it is on.
        static const U8 kOrder[6] = { ST_ON, ST_SHOWN, ST_SOLID, ST_ACTIVE, ST_VENT, ST_ON };
        for (size_t i = 0; i < sT.size(); i++)
        {
            U8 due = sTDue[i];
            if (due == 0)
            {
                continue;
            }
            if (budget <= 0)
            {
                left++;
                continue;
            }
            const SThing& t = sT[i];
            U8 want = sTSeen[i];
            for (S32 k = 0; k < 6; k++)
            {
                U8 f = kOrder[k];
                if (!(due & f) || (f == ST_ON && (k == 0) != ((want & ST_ON) != 0)))
                {
                    continue; // on: switched on at the start, off at the end
                }
                U8 cur = Fields(t, sTUse[i]);
                if (!((cur ^ want) & f))
                {
                    due &= (U8)~f; // as the host has it already
                    continue;
                }
                if (!SetField(t, f, (want & f) != 0))
                {
                    continue; // stays due
                }
                due &= (U8)~f;
                budget--;
                sTSetCount++;
                U8 now = Fields(t, sTUse[i]);
                bool took = !((now ^ want) & f);
                if (!took)
                {
                    sTUnset++;
                }
                if (iCoopLogEvery() > 0 && sTLogged < kStateLogged)
                {
                    sTLogged++;
                    logged = true;
                    printf("tssm: coop: state: thing %d (%08x, type %u) %s %d as on the host%s\n", (int)i,
                           (unsigned)t.id, (unsigned)t.type, FieldName(f), (want & f) ? 1 : 0,
                           took ? "" : " (its handler did not take it)");
                }
            }
            sTDue[i] = due;
            if (due != 0)
            {
                left++;
            }
        }
        sTDueThings = left;
        if (logged)
        {
            fflush(stdout);
        }
    }

    // Guest, at the first part of each kind after arriving in a level not
    // loaded from the host's block: its persistent dispatchers against the
    // host's (before anything is set). A dispatcher decides how the level
    // starts, so one that differs means the level loads again once.
    void GuestCheckPart(const LevelState& in, unsigned from, unsigned n)
    {
        for (unsigned i = 0; i < n; i++)
        {
            const SThing& t = sT[from + i];
            if (t.type != eBaseTypeDispatcher || !(t.b->baseFlags & 0x2) || !(sTUse[from + i] & ST_ON))
            {
                continue; // (a switch a camera's trigger flips is each game's own)
            }
            sTCheckDisp++;
            bool host = (level_state_get(in, i) & ST_ON) != 0;
            if (host != ((t.b->baseFlags & 0x1) != 0) && sTCheckDiffer++ == 0)
            {
                sTCheckFirst = t.id;
            }
        }
        sTCheckPart[in.part] = true;
        unsigned parts = level_state_parts((unsigned)sT.size());
        bool all = true;
        for (unsigned p = 0; p < parts; p++)
        {
            all = all && sTCheckPart[p];
        }
        if (!all && sTCheckDiffer == 0)
        {
            return; // the other part may still differ
        }
        sTCheckWanted = false;
        U32 scene = sTSceneId;
        char t[5];
        SceneText(scene, t);
        if (sTCheckDiffer == 0)
        {
            printf("tssm: coop: %s: checked against the host's level: its %d dispatchers are switched as here\n", t,
                   (int)sTCheckDisp);
        }
        else if (sReloaded == scene)
        {
            printf("tssm: coop: %s: %d of %d dispatchers still differ from the host's (the first %08x); the level "
                   "was loaded again once already, so it stays as it is\n",
                   t, (int)sTCheckDiffer, (int)sTCheckDisp, (unsigned)sTCheckFirst);
        }
        else
        {
            printf("tssm: coop: %s: %d of %d dispatchers differ from the host's (the first %08x); the level loads "
                   "again once to match\n",
                   t, (int)sTCheckDiffer, (int)sTCheckDisp, (unsigned)sTCheckFirst);
            sReloadDue = scene;
        }
        fflush(stdout);
    }

    // Guest: the parts that came, checked and taken.
    void GuestTake()
    {
        static LevelState in;
        while (iCoopTakeLevelState(&in))
        {
            zScene* sc = globals.sceneCur;
            if (!sTBuilt || sc == NULL || in.scene != sc->sceneID)
            {
                continue; // from the level the host was in before (between levels)
            }
            if (in.table != sTHash || in.things != (U16)sT.size())
            {
                sTMismatch++;
                if (!sTMismatchLogged)
                {
                    sTMismatchLogged = true;
                    char t[5];
                    SceneText(in.scene, t);
                    printf("tssm: coop: the host's state table of %s is not this level's (table %08x, %d things; here "
                           "%08x, %d): ignored\n",
                           t, (unsigned)in.table, (int)in.things, (unsigned)sTHash, (int)sT.size());
                    fflush(stdout);
                }
                continue;
            }
            sTHeard = true;
            unsigned from = (unsigned)in.part * (unsigned)kStatePartThings;
            unsigned n = level_state_part_size(in.things, in.part);
            static U8 cur[kStatePartThings];
            for (unsigned i = 0; i < n; i++)
            {
                cur[i] = Fields(sT[from + i], sTUse[from + i]);
            }
            // In full: the first part after arriving (and the like), and
            // every part for a while after the host refused a press of this
            // game's (the scripts that press started here still switch
            // things).
            bool first = sTFull[in.part];
            bool full = first || (sTFullUntil != 0 && iCoopNowNs() < sTFullUntil);
            if (full)
            {
                // This game's own state of the level is kept aside before
                // anything of the host's is set (its save keeps nothing of
                // it, 5.7).
                iCoopCombatHostHere(sc->sceneID);
                if (sTCheckWanted && !sTCheckPart[in.part])
                {
                    GuestCheckPart(in, from, n);
                }
            }
            if (!full)
            {
                // A generator the host's game switched (not the first
                // message: that is where the host has it, not a switch):
                // its running is the host's from now on, every frame.
                for (unsigned i = 0; i < n; i++)
                {
                    unsigned k = from + i;
                    if (sT[k].type == eBaseTypeEGenerator && (sTUse[k] & ST_ACTIVE) && !(sTOwned[k] & ST_ACTIVE) &&
                        ((level_state_get(in, i) ^ sTSeen[k]) & ST_ACTIVE))
                    {
                        sTOwned[k] |= ST_ACTIVE;
                        sTOwnedList.push_back((U16)k);
                    }
                }
            }
            sTHeardAt = iCoopNowNs();
            unsigned got = level_state_due(in, full, &sTUse[from], cur, &sTSeen[from], &sTDue[from]);
            sTFull[in.part] = false;
            S32 dueThings = 0;
            for (size_t i = 0; i < sTDue.size(); i++)
            {
                dueThings += sTDue[i] != 0 ? 1 : 0;
            }
            sTDueThings = dueThings;
            if (first || (full && got > 0))
            {
                char t[5];
                SceneText(in.scene, t);
                printf("tssm: coop: %s: the host's level state, part %u of %u: %u of %u things differ here; they are "
                       "set as the host has them\n",
                       t, (unsigned)in.part + 1, level_state_parts(in.things), got, n);
                fflush(stdout);
            }
        }
    }

    // Guest: the fields the host's game owns (sTOwned) due again whenever
    // this game's own switching changed them, while the host's messages
    // come (never from an old one: a host that left keeps nothing here).
    void GuestOwned(U64 now)
    {
        if (sTOwnedList.empty() || sTHeardAt == 0 || iCoopAge(now, sTHeardAt) > kHostFresh)
        {
            return;
        }
        for (size_t j = 0; j < sTOwnedList.size(); j++)
        {
            U16 k = sTOwnedList[j];
            U8 differ = (U8)((Fields(sT[k], sTUse[k]) ^ sTSeen[k]) & sTOwned[k]);
            if (differ != 0 && (sTDue[k] & differ) != differ)
            {
                sTDueThings += sTDue[k] == 0 ? 1 : 0;
                sTDue[k] |= differ;
            }
        }
    }

    // Guest (TSSM_COOP_LOG): how many things are as the host last sent them.
    void GuestCheckLine(U64 now)
    {
        if (iCoopLogEvery() <= 0 || !sTBuilt || sT.empty() || (sTCheckLogAt != 0 && now - sTCheckLogAt < kStateCheckEvery))
        {
            return;
        }
        unsigned parts = level_state_parts((unsigned)sT.size());
        for (unsigned p = 0; p < parts; p++)
        {
            if (sTFull[p])
            {
                return; // not all heard yet
            }
        }
        sTCheckLogAt = now;
        S32 same = 0, listed = 0;
        char differ[256] = "";
        size_t len = 0;
        for (size_t i = 0; i < sT.size(); i++)
        {
            U8 d = (U8)((Fields(sT[i], sTUse[i]) ^ sTSeen[i]) & sTUse[i]);
            if (d == 0)
            {
                same++;
                continue;
            }
            if (listed < 4 && len < sizeof(differ) - 48)
            {
                listed++;
                len += (size_t)snprintf(differ + len, sizeof(differ) - len, " %08x(%s%s%s%s%s)", (unsigned)sT[i].id,
                                        (d & ST_ON) ? "on " : "", (d & ST_SHOWN) ? "shown " : "",
                                        (d & ST_SOLID) ? "solid " : "", (d & ST_ACTIVE) ? "active " : "",
                                        (d & ST_VENT) ? "vent " : "");
            }
        }
        printf("tssm: coop: state check: %d of %d things as the host has them%s%s; %d set, %d not taken\n",
               (int)same, (int)sT.size(), listed > 0 ? "; differ:" : "", differ, (int)sTSetCount, (int)sTUnset);
        fflush(stdout);
    }
} // namespace

// --- iCoopWorldInternal.h ---------------------------------------------------------------------

void iCoopStateHostFrame(U64 now, const PlayerState* partner, U64 partnerAt)
{
    HostServe(false);
    iCoopJoinHostFrame(now, partner, partnerAt);
    StateTableCheck();
    HostState(now, partner, partnerAt);
}

void iCoopStateHostBarrier(U32 scene)
{
    (void)scene;
    HostServe(true);
}

void iCoopStateGuestLoad(U32 scene, bool hostThere, bool lead)
{
    (void)scene; // the level as this game loaded it is the one asked for
    zScene* sc = globals.sceneCur;
    // A new visit: a reload to match is once per visit, and the visit goes
    // on through that reload.
    if (sc == NULL || sc->sceneID != sReloaded)
    {
        sReloaded = 0;
    }
    sSynced = 0;
    sReloadDue = 0;
    if (!hostThere || sc == NULL || !scene_valid(sc->sceneID))
    {
        return;
    }
    U32 id = sc->sceneID;
    char t[5];
    SceneText(id, t);
    const st_SERIAL_CLIENTINFO* c = Client(id);
    if (c == NULL || c->membuf == NULL || c->actsize != kSceneBlockBytes)
    {
        printf("tssm: coop: %s: this game's save has no room for the host's level block; its own is used\n", t);
        fflush(stdout);
        return;
    }
    Layout L;
    BuildLayout(sc, true, &L);
    U16 req = NextReq();
    Ask(id, req);
    printf("tssm: coop: %s is loaded; asked the host for its level block (request %u%s)\n", t, (unsigned)req,
           lead ? ", the host goes there too" : "");
    fflush(stdout);
    static LevelBlock b;
    U64 waited = 0;
    if (!WaitBlock(&b, &waited))
    {
        iCoopExpectLevelBlock(0, 0);
        printf("tssm: coop: %s: no level block from the host after %d ms; this game's own is used, and the level "
               "is checked against the host's state table when it comes\n",
               t, (int)(waited / kNsPerMs));
        fflush(stdout);
        return;
    }
    static U32 w[kBlockWords];
    size_t bits = 0;
    if (!CheckBlock(b, L, w, &bits))
    {
        Answer(b, LBA_REFUSED);
        return;
    }
    LoadHostBlock(id, w, (b.flags & LB_HAS) != 0);
    Answer(b, LBA_TAKEN);
    sSynced = id;
    sMarkEpoch = iCoopSessionEpoch();
    printf("tssm: coop: %s: the host's level block taken (request %u, waited %d ms, %s, %d persistent things, %d "
           "bits); the level starts as the host has it\n",
           t, (unsigned)b.req, (int)(waited / kNsPerMs), (b.flags & LB_HAS) ? "a block" : "none: a first visit",
           (int)L.t.size(), (int)bits);
    fflush(stdout);
}

void iCoopStateGuestFrame(U64 now, const PlayerState* partner, U64 partnerAt)
{
    (void)partner;
    (void)partnerAt;
    zScene* sc = globals.sceneCur;
    if (sc == NULL)
    {
        return;
    }
    U32 scene = sc->sceneID;
    StateTableCheck();
    // A new session (a join, or joining again): what the host has may have
    // changed since this game's load: every part is applied in full again,
    // and a level not loaded from the host's block in this session is
    // checked again.
    U32 epoch = iCoopSessionEpoch();
    if (sTEpoch != epoch)
    {
        sTEpoch = epoch;
        for (size_t p = 0; p < kStateParts; p++)
        {
            sTFull[p] = true;
            sTCheckPart[p] = false;
        }
        sTCheckWanted = false;
        sTCheckDisp = sTCheckDiffer = 0;
    }
    if (sSynced != 0 && sMarkEpoch != epoch)
    {
        sSynced = 0;
    }
    // The check, once a visit (and session): only when nothing of the level
    // was set yet.
    if (!sTCheckWanted && sSynced != scene && sTBuilt && scene_valid(scene))
    {
        bool fresh = true;
        unsigned parts = level_state_parts((unsigned)sT.size());
        for (unsigned p = 0; p < parts; p++)
        {
            fresh = fresh && sTFull[p] && !sTCheckPart[p];
        }
        sTCheckWanted = fresh && parts > 0;
    }
    if (sTBuilt)
    {
        GuestTake();
        GuestOwned(now);
        GuestSet();
        GuestCheckLine(now);
    }
    if (sReloadDue != 0)
    {
        if (sReloadDue != scene)
        {
            sReloadDue = 0;
        }
        else if (PlainPlay() && iCoopWorldReloadLevel("synced the level with the host"))
        {
            sReloaded = scene;
            sReloadDue = 0;
            iCoopAddNotice("Syncing the level with the host...");
        }
    }
}

void iCoopStateSceneExit()
{
    zScene* sc = globals.sceneCur;
    bool again = sc != NULL && sc->pendingPortal != NULL && sc->pendingPortal->passet != NULL &&
                 sc->pendingPortal->passet->sceneID == sReloaded;
    if (!again)
    {
        sReloaded = 0;
    }
    sSynced = 0;
    sReloadDue = 0;
    sReqPending = false;
    ClearStateTable();
}

void iCoopStateSceneReset()
{
    // This game's own reset loads the level's state again from its buffer:
    // every part is applied in full again (nothing is checked: the level was
    // loaded already).
    for (size_t p = 0; p < kStateParts; p++)
    {
        sTFull[p] = true;
    }
    sTGuestHere = false; // the host's side: every part at once
}

void iCoopStateGuestResync(const char* why)
{
    if (!sTBuilt)
    {
        return;
    }
    for (size_t p = 0; p < kStateParts; p++)
    {
        sTFull[p] = true;
    }
    sTFullUntil = iCoopNowNs() + kResyncFor;
    char t[5];
    SceneText(sTSceneId, t);
    printf("tssm: coop: %s: %s; the host's level state is set here in full for the next %d s\n", t, why,
           (int)(kResyncFor / 1000000000ull));
    fflush(stdout);
}

void iCoopStateReset()
{
    sReqPending = false;
    sServedAt = 0;
    sServeLogged = 0;
    iCoopJoinReset();
    sReloadDue = 0;
    sTGuestHere = false;
    sTMismatch = 0;
    sTMismatchLogged = false;
    for (size_t p = 0; p < kStateParts; p++)
    {
        sTFull[p] = true;
        sTCheckPart[p] = false;
    }
    sTCheckWanted = false;
    sTCheckDisp = sTCheckDiffer = 0;
}

S32 iCoopStateMismatches()
{
    return sTMismatch;
}

bool iCoopStateGuestButton(const xBase* b, U16* index, U32* hash)
{
    if (!StateTableCurrent() || !sTHeard || b == NULL)
    {
        return false;
    }
    // The table is in asset ID order (and by type within an ID).
    size_t lo = 0, hi = sT.size();
    while (lo < hi)
    {
        size_t mid = (lo + hi) / 2;
        if (sT[mid].id < b->id)
        {
            lo = mid + 1;
        }
        else
        {
            hi = mid;
        }
    }
    for (size_t i = lo; i < sT.size() && sT[i].id == b->id; i++)
    {
        if (sT[i].b == b)
        {
            if (sT[i].type != eBaseTypeButton || !(sTUse[i] & ST_ACTIVE))
            {
                return false; // a pressure plate: each game's own
            }
            *index = (U16)i;
            *hash = sTHash;
            return true;
        }
    }
    return false;
}

bool iCoopStateGuestThing(const xBase* b, U16* index, U32* hash)
{
    if (!StateTableCurrent() || !sTHeard || b == NULL ||
        (b->baseType != eBaseTypeStatic && b->baseType != eBaseTypePlatform))
    {
        return false;
    }
    size_t lo = 0, hi = sT.size();
    while (lo < hi)
    {
        size_t mid = (lo + hi) / 2;
        if (sT[mid].id < b->id)
        {
            lo = mid + 1;
        }
        else
        {
            hi = mid;
        }
    }
    for (size_t i = lo; i < sT.size() && sT[i].id == b->id; i++)
    {
        if (sT[i].b == b)
        {
            *index = (U16)i;
            *hash = sTHash;
            return true;
        }
    }
    return false;
}

S32 iCoopStateHostThing(U32 scene, U32 hash, U32 index, xBase** out, bool* button)
{
    *out = NULL;
    *button = false;
    if (!StateTableCurrent() || scene != sTSceneId || hash != sTHash)
    {
        return -1;
    }
    if (index >= sT.size())
    {
        return 0;
    }
    *out = sT[index].b;
    *button = sT[index].type == eBaseTypeButton && (sTUse[index] & ST_ACTIVE) != 0;
    return 1;
}

// --- Join level's save parts (15.6) -----------------------------------------------------------

bool iCoopStateTaskCounters(size_t* count, U32* hash)
{
    // zMenuSB's own list of them (zMenuSB_LoadMenuCounters): the counters of
    // the menu's TASK COUNTER GROUP, in the group's order.
    *count = 0;
    *hash = 0;
    xGroup* g = (xGroup*)zSceneFindObject(xStrHash("TASK COUNTER GROUP"));
    if (g == NULL || g->baseType != eBaseTypeGroup)
    {
        return false;
    }
    U32 n = xGroupGetCount(g);
    std::vector<PersistThing> t;
    t.reserve(n);
    for (U32 i = 0; i < n; i++)
    {
        PersistThing p;
        p.kind = PK_COUNTER;
        p.type = eBaseTypeCounter;
        p.id = xGroupGetItem(g, i);
        p.most = 0.0f;
        t.push_back(p);
    }
    *count = n;
    *hash = layout_hash(t.data(), t.size());
    return true;
}

bool iCoopStateLiveParts(SavePart* plyr, SavePart* cntr)
{
    // As LiveBlock: the game's own save into this game's buffer, with the
    // three clients it writes put back after.
    zScene* sc = globals.sceneCur;
    st_SERIAL_CLIENTINFO* p = Client('PLYR');
    st_SERIAL_CLIENTINFO* c = Client('CNTR');
    if (sc == NULL || p == NULL || c == NULL || p->membuf == NULL || c->membuf == NULL ||
        p->actsize != 4 * (S32)kPlyrWords || c->actsize != 4 * (S32)kCntrWords)
    {
        return false;
    }
    Kept kp, kc, kl;
    Keep('PLYR', &kp);
    Keep('CNTR', &kc);
    Keep(sc->sceneID, &kl);
    zSceneSave(sc);
    memset(plyr->w, 0, sizeof(plyr->w));
    memset(cntr->w, 0, sizeof(cntr->w));
    for (size_t i = 0; i < kPlyrWords; i++)
    {
        plyr->w[i] = (U32)p->membuf[i];
    }
    for (size_t i = 0; i < kCntrWords; i++)
    {
        cntr->w[i] = (U32)c->membuf[i];
    }
    Put(kp);
    Put(kc);
    Put(kl);
    plyr->part = SP_PLYR;
    cntr->part = SP_CNTR;
    plyr->scene = cntr->scene = sc->sceneID;
    plyr->layout = 0;
    size_t n = 0;
    U32 hash = 0;
    iCoopStateTaskCounters(&n, &hash);
    cntr->layout = hash;
    return true;
}

bool iCoopStatePutParts(const U32* plyr, const U32* cntr)
{
    st_SERIAL_CLIENTINFO* p = Client('PLYR');
    st_SERIAL_CLIENTINFO* c = Client('CNTR');
    if (p == NULL || p->membuf == NULL || p->actsize != 4 * (S32)kPlyrWords)
    {
        return false;
    }
    for (size_t i = 0; i < kPlyrWords; i++)
    {
        p->membuf[i] = (S32)plyr[i];
    }
    if (cntr != NULL && c != NULL && c->membuf != NULL && c->actsize == 4 * (S32)kCntrWords)
    {
        for (size_t i = 0; i < kCntrWords; i++)
        {
            c->membuf[i] = (S32)cntr[i];
        }
    }
    return true;
}
