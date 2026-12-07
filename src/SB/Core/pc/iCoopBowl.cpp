// PC-only, online co-op (docs/MULTIPLAYER.md 22, protocol 18): each player's SpongeBowl balls on
// the other's screen. A game unit: it reads this player's balls (zEntPlayer.cpp) and draws the
// partner's with this game's own ball models and effects.
//
// Out, with each PLAYER_STATE (30 a second): this player's balls rolling, newest first, as many as
// fit kBowlsBudget, each with its number, look, place and turn; a ball that popped goes along for
// kPopKeep with BB_POPPED; the newest upgraded ball's lightning, with its zaps.
//
// In: the partner's balls 100 ms in the past, as the partner itself is drawn (iCoopPuppet.cpp),
// each between the two states around that moment. A ball is a copy of this game's own scene ball
// of that look (BUBBLEBOWL, or BUBBLEBOWL2 for the upgraded one) with a frame and a model of its
// own, drawn by the game's own xEntBoulder_Render (its shadow too) and never updated: it is in no
// grid and collides with nothing, so nothing it touches is hit. The host decides its enemies'
// damage as before: the host's own balls hurt them there, and a guest's own balls (on the guest's
// game) claim their hits (6.2); what either game draws of the other's balls is only drawn. A pop
// plays the game's pop where the ball popped (zFX_SpawnBubbleHit); an upgraded ball's also its
// explosion (zEntPlayerFX's PcPartnerExplode: the rings, the sparks, the shock wave, the sound)
// and its sphere for a second. The lightning ball has the game's 16 bolts about it and one to
// each zap, taken from the game's 80 only while kBoltReserve stay free for the game's own
// (bosses, hazards, enemies and this player's own ball), and after its pop they spread for the
// explosion's second, as his own do.

#include "iCoop.h"
#include "iCoopInternal.h"
#include "iCoopWorldInternal.h"

#include "iMath.h"
#include "xEnt.h"
#include "xEntBoulder.h"
#include "xMath.h"
#include "xMath3.h"
#include "xMathInlines.h"
#include "xVec3Inlines.h"
#include "xModel.h"
#include "xModelBucket.h"
#include "xRand.h"
#include "xSnd.h"
#include "zEntPlayer.h"
#include "zEntPlayerFX.h"
#include "zFX.h"
#include "zGlobals.h"
#include "zLightning.h"
#include "zScene.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace
{
    const U64 kNsPerMs = 1000000ull;
    const U64 kInterpDelay = 100 * kNsPerMs; // as the partner (iCoopPuppet.cpp)
    const U64 kGap = 400 * kNsPerMs;         // two states this far apart: no slide between them
    const F32 kSnap = 10.0f;                 // a jump this long between two states is not slid
    const U64 kPopKeep = 500 * kNsPerMs;     // a pop goes out with every state this long
    const U64 kPopLate = 1500 * kNsPerMs;    // a pop that comes this late is not played
    const size_t kBowlsBudget = 400;         // the most a BOWLS takes of a datagram
    const S32 kBoltReserve = 40;             // bolts left free for the game's own: one ball's 32, and more
    const F32 kExplodeTime = 1.0f;           // the explosion's sphere and spread bolts (TimeLeftForExplosion)
    const S32 kHist = 16;
    // The partner's pop numbers played (or let go) that are remembered: as many as its states kept
    // here can hold, so a number still in one is still known when that state is looked at again.
    const S32 kPlayed = kHist * (S32)iNet::kMaxBowlBalls;
    const S32 kPopsPerFrame = 8;        // the partner's pops played in one frame at most (the rest wait)
    const S32 kPopLinesPerSecond = 16;  // its pops logged a second at most (the rest counted)

    xEnt* Player()
    {
        return xglobals->___player_ent_dont_use_directly;
    }

    // --- out -------------------------------------------------------------------------------------

    struct OwnPop
    {
        zEntPlayerPcBall ball;
        U32 scene;
        U64 at;
    };
    OwnPop sPops[iNet::kMaxBowlPops]; // a BOWLS takes no more popped balls
    S32 sPopCount;
    U32 sPopCursor;
    bool sPopCursorSet;
    iNet::Bowls sOut;
    size_t sOutBytes;

    S16 ToWire(F32 v)
    {
        F32 r = floorf(v * 32767.0f + 0.5f);
        return (S16)(r > 32767.0f ? 32767.0f : (r < -32767.0f ? -32767.0f : r));
    }

    // The ball's turn as SE_ROT's: a unit quaternion (w >= 0) scaled to 32767, from the rows with
    // their lengths taken out.
    void RotToWire(const xMat3x3& m, S16 out[4])
    {
        xMat3x3 r = m;
        xVec3* rows[3] = { &r.right, &r.up, &r.at };
        for (S32 i = 0; i < 3; i++)
        {
            F32 l = xVec3Length(rows[i]);
            if (l > 1e-6f && l < 1e6f)
            {
                *rows[i] *= 1.0f / l;
            }
        }
        xQuat q;
        xQuatFromMat(&q, &r);
        F32 n = sqrtf(q.v.x * q.v.x + q.v.y * q.v.y + q.v.z * q.v.z + q.s * q.s);
        if (!(n > 1e-6f) || !(n < 1e6f))
        {
            out[0] = out[1] = out[2] = 0;
            out[3] = 32767;
            return;
        }
        if (q.s < 0.0f)
        {
            n = -n;
        }
        out[0] = ToWire(q.v.x / n);
        out[1] = ToWire(q.v.y / n);
        out[2] = ToWire(q.v.z / n);
        out[3] = ToWire(q.s / n);
        if (out[0] == 0 && out[1] == 0 && out[2] == 0 && out[3] == 0)
        {
            out[3] = 32767;
        }
    }

    void FillBall(iNet::BowlBall* o, const zEntPlayerPcBall& b, U8 flags)
    {
        o->serial = b.serial;
        o->flags = flags;
        o->pos[0] = b.pos.x;
        o->pos[1] = b.pos.y;
        o->pos[2] = b.pos.z;
        RotToWire(b.rot, o->rot);
    }

    // TSSM_COOP_LOG: "tssm: coop: bowls self frame 1230 ms 456789: 2 7:0:1.000,2.000,3.000 ... zaps 0"
    // (each ball's number:flags:place), with the clock for the sender's own.
    void LogBowls(const char* who, U32 frame, U64 ms, const iNet::Bowls& b)
    {
        char line[2048];
        char when[32] = "";
        if (ms != 0)
        {
            snprintf(when, sizeof(when), " ms %llu", (unsigned long long)ms);
        }
        S32 at = snprintf(line, sizeof(line), "tssm: coop: bowls %s frame %u%s: %d", who, (unsigned)frame, when,
                          (int)b.count);
        for (S32 i = 0; i < (S32)b.count && at < (S32)sizeof(line) - 64; i++)
        {
            const iNet::BowlBall& e = b.b[i];
            at += snprintf(line + at, sizeof(line) - at, " %u:%u:%.3f,%.3f,%.3f", (unsigned)e.serial,
                           (unsigned)e.flags, e.pos[0], e.pos[1], e.pos[2]);
        }
        printf("%s zaps %d\n", line, (int)b.zaps);
    }

    // TSSM_TEST_COOP_BOWL_FLOOD=<first>-<last> (coop_test's bowl-flood): from this game's frame
    // first to last, each BOWLS it sends also brings made-up popped balls, each a number not sent
    // before, as many as the message takes: a partner that floods pops (an honest one resends
    // kPopKeep's few), for the receiver's limits.
    S32 sFloodFirst = -2; // -2: not read yet, -1: off
    S32 sFloodLast;
    U16 sFloodNext;
    U32 sFloodSent;

    void FloodPops(iNet::Bowls& out, size_t& bytes, U32 frame)
    {
        if (sFloodFirst == -2)
        {
            sFloodFirst = -1;
            const char* v = getenv("TSSM_TEST_COOP_BOWL_FLOOD");
            int first = 0, last = 0;
            if (v != NULL && sscanf(v, "%d-%d", &first, &last) == 2 && first >= 0 && last >= first)
            {
                sFloodFirst = first;
                sFloodLast = last;
            }
        }
        xEnt* pl = Player();
        if (sFloodFirst < 0 || (S32)frame < sFloodFirst || (S32)frame > sFloodLast || pl == NULL)
        {
            return;
        }
        S32 popped = 0;
        for (S32 i = 0; i < (S32)out.count; i++)
        {
            popped += (out.b[i].flags & iNet::BB_POPPED) ? 1 : 0;
        }
        if (sFloodNext < 40000 || sFloodNext > 65000)
        {
            sFloodNext = 40000; // above this game's own numbers, ascending within the message
        }
        const U16 from = sFloodNext;
        const xVec3* at = xEntGetPos(pl);
        while (out.count < iNet::kMaxBowlBalls && popped < (S32)iNet::kMaxBowlPops && bytes + iNet::kBowlBallSize <= kBowlsBudget)
        {
            iNet::BowlBall* o = &out.b[out.count++];
            memset(o, 0, sizeof(*o));
            o->serial = sFloodNext++;
            o->flags = iNet::BB_POPPED;
            o->pos[0] = at->x + (F32)(o->serial % 5) - 2.0f;
            o->pos[1] = at->y + 1.0f;
            o->pos[2] = at->z - 3.0f;
            o->rot[3] = 32767;
            bytes += iNet::kBowlBallSize;
            popped++;
            sFloodSent++;
        }
        if (sFloodNext != from)
        {
            printf("tssm: coop: test: BOWLS flood frame %u: made-up pops %u-%u (%u in all)\n", (unsigned)frame,
                   (unsigned)from, (unsigned)(sFloodNext - 1), (unsigned)sFloodSent);
        }
    }

    // This player's pops since the last frame, kept kPopKeep (each with its level).
    void TakeOwnPops(U64 now)
    {
        if (!sPopCursorSet)
        {
            // From the first frame co-op runs: the ones before are no one's business.
            zEntPlayerPcBall skip;
            while (zEntPlayerPcBowlTakePop(&sPopCursor, &skip))
            {
            }
            sPopCursorSet = true;
        }
        U32 scene = globals.sceneCur != NULL ? globals.sceneCur->sceneID : 0;
        zEntPlayerPcBall b;
        while (zEntPlayerPcBowlTakePop(&sPopCursor, &b))
        {
            if (sPopCount == (S32)iNet::kMaxBowlPops)
            {
                memmove(sPops, sPops + 1, sizeof(OwnPop) * (iNet::kMaxBowlPops - 1));
                sPopCount--;
            }
            sPops[sPopCount].ball = b;
            sPops[sPopCount].scene = scene;
            sPops[sPopCount].at = now;
            sPopCount++;
            if (iCoopConnected())
            {
                printf("tssm: coop: own SpongeBowl ball %u popped at %.3f %.3f %.3f ms %llu%s%s\n",
                       (unsigned)b.serial, b.pos.x, b.pos.y, b.pos.z, (unsigned long long)(now / kNsPerMs),
                       b.upgraded ? " (upgraded)" : "", b.lightning ? " (lightning)" : "");
            }
        }
        S32 keep = 0;
        for (S32 i = 0; i < sPopCount; i++)
        {
            if (now - sPops[i].at < kPopKeep)
            {
                sPops[keep++] = sPops[i];
            }
        }
        sPopCount = keep;
    }

    // --- in --------------------------------------------------------------------------------------

    iCoopBowlsSample sHist[kHist];
    bool sHistPopsDone[kHist]; // each of sHist's pops played or let go: that state is not looked at again
    S32 sHistCount;
    U32 sSeen;
    U16 sPlayed[kPlayed]; // the partner's pops played (or let go), the newest kPlayed
    S32 sPlayedCount;
    S32 sPlayedNext;
    // The partner's pops this session, for the log: played, let go unplayed, played but not logged,
    // the most played in one frame (and those last logged).
    U32 sPopsPlayed;
    U32 sPopsLetGo;
    U32 sPopsNotLogged;
    S32 sPopsMostInFrame;
    U32 sPopsLogged[3];
    U64 sPopLogSecond;
    S32 sPopLogLines;

    bool Played(U16 serial)
    {
        for (S32 i = 0; i < sPlayedCount; i++)
        {
            if (sPlayed[i] == serial)
            {
                return true;
            }
        }
        return false;
    }

    void MarkPlayed(U16 serial)
    {
        if (Played(serial))
        {
            return;
        }
        sPlayed[sPlayedNext] = serial;
        sPlayedNext = (sPlayedNext + 1) % kPlayed;
        sPlayedCount = sPlayedCount < kPlayed ? sPlayedCount + 1 : kPlayed;
    }

    // A partner's ball on this screen: a copy of this game's scene ball of its look.
    struct Puppet
    {
        xEntBoulder ent;
        xEntFrame frame;
        xModelInstance model; // the scene ball's first model instance, with matrices of its own
        U8* matMem;
        xEntBoulder* source;
        F32 scale[3]; // the source's rows' lengths
        U16 serial;
        bool live; // drawn this frame
        Puppet* next;
    };
    Puppet* sPuppets;
    bool sPartsLogged;

    S32 MatCount(const xModelInstance* m)
    {
        return 1 + m->BoneCount + ((m->Flags >> 6) & 0x1);
    }

    Puppet* MakePuppet(xEntBoulder* src)
    {
        if (src == NULL || src->model == NULL || src->model->Mat == NULL || src->frame == NULL ||
            src->model->Anim != NULL)
        {
            return NULL;
        }
        Puppet* p = (Puppet*)calloc(1, sizeof(Puppet));
        if (p == NULL)
        {
            return NULL;
        }
        const S32 mats = MatCount(src->model);
        p->matMem = (U8*)calloc(1, mats * sizeof(RwMatrixTag) + 16);
        if (p->matMem == NULL)
        {
            free(p);
            return NULL;
        }
        RwMatrixTag* mat = (RwMatrixTag*)(((size_t)p->matMem + 15) & ~(size_t)15);
        memcpy(mat, src->model->Mat, mats * sizeof(RwMatrixTag));
        if (!sPartsLogged)
        {
            sPartsLogged = true;
            S32 parts = 0;
            for (xModelInstance* m = src->model; m != NULL; m = m->Next)
            {
                parts++;
            }
            printf("tssm: coop: the partner's SpongeBowl balls are drawn with this game's own (%d model part%s%s)\n",
                   (int)parts, parts == 1 ? "" : "s", parts > 1 ? "; the first is drawn" : "");
        }
        p->model = *src->model;
        p->model.Next = NULL;
        p->model.Parent = NULL;
        p->model.Pool = NULL;
        p->model.Anim = NULL;
        p->model.BucketNext = NULL;
        p->model.Mat = mat;
        p->model.Object = &p->ent;
        const xMat3x3* sm = (const xMat3x3*)src->model->Mat;
        const xVec3* rows[3] = { &sm->right, &sm->up, &sm->at };
        for (S32 i = 0; i < 3; i++)
        {
            F32 l = xVec3Length(rows[i]);
            p->scale[i] = (l > 1e-3f && l < 1e3f) ? l : 1.0f;
        }

        xEntBoulder* e = &p->ent;
        *e = *src;
        e->model = &p->model;
        p->frame = *src->frame;
        e->frame = &p->frame;
        e->collModel = NULL;
        e->camcollModel = NULL;
        e->bound.mat = src->bound.mat == (xMat4x3*)src->model->Mat ? (xMat4x3*)mat : NULL;
        e->collis = NULL;
        e->ffx = NULL;
        e->num_ffx = 0;
        e->driver = NULL;
        e->driven = NULL;
        e->anim_coll = NULL;
        e->moreFlags &= (U16)~XENT_MORE_FLAGS_ANIM_COLL;
        e->simpShadow = &e->simpShadow_embedded;
        e->entShadow = &e->entShadow_embedded;
        e->simpShadow_embedded.collSkipsItem = e;
        e->eventFunc = NULL;
        e->update = NULL;
        e->link = NULL;
        e->linkCount = 0;
        e->chkby = XENT_COLLTYPE_NONE;
        e->penby = XENT_COLLTYPE_NONE;
        e->collis_chk = 0;
        e->collis_pen = 0;
        memset(&e->gridb, 0, sizeof(e->gridb));
        e->currSndFX = (iSndHandle)0;
        xEntShow(e);
        p->source = src;
        p->next = sPuppets;
        sPuppets = p;
        return p;
    }

    // The scene ball of that look: the upgraded one's own when the level has it.
    xEntBoulder* SourceFor(bool upgraded)
    {
        xEntBoulder* plain = globals.player.bubblebowl[0];
        xEntBoulder* macho = globals.player.bubblebowl[1];
        return upgraded && macho != NULL ? macho : (plain != NULL ? plain : macho);
    }

    Puppet* PuppetFor(U16 serial, bool upgraded)
    {
        xEntBoulder* src = SourceFor(upgraded);
        if (src == NULL)
        {
            return NULL;
        }
        // The copy that drew this ball last frame (each frame starts with none drawn), else a spare.
        Puppet* spare = NULL;
        for (Puppet* p = sPuppets; p != NULL; p = p->next)
        {
            if (!p->live && p->source == src)
            {
                if (p->serial == serial)
                {
                    return p;
                }
                spare = spare != NULL ? spare : p;
            }
        }
        Puppet* p = spare != NULL ? spare : MakePuppet(src);
        if (p != NULL)
        {
            p->serial = serial;
        }
        return p;
    }

    void Place(Puppet* p, const xVec3& pos, const xQuat& q)
    {
        xMat4x3* m = (xMat4x3*)p->model.Mat;
        xQuatToMat(&q, m);
        m->right *= p->scale[0];
        m->up *= p->scale[1];
        m->at *= p->scale[2];
        m->pos = pos;
        p->frame.mat = *m;
        xMat3x3RMulVec(&p->ent.bound.sph.center, m, &p->ent.localCenter);
        p->ent.bound.sph.center += pos;
    }

    xQuat QuatOf(const S16 r[4])
    {
        xQuat q;
        q.v.x = r[0] / 32767.0f;
        q.v.y = r[1] / 32767.0f;
        q.v.z = r[2] / 32767.0f;
        q.s = r[3] / 32767.0f;
        F32 n = sqrtf(q.v.x * q.v.x + q.v.y * q.v.y + q.v.z * q.v.z + q.s * q.s);
        if (n > 1e-6f)
        {
            q.v *= 1.0f / n;
            q.s /= n;
        }
        else
        {
            q.v.assign(0.0f, 0.0f, 0.0f);
            q.s = 1.0f;
        }
        return q;
    }

    // The middle of a ball at `pos` with turn `q`, as the game's own bound (localCenter turned).
    xVec3 CentreOf(bool upgraded, const xVec3& pos, const xQuat& q)
    {
        xVec3 c = pos;
        xEntBoulder* src = SourceFor(upgraded);
        if (src != NULL)
        {
            xMat3x3 m;
            xQuatToMat(&q, &m);
            xVec3 lc;
            xMat3x3RMulVec(&lc, &m, &src->localCenter);
            c += lc;
        }
        return c;
    }

    F32 RadiusOf(bool upgraded)
    {
        xEntBoulder* src = SourceFor(upgraded);
        return src != NULL ? src->bound.sph.r : 1.0f;
    }

    // --- bolts -----------------------------------------------------------------------------------

    struct Bolts
    {
        zLightning* l[16];
        F32 theta[16];
        F32 u[16];
        xVec3 end[16];
        xVec3 centre;
        F32 change; // time to the next random spread (0.5 s, as the game's)
        U16 serial; // the ball they are about
        bool any;
        bool refused; // none to spare for this ball (logged once)
    };
    Bolts sBolts;
    zLightning* sZap[iNet::kMaxBowlZaps];
    xVec3 sZapStart;
    xVec3 sZapEnd[iNet::kMaxBowlZaps];
    S32 sZapLogged = -1;
    U32 sBoltGen;
    F32 sExplodeLeft;  // > 0: the explosion's second, the bolts spread about sExplodeAt
    xVec3 sExplodeAt;
    iSndHandle sExplodeSnd = (iSndHandle)-1;

    // The sphere of the partner's explosion, a copy of the game's (zEntPlayerFX), and its time.
    xModelInstance sSphere;
    U8* sSphereMem;
    bool sSphereMade;
    F32 sSphereLeft;

    // The bolts of the game's are all made free or new at once (a level's reset or load): ours
    // are no longer ours.
    void BoltsCheckGen()
    {
        if (sBoltGen != gPcLightningResets)
        {
            sBoltGen = gPcLightningResets;
            memset(sBolts.l, 0, sizeof(sBolts.l));
            sBolts.any = false;
            memset(sZap, 0, sizeof(sZap));
        }
    }

    void KillBolts()
    {
        for (S32 i = 0; i < 16; i++)
        {
            if (sBolts.l[i] != NULL)
            {
                _zLightningKill(sBolts.l[i]);
                sBolts.l[i] = NULL;
            }
        }
        sBolts.any = false;
    }

    void KillZaps(S32 from)
    {
        for (S32 i = from; i < iNet::kMaxBowlZaps; i++)
        {
            if (sZap[i] != NULL)
            {
                _zLightningKill(sZap[i]);
                sZap[i] = NULL;
            }
        }
    }

    bool BoltToSpare()
    {
        return zLightningPcFree() > kBoltReserve;
    }

    // The 16 bolts about the ball whose middle is `centre`, ending `radius` from it, a new random
    // spread every half second (SuperMachoBowlLightning's Randomize and MoveEndpoints).
    void BoltsAbout(U16 serial, const xVec3& centre, F32 radius, F32 dt)
    {
        sBolts.centre = centre;
        if (!sBolts.any || sBolts.serial != serial)
        {
            KillBolts();
            sBolts.serial = serial;
            sBolts.refused = false;
            sBolts.change = -1.0f;
            _tagLightningAdd info = zEntPlayerFX::SuperMachoBowlLightning::LightningInfo;
            info.start = &sBolts.centre;
            info.end = &sBolts.centre;
            S32 got = 0;
            for (S32 i = 0; i < 16 && BoltToSpare(); i++)
            {
                sBolts.l[i] = zLightningAdd(&info);
                got += sBolts.l[i] != NULL;
            }
            sBolts.any = true;
            if (got > 0)
            {
                printf("tssm: coop: the partner's SpongeBowl ball %u has its lightning (%d bolts)\n",
                       (unsigned)serial, (int)got);
            }
            else
            {
                sBolts.refused = true;
                printf("tssm: coop: the partner's SpongeBowl ball %u: no bolts to spare for its lightning "
                       "(%d free)\n",
                       (unsigned)serial, (int)zLightningPcFree());
            }
        }
        sBolts.change -= dt;
        if (sBolts.change < 0.0f)
        {
            S32 i = 0;
            for (F32 u = -1.0f; u < 1.0f && i < 16; u += zEntPlayerFX::SuperMachoBowlLightning::Step)
            {
                sBolts.theta[i] = u > 0.0f ? xrand_RandomFloatRange(0.0f, PI) : xrand_RandomFloatRange(PI, 2.0f * PI);
                sBolts.u[i] = u;
                i++;
            }
            sBolts.change = 0.5f;
        }
        for (S32 i = 0; i < 16; i++)
        {
            if (sBolts.l[i] == NULL)
            {
                continue;
            }
            F32 s = xsqrt(1.0f - sBolts.u[i] * sBolts.u[i]);
            sBolts.end[i].x = radius * s * icos(sBolts.theta[i]);
            sBolts.end[i].y = radius * s * isin(sBolts.theta[i]);
            sBolts.end[i].z = radius * sBolts.u[i];
            sBolts.end[i] += centre;
            zLightningModifyEndpoints(sBolts.l[i], &sBolts.centre, &sBolts.end[i], 0.3f);
        }
    }

    // One bolt from the lightning ball's middle to each zap (zEntPlayerBowlTarget_Add's look);
    // `pos` is the ball's place in the state the zaps came with (they are where the bolts end).
    void ZapsFrom(const xVec3& centre, const xVec3& pos, const iNet::Bowls& b, U16 serial)
    {
        sZapStart = centre;
        S32 n = b.zaps;
        for (S32 i = 0; i < n; i++)
        {
            sZapEnd[i].assign(pos.x + b.zap[i][0] / 100.0f, pos.y + b.zap[i][1] / 100.0f,
                              pos.z + b.zap[i][2] / 100.0f);
            if (sZap[i] == NULL && BoltToSpare())
            {
                _tagLightningAdd info = zEntPlayerFX::SuperMachoBowlLightning::LightningInfo;
                info.thickness = 1.0f;
                info.segmentsPerMeter = 3.0f;
                info.start = &sZapStart;
                info.end = &sZapEnd[i];
                sZap[i] = zLightningAdd(&info);
            }
            if (sZap[i] != NULL)
            {
                zLightningModifyEndpoints(sZap[i], &sZapStart, &sZapEnd[i]);
            }
        }
        KillZaps(n);
        if (n != sZapLogged)
        {
            sZapLogged = n;
            printf("tssm: coop: the partner's SpongeBowl ball %u zaps %d\n", (unsigned)serial, (int)n);
        }
    }

    void SphereAt(const xVec3& pos)
    {
        xModelInstance* src = zEntPlayerFX::SuperMachoBowlExplosion::ExplosionSphere;
        if (!sSphereMade)
        {
            sSphereMade = true;
            if (src != NULL && src->Mat != NULL && src->Anim == NULL)
            {
                const S32 mats = MatCount(src);
                sSphereMem = (U8*)calloc(1, mats * sizeof(RwMatrixTag) + 16);
                if (sSphereMem != NULL)
                {
                    RwMatrixTag* mat = (RwMatrixTag*)(((size_t)sSphereMem + 15) & ~(size_t)15);
                    memcpy(mat, src->Mat, mats * sizeof(RwMatrixTag));
                    sSphere = *src;
                    sSphere.Next = NULL;
                    sSphere.Parent = NULL;
                    sSphere.Pool = NULL;
                    sSphere.BucketNext = NULL;
                    sSphere.Mat = mat;
                }
            }
        }
        if (sSphereMem != NULL)
        {
            ((xMat4x3*)sSphere.Mat)->pos = pos;
            sSphereLeft = kExplodeTime;
        }
    }

    // The partner's ball popped: the game's pop where it was, and an upgraded ball's explosion.
    void PlayPop(const iNet::BowlBall& e, U64 late)
    {
        const bool upgraded = (e.flags & iNet::BB_UPGRADED) != 0;
        const xVec3 pos = { e.pos[0], e.pos[1], e.pos[2] };
        const xQuat q = QuatOf(e.rot);
        xVec3 centre = CentreOf(upgraded, pos, q);
        zFX_SpawnBubbleHit(&centre, xrand_RandomInt32() % 64 + 36);
        bool spread = false;
        if (upgraded)
        {
            xVec3 at = pos;
            zEntPlayerFX::SuperMachoBowlExplosion::PcPartnerExplode(at, &sExplodeSnd);
            SphereAt(pos);
            // Its bolts spread for the explosion's second, as his own do (Exploding).
            if (sBolts.any && sBolts.serial == e.serial)
            {
                sExplodeLeft = kExplodeTime;
                sExplodeAt = centre;
                spread = true;
            }
        }
        // At most kPopLinesPerSecond lines a second (a partner could send far more pops).
        const U64 nowNs = iCoopNowNs();
        const U64 second = nowNs / (1000 * kNsPerMs);
        if (second != sPopLogSecond)
        {
            sPopLogSecond = second;
            sPopLogLines = 0;
        }
        if (sPopLogLines >= kPopLinesPerSecond)
        {
            sPopsNotLogged++;
            return;
        }
        sPopLogLines++;
        printf("tssm: coop: the partner's SpongeBowl ball %u popped at %.3f %.3f %.3f ms %llu%s%s (%u ms late)\n",
               (unsigned)e.serial, pos.x, pos.y, pos.z, (unsigned long long)(nowNs / kNsPerMs),
               upgraded ? " (upgraded: its explosion)" : "", spread ? " (its lightning spreads)" : "",
               (unsigned)(late / kNsPerMs));
    }

    void HideAll()
    {
        for (Puppet* p = sPuppets; p != NULL; p = p->next)
        {
            p->live = false;
        }
    }

    // Every pop up to now let go unplayed (the balls were not on this screen).
    void LetPopsGo()
    {
        for (S32 i = 0; i < sHistCount; i++)
        {
            if (sHistPopsDone[i])
            {
                continue;
            }
            sHistPopsDone[i] = true;
            for (S32 k = 0; k < (S32)sHist[i].b.count; k++)
            {
                const iNet::BowlBall& e = sHist[i].b.b[k];
                if ((e.flags & iNet::BB_POPPED) && !Played(e.serial))
                {
                    MarkPlayed(e.serial);
                    sPopsLetGo++;
                }
            }
        }
    }

    const iNet::BowlBall* Find(const iNet::Bowls& b, U16 serial)
    {
        for (S32 i = 0; i < (S32)b.count; i++)
        {
            if (b.b[i].serial == serial)
            {
                return &b.b[i];
            }
        }
        return NULL;
    }

    U32 sDrawFrame;
} // namespace

// --- iCoopWorldInternal.h ---------------------------------------------------------------------------

const iNet::Bowls* iCoopBowlOutgoing(U64 now, U32 frame, bool log)
{
    sOutBytes = 0;
    if (!iCoopConnected() || globals.sceneCur == NULL || !iNet::scene_valid(globals.sceneCur->sceneID))
    {
        return NULL;
    }
    const U32 scene = globals.sceneCur->sceneID;
    static zEntPlayerPcBall own[64];
    const S32 n = zEntPlayerPcBowlBalls(own, 64);
    xVec3 zaps[iNet::kMaxBowlZaps];
    const S32 zapCount = zEntPlayerPcBowlZaps(zaps, iNet::kMaxBowlZaps);

    iNet::Bowls& out = sOut;
    memset(&out, 0, offsetof(iNet::Bowls, b));
    out.scene = scene;
    size_t bytes = 3 + iNet::kBowlsHeaderSize;
    // The pops first (newest first), then the balls rolling, newest first, while they fit.
    for (S32 i = sPopCount - 1; i >= 0 && out.count < iNet::kMaxBowlBalls; i--)
    {
        if (sPops[i].scene != scene || bytes + iNet::kBowlBallSize > kBowlsBudget)
        {
            continue;
        }
        bool dup = Find(out, sPops[i].ball.serial) != NULL;
        if (!dup)
        {
            U8 flags = iNet::BB_POPPED | (sPops[i].ball.upgraded ? iNet::BB_UPGRADED : 0);
            FillBall(&out.b[out.count++], sPops[i].ball, flags);
            bytes += iNet::kBowlBallSize;
        }
    }
    S32 lightning = -1;
    for (S32 i = 0; i < n && out.count < iNet::kMaxBowlBalls; i++)
    {
        if (Find(out, own[i].serial) != NULL)
        {
            continue; // it popped this moment: its pop says where
        }
        size_t need = iNet::kBowlBallSize;
        if (own[i].lightning && lightning < 0)
        {
            need += iNet::kBowlZapSize * (size_t)zapCount;
        }
        if (bytes + need > kBowlsBudget)
        {
            break;
        }
        U8 flags = own[i].upgraded ? iNet::BB_UPGRADED : 0;
        if (own[i].lightning && own[i].upgraded && lightning < 0)
        {
            flags |= iNet::BB_LIGHTNING;
            lightning = i;
            for (S32 z = 0; z < zapCount; z++)
            {
                F32 d[3] = { (zaps[z].x - own[i].pos.x) * 100.0f, (zaps[z].y - own[i].pos.y) * 100.0f,
                             (zaps[z].z - own[i].pos.z) * 100.0f };
                if (!(fabsf(d[0]) <= 32767.0f && fabsf(d[1]) <= 32767.0f && fabsf(d[2]) <= 32767.0f))
                {
                    continue; // past where a zap can be: left out
                }
                for (S32 k = 0; k < 3; k++)
                {
                    out.zap[out.zaps][k] = (S16)floorf(d[k] + 0.5f);
                }
                out.zaps++;
            }
        }
        FillBall(&out.b[out.count++], own[i], flags);
        bytes += need;
    }
    FloodPops(out, bytes, frame);
    if (out.count == 0)
    {
        return NULL;
    }
    // Ascending by number, as the message has them.
    for (S32 i = 1; i < (S32)out.count; i++)
    {
        for (S32 j = i; j > 0 && out.b[j].serial < out.b[j - 1].serial; j--)
        {
            iNet::BowlBall t = out.b[j];
            out.b[j] = out.b[j - 1];
            out.b[j - 1] = t;
        }
    }
    if (!iNet::bowls_valid(out))
    {
        static S32 sBadLogged;
        if (sBadLogged++ < 4)
        {
            printf("tssm: coop: this player's SpongeBowl balls did not make a valid message; not sent\n");
        }
        return NULL;
    }
    sOutBytes = iNet::bowls_msg_size(out);
    // Every one sent, so a test can follow each ball's way (the partner's are logged on its log
    // frames, the frame numbers matching).
    if (log)
    {
        LogBowls("self", frame, now / kNsPerMs, out);
    }
    return &out;
}

size_t iCoopBowlOutBytes()
{
    return sOutBytes;
}

void iCoopBowlFrame(U64 now, F32 dt, bool show, bool stalled, bool logFrame)
{
    sDrawFrame++;
    TakeOwnPops(now);
    BoltsCheckGen();

    // The partner's, in.
    {
        S32 logEvery = iCoopLogEvery();
        iCoopBowlsSample fresh[kHist];
        S32 n = iCoopTakeBowls(fresh, kHist, &sSeen);
        for (S32 i = 0; i < n; i++)
        {
            if (logEvery > 0 && fresh[i].frame % (U32)logEvery == 0 && fresh[i].b.count > 0)
            {
                LogBowls("partner", fresh[i].frame, 0, fresh[i].b);
            }
            if (sHistCount == kHist)
            {
                memmove(sHist, sHist + 1, sizeof(iCoopBowlsSample) * (kHist - 1));
                memmove(sHistPopsDone, sHistPopsDone + 1, sizeof(bool) * (kHist - 1));
                sHistCount--;
            }
            sHistPopsDone[sHistCount] = false;
            sHist[sHistCount++] = fresh[i];
        }
    }

    if (sSphereLeft > 0.0f)
    {
        sSphereLeft -= dt;
    }
    const U32 scene = globals.sceneCur != NULL ? globals.sceneCur->sceneID : 0;
    if (!show || sHistCount == 0 || scene == 0)
    {
        HideAll();
        LetPopsGo();
        KillBolts();
        KillZaps(0);
        sExplodeLeft = 0.0f;
        return;
    }

    // The two states around the moment drawn (100 ms back; the newest while the partner's game
    // stalls).
    U64 t = now > kInterpDelay ? now - kInterpDelay : 0;
    if (stalled)
    {
        t = sHist[sHistCount - 1].at;
    }
    S32 a = -1;
    for (S32 i = sHistCount - 1; i >= 0; i--)
    {
        if (sHist[i].at <= t)
        {
            a = i;
            break;
        }
    }

    // Its pops up to that moment, each once. A state is looked at until each of its pops is played
    // or let go (sHistPopsDone), and at most kPopsPerFrame are played a frame: the rest wait for the
    // next frames, oldest first, so a partner sending many pops costs a few a frame.
    S32 plays = 0;
    for (S32 i = 0; i <= a; i++)
    {
        if (sHistPopsDone[i])
        {
            continue;
        }
        const iNet::Bowls& b = sHist[i].b;
        const U64 late = iCoopAge(now, sHist[i].at);
        bool done = true;
        for (S32 k = 0; k < (S32)b.count; k++)
        {
            const iNet::BowlBall& e = b.b[k];
            if (!(e.flags & iNet::BB_POPPED) || Played(e.serial))
            {
                continue;
            }
            if (b.scene != scene || late >= kPopLate)
            {
                MarkPlayed(e.serial);
                sPopsLetGo++;
                continue;
            }
            if (plays >= kPopsPerFrame)
            {
                done = false;
                break;
            }
            MarkPlayed(e.serial);
            PlayPop(e, late);
            plays++;
            sPopsPlayed++;
        }
        sHistPopsDone[i] = done;
        if (!done)
        {
            break;
        }
    }
    sPopsMostInFrame = plays > sPopsMostInFrame ? plays : sPopsMostInFrame;

    HideAll();
    bool lightning = false;
    if (a >= 0 && sHist[a].b.scene == scene)
    {
        const iCoopBowlsSample& A = sHist[a];
        const iCoopBowlsSample* B = a + 1 < sHistCount ? &sHist[a + 1] : NULL;
        if (B != NULL && (B->b.scene != scene || B->at - A.at > kGap))
        {
            B = NULL;
        }
        const F32 f = B != NULL && B->at > A.at ? (F32)(t - A.at) / (F32)(B->at - A.at) : 0.0f;
        for (S32 k = 0; k < (S32)A.b.count; k++)
        {
            const iNet::BowlBall& e = A.b.b[k];
            if ((e.flags & iNet::BB_POPPED) || Played(e.serial))
            {
                continue;
            }
            const bool upgraded = (e.flags & iNet::BB_UPGRADED) != 0;
            xVec3 pos = { e.pos[0], e.pos[1], e.pos[2] };
            xQuat q = QuatOf(e.rot);
            const iNet::BowlBall* eb = B != NULL ? Find(B->b, e.serial) : NULL;
            if (eb != NULL)
            {
                xVec3 pb = { eb->pos[0], eb->pos[1], eb->pos[2] };
                if (xVec3Dist(&pos, &pb) <= kSnap)
                {
                    const F32 g = f < 0.0f ? 0.0f : (f > 1.0f ? 1.0f : f);
                    pos += (pb - pos) * g;
                    const xQuat qa = q, qb = QuatOf(eb->rot);
                    xQuatSlerp(&q, &qa, &qb, g);
                }
            }
            Puppet* p = PuppetFor(e.serial, upgraded);
            if (p == NULL)
            {
                continue;
            }
            Place(p, pos, q);
            p->live = true;
            const bool bolts = (e.flags & iNet::BB_LIGHTNING) != 0;
            // The lightning ball goes red while it has zaps (UpdateFlashing), else its own colour.
            p->model.RedMultiplier = 1.0f;
            p->model.GreenMultiplier = bolts && A.b.zaps > 0 ? 0.0f : 1.0f;
            p->model.BlueMultiplier = bolts && A.b.zaps > 0 ? 0.0f : 1.0f;
            if (bolts && !lightning)
            {
                lightning = true;
                sExplodeLeft = 0.0f; // a new ball's bolts end the last explosion's (Start)
                BoltsAbout(e.serial, p->ent.bound.sph.center, RadiusOf(upgraded) + 0.2f, dt);
                const xVec3 at = { e.pos[0], e.pos[1], e.pos[2] };
                ZapsFrom(p->ent.bound.sph.center, at, A.b, e.serial);
            }
        }
    }
    if (!lightning)
    {
        KillZaps(0);
        sZapLogged = -1;
        if (sExplodeLeft > 0.0f && sBolts.any)
        {
            sExplodeLeft -= dt;
            BoltsAbout(sBolts.serial, sExplodeAt, 4.0f, dt);
        }
        if (sExplodeLeft <= 0.0f)
        {
            sExplodeLeft = 0.0f;
            KillBolts();
        }
    }

    if (logFrame)
    {
        char line[2048];
        S32 drawn = 0;
        S32 at = 0;
        line[0] = '\0';
        for (Puppet* p = sPuppets; p != NULL; p = p->next)
        {
            if (p->live)
            {
                drawn++;
                if (at < (S32)sizeof(line) - 64)
                {
                    const xVec3& v = ((xMat4x3*)p->model.Mat)->pos;
                    at += snprintf(line + at, sizeof(line) - at, " %u:%.3f,%.3f,%.3f", (unsigned)p->serial, v.x, v.y,
                                   v.z);
                }
            }
        }
        if (drawn > 0)
        {
            printf("tssm: coop: partner balls drawn ms %llu: %d%s\n", (unsigned long long)(now / kNsPerMs),
                   (int)drawn, line);
        }
        if (sPopsPlayed != sPopsLogged[0] || sPopsLetGo != sPopsLogged[1] || sPopsNotLogged != sPopsLogged[2])
        {
            sPopsLogged[0] = sPopsPlayed;
            sPopsLogged[1] = sPopsLetGo;
            sPopsLogged[2] = sPopsNotLogged;
            printf("tssm: coop: the partner's SpongeBowl pops: %u played, %u let go, %u not logged, at most %d in "
                   "a frame\n",
                   (unsigned)sPopsPlayed, (unsigned)sPopsLetGo, (unsigned)sPopsNotLogged, (int)sPopsMostInFrame);
        }
    }
}

void iCoopBowlSceneExit()
{
    // The copies are of the level's balls and the bolts of its lightning: both go with it.
    BoltsCheckGen();
    KillBolts();
    KillZaps(0);
    sExplodeLeft = 0.0f;
    while (sPuppets != NULL)
    {
        Puppet* p = sPuppets;
        sPuppets = p->next;
        free(p->matMem);
        free(p);
    }
    free(sSphereMem);
    sSphereMem = NULL;
    sSphereMade = false;
    sSphereLeft = 0.0f;
    sHistCount = 0;
    sPopCount = 0;
}

void iCoopBowlReset()
{
    // A new session or the end of one: nothing of the last partner's is drawn or played. Every
    // frame while co-op is off: nothing to do then.
    if (sHistCount == 0 && sPopCount == 0 && !sBolts.any && sExplodeLeft <= 0.0f && sSphereLeft <= 0.0f &&
        sPlayedCount == 0 && sSeen == 0 && !sPopCursorSet)
    {
        bool live = false;
        for (Puppet* p = sPuppets; p != NULL; p = p->next)
        {
            live = live || p->live;
        }
        for (S32 i = 0; i < iNet::kMaxBowlZaps; i++)
        {
            live = live || sZap[i] != NULL;
        }
        if (!live)
        {
            return;
        }
    }
    HideAll();
    BoltsCheckGen();
    KillBolts();
    KillZaps(0);
    sExplodeLeft = 0.0f;
    sSphereLeft = 0.0f;
    sHistCount = 0;
    sSeen = 0;
    sPlayedCount = 0;
    sPlayedNext = 0;
    sPopsPlayed = sPopsLetGo = sPopsNotLogged = 0;
    sPopsMostInFrame = 0;
    sPopsLogged[0] = sPopsLogged[1] = sPopsLogged[2] = 0;
    sPopCount = 0;
    sPopCursorSet = false; // this player's pops from before the session are not the partner's to see
    sZapLogged = -1;
}

// --- iCoop.h ------------------------------------------------------------------------------------------

void iCoopRenderPartnerBalls()
{
    if (sPuppets == NULL && sSphereLeft <= 0.0f)
    {
        return;
    }
    if (!iCoopRunning() || globals.sceneCur == NULL || Player() == NULL)
    {
        return;
    }
    iCoopCostScope cost(ICOOP_COST_DRAW);
    for (Puppet* p = sPuppets; p != NULL; p = p->next)
    {
        if (p->live && p->ent.render != NULL)
        {
            p->ent.render(&p->ent);
        }
    }
    if (sSphereLeft > 0.0f && sSphereMem != NULL && zEntPlayerFX::SuperMachoBowlLightning::Scale > 0.0f)
    {
        const F32 s = zEntPlayerFX::SuperMachoBowlLightning::Scale;
        sSphere.Surf = zEntPlayerFX::SuperMachoBowlExplosion::Surface;
        sSphere.Scale.assign(s, s, s);
        xModelBucket_Add(&sSphere);
    }
}
