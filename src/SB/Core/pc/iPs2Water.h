#ifndef IPS2WATER_H
#define IPS2WATER_H

#include <types.h>

#include <rwcore.h>
#include <rpworld.h>

// PC only, compiled with the game units: the PS2 release's water surface, as
// [extras] water = ps2 in SC02 and B301, and the default sea for B301 with
// PS2 files. It uses the Xbox water's bodies, facade lists and targets, which
// iXboxWater.cpp keeps running; the surface, the level of detail and the
// bodies' visibility are the PS2's. Elsewhere ps2 is the Xbox water.
//
// Each water.ini section gives 12 waves; their sum is sampled after every
// update of their phases (xWaterUpdate) into one periodic height field a
// tile wide (the scene's waterTileWidth: 16 in SC02, 64 in B301). A body's
// tiles are the ones its mesh's triangles cover;
// a quadtree over them is cut every frame into regions with a level of
// detail by distance (32 cells a tile side down to 1), drawn as instances of
// up to 16x16 cells (iPs2WaterGrid.h). A body that allows overfill (B301)
// lets far, coarse regions cover tiles past the mesh. Each vertex gets the
// PS2's per-vertex lighting, Fresnel weight, distance blend into the next
// coarser level, and two texture coordinates: one into the refraction target
// (drawn opaque, tinted) and one into the reflection target (added on top).
//
// A body starts visible when its asset's flags have bit 0 (SC02's do;
// B301's is shown by its dispatcher's Visible at SceneBegin), and the
// Visible and Invisible events show and hide it. A body that is hidden or
// has no tile in view draws neither its targets nor its surface.
//
// Both targets are drawn from the scene's camera with its view window
// widened by 1.05 and 1.2, the refraction with a near plane of 0.2; the
// surface's target coordinates are in that widened window.
//
// It runs with the Xbox files and with the PS2 files (whose plat.HIP has none
// of the Xbox water's bump frames; the surface reads none). The GameCube files
// have no water body, so they keep the GameCube water.
//
// The surface leaves the frame's alpha (the glow's mask) as the scene has it.
// On the PS2 the refraction target's alpha bit is clear where the water is
// (its facades are drawn with alpha writes masked) and the reflection writes
// a few 128ths at most, so the PS2's water adds about nothing to the glow.
//
// The vertices are made on the CPU each frame and drawn through Im3D (two or
// three passes a flush, the third only where the reflection can pass 1).
//
// Environment, for tests:
//   TSSM_PS2WATER_DEBUG=flat     no waves (a flat surface)
//   TSSM_PS2WATER_DEBUG=refract  the refraction pass alone
//   TSSM_PS2WATER_DEBUG=reflect  the reflection pass alone (on black)
//   TSSM_PS2WATER_DEBUG=lod      the refraction tinted by level of detail
//                                (red, yellow, green, cyan, blue, magenta
//                                from LOD 0)
//   TSSM_PS2WATER_DEBUG=time     the CPU time of the surfaces, logged every
//                                600 surfaces drawn

// xWaterScenePrepare: whether the PS2 surface will take this scene (the
// setting, a level with PS2 water, water.ini read). It needs none of the Xbox
// water's bump frames, which the PS2 files lack.
bool iPs2WaterWanted(U32 sceneID);

// xWaterSceneInit, once the Xbox water is active: whether the PS2 surface
// takes this scene (the setting, the scene, water.ini), with the scene's
// waterTileWidth. Logs one line.
void iPs2WaterSceneInit(U32 sceneID, F32 tileWidth);

// Whether the PS2 surface is drawn in this scene.
bool iPs2WaterOn();

// xWaterAddBody: the body `index`'s tiles from its world-space mesh, its
// motion (the water.ini section whose name hashes to `motion`) and its
// asset's flags (bit 0 visible, bit 1 no overfill).
void iPs2WaterAddBody(S32 index, const F32* world, U32 vertexCount, const RpTriangle* tris,
                      U32 triCount, U32 motion, U32 flags);

// xWaterSetBodyVisibility: the body object's visible (iXboxWater.h), at
// setup, at reset and on its Visible and Invisible events.
void iPs2WaterSetVisible(S32 index, bool visible);

// xWaterUpdate: the waves' phases.
void iPs2WaterUpdate(F32 dt);

// xWaterRender's first half, for the scene's camera: every visible body's
// regions and tiles, then the height fields for the levels they use. Before
// the targets and surfaces that use them.
void iPs2WaterGather(RwCamera* cam);

// Whether body `index` draws this frame (visible, a tile in view at the last
// gather): its targets and surface are drawn only then.
bool iPs2WaterBodyDrawn(S32 index);

// Whether the player at `pos` is drawn into body `index`'s refraction target:
// inside the body's bound (grown by 1) and below its plane + 1.
bool iPs2WaterPlayerInRefraction(S32 index, const F32* pos);

// The targets' cameras: the scene camera's view window times windowScale
// (1.05, 1.2), and the refraction's near plane (0.2).
void iPs2WaterTargetCamera(F32* windowScale, F32* refractNear);

// The surface of body `index`, inside the scene's camera, from the body's two
// target textures.
void iPs2WaterDrawSurface(S32 index, RwCamera* cam, RwTexture* refract, RwTexture* reflect);

// setup_all, before the bodies are added again.
void iPs2WaterClearBodies();

void iPs2WaterSceneExit();

#endif
