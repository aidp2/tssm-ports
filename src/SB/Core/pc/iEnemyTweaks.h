#ifndef IENEMYTWEAKS_H
#define IENEMYTWEAKS_H

#include <types.h>

// Two enemy options of the Enhancements tab's "Gameplay changes" ([gameplay] in
// config.ini), each off by default; off, the enemies act as in the original. The
// game code asks these where the change is made (zNMETypeStdPopper.cpp,
// zNMETypeStdSpinner.cpp), inside #ifdef PLATFORM_PC.

// gameplay.popper_sneak: a Popper that has not noticed the player does not
// notice SpongeBob sneaking up behind it.
bool iEnemyPopperSneak();

// gameplay.spinner_dizzy: a Spinner that has spun iEnemySpinnerDizzySeconds
// without a break gets dizzy, the stunned state Patrick's stun puts it in.
bool iEnemySpinnerDizzy();

// gameplay.spinner_dizzy_seconds: 10 by default; held to the 1 to 60 the
// Enhancements tab offers, so a hand-typed 0 cannot make a Spinner dizzy at once.
const F32 kEnemySpinnerDizzyDefault = 10.0f;
const F32 kEnemySpinnerDizzyMin = 1.0f;
const F32 kEnemySpinnerDizzyMax = 60.0f;
F32 iEnemySpinnerDizzySeconds();

// gameplay.enemy_clouds, in Settings > Display under the frame rate cap: how
// the Foggers' breath and the Slammers' dust follow the frame rate, an
// iCloudPace (iOriginalRate.h). original (once a frame, as 0.9.9: the clouds
// shrink above 60), same_size (the default) or gamecube; an unknown word is
// same_size. Read where the clouds move (zNMEParFXTypeFogBreath.cpp,
// zNMEParFXTypePuffRing.cpp, zNMETypeStdFogger.cpp), so it applies at once.
// Each game's own: in co-op the host's decides the hits, and a guest's only
// shapes its copy of the host's clouds, which hurts nobody.
S32 iEnemyCloudPace();

// Whether the player's current animation is the game's sneak: SpongeBob's
// tiptoe or slow walk, the animations his sneak sound plays with
// (zEntPlayer.cpp: the state's user flags & 0x1e are 2 or 4).
bool iEnemySneakAnim(U32 animUserFlags, bool spongebob);

// Whether a point (dx, dz) from an enemy that faces (atx, atz) is behind it: in
// the half of the ground behind the line through it across its facing.
bool iEnemyIsBehind(F32 dx, F32 dz, F32 atx, F32 atz);

#endif
