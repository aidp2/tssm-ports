#ifndef IORIGINALRATE_H
#define IORIGINALRATE_H

#include <types.h>

#include <math.h>

// PC-only: game code that acts once a frame, at any frame rate (GitHub issue 2,
// the enemies' clouds). Header only, with no game headers, so
// tests/cloudratetest.cpp can check it alone.
//
// A few of the game's effects act once a frame rather than by the frame's
// time: a Fogger's breath spews its particles every frame of the attack, and a
// cloud's particles keep a fixed share of their speed every frame. The console
// ran them at its own rate: 60 frames a second, or 30 in the levels the
// GameCube holds there (frame_lock = gamecube). At 120 the cloud stopped in
// half the distance and came twice as thick; at 30 in a 60 level it went twice
// as far. The particles hurt where they are, so the part that hurts moved too.
//
// These run them against the original's frame instead. A frame within an
// eighth of the original's period is one of its own frames and runs exactly as
// before, so a cap of 60 (and the GameCube's hold in its levels) gives the
// console's arithmetic bit for bit; the steady frame time (iSteadyFrame.h)
// keeps such frames well inside that. A shorter or longer frame takes its share
// of the original's frame. A late frame takes its whole time, where the
// console's late frame acted once: the time-correct result, not the console's.
//
// The enemy clouds setting (iCloudPace, below) picks the frame, or none: its
// Original runs the clouds once a frame as the original code and 0.9.9 do.

// The original's frame, in seconds: `retraces` frames of 1/60 s, 1 when 0
// (iExtrasHeldRetraces: nothing held). A build with PAL timing must use its
// retrace rate here, or every 50 Hz frame counts as off the original's rate. A
// build without the GameCube's hold (the 3DS) has 1/60 s in the held levels,
// unless the setting asks for the GameCube's sizes (iCloudFrame).
//
// Not covered by the co-op version (tools/coop_id.cmake): the host alone
// decides the hits, and the guest's breath (zNMEFogger_PcBreathShown) is only
// drawn.
inline F32 iOriginalFrame(S32 retraces)
{
    return (retraces > 1 ? (F32)retraces : 1.0f) / 60.0f;
}

// The enemy clouds setting ([gameplay] enemy_clouds, iEnemyTweaks.h): which
// frame the clouds above are measured against.
enum iCloudPace
{
    // Once a frame, whatever its time, as 0.9.9 and the original code: above 60
    // the clouds shrink, at 30 in a 60 level they go almost twice as far.
    iCLOUD_ORIGINAL = 0,

    // The original's frame for the level as the port runs it: 1/60 s, or 2/60
    // while the GameCube's hold (frame_lock = gamecube) holds it.
    iCLOUD_SAME_SIZE = 1,

    // The GameCube's own frame for the level, whether or not the port holds it:
    // 2/60 s in its six 30 fps levels (zSceneInit's globals.minVSyncCnt), so
    // their clouds have the GameCube's bigger size at any cap.
    iCLOUD_GAMECUBE = 2
};

// The frame the clouds follow for `pace`, with `held` retraces held now
// (iExtrasHeldRetraces) and `level` the level's own count (globals.minVSyncCnt):
// 0 for iCLOUD_ORIGINAL, which every function below takes as "once a frame".
// The two others agree wherever the hold is on, and in every 60 fps level.
inline F32 iCloudFrame(S32 pace, S32 held, S32 level)
{
    if (pace == iCLOUD_ORIGINAL)
    {
        return 0.0f;
    }
    return iOriginalFrame(pace == iCLOUD_GAMECUBE && level > held ? level : held);
}

// Whether a frame of `dt` seconds is one of the original's own frames.
// A frame of 0 (iCLOUD_ORIGINAL) takes every frame as one.
inline bool iOriginalOnTime(F32 dt, F32 frame)
{
    if (frame <= 0.0f)
    {
        return true;
    }
    const F32 off = dt - frame;
    return off < frame / 8.0f && off > -frame / 8.0f;
}

// What a particle keeps of its speed over `dt` seconds when it kept `keep` each
// original frame.
inline F32 iOriginalKeep(F32 keep, F32 dt, F32 frame)
{
    if (iOriginalOnTime(dt, frame))
    {
        return keep;
    }
    return (F32)pow((F64)keep, (F64)(dt / frame));
}

// What to scale a moving particle's step by over `dt` seconds when its speed
// keeps `keep` each original frame (iOriginalKeep), so that it covers the
// distance the original's frames give it: the original moves it by a whole
// frame's speed before the speed drops, which finer frames do not. With it a
// coasting particle stops where the original's does, and one pushed along
// (a cloud's lift) drifts as fast, at any frame rate. 1 on time, and for a
// frame of no time, which moves nothing.
inline F32 iOriginalStep(F32 keep, F32 dt, F32 frame)
{
    if (iOriginalOnTime(dt, frame))
    {
        return 1.0f;
    }
    const F64 r = (F64)(dt / frame);
    if (r < 1e-6 || (keep > 0.999999f && keep < 1.000001f))
    {
        return 1.0f;
    }
    return (F32)((1.0 - pow((F64)keep, r)) / (r * (1.0 - (F64)keep)));
}

// How many times an action the original ran once a frame runs this frame.
// `*due` is what is owed, in original frames: 1 when the action starts, so its
// first frame runs it at once. An on-time frame runs it once and owes the next
// frame one, so a cap of 60 never runs it twice or skips it. A frame counts
// for at most 1/30 s, as the enemies' update clamps it (zMODEnemy::Timestep),
// so the guest's copy, which gets the frame's own time, owes what the host's
// does; at most four frames are owed.
inline S32 iOriginalSteps(F32* due, F32 dt, F32 frame)
{
    dt = (dt <= (1.0f / 28.0f)) ? dt : (1.0f / 30.0f);
    if (iOriginalOnTime(dt, frame))
    {
        *due = 1.0f;
        return 1;
    }
    S32 n = (S32)(*due + 1.0f / 64.0f);
    if (n < 0)
    {
        n = 0;
    }
    *due += dt / frame - (F32)n;
    if (*due > 4.0f)
    {
        *due = 4.0f;
    }
    return n;
}

#endif
