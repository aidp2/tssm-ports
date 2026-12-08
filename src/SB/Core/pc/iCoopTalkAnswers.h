#ifndef ICOOPTALKANSWERS_H
#define ICOOPTALKANSWERS_H

// PC-only: online co-op. The guest's copy of the host's answers to its talk's
// steps (iCoopFlow.cpp, docs/MULTIPLAYER.md 21.3): a ring of the last 64 steps
// by step number, read as the guest's copy catches up. A step the host folded
// into a later one (PushTalk) had no answer, so the steps jumped over are
// cleared. Header-only so tssm_nettest checks it without the game.

#include <stdint.h>
#include <string.h>

enum
{
    kTalkAnswerRing = 64
};

// Clears the answers of the steps after `from` up to `to`. A span of the whole
// ring or more clears all of it: every slot then held an older step's answer.
inline void TalkAnswersClear(uint8_t* ring, uint32_t from, uint32_t to)
{
    if (to <= from)
    {
        return;
    }
    if (to - from >= kTalkAnswerRing)
    {
        memset(ring, 0, kTalkAnswerRing);
        return;
    }
    for (uint32_t s = from + 1; s <= to; s++)
    {
        ring[s % kTalkAnswerRing] = 0;
    }
}

// TALK_STEP: the host's steps move on to `step`, with its answer.
inline void TalkAnswersStep(uint8_t* ring, uint32_t* steps, uint32_t step, uint8_t answer)
{
    if (step <= *steps)
    {
        return;
    }
    TalkAnswersClear(ring, *steps, step - 1);
    *steps = step;
    ring[step % kTalkAnswerRing] = answer;
}

// TALK_STOP: the host's talk stopped after `last` steps.
inline void TalkAnswersStop(uint8_t* ring, uint32_t* steps, uint32_t last)
{
    if (last <= *steps)
    {
        return;
    }
    TalkAnswersClear(ring, *steps, last);
    *steps = last;
}

inline uint8_t TalkAnswerOf(const uint8_t* ring, uint32_t step)
{
    return ring[step % kTalkAnswerRing];
}

#endif
