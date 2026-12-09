#ifndef IENEMYTEST_H
#define IENEMYTEST_H

#include <types.h>

// PC-only debug log for the enemy options (iEnemyTweaks.h), run from the
// capture hook like iTestEvents.h's:
//
//   TSSM_TEST_NMELOG=<n>    every n frames, and on any frame one changes what it
//                           is doing, logs the scene's Poppers, Spinners and
//                           Mervyns ("tssm: test: frame 900: t 15.012 popper 1A2B3C4D
//                           normal at (x, y, z) facing (x, z) player 12.50 away
//                           behind"), after a line with the player's animation,
//                           its user flags and whether that is the sneak. t is
//                           the frames' measured times added up, in seconds.
//
// The hook runs only when another capture or test variable is set (TSSM_INPUT,
// TSSM_CAPTURE_FRAMES, TSSM_TEST_PLACE, ...).
void iEnemyTestFrame(S32 frame);

#endif
