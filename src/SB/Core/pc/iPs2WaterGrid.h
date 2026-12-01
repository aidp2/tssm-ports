#ifndef IPS2WATERGRID_H
#define IPS2WATERGRID_H

#include <types.h>

// PC-only: the arithmetic of the PS2 release's water surface (iPs2Water.h),
// with no game headers, so tests/ps2watertest.cpp can check it alone. Names
// follow the PS2 build's symbols.
//
//   - Waves: 12 per water.ini section, drawn from the section's seed with the
//     game's MT19937, then snapped to whole cycles a tile (iPs2WaterMakeWaves).
//   - Tile set: the body mesh's triangles rasterised into one bit per tile,
//     row by row, as the PS2 does it (iPs2WaterTileSet).
//   - Quadtree over the tile set; every frame its nodes become regions, each
//     with a level of detail from its distance to the camera, split where the
//     LOD changes or the view's edge crosses it (iPs2WaterGatherRegions).
//   - Regions become tile instances of up to 16x16 cells per LOD
//     (iPs2WaterGatherTiles, iPs2WaterInstances).
//   - The height field covers one tile and is periodic; LOD l has 2^(5-l)
//     samples a side, every second sample of the level below. By is the next
//     coarser level's interpolation of Ay, for the distance blend.

enum
{
    iPS2WATER_WAVES = 12,
    iPS2WATER_LODS = 6, // 0 (32 cells a tile side) .. 5 (1 cell)
    iPS2WATER_FIELD = 32, // samples a side at LOD 0
    iPS2WATER_MAX_REGIONS = 0x1000,
    iPS2WATER_MAX_LOD_TILES = 128, // per LOD per body
    iPS2WATER_INSTANCE_CELLS = 16 // a tile instance draws up to 16x16 cells
};

struct iPs2WaterWave
{
    F32 amplitude;
    F32 phase;
    F32 speed;
    F32 fx;
    F32 fz;
};

struct iPs2WaterWaveParams
{
    S32 seed;
    F32 amplitudeMin;
    F32 gravity;
    F32 windSpeed;
    F32 windDir; // radians
    F32 scaleAmplitude;
    F32 scaleSpeed;
    F32 scaleWaveLength;
};

// xWaterAddMotion's 12 waves for a tile width.
void iPs2WaterMakeWaves(const iPs2WaterWaveParams& p, F32 tileWidth,
                        iPs2WaterWave out[iPS2WATER_WAVES]);

// A phase wrapped into [-pi, pi).
F32 iPs2WaterWrapPhase(F32 a);

// The bounding height: the sum of the first four waves' amplitudes (the
// PS2's loop covers four).
F32 iPs2WaterMaxHeight(const iPs2WaterWave waves[iPS2WATER_WAVES]);

// xWaterTileSet: a bit per tile, rows of whole 32-bit words (bit 31 of a word
// is its first column), over the mesh's world XZ bounds in tiles.
struct iPs2WaterTileSet
{
    S32 gridx; // in tiles
    S32 gridz;
    S32 sizex;
    S32 sizez;
    F32 y; // the plane: the world y of the mesh's first vertex
    S32 stride; // words a row
    S32 words; // allocated: sizez * stride and some slack for the spill
    U32* bits; // malloc'd
};

// From world-space vertices (x, y, z) and triangles (three vertex indices
// each). False (and nothing allocated) for no vertices or a box over
// 1 << 20 tiles.
bool iPs2WaterTileSetMake(iPs2WaterTileSet* ts, const F32* world, U32 vertexCount,
                          const U32* tris, U32 triCount, F32 tileWidth);
void iPs2WaterTileSetFree(iPs2WaterTileSet* ts);
bool iPs2WaterTileSetHas(const iPs2WaterTileSet& ts, S32 x, S32 z);
S32 iPs2WaterTileSetCount(const iPs2WaterTileSet& ts); // the set bits

// triangle_render_1bit: one triangle, in tile units relative to the set's
// corner, into the bits (exposed for the tests). `words` is the buffer's
// size: the PS2 writes past a row's end (and past the set) for some spans;
// those writes land in the rows after it, and past the buffer are dropped.
void iPs2WaterRenderTriangle(U32* bits, S32 words, S32 stride, F32 ax, F32 ay, F32 bx, F32 by,
                             F32 cx, F32 cy);

// tile_quadtree: levels[d] has 2^d x 2^d bytes; a leaf in the set is 0x19; a
// parent has 0x10 when all four children have it, 0x08 when any child is
// present, and the count of present children in the low bits.
struct iPs2WaterQuadtree
{
    S32 depth;
    S32 rootx; // in tiles
    S32 rootz;
    F32 scale; // the tile width
    F32 planeY;
    U8* levels[16];
};

bool iPs2WaterQuadtreeMake(iPs2WaterQuadtree* qt, const iPs2WaterTileSet& ts, F32 tileWidth);
void iPs2WaterQuadtreeFree(iPs2WaterQuadtree* qt);

// The view for the gather: the camera's frame (right, up, at), its view
// window (already widened), near and far planes. A point's clip flags have
// one bit per frustum plane it is outside of (at most one of each opposite
// pair): 1/2 the two side planes, 4/8 top/bottom, 0x10 near, 0x20 far.
struct iPs2WaterView
{
    F32 pos[3];
    F32 right[3];
    F32 up[3];
    F32 at[3];
    F32 windowX;
    F32 windowY;
    F32 nearZ;
    F32 farZ;
};

U8 iPs2WaterClipFlags(const iPs2WaterView& v, F32 x, F32 y, F32 z);

// floor(log2((int)(scale * (dist - dmin) + 1))), 0..5.
S32 iPs2WaterLodFor(F32 dist, F32 lodDistMin, F32 lodScale);

struct iPs2WaterRegion
{
    U8 lod;
    U8 repeatPower; // the node's level above the leaves: 2^rp tiles a side
    U8 flags; // bit 0: partly outside the view
    U16 gridx; // in tiles from the root
    U16 gridz;
};

// tile_quadtree::gather_regions. minTess is 4 for a body that allows
// overfill, else 0. Returns the region count (at most `max`).
S32 iPs2WaterGatherRegions(const iPs2WaterQuadtree& qt, iPs2WaterRegion* out, S32 max,
                           F32 lodDistMin, F32 lodScale, S32 minTess, const iPs2WaterView& view);

struct iPs2WaterLodTile
{
    F32 x;
    F32 z;
    S32 width; // in cells of its LOD
    U32 flags;
};

struct iPs2WaterBatchTiles
{
    S32 used[iPS2WATER_LODS];
    S32 total;
    S32 minLod; // 5 and 0 when none
    S32 maxLod;
    iPs2WaterLodTile tiles[iPS2WATER_LODS][iPS2WATER_MAX_LOD_TILES];
};

// gather_batch_tiles: the regions by LOD (a region's LOD at most its repeat
// power + 3), up to 128 a LOD. `regions` is scratch of
// iPS2WATER_MAX_REGIONS.
void iPs2WaterGatherTiles(const iPs2WaterQuadtree& qt, iPs2WaterRegion* regions,
                          F32 lodDistMin, F32 lodScale, bool overfill, const iPs2WaterView& view,
                          iPs2WaterBatchTiles* out);

// get_lod_blend_range: the distances over which LOD `lod` blends into the
// next coarser one.
void iPs2WaterLodBlendRange(S32 lod, F32 lodDistMin, F32 lodDistInterval, F32 tileWidth,
                            F32* blendMin, F32* blendMax);

// One drawn instance: `width` x `width` cells from (x, z), sampling the field
// from chunk (ci, cj): vertex (a, b) reads sample ((ci * 16 + a) mod n,
// (cj * 16 + b) mod n) and sits at (x + b * dxz, z + a * dxz).
struct iPs2WaterInstance
{
    F32 x;
    F32 z;
    S32 width;
    S32 ci;
    S32 cj;
    U32 flags;
};

// render_tile_lod's instances for one LOD of a batch, in the PS2's order.
// Returns the count (at most `max`).
S32 iPs2WaterInstances(const iPs2WaterBatchTiles& bt, S32 lod, F32 tileWidth,
                       iPs2WaterInstance* out, S32 max);

// One LOD's periodic field over a tile: n x n samples (row = z), height Ay,
// its blend target By, and the normal.
struct iPs2WaterField
{
    S32 n;
    F32 ay[iPS2WATER_FIELD * iPS2WATER_FIELD];
    F32 by[iPS2WATER_FIELD * iPS2WATER_FIELD];
    F32 nx[iPS2WATER_FIELD * iPS2WATER_FIELD];
    F32 ny[iPS2WATER_FIELD * iPS2WATER_FIELD];
    F32 nz[iPS2WATER_FIELD * iPS2WATER_FIELD];
};

// The sum of the waves at n x n points a tile apart by tileWidth / n; By = Ay.
void iPs2WaterFieldCompute(const iPs2WaterWave waves[iPS2WATER_WAVES], F32 tileWidth, S32 n,
                           bool flat, iPs2WaterField* f);

// prune_odds: every second sample of `in` (n / 2 a side); By = Ay.
void iPs2WaterFieldPrune(const iPs2WaterField& in, iPs2WaterField* out);

// LOD 4 (2 x 2 samples): prune_odds writes its rows 4 floats apart, but the
// field is read 2 apart, so its second row is the two floats after the first,
// which hold what the same buffer had before: LOD 2's first row, samples 2
// and 3, when LOD 2 was made this frame (the finest LOD in view at most 2).
// Ay and the normal; By follows from Ay.
void iPs2WaterFieldLod4Rows(const iPs2WaterField& lod2, iPs2WaterField* lod4);

// downsample_mesh: By from Ay -- odd samples replaced by their neighbours'
// average along the row or column, odd/odd ones by the two on the diagonal
// the strips' triangles share.
void iPs2WaterFieldDownsample(iPs2WaterField* f);

#endif
