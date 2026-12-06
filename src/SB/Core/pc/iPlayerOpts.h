#ifndef IPLAYEROPTS_H
#define IPLAYEROPTS_H

#include <types.h>

// PC-only: the Enhancements tab's "Player options", Proboscis-2's suggestions
// (docs/GUI.md, plans PLAN-1.0.0.md). Each is off by default, and off the game
// plays as the original. The settings are read through iGameplayShared.h, which
// answers with a co-op host's while a joiner follows one.
//
//   gameplay.fogger_size     Foggers drawn 0.25 to 4 times their size
//                            (zNMETypeStdFogger.cpp, zNMEFogger_PcApplySize).
//   upgrades.<move>_off      a bought upgrade played as before it was bought,
//                            the save untouched (zEntPlayer.cpp, zEntPlayer_PcPowerUp).
//   upgrades.menu_button     an Upgrades button in the overlay that opens the
//                            game's own upgrade window (gui/iGui.cpp).
//   gameplay.hold_dash       hold gameplay.dash_button to run twice as fast
//                            (zEntPlayer.cpp's run speed).
//
// The dash button keeps its own job. Back: in play, a press of it is held back
// from the game while it is down; let go within kPlayerOptsTapSeconds, the game
// gets the press then (Back still opens the upgrade window); held longer, it was
// a dash only. LB and RB (white and black, which do nothing alone in play) pass
// through to the game, so the combinations made with them (flight's white+black,
// the character switch's tap) still work. No dash starts on LB while the Cheats
// tab's character switch is on LB, nor on Back while LT+RT are down for quick
// death. Out of play (menus, the pause screen, a cutscene, the overlay) the
// button is the game's as before.
//
// Test switches (tools/player_opts_runs.py, tools/coop_test.py --variant settings):
//   TSSM_TEST_OPTSLOG=<n>            every n frames: the word in force, the power-ups as
//                                    saved and as used, the dash, the pause, the player.
//   TSSM_TEST_OPTSSET=<f>:<key>:<v>  at frame f a setting changed, not saved (up to 8).
//   TSSM_TEST_UPGRADES_BUTTON=<f>    at frame f the overlay's Upgrades button.

// The longest press that is still a tap, in seconds.
#define kPlayerOptsTapSeconds 0.3f

// The dash's run-speed scale while it is held.
#define kPlayerOptsDashScale 2.0f

// iPad.cpp, port 0, every frame: the buttons as the game is to see them (`on`
// is XPAD_BUTTON_*, after the binding and before the menus' Back-as-Z). With
// every option off it returns `on` unchanged.
U32 iPlayerOptsPad(U32 on);

// 1, or kPlayerOptsDashScale while the dash is on and its button held in play.
F32 iPlayerOptsDashScale();

// TRUE while hold to dash is in force and its button is the one setting `bit`
// (XPAD_BUTTON_L2: co-op's LB then changes no costume on a long press).
bool iPlayerOptsDashUses(U32 bit);

// FALSE while the dash cannot use LB (the Cheats tab's character switch is on it): the
// tab greys that choice out.
bool iPlayerOptsDashLbOffered();

// TRUE while the game's upgrade window can be asked for: in a level, playing,
// not paused, the player in control.
bool iPlayerOptsUpgradeWindowReady();

// Asks for the game's upgrade window: once the overlay is closed, the game gets
// one press of Back, as from the pad. Dropped when not ready by then.
void iPlayerOptsQueueUpgradeWindow();

// For the overlay: the save's level of a move (PowerUp slot 0 to 7: 0 not learned, 1
// learned, 2 upgrade bought) while a level is played, else -1.
S32 iPlayerOptsBoughtLevel(S32 slot);

#endif
