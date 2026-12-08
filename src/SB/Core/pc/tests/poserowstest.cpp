// tssm_poserowstest: the guest's pose of a host-owned thing, its rows
// (iCoopPoseRows.h), on its own: no game, no data.
//
//     tssm_poserowstest
//
// A shared carrier that the host holds still at a compound rotation is posed
// on the guest every frame. Each pose scales the rotation's rows by the
// thing's row lengths; measured again from the last pose, those lengths crept
// by a few percent over a long hold, and a guest-side rider (xEntMove's
// oldmat-to-mat change) crept with them. The kept lengths must not move.
// Exit code 0 when every check passed.

#include "iCoopPoseRows.h"

#include <math.h>
#include <stdio.h>

static int sChecks;
static int sFailures;

static void Check(bool ok, const char* what)
{
    sChecks++;
    if (!ok)
    {
        sFailures++;
        printf("FAIL: %s\n", what);
    }
}

static unsigned sSeed = 12345u;

static float Rand01()
{
    sSeed = sSeed * 1664525u + 1013904223u;
    return (float)((sSeed >> 8) & 0xFFFFFF) / 16777216.0f;
}

// A random rotation as the network carries it: x y z w scaled to 32767.
static void RandQuat(float q[4])
{
    float v[4], n;
    do
    {
        for (int i = 0; i < 4; i++)
        {
            v[i] = Rand01() * 2.0f - 1.0f;
        }
        n = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2] + v[3] * v[3]);
    } while (!(n > 0.1f && n <= 1.0f));
    for (int i = 0; i < 4; i++)
    {
        float s = floorf(v[i] / n * 32767.0f + 0.5f);
        q[i] = (float)(short)s;
    }
}

static float RowLen(const float row[3])
{
    return sqrtf(row[0] * row[0] + row[1] * row[1] + row[2] * row[2]);
}

// Poses a held thing `poses` times, as Pose in iCoopWorld.cpp does; returns
// the largest relative change of a row length from where it started.
// `keep` false measures the length from the last pose each time (the old way).
static float Hold(const float q[4], const float start[3], int poses, bool keep)
{
    float r[3][3];
    iCoopRowsFromQuat(q, r);
    float rows[3][3], kept[3] = { 0.0f, 0.0f, 0.0f };
    for (int k = 0; k < 3; k++)
    {
        for (int c = 0; c < 3; c++)
        {
            rows[k][c] = r[k][c] * start[k];
        }
    }
    float worst = 0.0f;
    for (int p = 0; p < poses; p++)
    {
        for (int k = 0; k < 3; k++)
        {
            float l = RowLen(rows[k]);
            if (keep)
            {
                l = iCoopKeptRowLen(&kept[k], l);
            }
            for (int c = 0; c < 3; c++)
            {
                rows[k][c] = r[k][c] * l;
            }
        }
    }
    for (int k = 0; k < 3; k++)
    {
        float d = fabsf(RowLen(rows[k]) - start[k]) / start[k];
        worst = d > worst ? d : worst;
    }
    return worst;
}

int main()
{
    const int kQuats = 200;
    const int kPoses = 120000; // about 17 minutes held at 120 frames a second
    const float scales[3][3] = { { 1.25f, 1.25f, 1.25f }, { 0.5f, 2.0f, 3.0f }, { 1.0f, 1.0f, 1.0f } };

    int oldCrept = 0;
    float worstKept = 0.0f, worstOld = 0.0f;
    for (int s = 0; s < 3; s++)
    {
        for (int i = 0; i < kQuats; i++)
        {
            float q[4];
            RandQuat(q);
            float kept = Hold(q, scales[s], kPoses, true);
            worstKept = kept > worstKept ? kept : worstKept;
            float old = Hold(q, scales[s], kPoses, false);
            worstOld = old > worstOld ? old : worstOld;
            oldCrept += old > 1e-4f ? 1 : 0;
        }
    }
    printf("held %d rotations x 3 scales for %d poses: kept lengths moved at most %.3g, "
           "re-measured ones at most %.3g (%d of %d over 0.01%%)\n",
           kQuats, kPoses, worstKept, worstOld, oldCrept, kQuats * 3);
    Check(worstKept < 1e-5f, "a kept row length stays where it started");
    // The test can see the creep it guards against.
    Check(oldCrept > 0, "re-measured row lengths creep (the old way)");

    // A real rescale by the guest's own code (well past rounding) is taken.
    float k = 0.0f;
    Check(iCoopKeptRowLen(&k, 1.25f) == 1.25f && k == 1.25f, "the first length is kept");
    Check(iCoopKeptRowLen(&k, 1.2500001f) == 1.25f, "rounding noise gives the kept length");
    Check(iCoopKeptRowLen(&k, 2.0f) == 2.0f && k == 2.0f, "a rescale is taken");
    Check(iCoopKeptRowLen(&k, 2.0f * (1.0f + 5e-4f)) == 2.0f, "a change under 0.1% is noise");

    // A zero quaternion is no rotation.
    float z[4] = { 0.0f, 0.0f, 0.0f, 0.0f }, m[3][3];
    iCoopRowsFromQuat(z, m);
    Check(m[0][0] == 1.0f && m[1][1] == 1.0f && m[2][2] == 1.0f && m[0][1] == 0.0f, "a zero quaternion is no rotation");

    printf("%d checks, %d failed\n", sChecks, sFailures);
    return sFailures == 0 ? 0 : 1;
}
