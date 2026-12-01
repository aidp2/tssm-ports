#ifndef IGAMEPLAY_H
#define IGAMEPLAY_H

#include "types.h"

// The Enhancements tab's "Gameplay changes" ([gameplay] in config.ini). Each is
// off by default, and off the game plays as the original.

// gameplay.manliness_max: the Manliness Points cap is the most the game's
// 32-bit counter holds instead of 99,999, and the HUD shows new points at once
// instead of counting up to them.
BOOL iGameplayManlinessMax();

// The cap: 99,999 (the game's own) or, with manliness_max on, 4,294,967,295.
U32 iGameplayManlinessCap();

// cur + points * multiplier, never below 0 or above the cap. points is the
// game's U32 argument, which its events also use for a negative amount (an
// S32 passed through), so it is read as signed.
U32 iGameplayManlinessAdd(U32 cur, U32 points, U32 multiplier);

// points * multiplier, stopping at the cap.
U32 iGameplayManlinessSet(U32 points, U32 multiplier);

// gameplay.slide_drive_health: the sliding and driving levels' health is the
// most health SpongeBob or Patrick has on foot (3 to 6, upgrades and the
// health cheat included) instead of 3.
BOOL iGameplaySlideDriveHealth();

// The sliding and driving levels' health: 3, or with slide_drive_health on
// the larger of SpongeBob's and Patrick's maximum health (3 to 6).
U32 iGameplaySlideDriveMaxHealth();

// Sets the sliding/driving character's maximum health from the above, and
// lowers its health to that if it is over. Called where the game resets
// health, so a change takes effect when a level starts or restarts.
void iGameplaySyncSlideDriveHealth();

#endif
