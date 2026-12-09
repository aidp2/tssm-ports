#include "iFontTables.h"

#include <stddef.h>
#include <stdio.h>

// The European programs' lists, as compiled into them (the Xbox German
// DEFAULT.XBE and GameCube GGVD main.dol; the Xbox Fr/Es/It/Nl DEFAULT.XBE,
// the European PS2 programs and GameCube GGVX main.dol, which agree). The US
// lists are the decomp's own, in xFont.cpp. The first 56 SpongeBob and 117
// plain entries are the US ones; the SpongeBob list's next 16 are reordered
// (upper case first, as the pictures have them: the US list puts lower case
// there, which the SpongeBob font maps to upper case anyway), then the added
// cells follow. Ü twice and Ì twice are the discs' own: a later entry wins.
namespace
{
    const char kTitleDE[] =
        "~{}#ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789?!.,-:\xAE\"'&()<>/%"
        "\xDC\xDB\xD9\xC2\xC4\xC0\xCA\xC8\xC9\xCE\xD6\xD4\xC7\xDF"
        "+\xC7"
        "\xC1\xCD\xD3\xDA\xDC\xD1\xBF\xA1";

    const char kTitleEU4[] =
        "~{}#ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789?!.,-:\xAE\"'&()<>/%"
        "\xDC\xDB\xD9\xC2\xC4\xC0\xCA\xC8\xC9\xCE\xD6\xD4\xC7\xDF"
        "+\xC7"
        "\xC1\xCD\xD3\xDA\xDC\xD1\xBF\xA1"
        "\xCF\xB0\xCC\xCC\xD2";

    const char kPlainEU4[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789?!.,;:+-=/&()%\"'_<>*[]"
        "\xDC\xDB\xD9\xC2\xC4\xC0\xCA\xC8\xC9\xCE\xD6\xD4\xC7\xDF"
        "\xFC\xFB\xF9\xE2\xE4\xE0\xEA\xE8\xE9\xEE\xF6\xF4\xE7"
        "~\xA9\xAE\x99@|"
        "\xE1\xED\xF3\xFA\xFC\xF1\xBF\xA1\xCF\xB0\xCC\xEC\xF2";

    static_assert(sizeof(kTitleDE) - 1 == 80, "the German SpongeBob list has 80 entries");
    static_assert(sizeof(kTitleEU4) - 1 == 85, "the European SpongeBob list has 85 entries");
    static_assert(sizeof(kPlainEU4) - 1 == 130, "the European plain list has 130 entries");

    // How many of cells [from, to] are drawn.
    S32 Drawn(const U8* drawn, S32 count, S32 from, S32 to)
    {
        S32 n = 0;
        for (S32 i = from; i <= to && i < count; i++)
        {
            n += drawn[i] != 0;
        }
        return n;
    }
} // namespace

// The cells each family adds, after the US ones (REGIONS-RESEARCH 2.3, checked
// on every set's picture by the log line xFont.cpp writes):
//   SpongeBob: US draws 0-71; German adds 72-79; Fr/Es/It/Nl adds 72-84.
//   plain:     US draws 0-116; German adds 117-124; Fr/Es/It/Nl adds 117-129.
// A family is the picture with all of its added cells drawn and none of the
// next family's; anything in between fits none.
namespace
{
    struct Added
    {
        S32 first;   // the first added cell
        S32 lastDE;  // the German pictures' last
        S32 lastEU4; // the Fr/Es/It/Nl pictures' last
    };

    Added AddedCells(bool title)
    {
        Added a;
        a.first = title ? 72 : 117;
        a.lastDE = title ? 79 : 124;
        a.lastEU4 = title ? 84 : 129;
        return a;
    }
} // namespace

void iFontDescribeCells(bool title, const U8* drawn, S32 count, char* out, S32 size)
{
    if (out == NULL || size <= 0)
    {
        return;
    }
    const Added a = AddedCells(title);
    snprintf(out, (size_t)size, "%d-%d: %d of %d, %d-%d: %d of %d", (int)a.first, (int)a.lastDE,
             drawn != NULL ? (int)Drawn(drawn, count, a.first, a.lastDE) : 0,
             (int)(a.lastDE - a.first + 1), (int)(a.lastDE + 1), (int)a.lastEU4,
             drawn != NULL ? (int)Drawn(drawn, count, a.lastDE + 1, a.lastEU4) : 0,
             (int)(a.lastEU4 - a.lastDE));
}

iFontFamily iFontFamilyOf(bool title, const U8* drawn, S32 count)
{
    if (drawn == NULL)
    {
        return IFONT_FAMILY_UNKNOWN;
    }

    const Added added = AddedCells(title);
    const S32 first = added.first;
    const S32 lastDE = added.lastDE;
    const S32 lastEU4 = added.lastEU4;
    if (count <= lastEU4)
    {
        return IFONT_FAMILY_UNKNOWN;
    }

    const S32 de = Drawn(drawn, count, first, lastDE);
    const S32 eu4 = Drawn(drawn, count, lastDE + 1, lastEU4);
    const S32 deCells = lastDE - first + 1;
    const S32 eu4Cells = lastEU4 - lastDE;

    if (de == 0 && eu4 == 0)
    {
        return IFONT_FAMILY_US;
    }
    if (de == deCells && eu4 == 0)
    {
        return IFONT_FAMILY_DE;
    }
    if (de == deCells && eu4 == eu4Cells)
    {
        return IFONT_FAMILY_EU4;
    }
    return IFONT_FAMILY_UNKNOWN;
}

const char* iFontList(bool title, iFontFamily family)
{
    switch (family)
    {
    case IFONT_FAMILY_DE:
        // The German programs' plain list is the US one.
        return title ? kTitleDE : NULL;
    case IFONT_FAMILY_EU4:
        return title ? kTitleEU4 : kPlainEU4;
    default:
        return NULL;
    }
}

const char* iFontFamilyName(iFontFamily family)
{
    switch (family)
    {
    case IFONT_FAMILY_US:
        return "US";
    case IFONT_FAMILY_DE:
        return "German";
    case IFONT_FAMILY_EU4:
        return "Fr/Es/It/Nl";
    default:
        return "unknown";
    }
}
