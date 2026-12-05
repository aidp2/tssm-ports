// PC-only, co-op (docs/MULTIPLAYER.md 16): one set of Xbox extras for both games.
//
// Three of the port's Xbox extras (iExtras.h) change what a level does or
// when: the frame lock (30 or 60 frames a second in six levels), the
// spotlights (lights that are on or off) and the crowds (objects that move or
// stand still). The host's game owns the world, so the guest runs them the
// host's way for the session; the glow and the water are only drawn and stay
// each player's own.
//
//   * The host sends EV_EXTRAS (protocol 10) once a session, and again when
//     its settings change or it has loaded another level: its settings now,
//     and the ones its level loaded with.
//   * The guest keeps the newest (iNet::extras_inbox_take) and hands the
//     settings to iExtrasSessionSet, which answers for config.ini's while the
//     session lasts. The frame lock follows at once, the other two when a
//     level loads, exactly as when the player changes them in Settings. The
//     guest's config.ini is never written.
//   * A guest goes to no level of the host's before the host's choices came
//     (iCoopExtrasHeard gates following and Join level), so the level loads
//     with them. One that is already in the host's level, loaded another way
//     in a level where it matters (iExtrasSceneDiffers), loads it again once
//     a visit, with what the host's level loaded with.
//   * When the session ends the player's own settings are back
//     (iExtrasSessionClear): the frame lock at once, the rest at the next
//     level, as the Settings tab's "next level" tag says.
//
// EV_EXTRAS also carries the host's iCheatsShared record (protocol 11): its
// cheats, Extras items and points multiplier, and since protocol 12 in the
// record's port word the Developer tab's Always Portal and character switch
// (iDevExtras.h) and Enhancements > Gameplay changes (iGameplayShared.h), and since
// protocol 13 in its challenges word Enhancements > Challenges (iChallengeConfig.h), and
// in version 3 the 0.9.9 port cheats and version 4 the SpongeBall swap (iCheats.h). Beside the record,
// in the event's `bits`, Enhancements > Player options' word (iGameplayShared.h,
// protocol 14). The guest follows them for the session and has its own back when it ends.

#include "iCoop.h"
#include "iCoopInternal.h"
#include "iCoopWorldInternal.h"

#include "iExtras.h"
#include "iCheats.h"
#include "iGameplayShared.h"

#include "zGlobals.h"
#include "zScene.h"

#include <stdio.h>
#include <string.h>

using namespace iNet;

namespace
{
    const U64 kNsPerMs = 1000000ull;
    const U64 kSendEvery = 250 * kNsPerMs; // EV_EXTRAS at most this often
    const U64 kReloadWait = 30000 * kNsPerMs; // a reload that cannot start (a cutscene) is given up

    struct Sent
    {
        iExtrasFeature feature;
        U8 bit;
    };
    const Sent kSent[3] = {
        { iEXTRAS_FRAME_LOCK, XB_FRAME_LOCK },
        { iEXTRAS_SPOTLIGHTS, XB_SPOTLIGHTS },
        { iEXTRAS_CROWDS, XB_CROWDS },
    };

    // Host: what the guest was last told this session.
    bool sSent;
    U8 sSentNow, sSentAtLoad;
    U32 sSentScene;
    U64 sSentAt;
    U8 sSentCheats[ICHEATS_SHARED_BYTES];
    U32 sSentOpts;
    static_assert(kPlayerOptsBits == IGAMEPLAY_OPTS_BITS && kPlayerOptsDash == IGAMEPLAY_OPTS_DASH &&
                      kPlayerOptsUpgradesOff == IGAMEPLAY_OPTS_UPGRADES_OFF &&
                      kPlayerOptsFoggerShift == IGAMEPLAY_OPTS_FOGGER_SHIFT &&
                      kPlayerOptsFoggerMask == IGAMEPLAY_OPTS_FOGGER_MASK &&
                      kPlayerOptsFoggerMin == IGAMEPLAY_OPTS_FOGGER_MIN &&
                      kPlayerOptsFoggerMax == IGAMEPLAY_OPTS_FOGGER_MAX,
                  "co-op player options word");
    static_assert(sizeof(GameEvent::cheats) == ICHEATS_SHARED_BYTES, "co-op cheat record size");
    // The parser's check of the record (iNetProto.h) and the record's own bits (iCheats.h).
    static_assert(kCheatsVersion == ICHEATS_SHARED_VERSION, "co-op cheat record version");
    static_assert(kCheatsPortBits == ICHEATS_SHARED_PORT_BITS, "co-op cheat record's port bits");
    static_assert(kCheatsChallengeBits == ICHEATS_SHARED_CH_BITS &&
                      kCheatsRingsMask == ICHEATS_SHARED_CH_NEXT_RINGS_MASK &&
                      kCheatsRingsMax == ICHEATS_SHARED_CH_NEXT_RINGS_MAX,
                  "co-op cheat record's challenges word");
    static_assert(kCheatsSpringShift == ICHEATS_SHARED_GP_SPRINGBOARD_SHIFT &&
                      kCheatsSpringMask == ICHEATS_SHARED_GP_SPRINGBOARD_MASK &&
                      kCheatsSpringMax == ICHEATS_SHARED_GP_SPRINGBOARD_MAX,
                  "co-op cheat record's springboard percent");
    static_assert(kCheatsSwitchBits == ICHEATS_SHARED_SW_BITS &&
                      kCheatsValueBits == ICHEATS_SHARED_VAL_BITS &&
                      kCheatsChoiceMax == ICHEATS_SHARED_VAL_CHOICE_MAX &&
                      kCheatsSpeedMax == ICHEATS_SHARED_VAL_SPEED_MAX &&
                      kCheatsNitroShift == ICHEATS_SHARED_VAL_NITRO_SHIFT &&
                      kCheatsNitroMask == ICHEATS_SHARED_VAL_NITRO_MASK &&
                      kCheatsNitroMax == ICHEATS_SHARED_VAL_NITRO_MAX &&
                      ICHEATS_SHARED_VAL_NO_HANS_SHIFT == 0 && ICHEATS_SHARED_VAL_SPEED_SHIFT == 2 &&
                      ICHEATS_SHARED_VAL_SPIN_SHIFT == 4,
                  "co-op cheat record's 0.9.9 port cheats");

    // Guest: the host's newest, and whether this game runs with it.
    ExtrasInbox sIn;
    bool sSet;
    // Guest: the level being loaded again to match the host's, and the one
    // that was (once a visit).
    bool sReload, sReloadIssued;
    U32 sReloadScene, sReloadSerial;
    U64 sReloadAt;
    U32 sVisit;
    bool sVisitReloaded;

    bool Guest()
    {
        return iCoopLocalSlot() == 1;
    }

    U32 Scene()
    {
        return globals.sceneCur != NULL && scene_valid(globals.sceneCur->sceneID) ? globals.sceneCur->sceneID : 0;
    }

    const char* LookName(bool xbox)
    {
        return xbox ? "xbox" : "gamecube";
    }

    // The guest's settings for the session: the host's now; while its level
    // loads again to match, the ones the host's level loaded with.
    void Apply()
    {
        for (S32 i = 0; i < 3; i++)
        {
            U8 bits = sReload && kSent[i].feature != iEXTRAS_FRAME_LOCK ? sIn.at_load : sIn.now;
            iExtrasSessionSet(kSent[i].feature, (bits & kSent[i].bit) ? iEXTRAS_XBOX : iEXTRAS_GAMECUBE);
        }
        sSet = true;
        iExtrasApply();
    }

    void GiveBack(const char* why)
    {
        if (!sSet)
        {
            return;
        }
        iCheatsGameReleaseHost();
        sSet = false;
        iExtrasSessionClear();
        iExtrasApply();
        printf("tssm: coop: extras: %s; this game's own settings are back (frame lock %s now, spotlights %s and "
               "crowds %s from the next level)\n",
               why, LookName(iExtrasSetting(iEXTRAS_FRAME_LOCK) == iEXTRAS_XBOX),
               LookName(iExtrasSetting(iEXTRAS_SPOTLIGHTS) == iEXTRAS_XBOX),
               LookName(iExtrasSetting(iEXTRAS_CROWDS) == iEXTRAS_XBOX));
        const U32 own = iGameplayOpts();
        printf("tssm: coop: player options: this game's own are back: upgrades off 0x%02X, dash %s, Fogger "
               "size %d%%\n",
               (unsigned)(own & IGAMEPLAY_OPTS_UPGRADES_OFF), (own & IGAMEPLAY_OPTS_DASH) ? "on" : "off",
               (int)iGameplayOwnFoggerPercent());
        fflush(stdout);
    }

    void HostFrame(U64 now)
    {
        if (sSent && now - sSentAt < kSendEvery)
        {
            return;
        }
        sSentAt = now;
        U32 scene = Scene();
        U8 cur = 0, atLoad = 0;
        for (S32 i = 0; i < 3; i++)
        {
            iExtrasFeature f = kSent[i].feature;
            bool xbox = iExtrasOwnSetting(f) == iEXTRAS_XBOX;
            if (xbox)
            {
                cur |= kSent[i].bit;
            }
            // The frame lock is never a level's; before a level, the settings
            // a level would load with.
            if (f != iEXTRAS_FRAME_LOCK && scene != 0)
            {
                xbox = iExtrasAtLevelLoad(f) == iEXTRAS_XBOX;
            }
            if (xbox)
            {
                atLoad |= kSent[i].bit;
            }
        }
        iCheatsShared shared;
        iCheatsSharedGet(&shared);
        U8 cheats[ICHEATS_SHARED_BYTES];
        iCheatsSharedPack(&shared, cheats);
        const U32 opts = iGameplayOpts();
        if (sSent && sSentNow == cur && sSentAtLoad == atLoad && sSentScene == scene &&
            memcmp(sSentCheats, cheats, sizeof(cheats)) == 0 && sSentOpts == opts)
        {
            return;
        }
        GameEvent e;
        memset(&e, 0, sizeof(e));
        e.type = EV_EXTRAS;
        e.scene = scene;
        e.kind = cur;
        e.level = atLoad;
        memcpy(e.cheats, cheats, sizeof(cheats));
        e.bits = opts;
        if (!iCoopPushEvent(e))
        {
            sSent = false;
            return; // next frame
        }
        sSent = true;
        memcpy(sSentCheats, cheats, sizeof(cheats));
        sSentOpts = opts;
        sSentNow = cur;
        sSentAtLoad = atLoad;
        sSentScene = scene;
        printf("tssm: coop: extras sent: frame lock %s, spotlights %s, crowds %s (this level loaded with spotlights "
               "%s, crowds %s)\n",
               LookName(cur & XB_FRAME_LOCK), LookName(cur & XB_SPOTLIGHTS), LookName(cur & XB_CROWDS),
               LookName(atLoad & XB_SPOTLIGHTS), LookName(atLoad & XB_CROWDS));
        fflush(stdout);
    }

    // Guest: TRUE when this level, the host's too, was loaded with another
    // version than the host's of something that differs in it.
    bool LevelDiffers(U32 scene)
    {
        for (S32 i = 0; i < 3; i++)
        {
            iExtrasFeature f = kSent[i].feature;
            iExtrasLook hosts = (sIn.at_load & kSent[i].bit) ? iEXTRAS_XBOX : iEXTRAS_GAMECUBE;
            if (f != iEXTRAS_FRAME_LOCK && iExtrasSceneDiffers(f, scene) && iExtrasAtLevelLoad(f) != hosts)
            {
                return true;
            }
        }
        return false;
    }

    void GuestFrame(U64 now)
    {
        U32 scene = Scene();
        if (scene != sVisit)
        {
            sVisit = scene;
            sVisitReloaded = false;
        }
        if (!sIn.known || scene == 0)
        {
            return;
        }
        if (sReload)
        {
            bool loaded = iExtrasSceneSerial() != sReloadSerial;
            if (scene != sReloadScene || loaded || now - sReloadAt > kReloadWait)
            {
                if (!loaded && scene == sReloadScene)
                {
                    printf("tssm: coop: extras: the level could not be loaded again for 30 s; it stays as it is\n");
                    fflush(stdout);
                }
                sReload = false;
                Apply();
            }
            else if (!sReloadIssued && iCoopWorldReloadLevel("took the host's Xbox extras"))
            {
                sReloadIssued = true;
                iCoopAddNotice("Loading the level again with the host's Xbox extras...");
            }
            return;
        }
        if (sIn.scene == scene && !sVisitReloaded && LevelDiffers(scene))
        {
            sVisitReloaded = true;
            sReload = true;
            sReloadIssued = false;
            sReloadScene = scene;
            sReloadSerial = iExtrasSceneSerial();
            sReloadAt = now;
            Apply();
            printf("tssm: coop: extras: this level was loaded with other spotlights or crowds than the host's; it "
                   "loads again once to match\n");
            fflush(stdout);
        }
    }
} // namespace

void iCoopExtrasFrame(U64 now)
{
    if (!iCoopRunning())
    {
        iCoopExtrasReset();
        return;
    }
    if (!iCoopConnected())
    {
        sSent = false;
        iCoopExtrasSessionOver();
        return;
    }
    if (Guest())
    {
        GuestFrame(now);
    }
    else
    {
        HostFrame(now);
    }
}

void iCoopExtrasEvent(const GameEvent& e)
{
    if (e.type != EV_EXTRAS || !Guest())
    {
        return;
    }
    bool first = !sIn.known;
    iCheatsShared shared;
    if (!iCheatsSharedUnpack(e.cheats, sizeof(e.cheats), &shared))
    {
        return;
    }
    // The player options first: they are in force from the moment the record is.
    if (iGameplayOpts() != e.bits || !iCheatsFollowing())
    {
        printf("tssm: coop: player options: the host's are in force: upgrades off 0x%02X, dash %s, "
               "Fogger size %u%%\n",
               (unsigned)(e.bits & IGAMEPLAY_OPTS_UPGRADES_OFF), (e.bits & IGAMEPLAY_OPTS_DASH) ? "on" : "off",
               (e.bits & IGAMEPLAY_OPTS_FOGGER_MASK) ? (unsigned)((e.bits & IGAMEPLAY_OPTS_FOGGER_MASK) >>
                                                                  IGAMEPLAY_OPTS_FOGGER_SHIFT) :
                                                       100u);
        fflush(stdout);
    }
    iGameplayOptsSetHost(e.bits);
    iCheatsSharedSet(&shared);
    if (!extras_inbox_take(&sIn, e) && sSet)
    {
        return;
    }
    if (!sIn.known)
    {
        return;
    }
    Apply();
    bool differ = false;
    for (S32 i = 0; i < 3; i++)
    {
        differ = differ || (iExtrasOwnSetting(kSent[i].feature) == iEXTRAS_XBOX) != ((sIn.now & kSent[i].bit) != 0);
    }
    printf("tssm: coop: extras: the host's are in force for this session: frame lock %s, spotlights %s, crowds %s "
           "(%s this game's own settings)\n",
           LookName(sIn.now & XB_FRAME_LOCK), LookName(sIn.now & XB_SPOTLIGHTS), LookName(sIn.now & XB_CROWDS),
           differ ? "not" : "the same as");
    fflush(stdout);
    if (first && differ)
    {
        iCoopAddNotice("using the host's Xbox extras while joined (see Settings)");
    }
}

void iCoopExtrasSessionOver()
{
    // Joining again keeps the host's (8.3): the game runs on as joined. Once
    // that has ended too (it gave up, or was refused), they go.
    if (sSet && !(iCoopRunning() && (iCoopConnected() || iCoopJoiningAgain())))
    {
        extras_inbox_reset(&sIn);
        sReload = false;
        sVisitReloaded = false;
        GiveBack("the session is over");
    }
}

bool iCoopExtrasHeard()
{
    return !Guest() || sIn.known;
}

void iCoopExtrasReset()
{
    sSent = false;
    extras_inbox_reset(&sIn);
    sReload = false;
    sVisitReloaded = false;
    // A guest joining again by itself keeps them until the host's come again.
    if (!iCoopJoiningAgain())
    {
        GiveBack("the session is over");
    }
}
