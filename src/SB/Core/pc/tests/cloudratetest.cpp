// tssm_cloudratetest: the enemies' clouds at any frame rate (GitHub issue 2,
// iOriginalRate.h): no game, no data, no window.
//
//     tssm_cloudratetest
//
// One particle of a Fogger's breath (keeps 90% of its speed each frame) and of
// a Slammer's dust (99%) is flown through the game's own update
// (cloudratetest_game.cpp) at caps of 30, 60, 120 and 240, the frames steady as
// iSteadyFrame.h gives them. Checks:
//   - at the original's own rate (60, or 30 under the GameCube's hold, and a
//     59.94 Hz screen) every update gives the speed the console's arithmetic
//     gives, bit for bit;
//   - at every cap the particle goes as far as at 60, within 2%, rises as far
//     on its lift, within 5%, and has the same speed left after a second,
//     within 1% (before, 120 stopped it in half the distance and 30 sent it
//     twice as far);
//   - the particle blocks hold as many breath and puff particles as the
//     console's, 20 a block and 640 in all, on 32 and 64 bits alike;
//   - the Fogger's breath (iOriginalSteps) comes 60 times a second at every
//     cap, never twice or not at all in a frame at 60 or under the hold, starts
//     on the attack's first frame, and a stall does not let out a burst; a
//     frame's own time (the guest's copy) gives what the enemies' clamped time
//     (the host's) gives.
// Exit code 0 when every check passes.

#include "iOriginalRate.h"
#include "tests/cloudratetest.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int sChecks;
static int sFailures;

static void Check(bool ok, const char* fmt, double a = 0.0, double b = 0.0)
{
    sChecks++;
    if (!ok)
    {
        sFailures++;
        printf("FAIL: ");
        printf(fmt, a, b);
        printf("\n");
    }
}

// A frame as the steady frame time gives it at `fps`: the period, a
// ten-thousandth long (iSteadyFrame.h).
static F32 Steady(double fps)
{
    return (F32)(1.0001 / fps);
}

// One NTSC retrace.
static const double kRetrace = 1001.0 / 60000.0;

typedef CloudRun (*Fly)(F32, F32, S32, F32, F32, F32);

static void Identical(const char* what, Fly fly, int pct, F32 dt, S32 held)
{
    CloudRun run = fly((F32)pct, dt, held, 0.9f, 7.5f, 0.0f);
    // The console's arithmetic: FogSysUpdate and PuffSysUpdate as they were.
    const F32 keep = 0.01f * (U8)pct;
    F32 vel = 7.5f;
    int same = 0, frames = run.frames < CLOUDRUN_FRAMES ? run.frames : CLOUDRUN_FRAMES;
    for (int i = 0; i < frames; i++)
    {
        vel *= keep;
        same += memcmp(&vel, &run.vel[i], sizeof(F32)) == 0;
    }
    char text[160];
    snprintf(text, sizeof(text), "%s keeping %d%%%% at dt %.6f (hold %d): %%.0f of %%.0f updates bit for bit",
             what, pct, dt, (int)held);
    Check(same == frames && frames > 20, text, same, frames);
}

static void Reach(const char* what, Fly fly, int pct, F32 seconds, F32 lift)
{
    const CloudRun at60 = fly((F32)pct, Steady(60), 0, seconds, 7.5f, 0.0f);
    const CloudRun one60 = fly((F32)pct, Steady(60), 0, 1.0f, 7.5f, 0.0f);
    const CloudRun up60 = fly((F32)pct, Steady(60), 0, seconds, 0.0f, lift);
    const int caps[] = { 30, 60, 120, 240 };
    for (int i = 0; i < 4; i++)
    {
        const CloudRun run = fly((F32)pct, Steady(caps[i]), 0, seconds, 7.5f, 0.0f);
        const CloudRun one = fly((F32)pct, Steady(caps[i]), 0, 1.0f, 7.5f, 0.0f);
        const CloudRun up = fly((F32)pct, Steady(caps[i]), 0, seconds, 0.0f, lift);
        printf("%s keeping %d%% at %d: reach in %.2f s %.3f, speed left after 1 s %.4f, lift %.3f\n", what,
               pct, caps[i], seconds, run.reach, one.speed, up.rise);
        char text[160];
        snprintf(text, sizeof(text), "%s keeping %d%%%% at %d: reach %%.3f, at 60 %%.3f", what, pct, caps[i]);
        Check(fabs(run.reach / at60.reach - 1.0) < 0.02, text, run.reach, at60.reach);
        snprintf(text, sizeof(text), "%s keeping %d%%%% at %d: lifted %%.3f, at 60 %%.3f", what, pct, caps[i]);
        Check(fabs(up.rise / up60.rise - 1.0) < 0.05, text, up.rise, up60.rise);
        snprintf(text, sizeof(text), "%s keeping %d%%%% at %d: speed after 1 s %%.4f, at 60 %%.4f", what, pct,
                 caps[i]);
        Check(fabs(one.speed / one60.speed - 1.0) < 0.01, text, one.speed, one60.speed);
    }
}

// The breaths in `seconds` at `fps` steady frames against the original's frame
// `frame`, with the most and fewest in a frame after the first.
static void Breaths(double fps, F32 frame, double seconds, int* total, int* most, int* fewest, int* first,
                    double jitter = 0.0)
{
    F32 due = 1.0f; // zNMEGoalFogAttack::Enter
    *total = 0;
    *most = 0;
    *fewest = 1 << 30;
    unsigned seed = 1;
    const int frames = (int)(seconds * fps + 0.5);
    for (int k = 0; k < frames; k++)
    {
        seed = seed * 1664525u + 1013904223u;
        const double wobble = jitter * ((double)(seed >> 8) / 16777216.0 * 2.0 - 1.0);
        const int n = iOriginalSteps(&due, (F32)(1.0001 / fps * (1.0 + wobble)), frame);
        if (k == 0)
        {
            *first = n;
        }
        else
        {
            *most = n > *most ? n : *most;
            *fewest = n < *fewest ? n : *fewest;
        }
        *total += n;
    }
}

int main()
{
    // The original's own rate: bit for bit.
    Identical("breath", CloudTestFog, 90, Steady(60), 0);
    Identical("breath", CloudTestFog, 87, Steady(60), 0);
    Identical("dust", CloudTestPuff, 99, Steady(60), 0);
    Identical("breath", CloudTestFog, 90, (F32)(1.0 / 59.94), 0);
    Identical("breath", CloudTestFog, 90, (F32)(2 * kRetrace * 1.0001), 2);
    Identical("dust", CloudTestPuff, 99, (F32)(2 * kRetrace * 1.0001), 2);
    Identical("breath", CloudTestFog, 90, (F32)(1.0 / 60.0), 0);

    // The same reach and the same speed left at every cap.
    Reach("breath", CloudTestFog, 90, 1.23f, 3.5f);
    Reach("breath", CloudTestFog, 87, 2.25f, 6.5f);
    Reach("dust", CloudTestPuff, 99, 1.0f, 1.0f);

    // The breaths: 60 a second (30 under the hold), steady at the original's
    // rate.
    const F32 frame = iOriginalFrame(0);
    const F32 held = iOriginalFrame(2);
    Check(frame == 1.0f / 60.0f && held == 2.0f / 60.0f && iOriginalFrame(1) == frame,
          "iOriginalFrame: 1/60 s, 2/60 s held");
    const int caps[] = { 30, 60, 120, 240 };
    for (int i = 0; i < 4; i++)
    {
        int total, most, fewest, first;
        Breaths(caps[i], frame, 10.0, &total, &most, &fewest, &first);
        printf("breaths at %d: %d in 10 s, %d to %d a frame, %d on the first\n", caps[i], total, fewest, most,
               first);
        char text[120];
        snprintf(text, sizeof(text), "breaths at %d: %%.0f in 10 s, %%.0f expected", caps[i]);
        Check(total >= 599 && total <= 601, text, total, 600);
        snprintf(text, sizeof(text), "breaths at %d: %%.0f on the attack's first frame", caps[i]);
        Check(first == 1, text, first);
        snprintf(text, sizeof(text), "breaths at %d: %%.0f to %%.0f a frame", caps[i]);
        const int want = caps[i] == 30 ? 2 : 1;
        Check(most == want && fewest == (caps[i] > 60 ? 0 : want), text, fewest, most);
    }
    {
        // An hour at 60 with frames a few percent off: once every frame.
        int total, most, fewest, first;
        Breaths(60, frame, 3600.0, &total, &most, &fewest, &first, 0.03);
        Check(most == 1 && fewest == 1 && first == 1, "an hour at 60: %.0f to %.0f breaths a frame", fewest,
              most);
        // Two hours at 120: never two in one frame.
        Breaths(120, frame, 7200.0, &total, &most, &fewest, &first);
        // (The steady frame time runs the game a ten-thousandth fast.)
        Check(most == 1 && fabs(total - 7200.0 * 60.0 * 1.0001) <= 1.0,
              "two hours at 120: %.0f breaths, at most %.0f a frame", total, most);
        // The GameCube's hold, 29.97 a second against its own frame.
        Breaths(60000.0 / 2002.0, held, 600.0, &total, &most, &fewest, &first);
        Check(most == 1 && fewest == 1, "held: %.0f to %.0f breaths a frame", fewest, most);
    }
    {
        // A frame of no time moves nothing and leaves the speed as it was.
        Check(iOriginalStep(0.9f, 0.0f, frame) == 1.0f && iOriginalKeep(0.9f, 0.0f, frame) == 1.0f,
              "a frame of no time: step %.3f, kept %.3f", iOriginalStep(0.9f, 0.0f, frame),
              iOriginalKeep(0.9f, 0.0f, frame));
    }
    {
        // A stall of a tenth of a second (zGameLoop's most): four at most.
        F32 due = 1.0f;
        iOriginalSteps(&due, (F32)(1.0 / 120.0), frame);
        const int stall = iOriginalSteps(&due, 0.1f, frame);
        const int after = iOriginalSteps(&due, 0.1f, frame);
        Check(stall <= 1 && after <= 4, "a stall: %.0f then %.0f breaths", stall, after);
    }
    {
        // At 120 with hitches up to a tenth of a second: the guest's copy, paced
        // by the frame's own time, breathes as the host does on the enemies'
        // clamped time (zMODEnemy::Timestep), never more than twice a frame.
        F32 guest = 1.0f;
        F32 host = 1.0f;
        int differ = 0;
        int most = 0;
        unsigned seed = 7;
        for (int k = 0; k < 120 * 600; k++)
        {
            seed = seed * 1664525u + 1013904223u;
            F32 dt = Steady(120);
            if ((seed >> 24) < 3)
            {
                dt = (F32)(0.02 + 0.08 * (double)((seed >> 8) & 0xffff) / 65535.0);
            }
            const F32 clamped = (dt <= (1.0f / 28.0f)) ? dt : (1.0f / 30.0f);
            const int g = iOriginalSteps(&guest, dt, frame);
            const int h = iOriginalSteps(&host, clamped, frame);
            differ += g != h;
            most = g > most ? g : most;
        }
        Check(differ == 0 && most <= 2, "hitches at 120: guest and host differ in %.0f frames, at most %.0f a frame",
              differ, most);
    }

    for (int which = 0; which < 2; which++)
    {
        const CloudPool pool = CloudTestPool(which);
        printf("%s particles (%d bytes): %d to a block, %d in all\n", which == 0 ? "breath" : "puff",
               (int)pool.stride, (int)pool.first, (int)pool.total);
        Check(pool.first == 20 && pool.total == 640, which == 0 ? "breath particles: %.0f to a block, %.0f in all"
                                                                : "puff particles: %.0f to a block, %.0f in all",
              pool.first, pool.total);
    }

    printf("%d checks, %d failed\n", sChecks, sFailures);
    return sFailures == 0 ? 0 : 1;
}
