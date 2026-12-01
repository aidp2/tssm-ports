// tssm_ps2watertest: the PS2 water's arithmetic (iPs2WaterGrid.h) on its own,
// with made-up meshes and views: no game, no data, no window.
//
//     tssm_ps2watertest
//
// The level numbers (SC02's and B301's masks) come from the shipped meshes
// and are checked in the game's log; here the rules are checked on small
// cases worked out by hand. Exit code 0 when every check passed.

#include "iPs2WaterGrid.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <vector>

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

// A rectangle as two triangles, in world units.
static bool MakeRect(iPs2WaterTileSet* ts, F32 x0, F32 z0, F32 x1, F32 z1, F32 tw)
{
    const F32 v[] = { x0, 5.0f, z0, x1, 5.0f, z0, x1, 5.0f, z1, x0, 5.0f, z1 };
    const U32 t[] = { 0, 1, 2, 0, 2, 3 };
    return iPs2WaterTileSetMake(ts, v, 4, t, 2, tw);
}

static void TestTileSet()
{
    iPs2WaterTileSet ts;
    Check(MakeRect(&ts, 0.0f, 0.0f, 64.0f, 48.0f, 16.0f), "rect: made");
    Check(ts.sizex == 4 && ts.sizez == 3 && ts.gridx == 0 && ts.gridz == 0, "rect: 4 x 3 tiles");
    Check(ts.y == 5.0f, "rect: the plane at the first vertex");
    Check(iPs2WaterTileSetCount(ts) == 12, "rect: every tile in the mask");
    iPs2WaterTileSetFree(&ts);

    // A small triangle inside one tile of a bigger box.
    const F32 v[] = { 0.0f, 1.0f, 0.0f, 64.0f, 1.0f, 64.0f, 37.0f, 1.0f, 21.0f,
                      38.0f, 1.0f, 21.0f, 37.5f, 1.0f, 22.0f };
    const U32 t[] = { 2, 3, 4 };
    Check(iPs2WaterTileSetMake(&ts, v, 5, t, 1, 16.0f), "small: made");
    Check(iPs2WaterTileSetCount(ts) == 1 && iPs2WaterTileSetHas(ts, 2, 1), "small: tile (2, 1) only");
    iPs2WaterTileSetFree(&ts);

    // Negative corners: floor, so -40 .. -8 is tiles -3 .. -1.
    Check(MakeRect(&ts, -40.0f, -40.0f, -8.0f, -8.0f, 16.0f), "neg: made");
    Check(ts.gridx == -3 && ts.sizex == 3 && ts.sizez == 3, "neg: 3 x 3 from -3");
    iPs2WaterTileSetFree(&ts);

    // A row whose span runs past one word: no head, 32 bits of whole words
    // written as two words, then 9 bits.
    U32 bits[8];
    memset(bits, 0, sizeof(bits));
    iPs2WaterRenderTriangle(bits, 8, 3, 0.0f, 0.5f, 20.0f, 0.5f, 40.0f, 0.5f);
    Check(bits[0] == 0xFFFFFFFFu && bits[1] == 0xFFFFFFFFu && bits[2] == 0xFF800000u,
          "span: the whole-word run is twice its length");

    // Writes past the buffer are dropped.
    memset(bits, 0, sizeof(bits));
    iPs2WaterRenderTriangle(bits, 2, 1, 0.0f, 0.5f, 50.0f, 0.5f, 100.0f, 0.5f);
    Check(bits[2] == 0, "span: nothing past the buffer");
}

static void TestQuadtree()
{
    iPs2WaterTileSet ts;
    MakeRect(&ts, 0.0f, 0.0f, 48.0f, 48.0f, 16.0f);
    iPs2WaterQuadtree qt;
    Check(iPs2WaterQuadtreeMake(&qt, ts, 16.0f), "qt: made");
    Check(qt.depth == 2, "qt: 3 x 3 gives depth 2");
    Check(qt.levels[2][0] == 0x19 && qt.levels[2][3] == 0 && qt.levels[2][(2 << 2) + 2] == 0x19,
          "qt: leaves");
    Check(qt.levels[1][0] == 0x1C, "qt: a full parent");
    Check(qt.levels[1][1] == 0x0A, "qt: a parent with two children");
    Check(qt.levels[1][3] == 0x09, "qt: a parent with one child");
    Check(qt.levels[0][0] == 0x0C, "qt: the root");
    iPs2WaterQuadtreeFree(&qt);
    iPs2WaterTileSetFree(&ts);
}

static void LookDown(iPs2WaterView* v, F32 x, F32 y, F32 z)
{
    memset(v, 0, sizeof(*v));
    v->pos[0] = x;
    v->pos[1] = y;
    v->pos[2] = z;
    v->right[0] = -1.0f;
    v->up[2] = 1.0f;
    v->at[1] = -1.0f;
    v->windowX = 1.0f;
    v->windowY = 1.0f;
    v->nearZ = 0.1f;
    v->farZ = 10000.0f;
}

static void TestClipAndLod()
{
    iPs2WaterView v;
    LookDown(&v, 0.0f, 100.0f, 0.0f);
    Check(iPs2WaterClipFlags(v, 0.0f, 0.0f, 0.0f) == 0, "clip: straight ahead");
    Check((iPs2WaterClipFlags(v, 0.0f, 200.0f, 0.0f) & 0x30) == 0x10, "clip: behind the near plane");
    Check(iPs2WaterClipFlags(v, 0.0f, -20000.0f, 0.0f) == 0x20, "clip: past the far plane");
    Check(iPs2WaterClipFlags(v, 300.0f, 0.0f, 0.0f) == 1, "clip: one side");
    Check(iPs2WaterClipFlags(v, -300.0f, 0.0f, 0.0f) == 2, "clip: the other side");
    Check(iPs2WaterClipFlags(v, 0.0f, 0.0f, 300.0f) == 4, "clip: top");
    Check(iPs2WaterClipFlags(v, 0.0f, 0.0f, -300.0f) == 8, "clip: bottom");

    const F32 s = 1.0f / 16.0f;
    Check(iPs2WaterLodFor(0.0f, 0.0f, s) == 0 && iPs2WaterLodFor(15.0f, 0.0f, s) == 0,
          "lod: 0 within one interval");
    Check(iPs2WaterLodFor(16.0f, 0.0f, s) == 1 && iPs2WaterLodFor(47.0f, 0.0f, s) == 1,
          "lod: 1 up to 3 intervals");
    Check(iPs2WaterLodFor(48.0f, 0.0f, s) == 2, "lod: 2 from 3 intervals");
    Check(iPs2WaterLodFor(1e6f, 0.0f, s) == 5, "lod: at most 5");
    Check(iPs2WaterLodFor(5.0f, 10.0f, s) == 0, "lod: 0 before lod_dist_min");

    F32 lo, hi;
    iPs2WaterLodBlendRange(0, 0.0f, 16.0f, 16.0f, &lo, &hi);
    Check(lo == 0.0f && hi == 16.0f, "blend: LOD 0");
    iPs2WaterLodBlendRange(1, 0.0f, 16.0f, 16.0f, &lo, &hi);
    Check(lo == 24.0f && hi == 40.0f, "blend: LOD 1");
    iPs2WaterLodBlendRange(1, 0.0f, 4.0f, 16.0f, &lo, &hi);
    Check(lo == 4.0f && hi == 12.0f, "blend: a range under a tile");
}

// Every mask tile covered exactly once by the regions, none outside it.
static bool CoversMask(const iPs2WaterTileSet& ts, const iPs2WaterRegion* r, S32 n)
{
    std::vector<int> hits((size_t)(ts.sizex * ts.sizez) + 1, 0);

    for (S32 i = 0; i < n; i++)
    {
        const S32 w = 1 << r[i].repeatPower;

        for (S32 z = r[i].gridz; z < r[i].gridz + w; z++)
        {
            for (S32 x = r[i].gridx; x < r[i].gridx + w; x++)
            {
                if (!iPs2WaterTileSetHas(ts, x, z))
                {
                    return false;
                }

                hits[(size_t)(z * ts.sizex + x)]++;
            }
        }
    }

    for (S32 z = 0; z < ts.sizez; z++)
    {
        for (S32 x = 0; x < ts.sizex; x++)
        {
            if (hits[(size_t)(z * ts.sizex + x)] != (iPs2WaterTileSetHas(ts, x, z) ? 1 : 0))
            {
                return false;
            }
        }
    }

    return true;
}

static void TestGather()
{
    static iPs2WaterRegion regions[iPS2WATER_MAX_REGIONS];
    iPs2WaterTileSet ts;
    iPs2WaterQuadtree qt;

    // An L-shaped body: two rectangles.
    const F32 v[] = { 0, 0, 0, 160, 0, 0, 160, 0, 48, 0, 0, 48, 0, 0, 48, 48, 0, 48, 48, 0, 160,
                      0, 0, 160 };
    const U32 t[] = { 0, 1, 2, 0, 2, 3, 4, 5, 6, 4, 6, 7 };
    iPs2WaterTileSetMake(&ts, v, 8, t, 4, 16.0f);
    iPs2WaterQuadtreeMake(&qt, ts, 16.0f);
    Check(qt.depth == 4, "gather: 10 x 10 gives depth 4");

    const F32 spots[][3] = { { 80, 30, 80 }, { 10, 5, 10 }, { 150, 3, 20 }, { 80, 400, 80 } };
    bool covered = true;
    bool someSplit = false;

    for (size_t k = 0; k < sizeof(spots) / sizeof(spots[0]); k++)
    {
        iPs2WaterView view;
        LookDown(&view, spots[k][0], spots[k][1], spots[k][2]);
        view.windowX = view.windowY = 1000.0f; // everything in view
        const S32 n = iPs2WaterGatherRegions(qt, regions, iPS2WATER_MAX_REGIONS, 0.0f,
                                             1.0f / 16.0f, 0, view);

        if (!CoversMask(ts, regions, n))
        {
            covered = false;
            printf("  spot %d: %d regions do not cover the mask once\n", (int)k, (int)n);

            for (S32 i = 0; i < n; i++)
            {
                printf("    (%d, %d) rp %d lod %d\n", regions[i].gridx, regions[i].gridz,
                       regions[i].repeatPower, regions[i].lod);
            }
        }

        someSplit = someSplit || n > 1;
    }

    Check(covered, "gather: no overfill, every mask tile once");
    Check(someSplit, "gather: near views split the tree");

    // Far away, all LOD 5, overfill: one region for the whole tree.
    iPs2WaterView far;
    LookDown(&far, 80.0f, 5000.0f, 80.0f);
    far.windowX = far.windowY = 10.0f;
    S32 n = iPs2WaterGatherRegions(qt, regions, iPS2WATER_MAX_REGIONS, 0.0f, 1.0f / 16.0f, 4, far);
    // The root is not full and 4 + 5 - 5 is not under 4, so its three
    // quadrants with tiles are the regions, past the mask.
    Check(n == 3 && regions[0].repeatPower == 3 && regions[0].lod == 5 && !CoversMask(ts, regions, n),
          "gather: overfill, far: the root's quadrants, past the mask");

    // The same without overfill keeps to the mask.
    n = iPs2WaterGatherRegions(qt, regions, iPS2WATER_MAX_REGIONS, 0.0f, 1.0f / 16.0f, 0, far);
    Check(n > 1 && CoversMask(ts, regions, n), "gather: no overfill, far: the mask only");

    // Out of view: nothing.
    iPs2WaterView away;
    LookDown(&away, 5000.0f, 30.0f, 5000.0f);
    n = iPs2WaterGatherRegions(qt, regions, iPS2WATER_MAX_REGIONS, 0.0f, 1.0f / 16.0f, 0, away);
    Check(n == 0, "gather: out of view, no regions");

    // The batch: LOD at most repeat power + 3, widths in cells.
    static iPs2WaterBatchTiles bt;
    iPs2WaterGatherTiles(qt, regions, 0.0f, 1.0f / 16.0f, true, far, &bt);
    Check(bt.total == 3 && bt.used[5] == 3 && bt.tiles[5][0].width == 8, "tiles: far, LOD 5");

    iPs2WaterView near;
    LookDown(&near, 8.0f, 2.0f, 8.0f);
    near.windowX = near.windowY = 1000.0f;
    iPs2WaterGatherTiles(qt, regions, 0.0f, 1.0f / 16.0f, false, near, &bt);
    bool clamp = true;
    S32 sum = 0;

    for (S32 l = 0; l < iPS2WATER_LODS; l++)
    {
        for (S32 i = 0; i < bt.used[l]; i++)
        {
            const S32 cells = bt.tiles[l][i].width;
            const S32 rp = cells / (1 << (5 - l));
            clamp = clamp && cells == (1 << (5 - l)) * rp && (rp & (rp - 1)) == 0;
            sum += rp * rp;
        }
    }

    Check(bt.minLod == 0 && clamp, "tiles: near, LOD 0 first, widths of whole tiles");
    Check(sum == iPs2WaterTileSetCount(ts), "tiles: near, every mask tile");

    iPs2WaterQuadtreeFree(&qt);
    iPs2WaterTileSetFree(&ts);
}

static void TestInstances()
{
    static iPs2WaterBatchTiles bt;
    static iPs2WaterInstance in[64];
    memset(&bt, 0, sizeof(bt));
    bt.used[0] = 1;
    bt.tiles[0][0].x = 32.0f;
    bt.tiles[0][0].z = 64.0f;
    bt.tiles[0][0].width = 32;
    S32 n = iPs2WaterInstances(bt, 0, 16.0f, in, 64);
    Check(n == 4, "inst: a LOD 0 tile is 2 x 2 chunks");
    Check(in[0].x == 32.0f && in[0].z == 64.0f && in[0].width == 16 && in[0].ci == 0 &&
              in[0].cj == 0,
          "inst: chunk (0, 0)");
    Check(in[1].x == 40.0f && in[1].z == 64.0f && in[1].cj == 1, "inst: chunk (0, 1)");
    Check(in[3].x == 40.0f && in[3].z == 72.0f && in[3].ci == 1 && in[3].cj == 1,
          "inst: chunk (1, 1)");

    memset(&bt, 0, sizeof(bt));
    bt.used[1] = 1;
    bt.tiles[1][0].width = 16 << 2; // 4 x 4 tiles at LOD 1
    n = iPs2WaterInstances(bt, 1, 64.0f, in, 64);
    Check(n == 16 && in[0].width == 16 && in[5].x == 64.0f && in[5].z == 64.0f,
          "inst: a 4 x 4 tile region at LOD 1 repeats the tile");

    memset(&bt, 0, sizeof(bt));
    bt.used[3] = 1;
    bt.tiles[3][0].width = 4 << 1;
    n = iPs2WaterInstances(bt, 3, 16.0f, in, 64);
    Check(n == 1 && in[0].width == 8, "inst: LOD 3, 2 x 2 tiles in one instance");
}

static void TestField()
{
    static iPs2WaterField a, b;
    a.n = 4;

    for (S32 i = 0; i < 16; i++)
    {
        a.ay[i] = (F32)(i * i);
        a.nx[i] = (F32)i;
        a.ny[i] = 1.0f;
        a.nz[i] = 0.0f;
    }

    iPs2WaterFieldDownsample(&a);
    Check(a.by[0] == 0.0f && a.by[2 * 4 + 2] == 100.0f, "down: even samples kept");
    Check(a.by[1] == (0.0f + 4.0f) * 0.5f, "down: odd column, row neighbours");
    Check(a.by[3] == (4.0f + 0.0f) * 0.5f, "down: the row wraps");
    Check(a.by[4] == (0.0f + 64.0f) * 0.5f, "down: odd row, column neighbours");
    // (1, 1): row 2 col 0 and row 0 col 2.
    Check(a.by[5] == (64.0f + 4.0f) * 0.5f, "down: odd/odd, the strips' diagonal");

    iPs2WaterFieldPrune(a, &b);
    Check(b.n == 2 && b.ay[0] == 0.0f && b.ay[1] == 4.0f && b.ay[2] == 64.0f && b.nx[3] == 10.0f,
          "prune: every second sample");

    // LOD 4's second row is LOD 2's first row, samples 2 and 3.
    static iPs2WaterField l2, l3, l4;
    iPs2WaterWave w2[iPS2WATER_WAVES];
    memset(w2, 0, sizeof(w2));
    w2[0].amplitude = 1.0f;
    w2[0].fx = 2.0f * 3.14159265f / 16.0f;
    w2[0].fz = 2.0f * 3.14159265f / 16.0f;
    iPs2WaterFieldCompute(w2, 16.0f, 8, false, &l2);
    iPs2WaterFieldPrune(l2, &l3);
    iPs2WaterFieldPrune(l3, &l4);
    const F32 trueRow1 = l4.ay[2];
    iPs2WaterFieldLod4Rows(l2, &l4);
    Check(l4.ay[0] == l2.ay[0] && l4.ay[1] == l2.ay[4] && l4.ay[2] == l2.ay[2] &&
              l4.ay[3] == l2.ay[3] && l4.ay[2] != trueRow1,
          "lod4: the second row from LOD 2's first");

    iPs2WaterWave w[iPS2WATER_WAVES];
    memset(w, 0, sizeof(w));
    w[0].amplitude = 0.5f;
    w[0].fx = 2.0f * 3.14159265f / 16.0f;
    static iPs2WaterField f;
    iPs2WaterFieldCompute(w, 16.0f, 32, false, &f);
    Check(fabsf(f.ay[0] - 0.5f) < 1e-5f && fabsf(f.ay[16] + 0.5f) < 1e-5f, "field: one cycle a tile");
    Check(fabsf(f.ny[0] - 1.0f) < 1e-5f && f.nx[8] > 0.0f, "field: the normal leans off the slope");

    iPs2WaterFieldCompute(w, 16.0f, 32, true, &f);
    Check(f.ay[5] == 0.0f && f.ny[5] == 1.0f, "field: flat");
}

static void TestWaves()
{
    // Pond_sc02-like values.
    iPs2WaterWaveParams p;
    p.seed = 149;
    p.amplitudeMin = 0.01f;
    p.gravity = 9.8f;
    p.windSpeed = 2.0f;
    p.windDir = 0.5f;
    p.scaleAmplitude = 1.0f;
    p.scaleSpeed = 1.0f;
    p.scaleWaveLength = 1.0f;
    iPs2WaterWave a[iPS2WATER_WAVES], b[iPS2WATER_WAVES];
    iPs2WaterMakeWaves(p, 16.0f, a);
    iPs2WaterMakeWaves(p, 16.0f, b);
    Check(memcmp(a, b, sizeof(a)) == 0, "waves: the same seed gives the same waves");

    bool whole = true;

    for (S32 i = 0; i < iPS2WATER_WAVES; i++)
    {
        const F32 cx = a[i].fx * 16.0f / (2.0f * 3.14159265f);
        const F32 cz = a[i].fz * 16.0f / (2.0f * 3.14159265f);
        whole = whole && fabsf(cx - floorf(cx + 0.5f)) < 1e-3f && fabsf(cz - floorf(cz + 0.5f)) < 1e-3f;
    }

    Check(whole, "waves: whole cycles a tile");
    Check(fabsf(iPs2WaterMaxHeight(a) - (a[0].amplitude + a[1].amplitude + a[2].amplitude +
                                          a[3].amplitude)) < 1e-6f,
          "waves: the bound sums the first four");

    p.seed = 19;
    iPs2WaterMakeWaves(p, 16.0f, b);
    Check(memcmp(a, b, sizeof(a)) != 0, "waves: another seed, other waves");

    Check(fabsf(iPs2WaterWrapPhase(3.5f) - (3.5f - 2.0f * 3.14159265f)) < 1e-5f &&
              fabsf(iPs2WaterWrapPhase(-3.5f) - (-3.5f + 2.0f * 3.14159265f)) < 1e-5f,
          "waves: the phase wraps into [-pi, pi)");
}

int main()
{
    TestTileSet();
    TestQuadtree();
    TestClipAndLod();
    TestGather();
    TestInstances();
    TestField();
    TestWaves();
    printf("ps2watertest: %d checks, %d failed\n", sChecks, sFailures);
    return sFailures == 0 ? 0 : 1;
}
