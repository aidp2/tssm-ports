#ifndef IRETURNFRAME_H
#define IRETURNFRAME_H

#include <types.h>

#include <stdio.h>

// PC-only: the game's frame time after a stop that was the port's own
// (iWindowGameFrameTime). Header only, as iSteadyFrame.h is.
//
// Coming back from the HOME menu, a sleep or the background, the frame that was
// under way also measures the system's work of coming back, and the one after it
// the audio devices' restart (iAudioSDLPoll; 200 ms on a New 3DS). zGameLoop
// caps those at 0.1 s, still three frames in one: a hand that brings the player
// back moved past the spot it stops at (zEntPlayerOOBState.cpp) and the game
// stayed on a dark screen for good. The console never had such a frame: it
// cannot be left while it plays, and after a disc error, its one stop from
// outside, zGameLoop gives the frame 1/30 s.
//
// The frames right after run late too: in an emulator, HOME gave the game frames
// of 67, 254, 55 and 67 ms, then ordinary ones, and at 30 frames a second a 67 ms
// one is enough to miss that spot.
//
// So the frame with such a stop in it and the few after it get one ordinary
// frame's time each at most. A late frame of the game's own (a load, a slow
// scene) keeps its time.
const S32 kReturnFrames = 8;

inline S32& iReturnFramesLeft()
{
    static S32 sLeft;
    return sLeft;
}

// The frame under way has a stop in it that was not the game's. Game thread.
inline void iReturnFrameMark()
{
    iReturnFramesLeft() = kReturnFrames;
}

// The time to give the game for a frame measured at `measured` seconds, with
// the pacer at `pacedRate` frames a second (0: no cap). 1/30 s or less: no cap
// under 30 asks for a longer step.
inline F32 iReturnFrameTime(F32 measured, S32 pacedRate)
{
    if (iReturnFramesLeft() == 0)
    {
        return measured;
    }
    iReturnFramesLeft()--;

    const F32 ordinary = 1.0f / (F32)(pacedRate > 30 ? pacedRate : 30);
    if (measured <= ordinary)
    {
        return measured;
    }
    if (measured > ordinary * 1.5f)
    {
        printf("tssm: frame time after coming back: %.1f ms measured, %.1f ms given\n",
               measured * 1000.0f, ordinary * 1000.0f);
    }
    return ordinary;
}

#endif
