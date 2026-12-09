// tssm_fonttablestest: which letter lists the two text fonts get from the cells
// their pictures have drawn (iFontTables.h), on made-up cell maps: no game, no
// data, no window.
//
//     tssm_fonttablestest
//
// That a US or UK picture keeps the decomp's lists; that the German and the
// Fr/Es/It/Nl pictures get their discs' lists, with the discs' own order and
// doubles (a later entry wins, as xFont.cpp's init_font_data has it); and that
// a picture between the families keeps the US lists. The cells each real
// picture draws are checked on the sets' own files by the game's log line
// ("tssm: font: ...", docs/REGIONS-FONTS.md).
// Exit code 0 when every check passed.

#include "iFontTables.h"

#include <stdio.h>
#include <string.h>

static int sChecks;
static int sFailures;

static void Check(bool ok, const char* what)
{
    sChecks++;

    if (!ok)
    {
        sFailures++;
        printf("FAIL: %s\n", what);
    }
}

// A picture with cells [0, last] drawn and the rest blank.
static void Cells(U8* drawn, S32 last)
{
    memset(drawn, 0, IFONT_CELLS);
    for (S32 i = 0; i <= last && i < IFONT_CELLS; i++)
    {
        drawn[i] = 1;
    }
}

// The cell a character is drawn from with a list: the last entry that is it.
static S32 CellOf(const char* list, U8 c)
{
    S32 cell = -1;
    for (S32 i = 0; list[i] != '\0'; i++)
    {
        if ((U8)list[i] == c)
        {
            cell = i;
        }
    }
    return cell;
}

int main()
{
    U8 drawn[IFONT_CELLS];

    // The SpongeBob font: US draws 0-71, German adds 72-79, Fr/Es/It/Nl 72-84.
    Cells(drawn, 71);
    Check(iFontFamilyOf(true, drawn, IFONT_CELLS) == IFONT_FAMILY_US, "SpongeBob: US picture");
    Check(iFontList(true, IFONT_FAMILY_US) == NULL, "SpongeBob: US keeps the decomp's list");
    Cells(drawn, 79);
    Check(iFontFamilyOf(true, drawn, IFONT_CELLS) == IFONT_FAMILY_DE, "SpongeBob: German picture");
    Cells(drawn, 84);
    Check(iFontFamilyOf(true, drawn, IFONT_CELLS) == IFONT_FAMILY_EU4,
          "SpongeBob: Fr/Es/It/Nl picture");

    // Something else in the SpongeBob picture's last row (the system font) changes nothing.
    Cells(drawn, 71);
    for (S32 i = 148; i < IFONT_CELLS; i++)
    {
        drawn[i] = 1;
    }
    Check(iFontFamilyOf(true, drawn, IFONT_CELLS) == IFONT_FAMILY_US,
          "SpongeBob: the system font's row is not looked at");

    // Between the families, or too few cells looked at: no disc's, so the US lists.
    Cells(drawn, 75);
    Check(iFontFamilyOf(true, drawn, IFONT_CELLS) == IFONT_FAMILY_UNKNOWN,
          "SpongeBob: half the German cells is no family");
    Cells(drawn, 82);
    Check(iFontFamilyOf(true, drawn, IFONT_CELLS) == IFONT_FAMILY_UNKNOWN,
          "SpongeBob: part of the Fr/Es/It/Nl cells is no family");
    Cells(drawn, 84);
    Check(iFontFamilyOf(true, drawn, 70) == IFONT_FAMILY_UNKNOWN,
          "SpongeBob: a picture too small to tell");
    Check(iFontList(true, IFONT_FAMILY_UNKNOWN) == NULL && iFontList(false, IFONT_FAMILY_UNKNOWN) == NULL,
          "no family: the US lists");
    Check(iFontFamilyOf(true, NULL, IFONT_CELLS) == IFONT_FAMILY_UNKNOWN, "no picture");

    // The plain font: US draws 0-116, German adds 117-124, Fr/Es/It/Nl 117-129.
    Cells(drawn, 116);
    Check(iFontFamilyOf(false, drawn, IFONT_CELLS) == IFONT_FAMILY_US, "plain: US picture");
    Cells(drawn, 124);
    Check(iFontFamilyOf(false, drawn, IFONT_CELLS) == IFONT_FAMILY_DE, "plain: German picture");
    Check(iFontList(false, IFONT_FAMILY_DE) == NULL,
          "plain: the German programs use the US list on their picture");
    Cells(drawn, 129);
    Check(iFontFamilyOf(false, drawn, IFONT_CELLS) == IFONT_FAMILY_EU4,
          "plain: Fr/Es/It/Nl picture");

    // The German SpongeBob list: 80, the umlauts on the cells the pictures have them.
    const char* de = iFontList(true, IFONT_FAMILY_DE);
    Check(de != NULL && strlen(de) == 80, "German SpongeBob list: 80 entries");
    if (de != NULL)
    {
        Check(CellOf(de, 0xC4) == 60, "German: Ä from cell 60");
        Check(CellOf(de, 0xD6) == 66, "German: Ö from cell 66");
        Check(CellOf(de, 0xDC) == 76, "German: Ü from cell 76, the disc's second entry");
        Check(CellOf(de, 0xDF) == 69, "German: ß from cell 69");
        Check(CellOf(de, 0xC7) == 71, "German: Ç from cell 71, the disc's second entry");
        Check(CellOf(de, 0xA1) == 79, "German: ¡ from cell 79");
        Check(CellOf(de, 0xD2) == -1, "German: no Ò");
    }

    // The Fr/Es/It/Nl lists: 85 and 130.
    const char* title = iFontList(true, IFONT_FAMILY_EU4);
    const char* plain = iFontList(false, IFONT_FAMILY_EU4);
    Check(title != NULL && strlen(title) == 85, "Fr/Es/It/Nl SpongeBob list: 85 entries");
    Check(plain != NULL && strlen(plain) == 130, "Fr/Es/It/Nl plain list: 130 entries");
    if (title != NULL && plain != NULL)
    {
        Check(strncmp(title, de, 80) == 0, "Fr/Es/It/Nl SpongeBob list starts as the German one");
        Check(CellOf(title, 0xC9) == 64, "Fr/Es/It/Nl: É from cell 64");
        Check(CellOf(title, 0xB0) == 81, "Fr/Es/It/Nl: ° from cell 81");
        Check(CellOf(title, 0xCC) == 83, "Fr/Es/It/Nl: Ì from cell 83, the disc's second entry");
        Check(CellOf(title, 0xD2) == 84, "Fr/Es/It/Nl: Ò from cell 84");
        Check(CellOf(plain, 0xFC) == 121, "Fr/Es/It/Nl plain: ü from cell 121, the disc's second");
        Check(CellOf(plain, 0xF2) == 129, "Fr/Es/It/Nl plain: ò from cell 129");
        Check(CellOf(plain, 0xA1) == 124, "Fr/Es/It/Nl plain: ¡ from cell 124");
        Check(CellOf(plain, 'z') == 51 && CellOf(plain, '|') == 116,
              "Fr/Es/It/Nl plain: the US entries where the US list has them");
        Check(CellOf(plain, 0xEB) == -1 && CellOf(title, 0xA9) == -1,
              "the discs' own gaps stay (ë, © in the SpongeBob font)");
    }

    Check(strcmp(iFontFamilyName(IFONT_FAMILY_US), "US") == 0 &&
              strcmp(iFontFamilyName(IFONT_FAMILY_UNKNOWN), "unknown") == 0,
          "names for the log");

    printf("tssm_fonttablestest: %d checks, %d failed\n", sChecks, sFailures);
    return sFailures == 0 ? 0 : 1;
}
