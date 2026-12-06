#ifndef IDRAWDIST_H
#define IDRAWDIST_H

#include <types.h>

// video.draw_distance: how far away the game keeps drawing things. Original is
// the console's distances; the others multiply the render-side ones. Read at
// each use, so a change applies at once.
//
// What it scales (docs/RENDERING.md, "Draw distance"):
//   - zLOD.cpp: the distance a model stops drawing (flag 0x400 and the fade
//     before it, FadeStart/FadeEnd) and swaps to a lower LOD model;
//   - zEntSimpleObj.cpp: its own copy of those for the static props;
//   - zEntPickup.cpp: the pickups' own 50 (100) unit render range;
//   - iCamera.cpp: the main camera's far plane, in a level without fog.
// What it leaves alone: the sky (iDrawDistIsSky), which keeps the console's distances and far
// plane at every setting; the update cull (zScene.cpp, the same table's distance
// is where things stop thinking), NPCs, pickups and animated props in zLOD
// (game code reads their 0x400 flag), particles and other effects with a cull
// distance of their own, and fog: in a fogged level the far plane is the fog's
// end and stays there.

enum iDrawDistLevel
{
    iDRAWDIST_ORIGINAL,
    iDRAWDIST_1_5X,
    iDRAWDIST_2X,
    iDRAWDIST_3X,
    iDRAWDIST_4X,
    iDRAWDIST_FAR,
    iDRAWDIST_COUNT
};

// The setting, parsed and held to this platform's limit (iDrawDistMaxLevel).
iDrawDistLevel iDrawDistCurrent();

// The multiplier for distances: 1 at Original, and at Far one large enough
// that only the far plane or fog ends the view.
F32 iDrawDistScale();

// The far plane for the main camera in a level without fog, from the game's
// own (400): never more than 4 times it.
F32 iDrawDistFarClip(F32 farClip);

// The config words ("original", "1.5x" ... "far"), the overlay's labels, and
// the word for a value. A word it does not know is Original, with *ok false.
const char* iDrawDistName(iDrawDistLevel level);
const char* iDrawDistLabel(iDrawDistLevel level);
iDrawDistLevel iDrawDistParse(const char* value, bool* ok);

// Whether an entity (by its asset ID) is sky the game draws as scenery: drawn at the console's
// distances and clipped at the console's far plane at every setting. The sky domes
// (xSkyDome.cpp) have their own far plane and no distance, so they are left out. Its depth is
// written against the game's plane, so scenery somewhat behind it can show through (RENDERING.md).
bool iDrawDistIsSky(U32 id);

// The farthest this platform offers: 1.5x on the 3DS, Far elsewhere.
iDrawDistLevel iDrawDistMaxLevel();

// The length of the alpha model list (xModelBucket.cpp) for a level whose own is `original`.
// Only `original` entries are used at Original. On the 3DS it is read at the level's load: the
// list is the console's unless the setting is on then.
S32 iDrawDistAlphaModels(S32 original);

#endif
