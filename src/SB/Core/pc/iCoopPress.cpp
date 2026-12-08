// PC-only: a guest's button presses, and the partner's scope on the host
// (docs/MULTIPLAYER.md 15.5). Compiled with the game units.
//
// The guest. When its player presses a button (zEntButton_Press: the attack
// matches the button and the button is ready), the press goes on in its own
// game as ever: its player sees the button's own camera show and teleport,
// and its own world changes. When the button is one of the level's state
// table (15.4) whose presses the table takes (not a pressure plate) and the
// host's state for that table has come, the press is also sent to the host
// (EV_PRESS: the table's hash, the button's place in it, the attack bits,
// this player's place).
//
// The host checks it (iNet::press_answer: its level and state table, a
// button that is not a pressure plate, attack bits the guest's character
// makes and the button takes, the button switched on, shown, solid and
// ready, the press's place one the guest was seen at in the last few seconds
// (not while its place is ignored, 5.4) and within the attack's reach, four
// a second), presses its own button (its Press event and the button's
// sound; not the player's one-liner), and answers (EV_PRESS_ACK). The
// level's state table then brings the button and what its links changed to
// the guest. A press the host refuses (but for "pressed already") makes the
// guest apply the host's state messages in full for 10 s: its button and
// what its own links and scripts changed go back to the host's.
//
// The partner's scope. The host's press runs "started by the partner": the
// Press event and everything it sends on (links, groups, dispatchers,
// counters, conditionals), and every script or timer it starts, with their
// own timed events, until each stops or ends. Inside it the host's game does
// not handle the events meant for its own player, camera and screen (Dropped,
// below): the host's player is never frozen, turned, moved, teleported or
// given the button's camera show. Everything that changes the world runs.
// The list comes from every (target kind, event) pair the 28 levels send
// (scratch/coopsync/scan; docs/MULTIPLAYER.md 15.5 has it).
//
// Network values: the event's scene, table hash and place (this game's own
// table, checked before anything is looked up), the attack bits (the parser
// bounds them; the rule checks them against the guest's character and the
// button), the place (finite and bounded by the parser; only compared with
// what this game sees). Nothing from the network is a pointer or a size.

#include "iCoop.h"
#include "iCoopInternal.h"
#include "iCoopWorldInternal.h"

#include "xBase.h"
#include "xBound.h"
#include "xEnt.h"
#include "xEntBoulder.h"
#include "xEvent.h"
#include "xSnd.h"
#include "xString.h"
#include "xTimer.h"
#include "zBase.h"
#include "zEntButton.h"
#include "zEntPlayer.h"
#include "zGlobals.h"
#include "zScene.h"
#include "zScript.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

using namespace iNet;

bool gCoopEventScope;
bool gCoopGuestHits;

namespace
{
    const S32 kMaxMarks = 64; // scripts and timers of the partner's running at once, at most
    const S32 kDropsLogged = 48; // dropped events logged a level
    const S32 kPressesLogged = 64; // presses and answers logged a level, each side

    // --- the partner's scope (host) -------------------------------------------------------------

    S32 sDepth; // > 0 while an event of the partner's runs (nested sends)
    // Per depth of those sends: the event's target was a script or timer that
    // ran already. A Run to one that runs does not start it again
    // (zScriptEventCB), so it stays the host's own: its later ControlOn or
    // UnfreezePlayer are for the host's player and must be handled.
    const S32 kWasDepth = 64;
    bool sWasRunning[kWasDepth];
    xBase* sMarks[kMaxMarks]; // the partner's scripts and timers that run
    S32 sMarkCount;
    bool sMarksFullLogged;
    U32 sScoped, sDropped; // this level: events run in the scope, and of those not handled
    S32 sDropsLogged;

    void Arm()
    {
        gCoopEventScope = sDepth > 0 || sMarkCount > 0;
    }

    S32 MarkAt(const xBase* b)
    {
        for (S32 i = 0; i < sMarkCount; i++)
        {
            if (sMarks[i] == b)
            {
                return i;
            }
        }
        return -1;
    }

    bool Marked(const xBase* b)
    {
        return b != NULL && sMarkCount > 0 && MarkAt(b) >= 0;
    }

    void Mark(xBase* b)
    {
        if (MarkAt(b) >= 0)
        {
            return;
        }
        if (sMarkCount == kMaxMarks)
        {
            if (!sMarksFullLogged)
            {
                sMarksFullLogged = true;
                printf("tssm: coop: press: more than %d scripts and timers of the guest's presses run at once; %08x runs "
                       "as the host's own\n",
                       (int)kMaxMarks, (unsigned)b->id);
                fflush(stdout);
            }
            return;
        }
        sMarks[sMarkCount++] = b;
    }

    void LogScopeEnded();

    void Unmark(const xBase* b)
    {
        S32 i = MarkAt(b);
        if (i < 0)
        {
            return;
        }
        sMarks[i] = sMarks[--sMarkCount];
        if (sMarkCount == 0)
        {
            LogScopeEnded();
        }
    }

    // A script or a timer: what carries the scope on after the event that
    // started it (its timed events, its end).
    bool Carrier(const xBase* b)
    {
        return b->baseType == eBaseTypeScript || b->baseType == eBaseTypeTimer;
    }

    bool Running(const xBase* b)
    {
        if (b->baseType == eBaseTypeScript)
        {
            return ((const _zScript*)b)->state == ZSCRIPT_STATE_RUNNING;
        }
        return ((const xTimer*)b)->state == 1;
    }

    bool Starts(U32 ev)
    {
        return ev == eEventRun || ev == eEventReset || ev == eEventScriptReset;
    }

    // The events meant for the host's own player, camera and screen rather
    // than the world: inside the partner's scope their target's handler is
    // not called (their links still run; each of their targets is judged on
    // its own). From every (target kind, event) pair the 28 levels send
    // (docs/MULTIPLAYER.md 15.5).
    bool Dropped(const xBase* to, U32 ev)
    {
        switch (to->baseType)
        {
        case eBaseTypePlayer:
            // The player's: control, freezing, out of bounds, its animation,
            // visibility and light kit, the car's engine, health. Only the
            // shared progress goes on (13.3).
            return ev != eEventGiveShinyObjects && ev != eEventGivePowerUp && ev != eEventEnable &&
                   ev != eEventDisable;
        case eBaseTypeCamera: // a camera marker's Switch, StartConversation, EndConversation
        case eBaseTypePortal: // TeleportPlayer
        case eBaseTypeCameraFly: // a fly-through
        case eBaseTypeCameraTweak:
        case eBaseTypeTalkBox: // a talk, with its control and camera
        case eBaseTypeScreenFade:
        case eBaseTypeRumbleEffect: // the host's controller
        case eBaseTypeRumbleSphericalEmitter:
        case eBaseTypeRumbleBoxEmitter:
        case eBaseTypeFog: // the presser's surroundings
            return ev != eEventEnable && ev != eEventDisable;
        case eBaseTypeCutsceneMgr:
            return ev != eEventEnable && ev != eEventDisable && ev != eEventPreload;
        case eBaseTypeDispatcher:
            // A dispatcher's own handler does the game's global things
            // (checkpoints, the follow camera, pauses and game states,
            // fades, the HUD, movies, the level's reset, the car's
            // animations, the cruise bubble, pad and sound settings); only
            // its switch, its reset and the music go on.
            switch (ev)
            {
            case eEventEnable:
            case eEventDisable:
            case eEventReset:
            case eEventMusicNewSong:
            case eEventMusicTempSong:
            case eEventMusicTempSongStop:
            case eEventSceneBegin:
            case eEventSceneEnd:
            case eEventRoomBegin:
            case eEventRoomEnd:
                return false;
            default:
                return true;
            }
        case eBaseTypeTaskBox: // its talk; its state (success, failure) goes on
            return ev == eEventStartConversation || ev == eEventEndConversation;
        case eBaseTypeNPC: // a talk, and Mindy's appearing for one
            return ev == eEventStartConversation || ev == eEventEndConversation || ev == eEventMindyStart ||
                   ev == eEventMindyEnd;
        case eBaseTypeBoulderGenerator: // a boulder at "the player": the presser's own game has it
            return ev == eEventLaunchBoulderAtPlayer;
        case eBaseTypePlatform: // the sky
            return ev == eEventSetSkyDome;
        case eBaseTypeEnv: // the light kit; its geometry's visibility counts go on (they come in pairs)
            return ev == eEventSetLightKit;
        default:
            return false;
        }
    }

    // A few names for the log; the rest by number.
    const char* EventName(U32 ev)
    {
        switch (ev)
        {
        case eEventControlOff: return "ControlOff";
        case eEventControlOn: return "ControlOn";
        case eEventFreezePlayer: return "FreezePlayer";
        case eEventUnfreezePlayer: return "UnfreezePlayer";
        case eEventOutOfBounds: return "OutOfBounds";
        case eEventTeleportPlayer: return "TeleportPlayer";
        case eEventSwitch: return "Switch";
        case eEventStartConversation: return "StartConversation";
        case eEventEndConversation: return "EndConversation";
        case eEventSetFollowCameraOrientation: return "SetFollowCameraOrientation";
        case eEventDispatcher_StoreCheckPoint: return "StoreCheckPoint";
        case eEventStartFade: return "StartFade";
        case eEventStartRumbleEffect: return "StartRumbleEffect";
        case eEventCelebrationAnimPlay: return "CelebrationAnimPlay";
        case eEventGiveHealth: return "GiveHealth";
        case eEventRun: return "Run";
        case eEventPress: return "Press";
        default: return NULL;
        }
    }

    const char* KindName(U8 type)
    {
        switch (type)
        {
        case eBaseTypePlayer: return "player";
        case eBaseTypeCamera: return "camera";
        case eBaseTypePortal: return "portal";
        case eBaseTypeCameraFly: return "fly-through";
        case eBaseTypeCameraTweak: return "camera tweak";
        case eBaseTypeTalkBox: return "talk box";
        case eBaseTypeScreenFade: return "screen fade";
        case eBaseTypeRumbleEffect:
        case eBaseTypeRumbleSphericalEmitter:
        case eBaseTypeRumbleBoxEmitter: return "rumble";
        case eBaseTypeFog: return "fog";
        case eBaseTypeCutsceneMgr: return "cutscene";
        case eBaseTypeDispatcher: return "dispatcher";
        case eBaseTypeTaskBox: return "task box";
        case eBaseTypeNPC: return "NPC";
        case eBaseTypeBoulderGenerator: return "boulder generator";
        case eBaseTypePlatform: return "platform";
        case eBaseTypeEnv: return "environment";
        default: return "thing";
        }
    }

    void ClearScope()
    {
        sDepth = 0;
        sMarkCount = 0;
        sMarksFullLogged = false;
        sScoped = sDropped = 0;
        sDropsLogged = 0;
        Arm();
    }

    // --- the presses -----------------------------------------------------------------------------

    struct Bucket
    {
        F32 tokens;
        U64 last;
        bool take(U64 now, F32 rate)
        {
            if (last == 0)
            {
                tokens = rate;
            }
            else if (now > last)
            {
                tokens += (F32)((F64)(now - last) / 1e9) * rate;
                if (tokens > rate)
                {
                    tokens = rate;
                }
            }
            last = now;
            if (tokens < 1.0f)
            {
                return false;
            }
            tokens -= 1.0f;
            return true;
        }
    };

    Bucket sPressBucket; // host: the guest's presses believed (and its hits on things, 15.12)

    // --- the hits on things (protocol 15, 15.12) ------------------------------------------------

    const U64 kThingHitEvery = 250000000ull; // ns: one claim per thing and hit event, and one hit on the host
    const S32 kThingHitsKept = 8;
    struct ThingHitAt
    {
        const xBase* b;
        U8 kind;
        U64 at;
    };
    ThingHitAt sGuestThingHits[kThingHitsKept]; // guest: its last claims
    ThingHitAt sHostThingHits[kThingHitsKept]; // host: the last hits it ran
    U32 sThingClaims, sThingHitsDone, sThingHitsRefused;

    U8 HitKindOf(U32 ev)
    {
        switch (ev)
        {
        case eEventHit: return HE_HIT;
        case eEventHit_Melee: return HE_MELEE;
        case eEventHit_BubbleBounce: return HE_BOUNCE;
        case eEventHit_BubbleBash: return HE_BASH;
        case eEventHit_BubbleBowl: return HE_BOWL;
        case eEventHit_PatrickSlam: return HE_SLAM;
        case eEventHit_Throw: return HE_THROW;
        case eEventHit_Cruise: return HE_CRUISE;
        case eEventHit_Cartwheel: return HE_CARTWHEEL;
        default: return 0;
        }
    }

    U32 HitEventOf(U8 kind)
    {
        switch (kind)
        {
        case HE_MELEE: return eEventHit_Melee;
        case HE_BOUNCE: return eEventHit_BubbleBounce;
        case HE_BASH: return eEventHit_BubbleBash;
        case HE_BOWL: return eEventHit_BubbleBowl;
        case HE_SLAM: return eEventHit_PatrickSlam;
        case HE_THROW: return eEventHit_Throw;
        case HE_CRUISE: return eEventHit_Cruise;
        case HE_CARTWHEEL: return eEventHit_Cartwheel;
        default: return eEventHit;
        }
    }

    // A link of `b`'s that a sender-less `ev` starts (the game's own hit).
    bool LinkedOn(const xBase* b, U32 ev)
    {
        for (S32 i = 0; i < b->linkCount; i++)
        {
            if (b->link[i].srcEvent == ev && b->link[i].chkAssetID == 0)
            {
                return true;
            }
        }
        return false;
    }

    // Within kThingHitEvery of the last one for this thing and hit: TRUE;
    // otherwise it is kept as the last one.
    bool TooSoon(ThingHitAt* list, const xBase* b, U8 kind, U64 now)
    {
        S32 oldest = 0;
        for (S32 i = 0; i < kThingHitsKept; i++)
        {
            if (list[i].b == b && list[i].kind == kind)
            {
                if (now - list[i].at < kThingHitEvery)
                {
                    return true;
                }
                oldest = i;
                break;
            }
            if (list[i].at < list[oldest].at)
            {
                oldest = i;
            }
        }
        list[oldest].b = b;
        list[oldest].kind = kind;
        list[oldest].at = now;
        return false;
    }
    U32 sPressesDone, sPressesRefused; // host, this session
    U32 sClaims, sAnswersDone, sAnswersRefused; // guest, this session
    S32 sPressLogged; // this level, each side
    U32 sLevelId; // the level the counts of a level are for

    F32 Dist(const F32* a, const F32* b)
    {
        F32 dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
        return sqrtf(dx * dx + dy * dy + dz * dz);
    }

    void SceneText(U32 id, char out[5])
    {
        for (int i = 0; i < 4; i++)
        {
            char c = (char)(id >> (24 - 8 * i));
            out[i] = ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) ? c : '?';
        }
        out[4] = '\0';
    }

    void LevelCheck()
    {
        U32 id = globals.sceneCur != NULL ? globals.sceneCur->sceneID : 0;
        if (id != sLevelId)
        {
            sLevelId = id;
            sPressLogged = 0;
        }
    }

    bool PressLogOk()
    {
        LevelCheck();
        return sPressLogged++ < kPressesLogged;
    }

    // The last script or timer of the partner's stopped or ended.
    void LogScopeEnded()
    {
        if (PressLogOk())
        {
            printf("tssm: coop: press: the scripts and timers the guest's presses started have ended (this level: %u "
                   "events ran in their scope, %u of them not handled here)\n",
                   (unsigned)sScoped, (unsigned)sDropped);
            fflush(stdout);
        }
    }

    void Answer(const GameEvent& e, U8 answer)
    {
        GameEvent a;
        memset(&a, 0, sizeof(a));
        a.type = EV_PRESS_ACK;
        a.scene = e.scene;
        a.table = e.table;
        a.id = e.id;
        a.kind = answer;
        if (event_valid(a, Role::Host))
        {
            iCoopPushEvent(a);
        }
    }

    // Guest: EV_PRESS for button `b`, place `index` of the table `hash`.
    bool SendClaim(xBase* b, U16 index, U32 hash, U32 mask, bool forced)
    {
        U32 bits = mask & (U32)kPressBits;
        xEnt* self = xglobals->___player_ent_dont_use_directly;
        if (bits == 0 || self == NULL || self->model == NULL || self->model->Mat == NULL ||
            globals.sceneCur == NULL)
        {
            return false;
        }
        GameEvent e;
        memset(&e, 0, sizeof(e));
        e.type = EV_PRESS;
        e.scene = globals.sceneCur->sceneID;
        e.table = hash;
        e.id = index;
        e.bits = bits;
        const F32* at = (const F32*)&self->model->Mat->pos;
        e.pos[0] = at[0];
        e.pos[1] = at[1];
        e.pos[2] = at[2];
        if (!event_valid(e, Role::Client) || !iCoopPushEvent(e))
        {
            return false;
        }
        sClaims++;
        if (PressLogOk())
        {
            printf("tssm: coop: press: button %d (%08x) pressed here with attack %05x; asked of the host%s\n",
                   (int)index, (unsigned)b->id, (unsigned)bits, forced ? " (forced, TSSM_TEST_PRESS)" : "");
            fflush(stdout);
        }
        return true;
    }
} // namespace

// --- iCoop.h: the hooks ------------------------------------------------------------------------

void iCoopGuestThingHit(xBase* from, xBase* to, U32 toEvent)
{
    // Every event this game sends comes by here first (docs/MULTIPLAYER.md 33).
    iCoopWorldGuestEventTo(from, to, toEvent);
    U8 kind = HitKindOf(toEvent);
    if (kind == 0)
    {
        return;
    }
    // The game's own hits have no sender, except a SpongeBowl ball's
    // (xEntBoulder_Update): zEntPlayerGetBBowl() is the ball whose update
    // runs, an older one's too ("Multiple bowling balls").
    bool ball = from != NULL && from == (xBase*)zEntPlayerGetBBowl();
    if ((from != NULL && !ball) || to == NULL || !(to->baseFlags & 0x20) || !xBaseIsEnabled(to) ||
        !LinkedOn(to, toEvent) || !iCoopRunning() || iCoopLocalSlot() != 1 || !iCoopConnected() ||
        globals.sceneCur == NULL)
    {
        return;
    }
    xEnt* self = xglobals->___player_ent_dont_use_directly;
    if (self == NULL || self->model == NULL || self->model->Mat == NULL)
    {
        return;
    }
    GameEvent e;
    memset(&e, 0, sizeof(e));
    e.type = EV_THING_HIT;
    e.scene = globals.sceneCur->sceneID;
    e.kind = kind;
    U32 scene, hash;
    S32 count;
    S32 id = iCoopWorldLookup(to);
    if (id >= 0)
    {
        // A shared thing: only a mover the host's snapshots pose here.
        if (!iCoopWorldGuestSynced() || iCoopWorldMover(id) == NULL || !iCoopWorldTable(&scene, &hash, &count))
        {
            return;
        }
        e.level = THT_WORLD;
        e.table = hash;
        e.id = (U16)id;
    }
    else
    {
        U16 index;
        if (!iCoopStateGuestThing(to, &index, &hash))
        {
            return;
        }
        e.level = THT_STATE;
        e.table = hash;
        e.id = index;
    }
    U64 now = iCoopNowNs();
    if (TooSoon(sGuestThingHits, to, kind, now))
    {
        return;
    }
    const F32* at = (const F32*)&self->model->Mat->pos;
    e.pos[0] = at[0];
    e.pos[1] = at[1];
    e.pos[2] = at[2];
    if (!event_valid(e, Role::Client) || !iCoopPushEvent(e))
    {
        return;
    }
    sThingClaims++;
    if (PressLogOk())
    {
        printf("tssm: coop: hit: %s thing %d (%08x) hit here (event %u); asked of the host%s\n",
               e.level == THT_WORLD ? "shared" : "state table", (int)e.id, (unsigned)to->id, (unsigned)toEvent,
               ball ? " (by the SpongeBowl ball)" : "");
        fflush(stdout);
    }
}

void iCoopButtonPress(xBase* b, U32 mask)
{
    if (!iCoopRunning() || iCoopLocalSlot() != 1 || !iCoopConnected() || b == NULL)
    {
        return;
    }
    U16 index;
    U32 hash;
    if (!iCoopStateGuestButton(b, &index, &hash))
    {
        if (PressLogOk())
        {
            printf("tssm: coop: press: button %08x pressed here only (not one of the host's state table, a pressure "
                   "plate, or the host's state has not come)\n",
                   (unsigned)b->id);
            fflush(stdout);
        }
        return;
    }
    SendClaim(b, index, hash, mask, false);
}

bool iCoopTestPressClaim(xBase* b, U32 mask)
{
    if (!iCoopRunning() || iCoopLocalSlot() != 1 || !iCoopConnected() || b == NULL)
    {
        return false;
    }
    U16 index;
    U32 hash;
    return iCoopStateGuestButton(b, &index, &hash) && SendClaim(b, index, hash, mask, true);
}

S32 iCoopScopeEnter(xBase* from, xBase* to, U32 toEvent)
{
    bool in = sDepth > 0;
    if (!in && sMarkCount > 0)
    {
        // A running script's or timer's own events (it is the sender), and
        // its own end (a script expires with no sender, a timer as its own).
        in = Marked(from) || (toEvent == eEventExpired && (from == NULL || from == to) && Marked(to));
        if (!in && Marked(to) && (Starts(toEvent) || toEvent == eEventStop || toEvent == eEventExpired))
        {
            Unmark(to); // the host's own game starts it again, or stops it: its own from now on
            Arm();
        }
    }
    if (!in)
    {
        return 0;
    }
    sDepth++;
    if (sDepth <= kWasDepth)
    {
        sWasRunning[sDepth - 1] = Carrier(to) && Running(to);
    }
    gCoopEventScope = true;
    sScoped++;
    if (!Dropped(to, toEvent))
    {
        return 1;
    }
    sDropped++;
    LevelCheck();
    if (sDropsLogged < kDropsLogged)
    {
        sDropsLogged++;
        const char* n = EventName(toEvent);
        char num[16];
        if (n == NULL)
        {
            snprintf(num, sizeof(num), "event %u", (unsigned)toEvent);
            n = num;
        }
        printf("tssm: coop: press: %s to %s %08x not handled here (the guest's press started it)\n", n,
               KindName(to->baseType), (unsigned)to->id);
        fflush(stdout);
    }
    return 2;
}

void iCoopScopeLeave(xBase* to, U32 toEvent)
{
    // Deeper than the record keeps: as if it ran already (not taken as the
    // partner's: at worst the host's player gets what it was sent).
    bool ran = sDepth <= 0 || sDepth > kWasDepth || sWasRunning[sDepth - 1];
    if (sDepth > 0)
    {
        sDepth--;
    }
    // A script or timer the partner's events started (it did not run
    // before), ran on, stopped or ended: the partner's while it runs.
    if (Carrier(to))
    {
        if (!Running(to))
        {
            Unmark(to);
        }
        else if (Starts(toEvent) && !ran)
        {
            Mark(to);
        }
    }
    Arm();
}

// --- iCoopWorldInternal.h ----------------------------------------------------------------------

void iCoopPressHostEvent(const GameEvent& e, const PlayerState* partner, U64 now)
{
    if (e.type != EV_PRESS)
    {
        return;
    }
    PressFacts f;
    memset(&f, 0, sizeof(f));
    xBase* b = NULL;
    bool button = false;
    S32 found = iCoopStateHostThing(e.scene, e.table, e.id, &b, &button);
    f.level = found >= 0 && partner != NULL && partner->scene == e.scene;
    // Where the guest was around the press: the places of its this game
    // believed in the last few seconds (its newest may be past a teleport
    // the button's own links made in the press's frame).
    f.placed = iCoopWorldPartnerSaid(e.pos, now, &f.said);
    f.in_table = found > 0;
    _zEntButton* bt = (found > 0 && button) ? (_zEntButton*)b : NULL;
    f.button = bt != NULL && bt->basset != NULL && bt->model != NULL && bt->model->Mat != NULL;
    if (f.button)
    {
        f.takes = bt->basset->buttonActFlags;
        f.on = xBaseIsEnabled(bt) != 0;
        f.shown = (bt->flags & 0x1) != 0;
        f.solid = (bt->chkby & XENT_COLLTYPE_PLYR) != 0;
        f.state = bt->state;
        f.reach = Dist(e.pos, (const F32*)&bt->model->Mat->pos);
    }
    f.character = partner != NULL ? partner->character : (U8)CHAR_END;
    f.rate = true;
    U8 answer = press_answer(e, f);
    if (answer == PRA_DONE)
    {
        f.rate = sPressBucket.take(now, (F32)kPressesPerSecond);
        answer = press_answer(e, f);
    }
    if (answer != PRA_DONE)
    {
        sPressesRefused++;
        if (PressLogOk())
        {
            printf("tssm: coop: press: the guest's press of thing %d (attack %05x) refused: %s\n", (int)e.id,
                   (unsigned)e.bits, press_answer_text(answer));
            fflush(stdout);
        }
        Answer(e, answer);
        return;
    }
    // The press, in the partner's scope: the button's own Press event (its
    // handler and its links), as the host's own press sends it, and its
    // sound at the button; the player's one-liner is the presser's.
    U32 droppedBefore = sDropped, scopedBefore = sScoped;
    sDepth++;
    if (sDepth <= kWasDepth)
    {
        sWasRunning[sDepth - 1] = false;
    }
    gCoopEventScope = true;
    zEntEvent(bt, eEventPress);
    if (sDepth > 0)
    {
        sDepth--;
    }
    Arm();
    xSndMgrPlay(xSndMgrGetSoundGroup(xStrHash("Button_press")), 0, (xVec3*)&bt->model->Mat->pos, NULL, NULL, NULL,
                NULL);
    sPressesDone++;
    if (PressLogOk())
    {
        char t[5];
        SceneText(e.scene, t);
        printf("tssm: coop: press: the guest's press of thing %d (%08x, attack %05x, %.1f away) applied in %s: %u "
               "events ran in its scope, %u of them not handled here; %d scripts and timers of its run on\n",
               (int)e.id, (unsigned)bt->id, (unsigned)e.bits, f.reach, t, (unsigned)(sScoped - scopedBefore),
               (unsigned)(sDropped - droppedBefore), (int)sMarkCount);
        fflush(stdout);
    }
    Answer(e, PRA_DONE);
}

void iCoopPressHostThingHit(const GameEvent& e, const PlayerState* partner, U64 now)
{
    if (e.type != EV_THING_HIT)
    {
        return;
    }
    ThingHitFacts f;
    memset(&f, 0, sizeof(f));
    xEnt* ent = NULL;
    if (e.level == THT_WORLD)
    {
        U32 scene, hash;
        S32 count;
        f.level = iCoopWorldTable(&scene, &hash, &count) && scene == e.scene && hash == e.table;
        f.in_table = f.level && (S32)e.id < count;
        ent = f.in_table ? iCoopWorldMover(e.id) : NULL;
    }
    else
    {
        xBase* b = NULL;
        bool button = false;
        S32 found = iCoopStateHostThing(e.scene, e.table, e.id, &b, &button);
        f.level = found >= 0;
        f.in_table = found > 0;
        // A plain object or platform of each game's own (not a shared thing,
        // whose own claims those are).
        if (found > 0 && b != NULL && !button && (b->baseFlags & 0x20) &&
            (b->baseType == eBaseTypeStatic || b->baseType == eBaseTypePlatform) && iCoopWorldLookup(b) < 0)
        {
            ent = (xEnt*)b;
        }
    }
    f.level = f.level && partner != NULL && partner->scene == e.scene;
    f.hittable = ent != NULL && ent->model != NULL && ent->model->Mat != NULL;
    U32 ev = HitEventOf(e.kind);
    if (f.hittable)
    {
        f.linked = LinkedOn(ent, ev);
        f.on = xBaseIsEnabled(ent) != 0;
        // Shown as zEntPlayer's attacks take it, but drawn or not on the host's
        // own screen (0x4: culled from the host's camera).
        f.shown = (ent->flags & 0x81) == 0x1;
        f.solid = (ent->moreFlags & 0x10) != 0 || ent->baseType == eBaseTypeStatic;
        xSphere s;
        if (ent->bound.type == XBOUND_TYPE_SPHERE || ent->bound.type == XBOUND_TYPE_BOX ||
            (ent->bound.type == XBOUND_TYPE_OBB && ent->bound.mat != NULL))
        {
            xBoundGetSphere(s, ent->bound);
        }
        else
        {
            s.center = *(const xVec3*)&ent->model->Mat->pos;
            s.r = 0.0f;
        }
        F32 d = Dist(e.pos, (const F32*)&s.center) - s.r;
        f.reach = d > 0.0f ? d : 0.0f;
    }
    f.placed = iCoopWorldPartnerSaid(e.pos, now, &f.said);
    if (partner != NULL && (partner->flags & (PS_DEAD | PS_PAUSED | PS_CUTSCENE)))
    {
        f.placed = false; // defeated, paused or in a cutscene: no hit of its
    }
    f.rate = true;
    U8 answer = thing_hit_answer(e, f);
    if (answer == PRA_DONE)
    {
        f.rate = sPressBucket.take(now, (F32)kPressesPerSecond) && !TooSoon(sHostThingHits, ent, e.kind, now);
        answer = thing_hit_answer(e, f);
    }
    if (answer != PRA_DONE)
    {
        sThingHitsRefused++;
        if (PressLogOk())
        {
            printf("tssm: coop: hit: the guest's hit on %s thing %d (event kind %d) refused: %s\n",
                   e.level == THT_WORLD ? "shared" : "state table", (int)e.id, (int)e.kind,
                   thing_hit_answer_text(answer));
            fflush(stdout);
        }
        if (e.level == THT_STATE)
        {
            Answer(e, answer); // its own copy and what its links changed go back to the host's
        }
        return;
    }
    // The hit, in the partner's scope, as the game's own sends it ({ 1, 9 }):
    // the thing's handler and its links run here, once; the snapshots and the
    // state table bring what they did to the guest.
    U32 droppedBefore = sDropped, scopedBefore = sScoped;
    sDepth++;
    if (sDepth <= kWasDepth)
    {
        sWasRunning[sDepth - 1] = false;
    }
    gCoopEventScope = true;
    F32 param[4] = { 1.0f, 9.0f, 0.0f, 0.0f };
    zEntEvent(ent, ev, param);
    if (sDepth > 0)
    {
        sDepth--;
    }
    Arm();
    sThingHitsDone++;
    if (PressLogOk())
    {
        char t[5];
        SceneText(e.scene, t);
        printf("tssm: coop: hit: the guest's hit on %s thing %d (%08x, event %u, %.1f away) applied in %s: %u "
               "events ran in its scope, %u of them not handled here\n",
               e.level == THT_WORLD ? "shared" : "state table", (int)e.id, (unsigned)ent->id, (unsigned)ev, f.reach,
               t, (unsigned)(sScoped - scopedBefore), (unsigned)(sDropped - droppedBefore));
        fflush(stdout);
    }
    if (e.level == THT_STATE)
    {
        Answer(e, PRA_DONE);
    }
}

void iCoopPressGuestAnswer(const GameEvent& e)
{
    if (e.type != EV_PRESS_ACK)
    {
        return;
    }
    if (e.kind == PRA_DONE)
    {
        sAnswersDone++;
    }
    else
    {
        sAnswersRefused++;
    }
    if (PressLogOk())
    {
        printf("tssm: coop: press: the host's answer for button %d: %s\n", (int)e.id, press_answer_text(e.kind));
        fflush(stdout);
    }
    // Refused, and not because the host's is pressed already (the state
    // table brings that): this game's button and what its own links changed
    // are this game's only, and the host never changes them. The host's
    // state table is applied in full for a while (the scripts the press
    // started here still switch things), so they go back to the host's.
    if (e.kind != PRA_DONE && e.kind != PRA_PRESSED)
    {
        iCoopStateGuestResync("the host refused this game's press");
    }
}

void iCoopPressSceneExit()
{
    if (sScoped > 0 && iCoopLogEvery() > 0)
    {
        printf("tssm: coop: press: this level ran %u events in the guest's scope, %u of them not handled here\n",
               (unsigned)sScoped, (unsigned)sDropped);
        fflush(stdout);
    }
    ClearScope();
}

void iCoopPressReset()
{
    // The partner's scripts that still run keep their scope until they end
    // or the level is left; only the counts start again.
    sPressBucket.tokens = 0.0f;
    sPressBucket.last = 0;
    sPressesDone = sPressesRefused = 0;
    sClaims = sAnswersDone = sAnswersRefused = 0;
    sThingClaims = sThingHitsDone = sThingHitsRefused = 0;
    memset(sGuestThingHits, 0, sizeof(sGuestThingHits));
    memset(sHostThingHits, 0, sizeof(sHostThingHits));
}
