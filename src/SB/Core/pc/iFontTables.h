#ifndef IFONTTABLES_H
#define IFONTTABLES_H

#include <types.h>

// PC-only: the letter lists of the game's two text fonts, chosen by the font
// pictures that were actually loaded (docs/REGIONS-RESEARCH.md 2.3, change D).
//
// **Why.** Each font is a picture in font.HIP (an 18 x 22 grid, 14 cells a row)
// and a list compiled into the program: character i of the list is drawn from
// cell i (xFont.cpp). The European programs carry other lists than the US one,
// because their pictures have more cells: the German Xbox and GameCube
// pictures add 8 SpongeBob-font cells (and 8 plain ones the German program does
// not list), the Fr/Es/It/Nl Xbox, every European PS2 and the Fr/Nl GameCube
// pictures add 13 to each font. The US list on a European picture draws the
// wrong glyphs ("WÄHLEN" as "WÚHLEN") or none (Spanish and Italian letters).
//
// **Which list.** The one the disc that shipped the picture uses, read from the
// picture itself: a picture whose added cells are drawn gets that family's
// lists, one with none of them drawn (US, UK) keeps the US lists the decomp
// has, untouched. Each font is judged by its own picture. The language is not
// asked: a language follows its disc's picture, and the lists follow the
// picture. A picture that fits no family (a mod's) keeps the US lists, and the
// log says so. The discs' own gaps stay: what a list leaves out is not drawn
// there either (REGIONS-RESEARCH 2.3, "Gaps on the PAL discs themselves").

enum iFontFamily
{
    IFONT_FAMILY_US,      // US, UK: the decomp's own lists
    IFONT_FAMILY_DE,      // the German Xbox and GameCube programs
    IFONT_FAMILY_EU4,     // Xbox Fr/Es/It/Nl, every European PS2, GameCube Fr/Nl
    IFONT_FAMILY_UNKNOWN  // fits none: the US lists, logged
};

enum
{
    // Cells the test looks at: the US lists end at 84 (SpongeBob) and 117
    // (plain), the European ones add up to 130.
    IFONT_CELLS = 154
};

// The family a picture belongs to, from which of its cells are drawn
// (drawn[i] non-zero: cell i has ink; `count` cells were looked at). `title`:
// the SpongeBob font (font1_sb), else the plain one (font_sb).
iFontFamily iFontFamilyOf(bool title, const U8* drawn, S32 count);

// The list a family uses for that font: a NUL-terminated string in the game's
// one-byte characters. NULL: keep the program's own (the US list).
const char* iFontList(bool title, iFontFamily family);

// For the log: how many of the cells each family adds are drawn, as
// "72-79: 8 of 8, 80-84: 5 of 5".
void iFontDescribeCells(bool title, const U8* drawn, S32 count, char* out, S32 size);

// "US", "German", "Fr/Es/It/Nl", "unknown": for the log.
const char* iFontFamilyName(iFontFamily family);

#endif
