#ifndef ICHALLENGECONFIG_H
#define ICHALLENGECONFIG_H

#include <types.h>

// The Enhancements tab's challenge options ([rings] and [time] in config.ini),
// each off by default. This part only reads the settings, formats times and
// keeps the records file; the game hooks are in iChallenges.h. No game code
// here, so the settings test links it alone.
//
// In co-op the host decides them for both games, as it does the Gameplay changes
// (iGameplayShared.h): they ride in iCheatsShared's `challenges` word (the
// ICHEATS_SHARED_CH_* bits, iCheats.h). The five readers below give what is in
// force: the host's while a joiner follows one (iCheatsFollowing), else
// config.ini's. A joiner's own settings wait, untouched.

// rings.next_rings: how many rings show at once, the one to pass and those
// after it: 1 (the original) to ICHALLENGE_MAX_NEXT_RINGS. 5 is the most the game
// can draw: zRingControl has five ring model instances (modelInstances[5], one per
// ring shown) and clamps the asset's numNextRingsToShow to 5 itself. The shared
// bubble arrays (zRing::bubblePos[300]) hold one ring's bubbles whatever the count;
// iRingsAfterShow refills them for the ring to pass.
#define ICHALLENGE_MAX_NEXT_RINGS 5
S32 iChallengeNextRings();

// rings.checkpoints: the Patty Wagon and sliding ring challenges restart at the
// last checkpoint passed instead of the start.
bool iChallengeRingCheckpoints();

// rings.no_time_limit: rings never run out or flash red, and a clock shows the
// challenge's time, with a best time per level.
bool iChallengeNoTimeLimit();

// time.show_both: the time challenges show the other challenge's time too.
bool iChallengeShowBoth();

// time.both_tokens: a Time Challenge run under Macho Time's time also earns
// Macho Time's token, given when Macho Time comes up after the ring challenge.
bool iChallengeBothTokens();

// config.ini's own, whatever a co-op host has: for the settings rows.
S32 iChallengeOwnNextRings();

// A host: the ICHEATS_SHARED_CH_* bits of what is in force, for
// iCheatsShared::challenges.
U32 iChallengeSharedBits();

// A co-op joiner: the host decides the challenges. The game then neither writes the
// records file beside its own save slot nor hands out a held Macho Time token: the
// host's game keeps the progress.
bool iChallengeHostDecides();

// A time as the race timer shows it: "M:SS" or "SS" under a minute, or with
// video.race_timer_60ths on "M:SS:FF".
void iChallengeFormatTime(F32 seconds, char* out, S32 size);

// --- the records file beside a save slot -------------------------------------------

// One level's records. A ring best of 0 is none yet.
struct iChallengeRecord
{
    char scene[5];
    F32 ringBest;
    bool machoHeld;
};

#define ICHALLENGE_MAX_RECORDS 32

struct iChallengeRecords
{
    S32 count;
    iChallengeRecord rec[ICHALLENGE_MAX_RECORDS];
};

// The level's record, made empty when there is none yet; NULL when full.
iChallengeRecord* iChallengeRecordFor(iChallengeRecords& r, const char* scene, bool make);

// Text file: a [SCENE] header per level, then ring_best and macho_held lines.
// A missing or damaged file reads as no records.
void iChallengeRecordsRead(const char* path, iChallengeRecords& r);
bool iChallengeRecordsWrite(const char* path, const iChallengeRecords& r);

#endif
