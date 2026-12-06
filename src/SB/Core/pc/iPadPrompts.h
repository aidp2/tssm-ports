#ifndef IPADPROMPTS_H
#define IPADPROMPTS_H

#include <types.h>

#include "iPadLayout.h"

struct iPadHostState;

// PC-only: keeping the game's button prompts true.
//
// **How a prompt is drawn.** Every button prompt is xtextbox markup in a TEXT
// asset. A move's prompt includes a picture by name -- button_spinattack_text
// is `{i:button_picture_04}` on the Xbox disc -- and the picture is
// `{tex:pad_button4;...}`, a 32x32 texture in font.HIP. Nothing draws a
// button any other way.
//
// **Two things can make one false, and this fixes both without touching the
// game code or the player's files:**
//
//   1. The move layout (iPadLayout.h). Under the gamecube layout the six move
//      prompts the Xbox disc points at X or B must point at the other one.
//      Those six TEXT assets hold exactly `{i:button_picture_0N}`; the digit is
//      rewritten in place in memory, which keeps the length and needs no
//      allocation. They are looked up with xSTFindAsset, the same way the text
//      box finds them.
//
//   2. The device. The pictures are an Xbox pad's, which is wrong for a
//      keyboard, a PlayStation, Switch or GameCube pad, or a rebound button.
//      The pad_button textures' rasters are swapped for ones this file draws:
//      the key's name on a keycap, the PlayStation's shapes, the Switch's, the
//      3DS's and GameCube's letters -- chosen through the BINDING, so a rebound button
//      draws what now presses it. input.button_icons picks the set; auto
//      follows the device last used. The Xbox set on an Xbox pad with the
//      default rows changes nothing. The GameCube release's font.HIP has
//      GameCube pictures in the same slots: with it, the gamecube set uses
//      them and the xbox set is drawn instead.
//
//   3. The verb. The Xbox disc says "Pull RT to talk"; with a key, a
//      GameCube pad's R or the Switch's or 3DS's ZR, it says "Press".
//      push_trigger_text is rewritten in place when the longer word fits the
//      asset.
//
//   4. On the Switch and the 3DS (iPadPrintedSet), the few sentences that
//      spell a button out instead of drawing it: TR02's race, which kept the
//      PlayStation 2's "Press X ... L1", says B and ZR, and on the Switch
//      "Press the START button" says +.
//
// All are re-applied every half second and whenever the layout, the bindings
// or the device change, because a level load brings in fresh copies.

// Once per frame, from iPadUpdate for port 0.
void iPadPromptsUpdate(const iPadHostState* host);

// Puts every raster back and frees the drawn ones.
void iPadPromptsShutdown();

// input.button_icons: "auto", "xbox", "playstation", "switch", "gamecube",
// "3ds", "keyboard" or "off".
void iPadPromptsSetIcons(const char* choice);
const char* iPadPromptsIconsChoice();

// The set being drawn right now ("keyboard", "playstation", ...), or NULL when
// the disc's own glyphs are showing.
const char* iPadPromptsActiveSet();

// Forget what was applied, so the next update re-applies everything (after a
// rebinding).
void iPadPromptsInvalidate();

// The raster the disc gives a texture: a pad_button texture's own when this
// file has swapped in another, otherwise the texture's raster. For a texture
// used as something other than a prompt (TT01's disco spotlights use
// pad_button1 as their flare, zSpotlight.cpp), which keeps the disc's picture.
struct RwTexture;
struct RwRaster;
RwRaster* iPadPromptsDiscRaster(RwTexture* texture);

// ---------------------------------------------------------------------------
// The pieces, for the tests.

// The six move prompts, by the name their TEXT asset has.
struct iPadPromptMove
{
    const char* name;
    // The digit the Xbox disc has, '3' (pad_button3, B) or '4' (pad_button4, X).
    char xbox;
};
extern const iPadPromptMove kPadPromptMoves[];
extern const S32 kPadPromptMoveCount;

// Rewrites one move prompt's text for `layout`. `text` is the asset's string
// (after the length word), `size` the bytes it may use. TRUE if it changed.
// `ps2Disc`: in the PS2 disc's numbering of the pictures (below) rather than
// the Xbox's.
S32 iPadPromptsPatchMove(const iPadPromptMove& move, char* text, U32 size, iPadLayoutKind layout,
                         bool ps2Disc = false);

// The PS2 release's font.HIP has the PS2's pictures in the same slots:
// cross, square, triangle and circle in pad_button1-4, then L1, R1, L2, R2,
// START, SELECT and the two sticks, each in the slot of its own name. Its move
// prompts number them so: a move the Xbox disc shows with picture 2 (Y) the
// PS2's shows with 3 (triangle), 3 (B) with 4 (circle) and 4 (X) with 2
// (square) -- the same button by position. While the port draws or picks the
// pictures (any input.button_icons but off) the PS2 prompts are given the
// Xbox's numbers, so every prompt reads one slot per binding row as on the
// other discs; with off they keep the PS2 disc's own. These are the moves that
// differ: kPadPromptMoves and these three, which no layout changes.
extern const iPadPromptMove kPadPromptPS2Moves[];
extern const S32 kPadPromptPS2MoveCount;

// The PS2 disc's picture number for the Xbox disc's ('2'-'4'), and back.
char iPadPromptsPS2Digit(char xbox);

// "Pull" <-> "Press" (and lower case) in push_trigger_text, in place when it
// fits `capacity` (the bytes after the length word), updating the length.
// TRUE if it changed.
S32 iPadPromptsPatchVerb(U32* len, char* text, U32 capacity, bool press);

// Replaces the first `from` in `text` with `to`, in place, when the result
// fits `capacity` (the bytes after the length word), updating the length.
// TRUE if it changed. For the Switch's names in sentences that spell a button
// out ("Press the START button").
S32 iPadPromptsPatchWords(U32* len, char* text, U32 capacity, const char* from, const char* to);

// Which XPAD bits a pad_button texture's picture stands for on the Xbox disc,
// by texture name; 0 for a name that is not a prompt picture.
U32 iPadPromptsTextureBits(const char* name);

// The label a glyph set draws for the input that `row` (a kPadBindButtons
// name) is bound to, or NULL when it keeps the disc's picture. For the tests
// and the input test.
const char* iPadPromptsLabelFor(const char* set, const char* row);

// A button's name in text, as the player's glyphs show it: `row` (a kPadBindButtons
// name, "a", "white", "back") by what it is bound to, in the set being drawn
// ("Square" with PlayStation glyphs for the Xbox's X, "Q" for a key, "Z+L" for a
// chord); with input.button_icons = off, in the disc's own pad's names. NULL when it
// cannot be named (unbound, or no such row): the caller keeps its own name. For the
// Cheats tab (iCheatsButtonText).
const char* iPadPromptsButtonText(const char* row);

// Whose pictures the loaded font.HIP has: the GameCube release's (true) or the
// Xbox's. Found from the font's own package when its pictures load; set here by
// the input test. On the GameCube font the gamecube set is the one that keeps
// the disc's pictures, and the xbox set draws its own.
void iPadPromptsSetGameCubeFont(bool gamecube);

// The same for the PS2 release's font.HIP: the playstation set keeps its
// pictures and the others are drawn.
void iPadPromptsSetPS2Font(bool ps2);

#endif
