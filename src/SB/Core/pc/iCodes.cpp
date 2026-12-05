// The Codes tab's data: the list, the recogniser, codes.ini and the request
// file's text. See iCodes.h. No game, GUI or file system here.

#include "iCodes.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace
{
#include "gecko/list.inc"

    const S32 kCodeListCount = (S32)(sizeof(kCodeList) / sizeof(kCodeList[0]));

    bool IsHex(char c)
    {
        return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f');
    }

    U32 HexValue(char c)
    {
        return c <= '9' ? (U32)(c - '0') : (U32)(toupper((unsigned char)c) - 'A' + 10);
    }

    std::string Trim(const std::string& s)
    {
        size_t a = 0;
        size_t b = s.size();
        while (a < b && isspace((unsigned char)s[a]))
        {
            a++;
        }
        while (b > a && isspace((unsigned char)s[b - 1]))
        {
            b--;
        }
        return s.substr(a, b - a);
    }

    std::vector<std::string> SplitLines(const char* text, size_t len)
    {
        std::vector<std::string> out;
        size_t start = 0;
        for (size_t i = 0; i <= len; i++)
        {
            if (i == len || text[i] == '\n')
            {
                size_t end = i;
                if (end > start && text[end - 1] == '\r')
                {
                    end--;
                }
                if (i < len || end > start)
                {
                    out.push_back(std::string(text + start, end - start));
                }
                start = i + 1;
            }
        }
        return out;
    }

    // "AAAAAAAA BBBBBBBB" from a line whose first two words are 8 hex digits or X
    // each; false for anything else.
    bool CodeLine(const std::string& line, std::string* out)
    {
        const char* p = line.c_str();
        while (*p == ' ' || *p == '\t')
        {
            p++;
        }
        char words[2][9];
        for (S32 w = 0; w < 2; w++)
        {
            for (S32 i = 0; i < 8; i++)
            {
                const char c = p[i];
                if (!IsHex(c) && c != 'x' && c != 'X')
                {
                    return false;
                }
                words[w][i] = (char)toupper((unsigned char)c);
            }
            words[w][8] = '\0';
            p += 8;
            if (w == 0)
            {
                if (*p != ' ' && *p != '\t')
                {
                    return false;
                }
                while (*p == ' ' || *p == '\t')
                {
                    p++;
                }
            }
        }
        // The two words end there: nothing, or a space before a comment.
        if (*p != '\0' && *p != ' ' && *p != '\t')
        {
            return false;
        }
        *out = std::string(words[0]) + " " + words[1];
        return true;
    }

    // XXXX-XXXX-XXXXX
    bool EncryptedLine(const std::string& t)
    {
        if (t.size() < 15 || t[4] != '-' || t[9] != '-')
        {
            return false;
        }
        for (size_t i = 0; i < 15; i++)
        {
            if (i != 4 && i != 9 && !isalnum((unsigned char)t[i]))
            {
                return false;
            }
        }
        return true;
    }

    std::vector<std::string> PatternLines(const char* text)
    {
        return SplitLines(text, strlen(text));
    }

    // Does pasted line `in` match pattern line `pat`? X in the pattern takes any
    // digit, or an X (left unfilled).
    bool LineMatches(const std::string& in, const std::string& pat)
    {
        if (in.size() != pat.size())
        {
            return false;
        }
        for (size_t i = 0; i < in.size(); i++)
        {
            if (pat[i] == 'X')
            {
                if (!IsHex(in[i]) && in[i] != 'X')
                {
                    return false;
                }
            }
            else if (in[i] != pat[i])
            {
                return false;
            }
        }
        return true;
    }

    // The values in the X runs of `pat`, read from `in`.
    void ReadValues(const std::vector<std::string>& in, const std::vector<std::string>& pat,
                    std::vector<U32>* values, bool* unfilled)
    {
        for (size_t l = 0; l < in.size() && l < pat.size(); l++)
        {
            const std::string& p = pat[l];
            for (size_t i = 0; i < p.size();)
            {
                if (p[i] != 'X')
                {
                    i++;
                    continue;
                }
                U32 v = 0;
                bool any = false;
                for (; i < p.size() && p[i] == 'X'; i++)
                {
                    if (in[l][i] == 'X')
                    {
                        *unfilled = true;
                    }
                    else
                    {
                        v = (v << 4) | HexValue(in[l][i]);
                        any = true;
                    }
                }
                if (any || !*unfilled)
                {
                    values->push_back(v);
                }
            }
        }
    }

    // Gecko's code types (the lead byte, its address bit cleared).
    bool GeckoType(U32 b)
    {
        b &= 0xFE;
        if (b <= 0x08 || (b >= 0x10 && b <= 0x18))
        {
            return true;
        }
        if ((b >= 0x20 && b <= 0x4E) || (b >= 0x60 && b <= 0x6E) || (b >= 0x80 && b <= 0x8E) ||
            (b >= 0xA0 && b <= 0xAE))
        {
            return true;
        }
        return b == 0xC0 || b == 0xC2 || b == 0xC4 || b == 0xC6 || b == 0xCC || b == 0xCE ||
               b == 0xE0 || b == 0xE2 || b == 0xF0 || b == 0xF2 || b == 0xF4 || b == 0xF6;
    }

    bool SameText(const char* a, const char* b)
    {
        for (; *a != '\0' && *b != '\0'; a++, b++)
        {
            if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            {
                return false;
            }
        }
        return *a == *b;
    }

    enum Known
    {
        kGecko,
        kGeckoEnabled,
        kGeckoDisabled,
        kAR,
        kAREnabled,
        kARDisabled,
        kTssm,
        kKnownCount
    };

    const char* const kKnownNames[kKnownCount] = { "Gecko",        "Gecko_Enabled",
                                                   "Gecko_Disabled", "ActionReplay",
                                                   "ActionReplay_Enabled", "ActionReplay_Disabled",
                                                   "TSSM_Codes" };

    // A code's name as Dolphin's _Enabled and _Disabled lines name it.
    bool NamedBy(const iCodesIniCode& code, const std::string& name)
    {
        return iCodesEnabledName(code) == name || code.name == name;
    }

    bool HasX(const iCodesIniCode& code)
    {
        return iCodesValueRuns(iCodesJoin(code.lines).c_str(), NULL) > 0;
    }

    // A code line with X digits in its two words, normalised; false for any other line.
    bool XLine(const std::string& line, std::string* norm)
    {
        return CodeLine(Trim(line), norm) && norm->find('X') != std::string::npos;
    }

    S32 KnownSection(const std::string& inner)
    {
        for (S32 i = 0; i < kKnownCount; i++)
        {
            if (SameText(inner.c_str(), kKnownNames[i]))
            {
                return i;
            }
        }
        return -1;
    }

    char FormatLetter(iGeckoFormat f)
    {
        return f == IGECKO_FORMAT_GECKO ? 'G' : 'A';
    }

    U32 Fnv1a(const std::string& s)
    {
        U32 h = 2166136261u;
        for (size_t i = 0; i < s.size(); i++)
        {
            h ^= (unsigned char)s[i];
            h *= 16777619u;
        }
        return h;
    }
} // namespace

// --- the list --------------------------------------------------------------------------------

S32 iCodeListCount()
{
    return kCodeListCount;
}

const iCodeListEntry* iCodeListAt(S32 index)
{
    return index >= 0 && index < kCodeListCount ? &kCodeList[index] : NULL;
}

S32 iCodeListFind(const char* id)
{
    for (S32 i = 0; id != NULL && i < kCodeListCount; i++)
    {
        if (strcmp(kCodeList[i].id, id) == 0)
        {
            return i;
        }
    }
    return -1;
}

const char* iCodeRouteTitle(iCodeRoute route)
{
    switch (route)
    {
    case ICODE_ROUTE_SETTING:
        return "In the port's settings";
    case ICODE_ROUTE_PLANNED_SETTING:
        return "Made into port settings";
    case ICODE_ROUTE_ENGINE:
    case ICODE_ROUTE_ENGINE_PLUS:
        return "Built-in codes";
    case ICODE_ROUTE_PLANNED:
        return "Planned";
    case ICODE_ROUTE_NOT_NEEDED:
        return "Not needed in the port";
    case ICODE_ROUTE_COOP:
        return "The kit's two-player patches";
    default:
        return "";
    }
}

const char* iCodeSourceCredit(iCodeSource source)
{
    switch (source)
    {
    case ICODE_SOURCE_WIKI_AR:
        return "Action Replay code from the Heavy Iron Modding wiki";
    case ICODE_SOURCE_WIKI_GECKO:
        return "Gecko code from the Heavy Iron Modding wiki";
    default:
        return "From Proboscis-2's Better Movie Engine mod kit";
    }
}

const char* iCodeReleaseText(iCodeRelease release)
{
    switch (release)
    {
    case ICODE_RELEASE_100:
        return "coming in 1.0.0";
    case ICODE_RELEASE_LATER:
        return "later";
    case ICODE_RELEASE_NONE:
        return "none";
    default:
        return "";
    }
}

bool iCodeNthPair(const char* field, S32 n, char* key, size_t keySize, char* value, size_t valueSize)
{
    const char* p = field != NULL ? field : "";
    for (S32 i = 0; i < n && *p != '\0'; i++)
    {
        const char* nl = strchr(p, '\n');
        p = nl != NULL ? nl + 1 : p + strlen(p);
    }
    if (*p == '\0')
    {
        return false;
    }
    const char* nl = strchr(p, '\n');
    const size_t len = nl != NULL ? (size_t)(nl - p) : strlen(p);
    const char* sep = (const char*)memchr(p, ':', len);
    const char* eq = (const char*)memchr(p, '=', len);
    if (eq == NULL || (sep != NULL && sep < eq))
    {
        eq = sep;
    }
    const size_t klen = eq != NULL ? (size_t)(eq - p) : len;
    snprintf(key, keySize, "%.*s", (int)klen, p);
    snprintf(value, valueSize, "%.*s", eq != NULL ? (int)(len - klen - 1) : 0, eq != NULL ? eq + 1 : "");
    return true;
}

// --- code text ---------------------------------------------------------------------------------

std::vector<std::string> iCodesLines(const char* text, S32* bad, bool* encrypted)
{
    std::vector<std::string> out;
    if (bad != NULL)
    {
        *bad = 0;
    }
    if (encrypted != NULL)
    {
        *encrypted = false;
    }
    if (text == NULL)
    {
        return out;
    }
    std::vector<std::string> lines = SplitLines(text, strlen(text));
    for (size_t i = 0; i < lines.size(); i++)
    {
        const std::string t = Trim(lines[i]);
        if (t.empty() || t[0] == '$' || t[0] == '*' || t[0] == '[' || t[0] == ';' || t[0] == '#')
        {
            continue;
        }
        std::string norm;
        if (CodeLine(t, &norm))
        {
            out.push_back(norm);
            continue;
        }
        if (encrypted != NULL && EncryptedLine(t))
        {
            *encrypted = true;
        }
        if (bad != NULL)
        {
            (*bad)++;
        }
        out.push_back(t);
    }
    return out;
}

std::string iCodesJoin(const std::vector<std::string>& lines)
{
    std::string s;
    for (size_t i = 0; i < lines.size(); i++)
    {
        if (i != 0)
        {
            s += '\n';
        }
        s += lines[i];
    }
    return s;
}

S32 iCodesValueRuns(const char* text, S32* width)
{
    S32 runs = 0;
    if (width != NULL)
    {
        *width = 0;
    }
    std::vector<std::string> lines = iCodesLines(text, NULL, NULL);
    for (size_t l = 0; l < lines.size(); l++)
    {
        std::string norm;
        if (!CodeLine(lines[l], &norm))
        {
            continue;
        }
        for (size_t i = 0; i < norm.size();)
        {
            if (norm[i] != 'X')
            {
                i++;
                continue;
            }
            S32 w = 0;
            for (; i < norm.size() && norm[i] == 'X'; i++)
            {
                w++;
            }
            if (runs == 0 && width != NULL)
            {
                *width = w;
            }
            runs++;
        }
    }
    return runs;
}

std::string iCodesFillValue(const char* text, U32 value)
{
    static const char kHex[] = "0123456789ABCDEF";
    std::string out;
    if (text == NULL)
    {
        return out;
    }
    std::vector<std::string> lines = SplitLines(text, strlen(text));
    for (size_t l = 0; l < lines.size(); l++)
    {
        std::string line = lines[l];
        std::string norm;
        if (CodeLine(Trim(line), &norm))
        {
            line = norm;
            for (size_t i = 0; i < line.size();)
            {
                if (line[i] != 'X')
                {
                    i++;
                    continue;
                }
                size_t end = i;
                while (end < line.size() && line[end] == 'X')
                {
                    end++;
                }
                for (size_t k = end; k > i; k--)
                {
                    const U32 shift = (U32)(end - k) * 4;
                    line[k - 1] = shift < 32 ? kHex[(value >> shift) & 15] : '0';
                }
                i = end;
            }
        }
        if (l != 0)
        {
            out += '\n';
        }
        out += line;
    }
    return out;
}

iGeckoFormat iCodesGuessFormat(const char* text)
{
    std::vector<std::string> lines = iCodesLines(text, NULL, NULL);
    bool gecko = false;
    bool ar = false;
    for (size_t i = 0; i < lines.size(); i++)
    {
        const std::string& l = lines[i];
        if (l.size() != 17 || !IsHex(l[0]) || !IsHex(l[1]))
        {
            continue;
        }
        if (l == "00000000 40000000")
        {
            ar = true;
            continue;
        }
        const U32 lead = (HexValue(l[0]) << 4) | HexValue(l[1]);
        const U32 t = lead & 0xFE;
        if (t == 0xC0 || t == 0xC2 || t == 0xC6 || t == 0xCC || t == 0xE0 || t == 0xE2 ||
            t == 0xF0 || t == 0xF2 || t == 0xF4 || t == 0xF6 || t == 0x46 || t == 0x4E ||
            t == 0x48)
        {
            gecko = true;
            // The lines after an insert or a string write are its data, not code lines.
            U32 n = 0;
            if (t == 0xC0 || t == 0xC2 || t == 0xF2 || t == 0xF4)
            {
                n = (U32)strtoul(l.c_str() + 9, NULL, 16);
            }
            i += n < lines.size() ? n : lines.size();
            continue;
        }
        if (t == 0x06 || t == 0x16)
        {
            const U32 bytes = (U32)strtoul(l.c_str() + 9, NULL, 16);
            const U32 n = (bytes + 7) / 8;
            // An Action Replay 06 is a write of its own; Gecko's is followed by data.
            i += n < lines.size() ? n : lines.size();
            continue;
        }
        if (!GeckoType(lead))
        {
            ar = true;
        }
    }
    if (gecko == ar)
    {
        return IGECKO_FORMAT_UNKNOWN;
    }
    return gecko ? IGECKO_FORMAT_GECKO : IGECKO_FORMAT_AR;
}

const char* iCodesFormatName(iGeckoFormat format)
{
    return format == IGECKO_FORMAT_GECKO ? "Gecko" :
           format == IGECKO_FORMAT_AR    ? "Action Replay" :
                                           "not known";
}

// --- the recogniser ------------------------------------------------------------------------------

bool iCodesRecognise(const char* text, iCodeMatch* out)
{
    iCodeMatch best;
    best.entry = -1;
    best.exact = false;
    best.listVersion = false;
    best.matchingLines = 0;
    best.valueUnfilled = false;

    std::vector<std::string> in = iCodesLines(text, NULL, NULL);
    best.lines = (S32)in.size();
    if (in.empty())
    {
        if (out != NULL)
        {
            *out = best;
        }
        return false;
    }

    for (S32 e = 0; e < kCodeListCount && !best.exact; e++)
    {
        for (S32 version = 0; version < 2; version++)
        {
            const char* src = version == 0 ? kCodeList[e].pattern : kCodeList[e].run;
            if (src == NULL || (version == 1 && strcmp(src, kCodeList[e].pattern) == 0))
            {
                continue;
            }
            std::vector<std::string> pat = PatternLines(src);
            if (pat.size() == in.size())
            {
                bool all = true;
                for (size_t i = 0; i < in.size() && all; i++)
                {
                    all = LineMatches(in[i], pat[i]);
                }
                if (all)
                {
                    best.entry = e;
                    best.exact = true;
                    best.listVersion = version == 1;
                    best.matchingLines = (S32)in.size();
                    best.differing.clear();
                    best.values.clear();
                    best.valueUnfilled = false;
                    ReadValues(in, pat, &best.values, &best.valueUnfilled);
                    break;
                }
            }
            // Partial: how many pasted lines are lines of this code.
            S32 matching = 0;
            std::vector<S32> differing;
            for (size_t i = 0; i < in.size(); i++)
            {
                bool found = false;
                for (size_t j = 0; j < pat.size() && !found; j++)
                {
                    found = LineMatches(in[i], pat[j]);
                }
                if (found)
                {
                    matching++;
                }
                else
                {
                    differing.push_back((S32)i + 1);
                }
            }
            const size_t most = in.size() > pat.size() ? in.size() : pat.size();
            if (matching > 0 && (size_t)matching * 2 >= most && matching > best.matchingLines)
            {
                best.entry = e;
                best.listVersion = version == 1;
                best.matchingLines = matching;
                best.differing = differing;
            }
        }
    }
    if (out != NULL)
    {
        *out = best;
    }
    return best.entry >= 0;
}

// --- codes.ini -------------------------------------------------------------------------------------

std::string iCodesEnabledName(const iCodesIniCode& code)
{
    if (code.format == IGECKO_FORMAT_GECKO)
    {
        // Dolphin reads a Gecko "$Name [author]" up to the first '[' as the name.
        const size_t open = code.name.find('[');
        if (open != std::string::npos)
        {
            const std::string cut = Trim(code.name.substr(0, open));
            if (!cut.empty())
            {
                return cut;
            }
        }
    }
    return code.name;
}

std::string iCodesPlainText(const char* text)
{
    static const char* const kNames[][2] = {
        { "a", "A" },         { "b", "B" },         { "x", "X" },     { "y", "Y" },
        { "lt", "L" },        { "rt", "R" },        { "back", "Z" },  { "white", "White" },
        { "black", "Black" }, { "right_stick", "C-Stick" },           { "right", "Right" },
    };
    std::string out;
    for (const char* p = text != NULL ? text : ""; *p != '\0';)
    {
        const char* close = *p == '{' ? strchr(p, '}') : NULL;
        if (close != NULL && close - p - 1 > 0 && close - p - 1 < 16)
        {
            const std::string row(p + 1, (size_t)(close - p - 1));
            const char* shown = NULL;
            for (size_t i = 0; shown == NULL && i < sizeof(kNames) / sizeof(kNames[0]); i++)
            {
                if (row == kNames[i][0])
                {
                    shown = kNames[i][1];
                }
            }
            if (shown != NULL)
            {
                out += shown;
                p = close + 1;
                continue;
            }
        }
        out += *p++;
    }
    return out;
}

void iCodesIniParse(const char* text, size_t len, iCodesIni* out)
{
    *out = iCodesIni();
    out->overLimit = false;
    iCodesIni::Section pre;
    pre.known = -1;
    out->sections.push_back(pre);

    std::vector<std::string> enabled[2]; // Gecko, Action Replay
    std::vector<std::string> disabled[2];
    struct PendingValue
    {
        iGeckoFormat format;
        std::string name;
        U32 value;
    };
    std::vector<PendingValue> values;
    struct PendingXLine
    {
        iGeckoFormat format;
        std::string name;
        S32 line; // 1-based
        std::string text; // "AAAAAAAA BBBBBBBB" with its X
    };
    std::vector<PendingXLine> xlines;
    S32 knownAt[kKnownCount];
    for (S32 i = 0; i < kKnownCount; i++)
    {
        knownAt[i] = -1;
    }
    S32 cur = 0; // the section lines go into
    S32 kind = -1;
    iCodesIniCode* code = NULL;
    S32 totalLines = 0;
    bool dropping = false; // past a limit: the rest of the codes are not kept

    if (text != NULL && len >= 3 && (U8)text[0] == 0xEF && (U8)text[1] == 0xBB && (U8)text[2] == 0xBF)
    {
        // A UTF-8 mark at the start (Notepad can save one): Dolphin skips it too.
        text += 3;
        len -= 3;
    }
    std::vector<std::string> lines = SplitLines(text != NULL ? text : "", text != NULL ? len : 0);
    for (size_t n = 0; n < lines.size(); n++)
    {
        const std::string& raw = lines[n];
        const std::string t = Trim(raw);
        if (!t.empty() && t[0] == '[' && t.find(']') != std::string::npos)
        {
            const std::string inner = Trim(t.substr(1, t.find(']') - 1));
            kind = KnownSection(inner);
            code = NULL;
            if (kind >= 0 && knownAt[kind] >= 0)
            {
                cur = knownAt[kind]; // Dolphin reads a repeated section as one
                continue;
            }
            iCodesIni::Section s;
            s.header = t;
            s.known = kind;
            out->sections.push_back(s);
            cur = (S32)out->sections.size() - 1;
            if (kind >= 0)
            {
                knownAt[kind] = cur;
            }
            continue;
        }
        iCodesIni::Section& sec = out->sections[cur];
        if (kind < 0)
        {
            sec.lines.push_back(raw);
            continue;
        }
        if (t.empty())
        {
            continue;
        }
        if (kind == kGecko || kind == kAR)
        {
            if (t[0] == '$')
            {
                code = NULL;
                if (dropping)
                {
                    continue; // past a limit: no more codes, not even empty ones
                }
                if ((S32)out->codes.size() >= ICODES_MAX_CODES)
                {
                    if (!dropping)
                    {
                        char why[160];
                        snprintf(why, sizeof(why),
                                 "The file has more than %d codes: the rest were not read, and the "
                                 "file is not changed by the game.",
                                 (int)ICODES_MAX_CODES);
                        out->problems.push_back(why);
                    }
                    dropping = true;
                    out->overLimit = true;
                    continue;
                }
                iCodesIniCode c;
                c.name = Trim(t.substr(1));
                c.format = kind == kGecko ? IGECKO_FORMAT_GECKO : IGECKO_FORMAT_AR;
                c.enabled = false;
                c.hasValue = false;
                c.value = 0;
                out->codes.push_back(c);
                code = &out->codes.back();
                continue;
            }
            if (dropping)
            {
                continue;
            }
            if (code == NULL)
            {
                sec.lines.push_back(raw);
                continue;
            }
            if (t[0] == '*')
            {
                code->notes.push_back(t.substr(1));
                continue;
            }
            if (totalLines >= ICODES_MAX_LINES)
            {
                if (!out->overLimit)
                {
                    char why[160];
                    snprintf(why, sizeof(why),
                             "The file has more than %d code lines: the rest were not read, and the "
                             "file is not changed by the game.",
                             (int)ICODES_MAX_LINES);
                    out->problems.push_back(why);
                }
                out->overLimit = true;
                dropping = true;
                out->codes.pop_back();
                code = NULL;
                continue;
            }
            totalLines++;
            code->lines.push_back(t);
            continue;
        }
        if (kind == kGeckoEnabled || kind == kAREnabled || kind == kGeckoDisabled ||
            kind == kARDisabled)
        {
            if (t[0] == '$')
            {
                const S32 f = kind == kGeckoEnabled || kind == kGeckoDisabled ? 0 : 1;
                if (kind == kGeckoEnabled || kind == kAREnabled)
                {
                    enabled[f].push_back(Trim(t.substr(1)));
                }
                else
                {
                    disabled[f].push_back(Trim(t.substr(1)));
                }
            }
            else
            {
                sec.lines.push_back(raw);
            }
            continue;
        }
        // [TSSM_Codes]: "value <number> <G|A> $<name>",
        // "xline <line> <G|A> <AAAAAAAA BBBBBBBB> $<name>" (a line's X version),
        // "mod <on|off> <G|A> "<folder>" $<name>", "modvalue <number> <G|A> "<folder>" $<name>"
        // and "earlier <key>=<value>".
        bool ok = false;
        if (t.compare(0, 8, "earlier ") == 0)
        {
            const std::string kv = Trim(t.substr(8));
            const size_t eq = kv.find('=');
            if (eq != std::string::npos && eq > 0)
            {
                out->earlier.push_back(Trim(kv.substr(0, eq)) + "=" + Trim(kv.substr(eq + 1)));
                continue;
            }
        }
        const size_t dollar = t.find('$');
        if (dollar != std::string::npos)
        {
            const std::string head = t.substr(0, dollar);
            const std::string name = Trim(t.substr(dollar + 1));
            char word[16], arg[16], fmt[4];
            if (sscanf(head.c_str(), "%15s %15s %3s", word, arg, fmt) == 3 &&
                (fmt[0] == 'G' || fmt[0] == 'A') && fmt[1] == '\0')
            {
                const iGeckoFormat f = fmt[0] == 'G' ? IGECKO_FORMAT_GECKO : IGECKO_FORMAT_AR;
                if (strcmp(word, "value") == 0)
                {
                    char* end = NULL;
                    const unsigned long v = strtoul(arg, &end, 10);
                    if (end != arg && *end == '\0')
                    {
                        PendingValue pv;
                        pv.format = f;
                        pv.name = name;
                        pv.value = (U32)v;
                        values.push_back(pv);
                        ok = true;
                    }
                }
                else if (strcmp(word, "xline") == 0)
                {
                    char* end = NULL;
                    const long at = strtol(arg, &end, 10);
                    char w1[16], w2[16];
                    std::string norm;
                    if (end != arg && *end == '\0' && at >= 1 && at <= ICODES_MAX_LINES &&
                        sscanf(head.c_str(), "%*s %*s %*s %15s %15s", w1, w2) == 2 &&
                        XLine(std::string(w1) + " " + w2, &norm))
                    {
                        PendingXLine x;
                        x.format = f;
                        x.name = name;
                        x.line = (S32)at;
                        x.text = norm;
                        xlines.push_back(x);
                        ok = true;
                    }
                }
                else if ((strcmp(word, "mod") == 0 &&
                          (strcmp(arg, "on") == 0 || strcmp(arg, "off") == 0)) ||
                         strcmp(word, "modvalue") == 0)
                {
                    const size_t q1 = head.find('"');
                    const size_t q2 = q1 != std::string::npos ? head.find('"', q1 + 1) : q1;
                    char* end = NULL;
                    const unsigned long v = strtoul(arg, &end, 10);
                    const bool isValue = strcmp(word, "modvalue") == 0;
                    if (q2 != std::string::npos && q2 > q1 && (!isValue || (end != arg && *end == '\0')))
                    {
                        const std::string folder = head.substr(q1 + 1, q2 - q1 - 1);
                        iCodesModChoice* m = NULL;
                        for (size_t c = 0; c < out->modChoices.size() && m == NULL; c++)
                        {
                            iCodesModChoice& o = out->modChoices[c];
                            if (o.mod == folder && o.format == f && o.name == name)
                            {
                                m = &o;
                            }
                        }
                        if (m == NULL)
                        {
                            iCodesModChoice nc;
                            nc.mod = folder;
                            nc.format = f;
                            nc.name = name;
                            nc.hasOn = false;
                            nc.on = false;
                            nc.hasValue = false;
                            nc.value = 0;
                            out->modChoices.push_back(nc);
                            m = &out->modChoices.back();
                        }
                        if (isValue)
                        {
                            m->hasValue = true;
                            m->value = (U32)v;
                        }
                        else
                        {
                            m->hasOn = true;
                            m->on = strcmp(arg, "on") == 0;
                        }
                        ok = true;
                    }
                }
            }
        }
        if (!ok)
        {
            sec.lines.push_back(raw);
        }
    }

    // Values onto their codes, wherever they were in the file. A value for a code that is
    // gone is dropped.
    for (size_t i = 0; i < values.size(); i++)
    {
        for (size_t c = 0; c < out->codes.size(); c++)
        {
            if (out->codes[c].format == values[i].format && out->codes[c].name == values[i].name)
            {
                out->codes[c].hasValue = true;
                out->codes[c].value = values[i].value;
            }
        }
    }

    // X lines back onto their codes: the line Dolphin's section has must still be the X
    // version filled with the code's value (else it was changed outside the port and
    // stays as it is).
    for (size_t i = 0; i < xlines.size(); i++)
    {
        for (size_t c = 0; c < out->codes.size(); c++)
        {
            iCodesIniCode& code2 = out->codes[c];
            if (code2.format != xlines[i].format || code2.name != xlines[i].name ||
                xlines[i].line > (S32)code2.lines.size())
            {
                continue;
            }
            std::string& line = code2.lines[(size_t)xlines[i].line - 1];
            std::string norm;
            if (CodeLine(Trim(line), &norm) &&
                norm == iCodesFillValue(xlines[i].text.c_str(), code2.hasValue ? code2.value : 0))
            {
                line = xlines[i].text;
            }
        }
    }

    // Ticks: Dolphin's _Enabled lines, by the name it matches on, then its _Disabled
    // lines, which win (as in Dolphin).
    for (S32 f = 0; f < 2; f++)
    {
        const iGeckoFormat fmt = f == 0 ? IGECKO_FORMAT_GECKO : IGECKO_FORMAT_AR;
        for (size_t i = 0; i < enabled[f].size(); i++)
        {
            bool used = false;
            for (size_t c = 0; c < out->codes.size(); c++)
            {
                iCodesIniCode& code2 = out->codes[c];
                if (code2.format == fmt && NamedBy(code2, enabled[f][i]))
                {
                    code2.enabled = true;
                    used = true;
                }
            }
            if (!used)
            {
                // A tick for a code this file does not have: kept, as Dolphin would.
                out->otherTicks[f].push_back(enabled[f][i]);
            }
        }
        for (size_t i = 0; i < disabled[f].size(); i++)
        {
            for (size_t c = 0; c < out->codes.size(); c++)
            {
                iCodesIniCode& code2 = out->codes[c];
                if (code2.format == fmt && NamedBy(code2, disabled[f][i]))
                {
                    code2.enabled = false;
                }
            }
            out->offNames[f].push_back(disabled[f][i]);
        }
    }
}

std::string iCodesIniWrite(const iCodesIni& ini)
{
    std::vector<std::string> out;
    bool written[kKnownCount];
    for (S32 k = 0; k < kKnownCount; k++)
    {
        written[k] = false;
    }

    struct Body
    {
        static void Known(const iCodesIni& ini, S32 k, std::vector<std::string>* out)
        {
            if (k == kGecko || k == kAR)
            {
                const iGeckoFormat f = k == kGecko ? IGECKO_FORMAT_GECKO : IGECKO_FORMAT_AR;
                for (size_t c = 0; c < ini.codes.size(); c++)
                {
                    const iCodesIniCode& code = ini.codes[c];
                    if (code.format != f)
                    {
                        continue;
                    }
                    out->push_back("$" + code.name);
                    for (size_t i = 0; i < code.notes.size(); i++)
                    {
                        out->push_back("*" + code.notes[i]);
                    }
                    const U32 value = code.hasValue ? code.value : 0;
                    for (size_t i = 0; i < code.lines.size(); i++)
                    {
                        // Dolphin reads no X: the filled line here, the X one in [TSSM_Codes].
                        std::string norm;
                        out->push_back(XLine(code.lines[i], &norm) ?
                                           iCodesFillValue(norm.c_str(), value) :
                                           code.lines[i]);
                    }
                }
            }
            else if (k == kGeckoEnabled || k == kAREnabled)
            {
                const S32 fi = k == kGeckoEnabled ? 0 : 1;
                const iGeckoFormat f = fi == 0 ? IGECKO_FORMAT_GECKO : IGECKO_FORMAT_AR;
                for (size_t c = 0; c < ini.codes.size(); c++)
                {
                    const iCodesIniCode& code = ini.codes[c];
                    // A code left at X with no value would run as X = 0 in Dolphin.
                    if (code.format == f && code.enabled && (code.hasValue || !HasX(code)))
                    {
                        out->push_back("$" + iCodesEnabledName(code));
                    }
                }
                for (size_t i = 0; i < ini.otherTicks[fi].size(); i++)
                {
                    bool mine = false;
                    for (size_t c = 0; c < ini.codes.size() && !mine; c++)
                    {
                        mine = ini.codes[c].format == f && NamedBy(ini.codes[c], ini.otherTicks[fi][i]);
                    }
                    if (!mine)
                    {
                        out->push_back("$" + ini.otherTicks[fi][i]);
                    }
                }
            }
            else if (k == kGeckoDisabled || k == kARDisabled)
            {
                const S32 fi = k == kGeckoDisabled ? 0 : 1;
                const iGeckoFormat f = fi == 0 ? IGECKO_FORMAT_GECKO : IGECKO_FORMAT_AR;
                for (size_t i = 0; i < ini.offNames[fi].size(); i++)
                {
                    bool on = false;
                    for (size_t c = 0; c < ini.codes.size() && !on; c++)
                    {
                        on = ini.codes[c].format == f && ini.codes[c].enabled &&
                             NamedBy(ini.codes[c], ini.offNames[fi][i]);
                    }
                    if (!on)
                    {
                        out->push_back("$" + ini.offNames[fi][i]);
                    }
                }
            }
            else
            {
                for (size_t c = 0; c < ini.codes.size(); c++)
                {
                    const iCodesIniCode& code = ini.codes[c];
                    if (code.hasValue)
                    {
                        char line[64];
                        snprintf(line, sizeof(line), "value %u %c $", (unsigned)code.value,
                                 FormatLetter(code.format));
                        out->push_back(line + code.name);
                    }
                    for (size_t i = 0; i < code.lines.size(); i++)
                    {
                        std::string norm;
                        if (XLine(code.lines[i], &norm))
                        {
                            char line[80];
                            snprintf(line, sizeof(line), "xline %d %c %s $", (int)(i + 1),
                                     FormatLetter(code.format), norm.c_str());
                            out->push_back(line + code.name);
                        }
                    }
                }
                for (size_t m = 0; m < ini.modChoices.size(); m++)
                {
                    const iCodesModChoice& mc = ini.modChoices[m];
                    if (mc.hasOn)
                    {
                        out->push_back(std::string("mod ") + (mc.on ? "on " : "off ") +
                                       FormatLetter(mc.format) + " \"" + mc.mod + "\" $" + mc.name);
                    }
                    if (mc.hasValue)
                    {
                        char line[64];
                        snprintf(line, sizeof(line), "modvalue %u %c \"", (unsigned)mc.value,
                                 FormatLetter(mc.format));
                        out->push_back(line + mc.mod + "\" $" + mc.name);
                    }
                }
                for (size_t e = 0; e < ini.earlier.size(); e++)
                {
                    out->push_back("earlier " + ini.earlier[e]);
                }
            }
        }

        static bool HasContent(const iCodesIni& ini, S32 k)
        {
            std::vector<std::string> lines;
            Known(ini, k, &lines);
            return !lines.empty();
        }
    };

    for (size_t s = 0; s < ini.sections.size(); s++)
    {
        const iCodesIni::Section& sec = ini.sections[s];
        if (!sec.header.empty())
        {
            out.push_back(sec.header);
        }
        for (size_t i = 0; i < sec.lines.size(); i++)
        {
            out.push_back(sec.lines[i]);
        }
        if (sec.known >= 0)
        {
            Body::Known(ini, sec.known, &out);
            written[sec.known] = true;
        }
    }
    for (S32 k = 0; k < kKnownCount; k++)
    {
        if (!written[k] && Body::HasContent(ini, k))
        {
            out.push_back(std::string("[") + kKnownNames[k] + "]");
            Body::Known(ini, k, &out);
        }
    }
    std::string text;
    for (size_t i = 0; i < out.size(); i++)
    {
        text += out[i];
        text += '\n';
    }
    return text;
}

S32 iCodesIniMerge(iCodesIni* into, const iCodesIni& from, S32* refused)
{
    S32 added = 0;
    S32 lines = 0;
    for (size_t c = 0; c < into->codes.size(); c++)
    {
        lines += (S32)into->codes[c].lines.size();
    }
    if (refused != NULL)
    {
        *refused = 0;
    }
    for (size_t i = 0; i < from.codes.size(); i++)
    {
        iCodesIniCode code = from.codes[i];
        bool have = false;
        for (size_t c = 0; c < into->codes.size() && !have; c++)
        {
            const iCodesIniCode& o = into->codes[c];
            have = o.format == code.format &&
                   iCodesJoin(iCodesLines(iCodesJoin(o.lines).c_str(), NULL, NULL)) ==
                       iCodesJoin(iCodesLines(iCodesJoin(code.lines).c_str(), NULL, NULL));
        }
        if (have)
        {
            continue;
        }
        if ((S32)into->codes.size() >= ICODES_MAX_CODES ||
            lines + (S32)code.lines.size() > ICODES_MAX_LINES)
        {
            if (refused != NULL)
            {
                (*refused)++;
            }
            continue;
        }
        const std::string base = code.name.empty() ? std::string("Code") : code.name;
        for (S32 n = 2;; n++)
        {
            bool taken = false;
            for (size_t c = 0; c < into->codes.size() && !taken; c++)
            {
                taken = into->codes[c].format == code.format &&
                        iCodesEnabledName(into->codes[c]) == iCodesEnabledName(code);
            }
            if (!taken)
            {
                break;
            }
            char suffix[16];
            snprintf(suffix, sizeof(suffix), " (%d)", (int)n);
            code.name = base + suffix;
        }
        code.enabled = false;
        lines += (S32)code.lines.size();
        into->codes.push_back(code);
        added++;
    }
    return added;
}

// --- the request file -------------------------------------------------------------------------

std::string iCodesRequestFileName(const char* text)
{
    char name[48];
    snprintf(name, sizeof(name), "code-request-%08x.txt",
             (unsigned)Fnv1a(iCodesJoin(iCodesLines(text, NULL, NULL))));
    return name;
}

std::string iCodesRequestText(const iCodesRequest& r)
{
    std::string s;
    char line[512];
    s += "TSSM Dehydrated code request\n";
    snprintf(line, sizeof(line), "Port version: %s (build %s), platform: %s\n",
             r.version != NULL ? r.version : "?", r.build != NULL ? r.build : "?",
             r.platform != NULL ? r.platform : "?");
    s += line;
    s += "Code name: ";
    s += r.name != NULL && r.name[0] != '\0' ? iCodesPlainText(r.name) : std::string("(no name)");
    s += "\nFormat: ";
    s += iCodesFormatName(r.format);
    s += "\n--- code ---\n";
    std::vector<std::string> lines = iCodesLines(r.text, NULL, NULL);
    for (size_t i = 0; i < lines.size(); i++)
    {
        s += lines[i];
        s += '\n';
    }
    s += "--- what each line touches ---\n";
    if (r.reportCount <= 0 || r.reports == NULL)
    {
        s += "(no report)\n";
    }
    static const char* const kStatus[] = { "runs", "runs, with a side effect", "needs a port patch",
                                           "not needed", "unknown", "not a code line" };
    for (S32 i = 0; r.reports != NULL && i < r.reportCount; i++)
    {
        const iGeckoLineReport& rep = r.reports[i];
        const S32 st = (S32)rep.status;
        snprintf(line, sizeof(line), "%d  %s: %.*s\n", (int)rep.line,
                 st >= 0 && st < 6 ? kStatus[st] : "?", (int)sizeof(rep.text), rep.text);
        s += line;
    }
    s += "--- known code ---\n";
    iCodeMatch match;
    if (iCodesRecognise(r.text, &match))
    {
        const iCodeListEntry* e = iCodeListAt(match.entry);
        snprintf(line, sizeof(line), "%s %s (%s). Route: %s%s%s.\n",
                 match.exact ? "Matches" : "Partly matches", e->id, iCodesPlainText(e->name).c_str(),
                 iCodeRouteTitle(e->route),
                 e->place[0] != '\0' ? ", " : "", e->place);
        s += line;
        if (!match.exact && !match.differing.empty())
        {
            s += "Lines that differ:";
            for (size_t i = 0; i < match.differing.size(); i++)
            {
                snprintf(line, sizeof(line), " %d", (int)match.differing[i]);
                s += line;
            }
            s += "\n";
        }
    }
    else
    {
        s += "Not in the list of known codes.\n";
    }
    s += "--- note from the player ---\n";
    s += r.note != NULL && r.note[0] != '\0' ? r.note : "(none)";
    s += "\n";
    return s;
}

const char* iCodesPlatformName()
{
#if defined(__3DS__)
    return "Nintendo 3DS";
#elif defined(__SWITCH__)
    return "Nintendo Switch";
#elif defined(__ANDROID__)
#if defined(__aarch64__)
    return "Android arm64";
#else
    return "Android";
#endif
#elif defined(_WIN32)
#if defined(_M_ARM64) || defined(__aarch64__)
    return "Windows ARM64";
#elif defined(_WIN64)
    return "Windows x64";
#else
    return "Windows x86";
#endif
#elif defined(__APPLE__)
#if defined(__aarch64__)
    return "macOS arm64";
#else
    return "macOS x86-64";
#endif
#elif defined(__linux__)
#if defined(__aarch64__)
    return "Linux arm64";
#else
    return "Linux x86-64";
#endif
#else
    return "unknown";
#endif
}
