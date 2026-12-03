#ifndef ICHALLENGES_H
#define ICHALLENGES_H

#include <types.h>

#include "xMath3.h"

// PC-only: the challenge options of Enhancements > Challenges (iChallengeConfig.h has
// the settings). The game files call these under PLATFORM_PC; with every option off each
// one returns at once and the game runs as the original.
//
//   rings.next_rings     zRingControl::Reset/ShowNextRings: up to 5 rings shown. The
//                        rings share one bubble array (zRing::bubblePos), so the active
//                        ring's bubbles are worked out again once later rings are shown.
//   rings.no_time_limit  zRing::Update: the active ring never runs out or turns red; the
//                        Sonic Wave's missile is kept alive. A clock shows the time, and
//                        the best per level is kept in the records file.
//   rings.checkpoints    the Mindy ring challenges restart at the last checkpoint: in the
//                        sliding levels the checkpoints the other challenges use (the
//                        CHECKPOINT_TRIG_GRP triggers, which the ring challenge's own
//                        script switches off), in the Patty Wagon levels the lap
//                        triggers (LAPCOUNTER_TRIG_01..06), the only course points the
//                        time races have. The ring, the lap count and the clock are put
//                        back to what they were there; the first ring after a restart gets
//                        2 s (Patty Wagon) or 4 s (sliding) more, measured for starting
//                        from a standstill.
//   time.show_both       the time challenges show the other challenge's time below
//                        their own two boxes.
//   time.both_tokens     a Time Challenge finished under Macho Time's time marks Macho
//                        Time won; its token is given when its talk would start (after
//                        the ring challenge, as the chain of tasks has it).
//
// The records file (best ring times, Macho Time won) is SpongeBobMovieNN.challenges
// beside the save slot in use (iSaveStore.h); the save itself is not touched.

class zRingControl;
struct zRaceTimer;
struct ztaskbox;
struct xBase;

// zRingControl
U32 iRingsShowCount(U32 assetCount);
void iRingsAfterShow(const zRingControl& rc);
S32 iRingsStartRing(const zRingControl& rc);
void iRingsEvent(zRingControl& rc, U32 event);
void iRingsRunUpdate(zRingControl& rc, F32 dt);
void iRingsLoad();

// zRing::Update: true while the rings have no time limit.
bool iRingsNoTimeLimit();

// zDispatcher's Set Check Point to pos, facing yaw: true to skip the store (the ring
// challenge's restart putting the checkpoint back at the start).
bool iRingsSkipStoreCheckPoint(const xBase* from, const xVec3& pos, F32 yaw);

// zRaceTimer's Stop, before the timer stops.
void iTimeRaceTimerStop(const zRaceTimer& timer);

// ztaskbox::start_talk, on the box that is about to talk.
void iTimeTaskTalk(ztaskbox& box);

// The clock, the other time and the messages; with the 2D text (zScene.cpp).
void iChallengesRender();

// TSSM_TEST_CHALLENGE / TSSM_TEST_CHALLENGELOG (iTestEvents.h), once a frame.
void iChallengesTestFrame(S32 frame);

#endif
