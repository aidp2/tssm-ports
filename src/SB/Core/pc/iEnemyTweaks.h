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

// gameplay.spinner_dizzy: a Spinner that has spun this long without a break gets
// dizzy, the stunned state Patrick's stun puts it in.
bool iEnemySpinnerDizzy();
const F32 kEnemySpinnerDizzySeconds = 10.0f;

// Whether the player's current animation is the game's sneak: SpongeBob's
// tiptoe or slow walk, the animations his sneak sound plays with
// (zEntPlayer.cpp: the state's user flags & 0x1e are 2 or 4).
bool iEnemySneakAnim(U32 animUserFlags, bool spongebob);

// Whether a point (dx, dz) from an enemy that faces (atx, atz) is behind it: in
// the half of the ground behind the line through it across its facing.
bool iEnemyIsBehind(F32 dx, F32 dz, F32 atx, F32 atz);

#endif
