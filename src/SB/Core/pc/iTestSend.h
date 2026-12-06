#ifndef ITESTSEND_H
#define ITESTSEND_H

#include <types.h>

// PC-only test aid for unattended runs (iCapture.cpp's frame hook calls it):
//
//   TSSM_TEST_SEND=<frame>:<name>[:<event>][,...]
//                  at that frame, the game's own event (a number from
//                  xEvent.h, eEventRun (18) when not given) to the current
//                  scene's object with that name, as a link in the level
//                  would send it. E.g. 1200:AUTOSAVE_DONE_SCRIPT starts the
//                  end of SC02, DE02 or GG02 (BB01: 700): the level's story
//                  movie, then the next level. Logged ("tssm: test: ...").
//
//   TSSM_TEST_PRESS=<frame>:<name>:<mask>[:force][,...]
//                  at that frame, the game's own press of the button with
//                  that name with the attack bits <mask> (hex, zEntButton.h's
//                  buttonActFlags: 0x8 the SpongeBowl, 0x40 a throw), as the
//                  player's attack presses it (zEntButton_Press: co-op's
//                  press claim included). With "force", only a co-op guest's
//                  claim of that press is sent to the host, whatever this
//                  game's own button is doing (docs/MULTIPLAYER.md 15.5).
//
// Compiled with the game units, because it calls game code. Nothing happens
// unless the variable is set.
void iTestSendFrame(S32 frame);

#endif
