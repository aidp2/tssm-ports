// The PS2 release's water surface: tiles, quadtree, levels of detail and the
// height field (iPs2WaterGrid.h). No game headers.

#include "iPs2WaterGrid.h"

#include <math.h>
#include <random>
#include <stdlib.h>
#include <string.h>

namespace
{
    const F32 kPi = 3.14159265f;

    // A random number in [0, 1), drawn as the wave code draws it from the
    // game's MT19937 (xRand.cpp: init_genrand(seed), then genrand_int32),
    // which std::mt19937 is; a generator of its own, so the game's random
    // numbers are not touched.
    F32 Unit(std::mt19937& rng)
    {
        return 2.3283064e-10f * (F32)(U32)rng();
    }

    // The normalising sum of the directional spread: about Gamma(e + 1),
    // summed as the game sums it (x from 0.1 below 10 in steps of 0.1).
    F32 GammaSum(F32 e)
    {
        F32 sum = 0.0f;

        for (F32 x = 0.1f; x < 10.0f; x += 0.1f)
        {
            sum += powf(x, e) * expf(-x);
        }

        return sum * 0.1f;
    }

    // The span writer of the tile rasteriser, with the PS2's word arithmetic:
    // shifts by the low 5 bits, a word index rounded toward zero, and the run
    // of whole words twice as long as the bits it covers.
    void Span(U32* bits, S32 words, S32 rowStart, S32 start, S32 count)
    {
        const S32 bit = start & 31;
        S32 w = rowStart + ((start < 0 ? start + 31 : start) >> 5);

        if (bit + count < 33)
        {
            if (w >= 0 && w < words)
            {
                bits[w] |= ((1u << (count & 31)) - 1u) << ((32 - (bit + count)) & 31);
            }

            return;
        }

        if (bit != 0)
        {
            count -= 32 - bit;

            if (w >= 0 && w < words)
            {
                bits[w] |= (1u << ((32 - bit) & 31)) - 1u;
            }

            w++;
        }

        const S32 full = count & ~31;
        const S32 rem = count - full;
        const S32 end = w + full / 16;

        for (; w != end; w++)
        {
            if (w >= 0 && w < words)
            {
                bits[w] = 0xFFFFFFFFu;
            }
        }

        if (rem > 0 && w >= 0 && w < words)
        {
            bits[w] |= ~((1u << ((32 - rem) & 31)) - 1u);
        }
    }

    // A row's span from its two edge positions at the row's far side,
    // stepping each edge by its slope but not past its end vertex.
    F32 Step(F32 x, F32 slope, F32 end)
    {
        return fabsf(slope) < fabsf(end - x) ? x + slope : end;
    }

    struct Corner
    {
        U8 flags;
        U8 lod;
    };

    struct Gather
    {
        const iPs2WaterQuadtree* qt;
        iPs2WaterRegion* out;
        S32 count;
        S32 max;
        F32 lodDistMin;
        F32 lodScale;
        S32 minTess;
        const iPs2WaterView* view;

        Corner At(F32 x, F32 z) const
        {
            Corner c;
            c.flags = iPs2WaterClipFlags(*view, x, qt->planeY, z);
            const F32 dx = view->pos[0] - x;
            const F32 dy = view->pos[1] - qt->planeY;
            const F32 dz = view->pos[2] - z;
            c.lod = (U8)iPs2WaterLodFor(sqrtf(dz * dz + dx * dx + dy * dy), lodDistMin, lodScale);
            return c;
        }

        // The LOD of the node's point nearest the camera (at the plane).
        S32 NearestLod(S32 ix, S32 iz, S32 width) const
        {
            const F32 s = qt->scale;
            const F32 x0 = s * (F32)(ix + qt->rootx);
            const F32 x1 = s * (F32)(ix + qt->rootx + width);
            const F32 z0 = s * (F32)(iz + qt->rootz);
            const F32 z1 = s * (F32)(iz + qt->rootz + width);
            const F32 cx = view->pos[0];
            const F32 cz = view->pos[2];
            const F32 x = cx < x0 ? x0 : cx > x1 ? x1 : cx;
            const F32 z = cz < z0 ? z0 : cz > z1 ? z1 : cz;
            const F32 dy = view->pos[1] - qt->planeY;
            return iPs2WaterLodFor(sqrtf((cz - z) * (cz - z) + (cx - x) * (cx - x) + dy * dy),
                                   lodDistMin, lodScale);
        }

        void Emit(S32 level, S32 ix, S32 iz, S32 lodMin, const Corner* p)
        {
            if (count >= max)
            {
                return;
            }

            iPs2WaterRegion& r = out[count++];
            r.lod = (U8)lodMin;
            r.repeatPower = (U8)level;
            r.gridx = (U16)ix;
            r.gridz = (U16)iz;
            r.flags = (p[0].flags | p[1].flags | p[2].flags | p[3].flags) ? 1 : 0;
        }

        // A point between two corners: their flags and LOD when the two have
        // the same, else its own.
        Corner Mid(const Corner& a, const Corner& b, F32 x, F32 z) const
        {
            Corner c;
            Corner own;
            bool made = false;

            if (a.flags == b.flags)
            {
                c.flags = a.flags;
            }
            else
            {
                own = At(x, z);
                made = true;
                c.flags = own.flags;
            }

            if (a.lod == b.lod)
            {
                c.lod = a.lod;
            }
            else
            {
                if (!made)
                {
                    own = At(x, z);
                }

                c.lod = own.lod;
            }

            return c;
        }

        void Child(S32 depth, S32 ix, S32 iz, S32 half, const Corner& c0, const Corner& c1,
                   const Corner& c2, const Corner& c3)
        {
            if ((c0.flags & c1.flags & c2.flags & c3.flags) != 0)
            {
                return;
            }

            Corner p[4] = { c0, c1, c2, c3 };
            S32 lodMin = NearestLod(ix, iz, half);
            S32 lodMax = p[0].lod;

            for (S32 k = 1; k < 4; k++)
            {
                lodMax = p[k].lod > lodMax ? p[k].lod : lodMax;
            }

            Recur(depth, ix, iz, lodMin, lodMax, p);
        }

        void Recur(S32 depth, S32 ix, S32 iz, S32 lodMin, S32 lodMax, const Corner* p)
        {
            const S32 level = qt->depth - depth;

            if (level == 0)
            {
                Emit(level, ix, iz, lodMin, p);
                return;
            }

            const S32 sum = level + (5 - lodMin);
            const U8 node = qt->levels[depth][((iz >> level) << depth) + (ix >> level)];
            const bool clipped = (p[0].flags | p[1].flags | p[2].flags | p[3].flags) != 0;
            const bool full = (node & 0x10) != 0 || sum < minTess;
            const bool whole = !clipped || sum <= 4;
            const bool even = lodMin == lodMax || sum <= 4;

            if (full && whole && even)
            {
                Emit(level, ix, iz, lodMin, p);
                return;
            }

            const S32 d1 = depth + 1;
            const S32 cl = level - 1;
            const S32 half = 1 << cl;
            const U8* kids = qt->levels[d1];
            const S32 row0 = ((iz >> cl) << d1) + (ix >> cl);
            const S32 row1 = (((iz >> cl) + 1) << d1) + (ix >> cl);
            const bool k00 = kids[row0] != 0;
            const bool k10 = kids[row0 + 1] != 0;
            const bool k01 = kids[row1] != 0;
            const bool k11 = kids[row1 + 1] != 0;

            const F32 s = qt->scale;
            const F32 w = (F32)(1 << level) * s;
            const F32 x = s * (F32)(ix + qt->rootx);
            const F32 z = s * (F32)(iz + qt->rootz);
            const F32 xc = x + w * 0.5f;
            const F32 zc = z + w * 0.5f;

            const Corner center = At(xc, zc);
            Corner left = center, right = center, top = center, bottom = center;

            if (k00 || k01)
            {
                left = Mid(p[0], p[2], x, zc);
            }

            if (k10 || k11)
            {
                right = Mid(p[1], p[3], x + w, zc);
            }

            if (k00 || k10)
            {
                top = Mid(p[0], p[1], xc, z);
            }

            if (k01 || k11)
            {
                bottom = Mid(p[2], p[3], xc, z + w);
            }

            if (k00)
            {
                Child(d1, ix, iz, half, p[0], top, left, center);
            }

            if (k10)
            {
                Child(d1, ix + half, iz, half, top, p[1], center, right);
            }

            if (k01)
            {
                Child(d1, ix, iz + half, half, left, center, p[2], bottom);
            }

            if (k11)
            {
                Child(d1, ix + half, iz + half, half, center, right, bottom, p[3]);
            }
        }
    };
} // namespace

void iPs2WaterMakeWaves(const iPs2WaterWaveParams& m, F32 tileWidth,
                        iPs2WaterWave out[iPS2WATER_WAVES])
{
    // generate_random_ocean_wave: a frequency around the spectrum's peak, a
    // phase and a direction; the amplitude from a Pierson-Moskowitz spectrum
    // with a cos^2s spread (s from the frequency's side of the peak), drawn
    // again up to 10 times while its cosine part is under amplitude_min.
    // Then xWaterAddMotion's scaling and convert_wave's snap to whole cycles
    // a tile.
    std::mt19937 rng((U32)m.seed);
    const F32 g = m.gravity;
    const F32 fp = 0.13f * g / m.windSpeed;
    const F32 lo = fp <= 0.5f ? 0.001f : fp - 0.5f;
    const F32 range = (fp + 0.5f) - lo;
    const F32 twoPi = 2.0f * kPi;

    for (S32 i = 0; i < iPS2WATER_WAVES; i++)
    {
        F32 a = 0.0f;
        F32 phi = 0.0f;
        F32 dir = 0.0f;
        F32 omega = 0.0f;
        F32 freq = 0.0f;

        for (S32 tries = 0;; tries++)
        {
            const F32 f = lo + range * Unit(rng);
            phi = kPi * Unit(rng);
            dir = twoPi * Unit(rng);

            const F32 k = (4.0f * kPi * kPi / g) * (f * f);
            omega = sqrtf(g * k);
            freq = 0.15915494f * omega;

            const F32 spectrum = 0.0081f * (g * g) / (powf(twoPi, 4.0f) * powf(freq, 5.0f)) *
                                 expf(-1.25f * powf(fp / freq, 4.0f));
            const F32 c = cosf(0.5f * (dir - m.windDir));
            const F32 s = freq < fp ? 6.97f * powf(freq / fp, 5.0f) :
                                      9.77f * powf(freq / fp, -2.5f);
            const F32 spread = GammaSum(s) * powf(c * c, s) /
                               (2.0f * sqrtf(kPi) * GammaSum(s - 0.5f));
            a = sqrtf(kPi * (kPi * (g * (spectrum * spread))) / (10.0f * (k * freq)));

            if (a * cosf(phi) >= m.amplitudeMin || tries >= 10)
            {
                break;
            }
        }

        const F32 frequency = omega * freq;

        iPs2WaterWave& w = out[i];
        w.amplitude = a * cosf(phi) * m.scaleAmplitude;
        w.phase = a * sinf(phi);
        w.speed = frequency * m.scaleSpeed;

        // convert_wave.
        const F32 len = m.scaleWaveLength / frequency;
        const F32 tw = tileWidth;
        const F32 lx = len * cosf(dir);
        const F32 lz = len * sinf(dir);
        w.fx = fabsf(lx) > 0.001f ? copysignf(fabsf(twoPi / tw * floorf(0.5f + tw / fabsf(lx))), lx) :
                                    0.0f;
        w.fz = fabsf(lz) > 0.001f ? copysignf(fabsf(twoPi / tw * floorf(0.5f + tw / fabsf(lz))), lz) :
                                    0.0f;
    }
}

F32 iPs2WaterWrapPhase(F32 a)
{
    a = fmodf(a + kPi, 2.0f * kPi);
    return (a < 0.0f ? a + 2.0f * kPi : a) - kPi;
}

F32 iPs2WaterMaxHeight(const iPs2WaterWave waves[iPS2WATER_WAVES])
{
    F32 h = 0.0f;

    for (S32 i = 0; i < 4; i++)
    {
        h += waves[i].amplitude;
    }

    return h;
}

void iPs2WaterRenderTriangle(U32* bits, S32 words, S32 stride, F32 Ax, F32 Ay, F32 Bx, F32 By,
                             F32 Cx, F32 Cy)
{
    // Sort by y: lo, mid, hi.
    F32 loY = By, loX = Bx;

    if (Ay <= By)
    {
        loY = Ay;
        loX = Ax;
        Ay = By;
        Ax = Bx;
    }

    F32 hiY = Ay, hiX = Ax;
    F32 mY = loY, mX = loX;
    loY = Cy;
    loX = Cx;

    if (mY <= Cy)
    {
        loY = mY;
        loX = mX;
        mY = Cy;
        mX = Cx;
    }

    if (hiY <= mY)
    {
        const F32 ty = hiY, tx = hiX;
        hiY = mY;
        hiX = mX;
        mY = ty;
        mX = tx;
    }

    S32 row = (S32)loY;
    const S32 rowMid = (S32)mY;
    const S32 rowHi = (S32)hiY;
    U32 flags = 0;
    F32 topDy;

    if (fabsf(loY - mY) <= 0.001f)
    {
        // A flat bottom: lo is its left end.
        flags = 1;

        if (!(loX <= mX))
        {
            const F32 ty = loY, tx = loX;
            loY = mY;
            loX = mX;
            mY = ty;
            mX = tx;
        }

        topDy = mY - hiY;
    }
    else
    {
        topDy = mY - hiY;

        if ((mX - loX) * (hiY - loY) - (hiX - loX) * (mY - loY) > 0.0f)
        {
            // mid and hi trade places, so that lo -> mid is the left edge.
            const F32 ty = mY, tx = mX;
            mY = hiY;
            mX = hiX;
            hiY = ty;
            hiX = tx;
            topDy = mY - hiY;
        }
    }

    if (fabsf(topDy) <= 0.001f)
    {
        flags |= 2;
    }

    if (flags == 3)
    {
        const S32 start = loX <= mX ? (S32)loX : (S32)mX;
        Span(bits, words, row * stride, start, (S32)hiX - start + 1);
        return;
    }

    const F32 iACy = 1.0f / (hiY - loY);
    const F32 ACx = hiX - loX;
    const F32 BCx = hiX - mX;
    const F32 BCy = hiY - mY;

    if (!(flags & 1))
    {
        const F32 dl = (mX - loX) / (mY - loY);
        const F32 dr = ACx * iACy;

        if (row <= rowMid)
        {
            F32 xr = dr * ((F32)row - loY) + loX + 0.0f;
            F32 xl = dl * ((F32)row - loY) + loX + 0.0f;

            do
            {
                const F32 l = Step(xl, dl, mX);
                const F32 r = Step(xr, dr, hiX);
                Span(bits, words, row * stride, (S32)l, (S32)r - (S32)l + 1);
                row++;
                xl = l;
                xr = r;
            } while (row <= rowMid);
        }
    }

    if (!(flags & 2))
    {
        F32 sl, sr, xl, xr, end = hiX;

        if (!(flags & 1))
        {
            if (mY < hiY)
            {
                sl = BCx / BCy;
                xl = sl * ((F32)row - mY) + mX + 0.0f;
                sr = ACx * iACy;
                xr = sr * ((F32)row - loY) + loX + 0.0f;
            }
            else
            {
                sl = (mX - loX) / (mY - loY);
                xl = sl * ((F32)row - loY) + loX + 0.0f;
                sr = BCx / BCy;
                xr = sr * ((F32)row - hiY) + hiX + 0.0f;
                end = mX;
            }
        }
        else
        {
            sl = ACx / (hiY - loY);
            xl = sl * ((F32)row - loY) + loX + 0.0f;
            sr = BCx / BCy;
            xr = sr * ((F32)row - mY) + mX + 0.0f;
        }

        if (row <= rowHi)
        {
            do
            {
                const F32 l = Step(xl, sl, end);
                const F32 r = Step(xr, sr, end);
                Span(bits, words, row * stride, (S32)l, (S32)r - (S32)l + 1);
                row++;
                xl = l;
                xr = r;
            } while (row <= rowHi);
        }
    }
}

bool iPs2WaterTileSetMake(iPs2WaterTileSet* ts, const F32* world, U32 vertexCount,
                          const U32* tris, U32 triCount, F32 tileWidth)
{
    memset(ts, 0, sizeof(*ts));

    if (vertexCount == 0 || !(tileWidth > 0.0f))
    {
        return false;
    }

    F32 minx = world[0], maxx = world[0], minz = world[2], maxz = world[2];

    for (U32 i = 1; i < vertexCount; i++)
    {
        const F32* p = &world[3 * i];
        minx = p[0] < minx ? p[0] : minx;
        maxx = p[0] > maxx ? p[0] : maxx;
        minz = p[2] < minz ? p[2] : minz;
        maxz = p[2] > maxz ? p[2] : maxz;
    }

    const F32 iscale = 1.0f / tileWidth;
    const F32 gx = floorf(minx * iscale);
    const F32 gz = floorf(minz * iscale);
    const F32 ex = ceilf(maxx * iscale);
    const F32 ez = ceilf(maxz * iscale);

    if (!(ex - gx <= 1024.0f && ez - gz <= 1024.0f && gx > -1e6f && gz > -1e6f))
    {
        return false;
    }

    ts->gridx = (S32)gx;
    ts->gridz = (S32)gz;
    ts->sizex = (S32)ex - ts->gridx;
    ts->sizez = (S32)ez - ts->gridz;
    ts->y = world[1];
    ts->stride = (ts->sizex + 31) / 32;

    if (ts->sizex * ts->sizez > (1 << 20) || ts->stride == 0)
    {
        return false;
    }

    ts->words = (ts->sizez + 4) * ts->stride + 2 * ts->stride + 8;
    ts->bits = (U32*)calloc((size_t)ts->words, sizeof(U32));

    if (ts->bits == NULL)
    {
        return false;
    }

    const F32 ox = (F32)ts->gridx;
    const F32 oz = (F32)ts->gridz;

    for (U32 t = 0; t < triCount; t++)
    {
        const U32* v = &tris[3 * t];

        if (v[0] >= vertexCount || v[1] >= vertexCount || v[2] >= vertexCount)
        {
            continue;
        }

        const F32* a = &world[3 * v[0]];
        const F32* b = &world[3 * v[1]];
        const F32* c = &world[3 * v[2]];
        iPs2WaterRenderTriangle(ts->bits, ts->words, ts->stride, a[0] * iscale - ox,
                                a[2] * iscale - oz, b[0] * iscale - ox, b[2] * iscale - oz,
                                c[0] * iscale - ox, c[2] * iscale - oz);
    }

    return true;
}

void iPs2WaterTileSetFree(iPs2WaterTileSet* ts)
{
    free(ts->bits);
    memset(ts, 0, sizeof(*ts));
}

bool iPs2WaterTileSetHas(const iPs2WaterTileSet& ts, S32 x, S32 z)
{
    if (ts.bits == NULL || x < 0 || z < 0 || x >= ts.sizex || z >= ts.sizez)
    {
        return false;
    }

    return (ts.bits[z * ts.stride + (x >> 5)] & (1u << (31 - (x & 31)))) != 0;
}

S32 iPs2WaterTileSetCount(const iPs2WaterTileSet& ts)
{
    S32 n = 0;

    for (S32 z = 0; z < ts.sizez; z++)
    {
        for (S32 x = 0; x < ts.sizex; x++)
        {
            n += iPs2WaterTileSetHas(ts, x, z) ? 1 : 0;
        }
    }

    return n;
}

bool iPs2WaterQuadtreeMake(iPs2WaterQuadtree* qt, const iPs2WaterTileSet& ts, F32 tileWidth)
{
    memset(qt, 0, sizeof(*qt));
    qt->scale = tileWidth;
    qt->planeY = ts.y;
    qt->rootx = ts.gridx;
    qt->rootz = ts.gridz;

    S32 dx = 0, dz = 0;

    for (S32 n = ts.sizex; n > 1; n >>= 1)
    {
        dx++;
    }

    if ((1 << dx) < ts.sizex)
    {
        dx++;
    }

    for (S32 n = ts.sizez; n > 1; n >>= 1)
    {
        dz++;
    }

    if ((1 << dz) < ts.sizez)
    {
        dz++;
    }

    qt->depth = dx > dz ? dx : dz;

    if (qt->depth >= 16)
    {
        return false;
    }

    for (S32 d = 0; d <= qt->depth; d++)
    {
        qt->levels[d] = (U8*)calloc((size_t)1 << (2 * d), 1);

        if (qt->levels[d] == NULL)
        {
            iPs2WaterQuadtreeFree(qt);
            return false;
        }
    }

    // load_tileset.
    U8* leaves = qt->levels[qt->depth];

    for (S32 z = 0; z < ts.sizez; z++)
    {
        for (S32 x = 0; x < ts.sizex; x++)
        {
            if (iPs2WaterTileSetHas(ts, x, z))
            {
                leaves[(z << qt->depth) + x] = 0x19;
            }
        }
    }

    // downsample_level, from the leaves up.
    for (S32 d = qt->depth; d > 0; d--)
    {
        const U8* in = qt->levels[d];
        U8* out = qt->levels[d - 1];
        const S32 n = 1 << (d - 1);

        for (S32 z = 0; z < n; z++)
        {
            for (S32 x = 0; x < n; x++)
            {
                const S32 k = ((2 * z) << d) + 2 * x;
                const U8 a = in[k], b = in[k + 1], c = in[k + (1 << d)], e = in[k + (1 << d) + 1];
                const U32 present = (a & 8) + (b & 8) + (c & 8) + (e & 8);
                out[(z << (d - 1)) + x] =
                    (U8)((a & 0x10 & b & c & e) | (present >> 3) | (a & 8) | (b & 8) | (c & 8) |
                         (e & 8));
            }
        }
    }

    return true;
}

void iPs2WaterQuadtreeFree(iPs2WaterQuadtree* qt)
{
    for (S32 d = 0; d < 16; d++)
    {
        free(qt->levels[d]);
    }

    memset(qt, 0, sizeof(*qt));
}

U8 iPs2WaterClipFlags(const iPs2WaterView& v, F32 x, F32 y, F32 z)
{
    const F32 dx = x - v.pos[0], dy = y - v.pos[1], dz = z - v.pos[2];
    const F32 lx = dx * v.right[0] + dy * v.right[1] + dz * v.right[2];
    const F32 ly = dx * v.up[0] + dy * v.up[1] + dz * v.up[2];
    const F32 lz = dx * v.at[0] + dy * v.at[1] + dz * v.at[2];
    U8 f = 0;

    if (-lx > v.windowX * lz)
    {
        f |= 1;
    }
    else if (lx > v.windowX * lz)
    {
        f |= 2;
    }

    if (ly > v.windowY * lz)
    {
        f |= 4;
    }
    else if (-ly > v.windowY * lz)
    {
        f |= 8;
    }

    if (lz < v.nearZ)
    {
        f |= 0x10;
    }
    else if (lz > v.farZ)
    {
        f |= 0x20;
    }

    return f;
}

S32 iPs2WaterLodFor(F32 dist, F32 lodDistMin, F32 lodScale)
{
    S32 v = (S32)(lodScale * (dist - lodDistMin) + 1.0f);
    S32 lod = 0;

    while (v > 1)
    {
        v >>= 1;
        lod++;
    }

    return lod > 5 ? 5 : lod;
}

S32 iPs2WaterGatherRegions(const iPs2WaterQuadtree& qt, iPs2WaterRegion* out, S32 max,
                           F32 lodDistMin, F32 lodScale, S32 minTess, const iPs2WaterView& view)
{
    if (qt.levels[0] == NULL || qt.levels[0][0] == 0)
    {
        return 0;
    }

    Gather g;
    g.qt = &qt;
    g.out = out;
    g.count = 0;
    g.max = max;
    g.lodDistMin = lodDistMin;
    g.lodScale = lodScale;
    g.minTess = minTess;
    g.view = &view;

    const S32 width = 1 << qt.depth;
    const F32 x0 = (F32)qt.rootx * qt.scale;
    const F32 z0 = (F32)qt.rootz * qt.scale;
    const F32 x1 = x0 + (F32)width * qt.scale;
    const F32 z1 = z0 + (F32)width * qt.scale;
    Corner p[4] = { g.At(x0, z0), g.At(x1, z0), g.At(x0, z1), g.At(x1, z1) };
    S32 lodMax = p[0].lod;

    for (S32 k = 1; k < 4; k++)
    {
        lodMax = p[k].lod > lodMax ? p[k].lod : lodMax;
    }

    if ((p[0].flags & p[1].flags & p[2].flags & p[3].flags) == 0)
    {
        g.Recur(0, 0, 0, g.NearestLod(0, 0, width), lodMax, p);
    }

    return g.count;
}

void iPs2WaterGatherTiles(const iPs2WaterQuadtree& qt, iPs2WaterRegion* regions,
                          F32 lodDistMin, F32 lodScale, bool overfill, const iPs2WaterView& view,
                          iPs2WaterBatchTiles* out)
{
    memset(out->used, 0, sizeof(out->used));
    out->total = 0;
    out->minLod = 5;
    out->maxLod = 0;

    const S32 n = iPs2WaterGatherRegions(qt, regions, iPS2WATER_MAX_REGIONS, lodDistMin,
                                         lodScale, overfill ? 4 : 0, view);

    for (S32 i = 0; i < n; i++)
    {
        const iPs2WaterRegion& r = regions[i];
        S32 lod = r.lod;

        if (r.repeatPower + 3 < lod)
        {
            lod = r.repeatPower + 3;
        }

        if (out->used[lod] >= iPS2WATER_MAX_LOD_TILES)
        {
            continue;
        }

        out->minLod = lod < out->minLod ? lod : out->minLod;
        out->maxLod = lod > out->maxLod ? lod : out->maxLod;

        iPs2WaterLodTile& t = out->tiles[lod][out->used[lod]++];
        t.flags = r.flags;
        t.width = (1 << (5 - lod)) << r.repeatPower;
        t.x = qt.scale * (F32)(S32)(r.gridx + qt.rootx);
        t.z = qt.scale * (F32)(S32)(r.gridz + qt.rootz);
        out->total++;
    }
}

void iPs2WaterLodBlendRange(S32 lod, F32 lodDistMin, F32 lodDistInterval, F32 tileWidth,
                            F32* blendMin, F32* blendMax)
{
    const F32 range = lodDistInterval * (F32)(1 << lod);
    F32 dmin = lod == 0 ? lodDistMin + 0.0f :
                          lodDistMin + lodDistInterval * (F32)(1 << (lod - 1));
    const F32 w = tileWidth <= range ? tileWidth : range;
    dmin = (range * 0.5f + dmin + 0.0f + 0.0f) - w * 0.5f;
    *blendMin = dmin;
    *blendMax = dmin + w;
}

S32 iPs2WaterInstances(const iPs2WaterBatchTiles& bt, S32 lod, F32 tileWidth,
                       iPs2WaterInstance* out, S32 max)
{
    const S32 n = 1 << (5 - lod);
    const S32 chunks = (n + 15) >> 4;
    const F32 dxz = tileWidth / (F32)n;
    const F32 chunkWidth = tileWidth / (F32)chunks;
    S32 count = 0;

    for (S32 i = 0; i < chunks; i++)
    {
        for (S32 j = 0; j < chunks; j++)
        {
            for (S32 k = 0; k < bt.used[lod]; k++)
            {
                const iPs2WaterLodTile& t = bt.tiles[lod][k];
                S32 unit = t.width / chunks;
                const S32 sub = (unit + 15) >> 4;
                const F32 step = dxz * (F32)(unit / sub);
                const F32 x = t.x + (F32)j * chunkWidth;
                unit = unit > iPS2WATER_INSTANCE_CELLS ? iPS2WATER_INSTANCE_CELLS : unit;

                for (S32 m = 0; m < sub; m++)
                {
                    for (S32 q = 0; q < sub; q++)
                    {
                        if (count >= max)
                        {
                            return count;
                        }

                        iPs2WaterInstance& in = out[count++];
                        in.x = (F32)q * step + x + 0.0f;
                        in.z = (F32)m * step + t.z + (F32)i * chunkWidth + 0.0f;
                        in.width = unit;
                        in.ci = i;
                        in.cj = j;
                        in.flags = t.flags;
                    }
                }
            }
        }
    }

    return count;
}

void iPs2WaterFieldCompute(const iPs2WaterWave waves[iPS2WATER_WAVES], F32 tileWidth, S32 n,
                           bool flat, iPs2WaterField* f)
{
    n = n < 1 ? 1 : n > iPS2WATER_FIELD ? iPS2WATER_FIELD : n;
    f->n = n;
    const F32 dxz = tileWidth / (F32)n;

    // heightmap_animate_waves steps each wave's angle by -fx a column and
    // -fz a row; the angle phase - fx x - fz z is split into a row part and
    // a column part, each a sine and cosine, and their sums give the point's
    // (cos(a - b) = cos a cos b + sin a sin b): 2n sines and cosines a wave
    // instead of n^2.
    F32 rc[iPS2WATER_WAVES][iPS2WATER_FIELD], rs[iPS2WATER_WAVES][iPS2WATER_FIELD];
    F32 cc[iPS2WATER_WAVES][iPS2WATER_FIELD], cs[iPS2WATER_WAVES][iPS2WATER_FIELD];

    for (S32 w = 0; w < iPS2WATER_WAVES && !flat; w++)
    {
        const iPs2WaterWave& wv = waves[w];

        for (S32 i = 0; i < n; i++)
        {
            const F32 a = wv.phase - wv.fz * ((F32)i * dxz);
            const F32 b = wv.fx * ((F32)i * dxz);
            rc[w][i] = cosf(a);
            rs[w][i] = sinf(a);
            cc[w][i] = cosf(b);
            cs[w][i] = sinf(b);
        }
    }

    for (S32 i = 0; i < n; i++)
    {
        for (S32 j = 0; j < n; j++)
        {
            F32 h = 0.0f;
            F32 gx = 0.0f;
            F32 gz = 0.0f;

            for (S32 w = 0; w < iPS2WATER_WAVES && !flat; w++)
            {
                const iPs2WaterWave& wv = waves[w];
                // t = a - b with a the row's angle and b the column's.
                const F32 c = rc[w][i] * cc[w][j] + rs[w][i] * cs[w][j];
                const F32 s = rs[w][i] * cc[w][j] - rc[w][i] * cs[w][j];
                h += wv.amplitude * c;
                gx += wv.amplitude * wv.fx * s;
                gz += wv.amplitude * wv.fz * s;
            }

            const S32 k = i * n + j;
            const F32 inv = 1.0f / sqrtf(1.0f + gx * gx + gz * gz);
            f->ay[k] = h;
            f->by[k] = h;
            f->nx[k] = -gx * inv;
            f->ny[k] = inv;
            f->nz[k] = -gz * inv;
        }
    }
}

void iPs2WaterFieldPrune(const iPs2WaterField& in, iPs2WaterField* out)
{
    const S32 n = in.n / 2;
    out->n = n;

    for (S32 i = 0; i < n; i++)
    {
        for (S32 j = 0; j < n; j++)
        {
            const S32 k = i * n + j;
            const S32 s = (2 * i) * in.n + 2 * j;
            out->ay[k] = in.ay[s];
            out->by[k] = in.ay[s];
            out->nx[k] = in.nx[s];
            out->ny[k] = in.ny[s];
            out->nz[k] = in.nz[s];
        }
    }
}

void iPs2WaterFieldLod4Rows(const iPs2WaterField& lod2, iPs2WaterField* lod4)
{
    if (lod2.n != 8 || lod4->n != 2)
    {
        return;
    }

    for (S32 j = 0; j < 2; j++)
    {
        lod4->ay[2 + j] = lod2.ay[2 + j];
        lod4->by[2 + j] = lod2.ay[2 + j];
        lod4->nx[2 + j] = lod2.nx[2 + j];
        lod4->ny[2 + j] = lod2.ny[2 + j];
        lod4->nz[2 + j] = lod2.nz[2 + j];
    }
}

void iPs2WaterFieldDownsample(iPs2WaterField* f)
{
    const S32 n = f->n;
    const S32 m = n - 1;
    const F32* a = f->ay;

    for (S32 i = 0; i < n; i++)
    {
        const S32 r = i * n;
        const S32 up = ((i - 1) & m) * n;
        const S32 dn = ((i + 1) & m) * n;

        for (S32 j = 0; j < n; j++)
        {
            F32 v;

            if (!(i & 1))
            {
                v = (j & 1) ? (a[r + ((j - 1) & m)] + a[r + ((j + 1) & m)]) * 0.5f : a[r + j];
            }
            else
            {
                v = (j & 1) ? (a[dn + ((j - 1) & m)] + a[up + ((j + 1) & m)]) * 0.5f :
                              (a[up + j] + a[dn + j]) * 0.5f;
            }

            f->by[r + j] = v;
        }
    }
}
