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
//   - the enemy clouds setting (iCloudPace), each choice at 30, 60, 120 and 240,
//     in a 60 fps level and in one of the GameCube's 30 fps levels with the
//     hold on and off: Original gives 0.9.9's numbers (the console's arithmetic
//     once a frame, a breath every frame); Same size gives the above, and 60's
//     clouds in a 30 fps level unheld; GameCube sizes gives Same size's except
//     in a 30 fps level unheld, where it gives the GameCube's held clouds (bit
//     for bit at 30) and 30 breaths a second; at an on-time 60 in a 60 fps
//     level the three are bit for bit alike.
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

typedef CloudRun (*Fly)(F32, F32, S32, F32, F32, F32, S32, S32);

static const char* const kPaceNames[3] = { "Original", "Same size", "GameCube sizes" };

// Bit for bit what the console's arithmetic gives, update by update: the speed
// kept by the whole share each update, whatever the update's time.
static void Identical(const char* what, Fly fly, int pct, F32 dt, S32 held, S32 pace = iCLOUD_SAME_SIZE,
                      S32 level = 0)
{
    CloudRun run = fly((F32)pct, dt, held, 0.9f, 7.5f, 0.0f, pace, level);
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
    snprintf(text, sizeof(text), "%s keeping %d%%%% at dt %.6f (hold %d, level %d, %s): %%.0f of %%.0f updates "
             "bit for bit", what, pct, dt, (int)held, (int)level, kPaceNames[pace]);
    Check(same == frames && frames > 20, text, same, frames);
}

static void Reach(const char* what, Fly fly, int pct, F32 seconds, F32 lift)
{
    const S32 same = iCLOUD_SAME_SIZE;
    const CloudRun at60 = fly((F32)pct, Steady(60), 0, seconds, 7.5f, 0.0f, same, 0);
    const CloudRun one60 = fly((F32)pct, Steady(60), 0, 1.0f, 7.5f, 0.0f, same, 0);
    const CloudRun up60 = fly((F32)pct, Steady(60), 0, seconds, 0.0f, lift, same, 0);
    const int caps[] = { 30, 60, 120, 240 };
    for (int i = 0; i < 4; i++)
    {
        const CloudRun run = fly((F32)pct, Steady(caps[i]), 0, seconds, 7.5f, 0.0f, same, 0);
        const CloudRun one = fly((F32)pct, Steady(caps[i]), 0, 1.0f, 7.5f, 0.0f, same, 0);
        const CloudRun up = fly((F32)pct, Steady(caps[i]), 0, seconds, 0.0f, lift, same, 0);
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

// ---- the enemy clouds setting (iCloudPace) -----------------------------------------
//
// Each setting at caps of 30, 60, 120 and 240, in a 60 fps level, and in one of
// the GameCube's six 30 fps levels with the port's hold (frame_lock = gamecube)
// on and off.

// A frame with the hold on: two NTSC retraces as the steady frame time gives
// them, at every cap from 30 up (the hold is below each of them).
static F32 HeldFrame()
{
    return (F32)(2 * kRetrace * 1.0001);
}

struct Cloud
{
    const char* what;
    Fly fly;
    int pct;
    F32 seconds;
    F32 lift;
};

static const Cloud kClouds[3] = { { "breath", CloudTestFog, 90, 1.23f, 3.5f },
                                  { "breath", CloudTestFog, 87, 2.25f, 6.5f },
                                  { "dust", CloudTestPuff, 99, 1.0f, 1.0f } };

// What 0.9.9's code gave in a 60 fps level at caps of 30, 60, 120 and 240:
// the reach, the speed left after 1 s and the lift, as this test printed them
// run against that code (the cloud fix's report, 2026-12-11).
static const double kOld[3][4][3] = {
    { { 2.450, 0.3179, 1.058 }, { 1.250, 0.0135, 0.622 }, { 0.625, 0.0000, 0.335 }, { 0.313, 0.0000, 0.174 } },
    { { 1.923, 0.1150, 3.351 }, { 0.962, 0.0018, 1.769 }, { 0.481, 0.0000, 0.911 }, { 0.240, 0.0000, 0.462 } },
    { { 6.508, 5.5477, 0.441 }, { 5.661, 4.1037, 0.409 }, { 4.379, 2.2453, 0.347 }, { 2.845, 0.6722, 0.259 } },
};

// A cloud's three measures: how far it goes, its speed after a second, how far
// its lift takes it.
struct Measure
{
    CloudRun reach;
    CloudRun one;
    CloudRun up;
};

static Measure Measured(const Cloud& c, F32 dt, S32 held, S32 level, S32 pace)
{
    Measure m;
    m.reach = c.fly((F32)c.pct, dt, held, c.seconds, 7.5f, 0.0f, pace, level);
    m.one = c.fly((F32)c.pct, dt, held, 1.0f, 7.5f, 0.0f, pace, level);
    m.up = c.fly((F32)c.pct, dt, held, c.seconds, 0.0f, c.lift, pace, level);
    return m;
}

static bool SameRun(const CloudRun& a, const CloudRun& b)
{
    if (a.frames != b.frames || memcmp(&a.reach, &b.reach, sizeof(F32)) != 0 ||
        memcmp(&a.rise, &b.rise, sizeof(F32)) != 0 || memcmp(&a.speed, &b.speed, sizeof(F32)) != 0)
    {
        return false;
    }
    const int n = a.frames < CLOUDRUN_FRAMES ? a.frames : CLOUDRUN_FRAMES;
    return memcmp(a.vel, b.vel, n * sizeof(F32)) == 0;
}

// Bit for bit the same, every measure.
static bool SameMeasure(const Measure& a, const Measure& b)
{
    return SameRun(a.reach, b.reach) && SameRun(a.one, b.one) && SameRun(a.up, b.up);
}

// Within 2% of the reach, 5% of the lift and 1% of the speed left of `want`.
static void Near(const char* label, const Measure& got, const Measure& want)
{
    char text[200];
    snprintf(text, sizeof(text), "%s: reach %%.3f, wanted %%.3f", label);
    Check(fabs(got.reach.reach / want.reach.reach - 1.0) < 0.02, text, got.reach.reach, want.reach.reach);
    snprintf(text, sizeof(text), "%s: lifted %%.3f, wanted %%.3f", label);
    Check(fabs(got.up.rise / want.up.rise - 1.0) < 0.05, text, got.up.rise, want.up.rise);
    snprintf(text, sizeof(text), "%s: speed after 1 s %%.4f, wanted %%.4f", label);
    Check(fabs(got.one.speed / want.one.speed - 1.0) < 0.01, text, got.one.speed, want.one.speed);
}

static void Modes()
{
    const S32 orig = iCLOUD_ORIGINAL;
    const S32 same = iCLOUD_SAME_SIZE;
    const S32 gc = iCLOUD_GAMECUBE;

    // The frame each setting follows: none for Original; the held frame for Same
    // size; the level's own for GameCube sizes.
    Check(iCloudFrame(orig, 0, 1) == 0.0f && iCloudFrame(orig, 2, 2) == 0.0f && iCloudFrame(orig, 0, 2) == 0.0f,
          "Original follows no frame");
    Check(iCloudFrame(same, 0, 1) == 1.0f / 60.0f && iCloudFrame(same, 0, 2) == 1.0f / 60.0f &&
              iCloudFrame(same, 2, 2) == 2.0f / 60.0f,
          "Same size: 1/60 s, 2/60 s only while held");
    Check(iCloudFrame(gc, 0, 1) == 1.0f / 60.0f && iCloudFrame(gc, 0, 0) == 1.0f / 60.0f &&
              iCloudFrame(gc, 0, 2) == 2.0f / 60.0f && iCloudFrame(gc, 2, 2) == 2.0f / 60.0f,
          "GameCube sizes: 2/60 s in a 30 fps level, held or not");

    const int caps[] = { 30, 60, 120, 240 };
    for (int k = 0; k < 3; k++)
    {
        const Cloud& c = kClouds[k];
        // The GameCube's own clouds in its 30 fps levels: its held frame, its
        // arithmetic.
        const Measure console30 = Measured(c, HeldFrame(), 2, 2, orig);
        const Measure same60 = Measured(c, Steady(60), 0, 1, same);
        for (int i = 0; i < 4; i++)
        {
            const F32 dt = Steady(caps[i]);
            char label[200];
            Measure m[3][3]; // [setting][0: a 60 fps level, 1: a 30 fps level unheld, 2: held]
            for (S32 p = 0; p < 3; p++)
            {
                m[p][0] = Measured(c, dt, 0, 1, p);
                m[p][1] = Measured(c, dt, 0, 2, p);
                m[p][2] = Measured(c, HeldFrame(), 2, 2, p);
                printf("%s keeping %d%% at %d, %s: reach %.3f / %.3f / %.3f, speed after 1 s %.4f / %.4f / "
                       "%.4f, lift %.3f / %.3f / %.3f (60 fps level / 30 fps level unheld / held)\n",
                       c.what, c.pct, caps[i], kPaceNames[p], m[p][0].reach.reach, m[p][1].reach.reach,
                       m[p][2].reach.reach, m[p][0].one.speed, m[p][1].one.speed, m[p][2].one.speed,
                       m[p][0].up.rise, m[p][1].up.rise, m[p][2].up.rise);
            }

            // Original: 0.9.9's numbers, the console's arithmetic once a frame,
            // and the level's count makes no difference.
            const double* old = kOld[k][i];
            snprintf(label, sizeof(label), "Original, %s keeping %d%%%% at %d: reach %%.4f, 0.9.9 %%.3f", c.what,
                     c.pct, caps[i]);
            Check(fabs(m[orig][0].reach.reach - old[0]) < 0.0006, label, m[orig][0].reach.reach, old[0]);
            snprintf(label, sizeof(label), "Original, %s keeping %d%%%% at %d: speed after 1 s %%.5f, 0.9.9 %%.4f",
                     c.what, c.pct, caps[i]);
            Check(fabs(m[orig][0].one.speed - old[1]) < 0.00006, label, m[orig][0].one.speed, old[1]);
            snprintf(label, sizeof(label), "Original, %s keeping %d%%%% at %d: lift %%.4f, 0.9.9 %%.3f", c.what,
                     c.pct, caps[i]);
            Check(fabs(m[orig][0].up.rise - old[2]) < 0.0006, label, m[orig][0].up.rise, old[2]);
            snprintf(label, sizeof(label), "Original, %s keeping %d%%%% at %d: a 30 fps level unheld as a 60 one",
                     c.what, c.pct, caps[i]);
            Check(SameMeasure(m[orig][1], m[orig][0]), label);
            Identical(c.what, c.fly, c.pct, dt, 0, orig, 1);
            Identical(c.what, c.fly, c.pct, dt, 0, orig, 2);
            Identical(c.what, c.fly, c.pct, HeldFrame(), 2, orig, 2);

            // Same size: 60's clouds at every cap (Reach, above) unless held; the
            // level's count makes no difference without the hold.
            snprintf(label, sizeof(label), "Same size, %s keeping %d%%%% at %d against 60", c.what, c.pct, caps[i]);
            Near(label, m[same][0], same60);
            snprintf(label, sizeof(label), "Same size, %s keeping %d%%%% at %d: a 30 fps level unheld as a 60 one",
                     c.what, c.pct, caps[i]);
            Check(SameMeasure(m[same][1], m[same][0]), label);

            // GameCube sizes: Same size's in a 60 fps level and under the hold; in
            // a 30 fps level unheld, the GameCube's own at every cap, bit for bit
            // at 30, and bigger than Same size's.
            snprintf(label, sizeof(label), "GameCube sizes, %s keeping %d%%%% at %d: a 60 fps level as Same size",
                     c.what, c.pct, caps[i]);
            Check(SameMeasure(m[gc][0], m[same][0]), label);
            snprintf(label, sizeof(label), "GameCube sizes, %s keeping %d%%%% at %d: held as Same size and the "
                     "GameCube", c.what, c.pct, caps[i]);
            Check(SameMeasure(m[gc][2], m[same][2]) && SameMeasure(m[gc][2], console30), label);
            snprintf(label, sizeof(label), "GameCube sizes, %s keeping %d%%%% at %d unheld against the GameCube's",
                     c.what, c.pct, caps[i]);
            Near(label, m[gc][1], console30);
            if (caps[i] == 30)
            {
                Identical(c.what, c.fly, c.pct, dt, 0, gc, 2);
            }
            snprintf(label, sizeof(label),
                     "GameCube sizes, %s keeping %d%%%% at %d unheld: reach %%.3f, Same size's %%.3f", c.what,
                     c.pct, caps[i]);
            Check(m[gc][1].reach.reach > m[same][1].reach.reach * 1.1f, label, m[gc][1].reach.reach,
                  m[same][1].reach.reach);
        }

        // At 60 in a 60 fps level, on time, the three are one: bit for bit.
        const F32 onTime[] = { Steady(60), (F32)(1.0 / 59.94), (F32)(1.0 / 60.0) };
        for (int t = 0; t < 3; t++)
        {
            const Measure a = Measured(c, onTime[t], 0, 1, orig);
            const Measure b = Measured(c, onTime[t], 0, 1, same);
            const Measure g = Measured(c, onTime[t], 0, 1, gc);
            char label[200];
            snprintf(label, sizeof(label), "%s keeping %d%%%% at dt %.6f in a 60 fps level: the three settings "
                     "bit for bit alike", c.what, c.pct, onTime[t]);
            Check(SameMeasure(a, b) && SameMeasure(a, g), label);
        }
    }

    // The breaths. Original: once a frame at every cap, as 0.9.9, also after a
    // stall. GameCube sizes in a 30 fps level unheld: 30 a second.
    for (int i = 0; i < 4; i++)
    {
        int total, most, fewest, first;
        char text[200];
        Breaths(caps[i], iCloudFrame(orig, 0, 1), 10.0, &total, &most, &fewest, &first, 0.03);
        const int frames = (int)(10.0 * caps[i] + 0.5);
        snprintf(text, sizeof(text), "Original breaths at %d: %%.0f in %%.0f frames, once each", caps[i]);
        Check(total == frames && most == 1 && fewest == 1 && first == 1, text, total, frames);

        Breaths(caps[i], iCloudFrame(same, 0, 2), 10.0, &total, &most, &fewest, &first);
        snprintf(text, sizeof(text), "Same size breaths at %d in a 30 fps level unheld: %%.0f in 10 s", caps[i]);
        Check(total >= 599 && total <= 601, text, total);

        Breaths(caps[i], iCloudFrame(gc, 0, 2), 10.0, &total, &most, &fewest, &first);
        printf("GameCube sizes breaths at %d in a 30 fps level unheld: %d in 10 s, %d to %d a frame\n", caps[i],
               total, fewest, most);
        snprintf(text, sizeof(text), "GameCube sizes breaths at %d in a 30 fps level unheld: %%.0f in 10 s, "
                 "%%.0f at most a frame", caps[i]);
        Check(total >= 299 && total <= 301 && most == 1 && first == 1 && fewest == (caps[i] == 30 ? 1 : 0), text,
              total, most);

        Breaths(caps[i], iCloudFrame(gc, 0, 1), 10.0, &total, &most, &fewest, &first);
        snprintf(text, sizeof(text), "GameCube sizes breaths at %d in a 60 fps level: %%.0f in 10 s", caps[i]);
        Check(total >= 599 && total <= 601, text, total);
    }
    {
        F32 due = 1.0f;
        const int stall = iOriginalSteps(&due, 0.1f, iCloudFrame(orig, 0, 1));
        const int after = iOriginalSteps(&due, (F32)(1.0 / 240.0), iCloudFrame(orig, 0, 1));
        Check(stall == 1 && after == 1, "Original after a stall: %.0f then %.0f breaths", stall, after);
        int total, most, fewest, first;
        Breaths(60000.0 / 2002.0, iCloudFrame(gc, 2, 2), 600.0, &total, &most, &fewest, &first);
        Check(most == 1 && fewest == 1, "GameCube sizes held: %.0f to %.0f breaths a frame", fewest, most);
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

    // The enemy clouds setting.
    Modes();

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
