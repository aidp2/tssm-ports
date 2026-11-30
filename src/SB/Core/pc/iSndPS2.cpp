#include "iSndPS2.h"

#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// See iSndPS2.h.

// Sanity bounds for data a mod could hand in; every retail value is inside.
#define ISNDPS2_MIN_RATE 1000
#define ISNDPS2_MAX_RATE 192000
#define ISNDPS2_MAX_SOUNDS 0xFFFF

#define ISNDPS2_FLAG_END 0x1
#define ISNDPS2_FLAG_REPEAT 0x2
#define ISNDPS2_FLAG_LOOPSTART 0x4

static inline U32 iLE32(const U8* p)
{
    return (U32)p[0] | ((U32)p[1] << 8) | ((U32)p[2] << 16) | ((U32)p[3] << 24);
}

static void iWhy(char* why, U32 whySize, const char* fmt, ...)
{
    if (why == NULL || whySize == 0)
    {
        return;
    }
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(why, whySize, fmt, ap);
    va_end(ap);
}

bool iSndPS2LooksLikeTable(const void* head, U32 headBytes, U32 size)
{
    if (head == NULL || headBytes < ISNDPS2_HEADER || size < ISNDPS2_HEADER)
    {
        return false;
    }
    const U8* h = (const U8*)head;
    const U64 n = (U64)iLE32(h) + iLE32(h + 4);
    if ((U64)ISNDPS2_HEADER + n * ISNDPS2_ENTRY != size)
    {
        return false;
    }
    return n == 0 ||
           (headBytes >= ISNDPS2_HEADER + 4 && memcmp(h + ISNDPS2_HEADER, "VAGp", 4) == 0);
}

bool iSndPS2ReadTable(const void* sndi, U32 size, iSndPS2Table* out, char* why, U32 whySize)
{
    memset(out, 0, sizeof(*out));
    iWhy(why, whySize, "");

    const U8* p = (const U8*)sndi;
    if (p == NULL || !iSndPS2LooksLikeTable(p, size < 12 ? size : 12, size))
    {
        iWhy(why, whySize, "not a PlayStation 2 sound table");
        return false;
    }

    const U32 ne = iLE32(p);
    const U32 ns = iLE32(p + 4);
    const U32 n = ne + ns; // fits: LooksLikeTable tied it to size
    if (n > ISNDPS2_MAX_SOUNDS)
    {
        iWhy(why, whySize, "too many sounds (%u)", n);
        return false;
    }

    iSndPS2Sound* s = (iSndPS2Sound*)calloc(n != 0 ? n : 1, sizeof(iSndPS2Sound));
    if (s == NULL)
    {
        iWhy(why, whySize, "out of memory");
        return false;
    }

    U32 skipped = 0;
    for (U32 i = 0; i < n; i++)
    {
        const U8* e = p + ISNDPS2_HEADER + ISNDPS2_ENTRY * i;
        if (memcmp(e, "VAGp", 4) != 0)
        {
            free(s);
            iWhy(why, whySize, "entry %u is not a VAG header", i);
            return false;
        }

        iSndPS2Sound* d = &s[i];
        d->assetID = iLE32(e + 0x08);
        const U32 dataSize = iLE32(e + 0x0C);
        d->rate = iLE32(e + 0x10);
        const U32 isize = iLE32(e + 0x14);
        const U32 icount = iLE32(e + 0x18);
        d->flags = i >= ne ? 0x2 : 0;
        d->bytes = dataSize - dataSize % ISNDPS2_FRAME_BYTES;
        d->samples = d->bytes / ISNDPS2_FRAME_BYTES * ISNDPS2_FRAME_SAMPLES;

        // The PS2 plays an interleaved stream one track of it at a time; none
        // is on the disc, so such a sound is not guessed at.
        const char* bad = NULL;
        if (d->rate < ISNDPS2_MIN_RATE || d->rate > ISNDPS2_MAX_RATE)
        {
            bad = "a rate out of range";
        }
        else if ((U64)(d->bytes / ISNDPS2_FRAME_BYTES) * ISNDPS2_FRAME_SAMPLES > 0xffffffffULL)
        {
            bad = "too many decoded samples";
        }
        else if (isize != 0 || icount > 1)
        {
            bad = "an interleaved stream";
        }
        if (bad != NULL)
        {
            if (skipped == 0)
            {
                iWhy(why, whySize, "sound %08x has %s (%u Hz, interleave %u x %u)", d->assetID, bad,
                     d->rate, isize, icount);
            }
            skipped++;
            d->bytes = 0;
            d->samples = 0;
        }
    }

    out->numEffects = ne;
    out->numStreams = ns;
    out->numSounds = n;
    out->numSkipped = skipped;
    out->sounds = s;
    return true;
}

void iSndPS2FreeTable(iSndPS2Table* t)
{
    if (t == NULL)
    {
        return;
    }
    free(t->sounds);
    memset(t, 0, sizeof(*t));
}

bool iSndPS2NameLoops(const char* name)
{
    if (name == NULL)
    {
        return false;
    }
    static const char kLoop[] = "_loop";
    for (const char* c = name; *c != '\0'; c++)
    {
        U32 k = 0;
        while (kLoop[k] != '\0' && c[k] != '\0' && tolower((U8)c[k]) == kLoop[k])
        {
            k++;
        }
        if (kLoop[k] == '\0')
        {
            return true;
        }
    }
    return false;
}

void iSndPS2Layout(const U8* data, U32 bytes, iSndPS2Shape* out)
{
    const U32 frames = data != NULL ? bytes / ISNDPS2_FRAME_BYTES : 0;
    out->samples = frames * ISNDPS2_FRAME_SAMPLES;
    out->loopStart = 0;
    out->loops = false;

    U32 loopFrame = 0;
    for (U32 f = 0; f < frames; f++)
    {
        const U8 flags = data[f * ISNDPS2_FRAME_BYTES + 1];
        if (flags & ISNDPS2_FLAG_LOOPSTART)
        {
            loopFrame = f;
        }
        if (!(flags & ISNDPS2_FLAG_END))
        {
            continue;
        }

        if ((flags & 0x7) == 0x7 && loopFrame == f)
        {
            // The terminator: a silent frame looping on itself.
            out->samples = f * ISNDPS2_FRAME_SAMPLES;
            return;
        }
        out->samples = (f + 1) * ISNDPS2_FRAME_SAMPLES;
        if (flags & ISNDPS2_FLAG_REPEAT)
        {
            out->loops = true;
            out->loopStart = loopFrame * ISNDPS2_FRAME_SAMPLES;
        }
        return;
    }
}

// The SPU's five prediction filters, in 64ths.
static const S32 kFilter[5][2] = { { 0, 0 }, { 60, 0 }, { 115, -52 }, { 98, -55 }, { 122, -60 } };

U32 iSndPS2Decode(const U8* src, U32 frames, iSndPS2State* st, S16* out)
{
    if (src == NULL || st == NULL || out == NULL)
    {
        return 0;
    }

    S32 h1 = st->hist1;
    S32 h2 = st->hist2;
    for (U32 f = 0; f < frames; f++)
    {
        const U8* fr = src + f * ISNDPS2_FRAME_BYTES;
        U32 shift = fr[0] & 0xF;
        U32 filter = fr[0] >> 4;
        if (shift > 12)
        {
            shift = 9;
        }
        if (filter > 4)
        {
            filter = 0;
        }
        const S32 f0 = kFilter[filter][0];
        const S32 f1 = kFilter[filter][1];

        for (U32 i = 0; i < ISNDPS2_FRAME_SAMPLES; i++)
        {
            const U8 b = fr[2 + i / 2];
            const S32 nib = (i & 1) ? (b >> 4) : (b & 0xF);
            // The nibble in the top of a 16-bit word, shifted down signed.
            S32 v = (S32)(S16)(U16)(nib << 12) >> shift;
            v += (h1 * f0 + h2 * f1 + 32) >> 6;
            v = v < -32768 ? -32768 : (v > 32767 ? 32767 : v);
            h2 = h1;
            h1 = v;
            out[f * ISNDPS2_FRAME_SAMPLES + i] = (S16)v;
        }
    }
    st->hist1 = h1;
    st->hist2 = h2;
    return frames * ISNDPS2_FRAME_SAMPLES;
}

void* iSndPS2DecodeSound(const iSndPS2Sound* s, const void* data, U32 bytes, U32* outBytes)
{
    if (outBytes != NULL)
    {
        *outBytes = 0;
    }
    if (s == NULL || data == NULL || s->bytes == 0 || s->samples == 0)
    {
        return NULL;
    }

    const U32 frames = 1 + (s->samples - 1) / ISNDPS2_FRAME_SAMPLES;
    if (frames > s->bytes / ISNDPS2_FRAME_BYTES || bytes / ISNDPS2_FRAME_BYTES < frames)
    {
        return NULL;
    }

    // A loop's frames are decoded a second time with the history the first
    // pass left, as the SPU plays them after the turn: most loop-start frames
    // use a filter, so decoding them from zero history clicks at the seam.
    const bool loops = (s->flags & 0x1) && s->loopStart < s->samples &&
                       s->loopStart % ISNDPS2_FRAME_SAMPLES == 0 &&
                       s->samples % ISNDPS2_FRAME_SAMPLES == 0;
    const U32 loopFrames = loops ? (s->samples - s->loopStart) / ISNDPS2_FRAME_SAMPLES : 0;

    const U64 pcmBytes = ((U64)frames + loopFrames) * ISNDPS2_FRAME_SAMPLES * sizeof(S16);
    if (pcmBytes > 0xffffffffULL)
    {
        return NULL;
    }
    S16* pcm = (S16*)malloc((size_t)pcmBytes);
    if (pcm == NULL)
    {
        return NULL;
    }

    iSndPS2State st = { 0, 0 };
    iSndPS2Decode((const U8*)data, frames, &st, pcm);
    U32 samples = s->samples;
    if (loops)
    {
        iSndPS2Decode((const U8*)data + (size_t)(frames - loopFrames) * ISNDPS2_FRAME_BYTES,
                      loopFrames, &st, pcm + samples);
        samples += loopFrames * ISNDPS2_FRAME_SAMPLES;
    }
    if (outBytes != NULL)
    {
        *outBytes = samples * (U32)sizeof(S16);
    }
    return pcm;
}

// See iSndPS2.h. The order of the operations, the constants and the
// polynomials are the PS2's.
void iSndPS2Mix(const iSndPS2MixIn* in, F32* left, F32* right)
{
    const F32 kHalfSqrt2 = 1.4142135f * 0.5f;
    F32 l;
    F32 r;

    if (!(in->flags & 0x8000))
    {
        l = in->vol * kHalfSqrt2;
        r = l;
    }
    else if (!(in->dist <= in->outerRadius))
    {
        l = 0.0f;
        r = 0.0f;
    }
    else
    {
        F32 pl = kHalfSqrt2;
        F32 pr = kHalfSqrt2;

        if (!in->mono)
        {
            // The direction to the sound in the ground plane; straight ahead
            // when it is on top of the listener.
            F32 fx = in->dx;
            F32 fz = in->dz;
            F32 d2 = fx * fx + fz * fz;
            F32 len = d2 < -1e-5f || d2 > 1e-5f ? sqrtf(d2) : 0.0f;
            if (len == 0.0f)
            {
                fx = in->atX;
                fz = in->atZ;
                len = sqrtf(fx * fx + fz * fz);
            }

            // A listener looking straight up or down has no forward axis on
            // the ground (the PS2 divides by zero): centred.
            if (len > 0.0f && len == len)
            {
                fx /= len;
                fz /= len;

                F32 c = fx * in->atX + fz * in->atZ;
                bool behind = c < 0.0f;
                c = fabsf(c);
                c = c > 1.0f ? 1.0f : c;
                F32 a = (((c * -0.0187293f + 0.074261f) * c - 0.2121144f) * c + 1.5707288f) *
                        sqrtf(1.0f - c);
                if (behind)
                {
                    a = 3.1415927f - a;
                }

                if (-(fx * in->rightX + fz * in->rightZ) >= 0.0f)
                {
                    // On the listener's right.
                    F32 x = a * 0.5f - 0.7853982f;
                    pl = -sinf(x);
                    pr = (x * x * 0.03705f - 0.4967f) * x * x + 1.0f;
                }
                else
                {
                    F32 x = -a * 0.5f - 0.7853982f;
                    pl = ((x * x * 0.00761f - 0.16605f) * x * x + 1.0f) * x;
                    pr = -cosf(x);
                }
            }
        }

        F32 att = 1.0f;
        if (in->innerRadius < in->dist)
        {
            F32 span = in->outerRadius - in->innerRadius;
            att = span > 0.0f ? (span - (in->dist - in->innerRadius)) / span : 0.0f;
        }

        l = att * in->vol * pl;
        r = att * in->vol * pr;
    }

    // Stereo takes the magnitudes (Dolby, mixed as stereo here, would keep the
    // sign of the rear channel).
    l = fabsf(l) * in->damped;
    r = fabsf(r) * in->damped;

    if (in->flags & 0x20)
    {
        l = 0.0f;
    }
    if (in->flags & 0x10)
    {
        r = 0.0f;
    }

    *left = l != l ? 0.0f : (l < 0.0f ? 0.0f : (l > 1.0f ? 1.0f : l));
    *right = r != r ? 0.0f : (r < 0.0f ? 0.0f : (r > 1.0f ? 1.0f : r));
}
