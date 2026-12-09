// iCoopPoseRows.h - the guest's pose of a host-owned thing, its rows: a
// rotation from the host's quaternion, scaled by the thing's own row lengths
// (docs/MULTIPLAYER.md 5.5). Plain floats, no game types, so
// tests/poserowstest.cpp runs the same code on its own.

#ifndef ICOOPPOSEROWS_H
#define ICOOPPOSEROWS_H

#include <math.h>

// The rows of a quaternion (x y z w, any length; zero gives no rotation).
static inline void iCoopRowsFromQuat(const float qi[4], float m[3][3])
{
    float n = sqrtf(qi[0] * qi[0] + qi[1] * qi[1] + qi[2] * qi[2] + qi[3] * qi[3]);
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 1.0f;
    if (n > 1e-6f)
    {
        x = qi[0] / n;
        y = qi[1] / n;
        z = qi[2] / n;
        w = qi[3] / n;
    }
    m[0][0] = 1.0f - 2.0f * (y * y + z * z);
    m[0][1] = 2.0f * (x * y - z * w);
    m[0][2] = 2.0f * (x * z + y * w);
    m[1][0] = 2.0f * (x * y + z * w);
    m[1][1] = 1.0f - 2.0f * (x * x + z * z);
    m[1][2] = 2.0f * (y * z - x * w);
    m[2][0] = 2.0f * (x * z - y * w);
    m[2][1] = 2.0f * (y * z + x * w);
    m[2][2] = 1.0f - 2.0f * (x * x + y * y);
}

// The length to pose a row at, given the length it has now. The rotation's
// rows are unit only to within rounding, so a length re-measured from the
// last pose creeps pose by pose; the first one measured is kept instead
// (*kept, 0 for none yet). A change well past rounding is someone else's
// rescale and is taken.
static inline float iCoopKeptRowLen(float* kept, float now)
{
    float k = *kept;
    if (!(k > 0.0f) || fabsf(now - k) > k * 1e-3f)
    {
        *kept = now;
        return now;
    }
    return k;
}

#endif
