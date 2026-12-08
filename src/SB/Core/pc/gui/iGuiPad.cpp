// The on-screen keyboard (the pad) for every text field of the overlay
// (docs/GUI.md, "Typing").
//
// Owner's test 2026-12-06: "Phone and switch need to have an on screen
// keyboard for everything, with a small button for opening the system
// keyboard." On Android and the Switch (PadFirst) every field is drawn
// read-only, so the system keyboard never opens by itself: a tap or a
// controller's A on the field opens this pad right under it, and the
// Keyboard button beside the field makes it editable and opens the system's
// keyboard in it. On a computer the fields are ImGui's as before; the Co-op
// tab's name and code pads are this pad there, opened by their buttons.
//
// One QWERTY pad in columns (1 Q A Z, 2 W S X, ...: a real keyboard's stagger
// would send the d-pad's down one key to the left, as ImGui scores a move
// down from the key's left edge). Which keys are lit comes from the field's
// own character filter; the rest are greyed, and the controller's cursor
// passes over them. Letters with Shift (for one letter), the digits, a page
// of symbols when the field takes any, Space, Delete and Done, and Enter for
// a field of several lines. The pad types at the end of the text and deletes
// from its end: a field shown read-only has no cursor to move.

#include "imgui.h"
#include "imgui_internal.h" // the controller's cursor, the field's active state, window scroll

#include <SDL3/SDL.h>

#include "gui/iGui.h"
#include "gui/iGuiInternal.h"
#include "iConfig.h"

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace
{
    // The rows under the digits. The letters' last row goes on with . - _
    // when the field takes any of them; the symbols' page has every other
    // printable character (and those three again).
    const char kDigits[] = "1234567890";
    const char* const kLetterRows[3] = { "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM" };
    const char kLetterMore[] = ".-_";
    const char* const kSymbolRows[3] = { "!@#$%^&*()~", "-_=+[]{}\\|`", ";:'\",./?<>" };
    // A pad without letters (a number) has its few symbols after the digits.
    const char kNumberMore[] = "-.";

    // The field the pad is open for, as its TextField drew it this frame.
    struct Field
    {
        ImGuiID id;
        char label[64];
        char* buf;
        size_t size;
        ImGuiInputTextCallback filter;
        iGui::PadSpec spec;
        S32 frame;           // the frame it was last drawn in
        ImGuiWindow* window; // the window it was drawn in
        ImRect rect;         // where, on screen
        bool secret;         // a password: no key of it is logged
    };

    bool sOpen;
    Field sField;
    char sAsked[64]; // PadOpen for a field not drawn yet: its label
    S32 sAskedFrame;
    bool sCursor; // put the controller's cursor on the first key
    char sHow[96];
    bool sShift;
    bool sSymbols;
    S32 sOpenFrame;              // the frame the pad opened in: a Start then is not its Done
    S32 sSettle;                 // frames left to bring the field and the pad into view
    float sTopContent = -1.0f;   // where the pad began in its window's content last frame
    float sFieldContent = -1.0f; // where its field began in its window's content last frame
    ImGuiID sDoneId;             // Done was pressed for this field: its TextField says so
    S32 sDoneFrame;
    ImGuiID sChangedId;          // the pad changed this field's text
    ImGuiID sSystemId;           // the field being typed with the system keyboard (PadFirst)
    ImGuiID sFocusId;            // put the keyboard focus in this field when it is drawn
    S32 sSystemFrame;            // the frame sSystemId (or sFocusId) was last drawn or asked for
    ImGuiID sFocusEndId;         // the focus was put there: its cursor goes to the text's end
    S32 sScrollEnd;              // frames to show the end of a field of several lines
    char sTyped[64];             // tests: the keys typed
    S32 sTypedCount;             // tests: keys typed in all
    char sTypedLast;             // tests: the last key typed
    // As last drawn (PadShown).
    S32 sDrawnFrame = -1;
    float sShownTop, sShownBottom, sViewTop, sViewBottom, sFieldTop, sFieldBottom;
    float sKeyHigh;   // the keys' height
    S32 sMoves;       // tests: frames on which what is above the pad moved (DrawPad's `shifted`)
    S32 sBoxLines;    // the lines a field of several lines shows while the pad types into it

    bool TouchWords()
    {
        return (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_IsTouchScreen) != 0;
    }

    bool IsLetter(char c)
    {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
    }

    char Upper(char c)
    {
        return (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c;
    }

    char Lower(char c)
    {
        return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
    }

    // Whether `filter` (ImGui's character filter callback) lets `c` in. No
    // filter: any printable character.
    bool Takes(ImGuiInputTextCallback filter, char c)
    {
        if (c < 32 || c > 126)
        {
            return false;
        }
        if (filter == NULL)
        {
            return true;
        }
        ImGuiInputTextCallbackData d;
        d.Ctx = ImGui::GetCurrentContext();
        d.EventFlag = ImGuiInputTextFlags_CallbackCharFilter;
        d.Flags = ImGuiInputTextFlags_CallbackCharFilter;
        d.EventChar = (ImWchar)(unsigned char)c;
        return filter(&d) == 0 && d.EventChar == (ImWchar)(unsigned char)c;
    }

    // A key is lit when the pad's keys (the field's filter by default) take it.
    bool Lit(char c)
    {
        return Takes(sField.spec.keys != NULL ? sField.spec.keys : sField.filter, c);
    }

    // What the pad for the field shows.
    struct Layout
    {
        bool letters; // the letter rows
        bool cases;   // both cases: Shift
        bool more;    // . - _ after M
        bool symbols; // a page of symbols
        bool space;
        char row0[16]; // the digits, and a number's - and .
        S32 widest;    // keys in the widest row
        S32 rows;      // rows of keys
    };

    Layout Plan()
    {
        Layout l;
        memset(&l, 0, sizeof(l));
        const bool capitals = (sField.spec.flags & iGui::PAD_CAPITALS) != 0;
        for (char c = 'A'; c <= 'Z'; c++)
        {
            const bool up = Lit(c);
            const bool low = !capitals && Lit(Lower(c));
            l.letters = l.letters || up || low;
            l.cases = l.cases || (up && low);
        }
        for (const char* m = kLetterMore; l.letters && *m != '\0'; m++)
        {
            l.more = l.more || Lit(*m);
        }
        snprintf(l.row0, sizeof(l.row0), "%s", kDigits);
        if (!l.letters)
        {
            for (const char* m = kNumberMore; *m != '\0'; m++)
            {
                if (Lit(*m))
                {
                    size_t n = strlen(l.row0);
                    l.row0[n] = *m;
                    l.row0[n + 1] = '\0';
                }
            }
        }
        for (S32 r = 0; r < 3 && !l.symbols; r++)
        {
            for (const char* s = kSymbolRows[r]; *s != '\0' && !l.symbols; s++)
            {
                const bool shown = (l.more && strchr(kLetterMore, *s) != NULL) || strchr(l.row0, *s) != NULL;
                l.symbols = !shown && Lit(*s);
            }
        }
        l.space = Lit(' ');
        l.widest = (S32)strlen(l.row0);
        if (l.letters && l.widest < 10)
        {
            l.widest = 10;
        }
        if (l.symbols && l.widest < 11)
        {
            l.widest = 11;
        }
        l.rows = (l.letters || l.symbols) ? 4 : 1;
        return l;
    }

    // The height the field's row and the pad share: what the window shows of
    // its content (the title, the tabs and the buttons under them are not
    // room). A window that grows with what it holds (a popup) is measured by
    // the screen instead.
    float ViewHeight()
    {
        ImGuiWindow* w = ImGui::GetCurrentWindow();
        if ((w->Flags & ImGuiWindowFlags_AlwaysAutoResize) != 0)
        {
            const ImGuiStyle& style = ImGui::GetStyle();
            return ImGui::GetMainViewport()->WorkSize.y * 0.85f - 2.0f * style.WindowPadding.y -
                   3.0f * style.ItemSpacing.y;
        }
        return w->InnerClipRect.GetHeight();
    }

    // The shortest a key gets: a line and a half of text. Below that a key's
    // letter no longer fits it with a margin and a fingertip covers more than
    // the key; a field that needs more room shows fewer lines (TextField).
    float LowestKey()
    {
        return floorf(ImGui::GetFontSize() * 1.5f);
    }

    // The pad's height, from the top of its first row to the help line's last
    // pixel, for keys `high` tall: as DrawPad places them (whole pixels; the
    // rows and the wide keys with the keys' gap under them).
    float PadHeight(const Layout& l, float high)
    {
        const float gap = floorf(high * 0.14f);
        return (float)l.rows * (high + gap) + floorf(high * 0.9f) + gap + ImGui::GetTextLineHeight();
    }

    // The keys' size (width, height): as large as on a phone or a TV, within
    // what the window shows (`above`: the field's row, from its top to where
    // the pad begins; the rows of keys, the row of wide keys and the line
    // under them) and its width (the widest row). The tallest whole-pixel key
    // that fits is taken, so the pad's last pixel is in view on the frame it
    // opens. A short window (a phone held sideways) keeps the keys' width:
    // they are then wider than tall, still a finger's size.
    ImVec2 KeySize(const Layout& l, float above)
    {
        const float font = ImGui::GetFontSize();
        const float full = font * (TouchWords() ? 2.6f : 2.1f);
        ImGuiWindow* w = ImGui::GetCurrentWindow();
        const bool grows = (w->Flags & ImGuiWindowFlags_AlwaysAutoResize) != 0;
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        const ImGuiStyle& style = ImGui::GetStyle();
        const float room = ViewHeight() - above;
        const float lowest = LowestKey();
        float high = floorf(full);
        while (high > lowest && PadHeight(l, high) > room)
        {
            high -= 1.0f;
        }
        const float width =
            grows ? vp->WorkSize.x * 0.9f - 2.0f * style.WindowPadding.x : ImGui::GetContentRegionAvail().x;
        const float gap = high * 0.14f;
        float wide = full;
        if (width > 0.0f && wide * (float)l.widest + gap * (float)(l.widest - 1) > width)
        {
            wide = fmaxf((width - gap * (float)(l.widest - 1)) / (float)l.widest, font * 1.2f);
        }
        if (high > wide)
        {
            high = wide;
        }
        // Whole pixels: ImGui places each row on one, and a fraction a row
        // would add up to the last pixel of the pad under the window's edge.
        return ImVec2(floorf(wide), floorf(high));
    }

    // --- tests: TSSM_GUI_PAD_TEST --------------------------------------------------

    // What a test may tap: the fields (by label), their Keyboard buttons
    // ("kbd:" and the label) and the pad's keys ("key:" and the character, or
    // the wide key's name). Last frame's, for this frame's taps.
    struct Spot
    {
        char name[72];
        ImRect rect;
        bool visible;
        bool enabled;
    };
    const S32 kMaxSpots = 96;
    Spot sSpots[2][kMaxSpots];
    S32 sSpotCount[2];
    S32 sSpotNow; // the set being filled this frame
    // What is above the pad moved in that frame (DrawPad's `shifted`): the
    // field's spot is where no finger would aim, for a frame.
    bool sSpotsAway[2];

    // The fields as last drawn, for `check`.
    struct Seen
    {
        char label[64];
        char text[200];
        size_t length;
        U32 hash; // the whole text's, for match
        bool password;
        bool active;
    };

    U32 Hash(const char* text)
    {
        U32 h = 2166136261u;
        for (const char* p = text; *p != '\0'; p++)
        {
            h = (h ^ (U32)(unsigned char)*p) * 16777619u;
        }
        return h;
    }
    const S32 kMaxSeen = 24;
    Seen sSeen[2][kMaxSeen];
    S32 sSeenCount[2];

    S32 sTest = -1; // 1: TSSM_GUI_PAD_TEST is set
    char sScrollTo[72];

    void NoteSpot(const char* name, bool enabled)
    {
        if (sTest != 1)
        {
            return;
        }
        if (sScrollTo[0] != '\0' && strcmp(sScrollTo, name) == 0 && !ImGui::IsItemVisible())
        {
            ImGui::SetScrollHereY(0.5f);
        }
        S32& n = sSpotCount[sSpotNow];
        if (n >= kMaxSpots)
        {
            return;
        }
        Spot& s = sSpots[sSpotNow][n++];
        snprintf(s.name, sizeof(s.name), "%s", name);
        s.rect = ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
        s.visible = ImGui::IsItemVisible();
        s.enabled = enabled;
    }

    void NoteField(const char* label, const char* buf, bool password, bool active)
    {
        if (sTest != 1)
        {
            return;
        }
        S32& n = sSeenCount[sSpotNow];
        if (n >= kMaxSeen)
        {
            return;
        }
        Seen& s = sSeen[sSpotNow][n++];
        snprintf(s.label, sizeof(s.label), "%s", label);
        s.length = strlen(buf);
        s.hash = Hash(buf);
        s.password = password;
        s.active = active;
        // Only the test's own words reach the log, and never a password's.
        size_t o = 0;
        for (const char* p = buf; !password && *p != '\0' && o + 3 < sizeof(s.text); p++)
        {
            if (*p == '\n')
            {
                s.text[o++] = '|';
            }
            else if ((unsigned char)*p >= 32 && (unsigned char)*p < 127)
            {
                s.text[o++] = *p;
            }
            else
            {
                s.text[o++] = '?';
            }
        }
        s.text[o] = '\0';
    }

    const Spot* FindSpot(const char* name)
    {
        const S32 last = 1 - sSpotNow;
        for (S32 i = 0; i < sSpotCount[last]; i++)
        {
            if (strcmp(sSpots[last][i].name, name) == 0)
            {
                return &sSpots[last][i];
            }
        }
        return NULL;
    }

    // --- typing ---------------------------------------------------------------------

    size_t Cap()
    {
        size_t cap = sField.size > 0 ? sField.size - 1 : 0;
        if (sField.spec.max > 0 && sField.spec.max < cap)
        {
            cap = sField.spec.max;
        }
        return cap;
    }

    void Changed()
    {
        sChangedId = sField.id;
        if (sField.spec.flags & iGui::PAD_MULTILINE)
        {
            sScrollEnd = 2;
        }
        // A field being typed in (on a computer, with the real keyboard) keeps
        // a copy of its own: it takes the new text. Only while it is active:
        // ImGui keeps the last field's state after it lets go, and a
        // read-only field's state has no copy to reload (a null read).
        ImGuiInputTextState* st = ImGui::GetInputTextState(sField.id);
        if (st != NULL && ImGui::GetActiveID() == sField.id)
        {
            st->ReloadUserBufAndMoveToEnd();
        }
    }

    void TypeChar(char c)
    {
        if (sField.buf == NULL)
        {
            return;
        }
        const size_t n = strlen(sField.buf);
        if (n < Cap() && n + 1 < sField.size)
        {
            sField.buf[n] = c;
            sField.buf[n + 1] = '\0';
            Changed();
        }
        sShift = false;
        sTypedCount++;
        sTypedLast = c;
        const size_t t = strlen(sTyped);
        if (t + 1 < sizeof(sTyped))
        {
            sTyped[t] = c == '\n' ? '|' : c;
            sTyped[t + 1] = '\0';
        }
    }

    void DeleteChar()
    {
        if (sField.buf == NULL)
        {
            return;
        }
        size_t n = strlen(sField.buf);
        if (sField.spec.flags & iGui::PAD_SKIP_DASHES)
        {
            while (n > 0 && (sField.buf[n - 1] == '-' || sField.buf[n - 1] == ' '))
            {
                n--;
            }
        }
        if (n > 0)
        {
            // The whole of a character the system keyboard typed (UTF-8).
            n--;
            while (n > 0 && ((unsigned char)sField.buf[n] & 0xC0) == 0x80)
            {
                n--;
            }
        }
        sField.buf[n] = '\0';
        Changed();
        if (sField.spec.flags & iGui::PAD_SHIFT_FIRST)
        {
            sShift = sField.buf[0] == '\0';
        }
    }

    void ClearText()
    {
        if (sField.buf == NULL)
        {
            return;
        }
        sField.buf[0] = '\0';
        Changed();
        if (sField.spec.flags & iGui::PAD_SHIFT_FIRST)
        {
            sShift = true;
        }
    }

    // --- open and close ---------------------------------------------------------------

    void CloseNow(const char* why)
    {
        sAsked[0] = '\0';
        if (!sOpen)
        {
            return;
        }
        // The text only while its field is still drawn (a number's is its own).
        const bool drawn = sField.buf != NULL && ImGui::GetCurrentContext() != NULL &&
                           sField.frame >= ImGui::GetFrameCount() - 1;
        printf("tssm: gui: pad: closed for '%s' (%s); it reads %u characters\n", sField.label, why,
               drawn ? (unsigned)strlen(sField.buf) : 0u);
        fflush(stdout);
        sOpen = false;
        sField.buf = NULL;
        sField.id = 0;
        sTopContent = -1.0f;
        sFieldContent = -1.0f;
    }

    // The pad opens for the field being drawn with this id.
    void Claim(ImGuiID id, const char* label, char* buf, size_t size, ImGuiInputTextCallback filter,
               const iGui::PadSpec* spec)
    {
        sOpen = true;
        sAsked[0] = '\0';
        sField.id = id;
        snprintf(sField.label, sizeof(sField.label), "%s", label);
        sField.buf = buf;
        sField.size = size;
        sField.filter = filter;
        sField.spec = *spec;
        sField.frame = ImGui::GetFrameCount();
        sField.window = ImGui::GetCurrentWindow();
        sShift = (spec->flags & iGui::PAD_SHIFT_FIRST) != 0 && buf[0] == '\0';
        sSymbols = false;
        sOpenFrame = ImGui::GetFrameCount();
        sSettle = 5;
        sTopContent = -1.0f;
        sFieldContent = -1.0f;
        printf("tssm: gui: pad: open for '%s' (%s)\n", label, sHow);
        fflush(stdout);
    }

    // The system keyboard in the field instead of the pad.
    void OpenSystem(ImGuiID id, const char* label, const char* how)
    {
        if (sOpen)
        {
            CloseNow("the system keyboard opened");
        }
        sSystemId = id;
        sFocusId = id;
        sSystemFrame = ImGui::GetFrameCount();
        printf("tssm: gui: pad: the system keyboard for '%s' (%s)\n", label, how);
        fflush(stdout);
    }

    // The field typed with the system keyboard goes back to the pad's
    // read-only way: the overlay closed, or the field is no longer drawn
    // (ImGui then drops its active state without the field seeing it let go).
    void DropSystem(const char* why)
    {
        if (sSystemId != 0)
        {
            if (ImGui::GetCurrentContext() != NULL && ImGui::GetActiveID() == sSystemId)
            {
                ImGui::ClearActiveID();
            }
            sSystemId = 0;
            printf("tssm: gui: pad: the system keyboard's field let go (%s)\n", why);
            fflush(stdout);
        }
        sFocusId = 0;
        sFocusEndId = 0;
    }

    // The controller's help line under the pad, from what it has.
    void HelpLine(const Layout& l, const char* done)
    {
        const U32 flags = sField.spec.flags;
        const bool join = strcmp(done, "Join") == 0;
        char line[200];
#ifdef __SWITCH__
        snprintf(line, sizeof(line), "B types, A deletes%s%s, + %s.",
                 l.cases ? ", X is Shift" : ((flags & iGui::PAD_KEYBOARD_KEY) ? ", X opens the keyboard" : ""),
                 (l.symbols && l.letters) ? ", Y switches to symbols" : "", join ? "joins" : "is done");
        ImGui::TextDisabled("%s", line);
#else
        if (TouchWords() && !SDL_HasGamepad())
        {
            snprintf(line, sizeof(line), "Tap the keys, then %s.%s", done,
                     (flags & iGui::PAD_KEYBOARD_KEY) ? " Keyboard opens the phone's keyboard." :
                     iGui::PadFirst()                 ? " Keyboard beside the field opens the phone's keyboard." :
                                                        "");
        }
        else
        {
            snprintf(line, sizeof(line), "Controller: A types, B deletes%s%s, Start %s.",
                     l.cases ? ", Y is Shift" : ((flags & iGui::PAD_KEYBOARD_KEY) ? ", Y opens the keyboard" : ""),
                     (l.symbols && l.letters) ? ", X switches to symbols" : "", join ? "joins" : "is done");
        }
        ImGui::TextDisabled("%s", line);
#endif
    }

    // The QWERTY rows of the page shown; the character pressed, or 0.
    char DrawKeys(const Layout& l, const ImVec2& key)
    {
        const bool capitals = (sField.spec.flags & iGui::PAD_CAPITALS) != 0;
        const bool symbolsPage = l.symbols && (sSymbols || !l.letters);
        const bool lettersPage = l.letters && !symbolsPage;
        char rows[4][16];
        S32 count = 0;
        snprintf(rows[count++], sizeof(rows[0]), "%s", l.row0);
        if (lettersPage)
        {
            snprintf(rows[count++], sizeof(rows[0]), "%s", kLetterRows[0]);
            snprintf(rows[count++], sizeof(rows[0]), "%s", kLetterRows[1]);
            snprintf(rows[count++], sizeof(rows[0]), "%s%s", kLetterRows[2], l.more ? kLetterMore : "");
        }
        else if (symbolsPage)
        {
            for (S32 r = 0; r < 3; r++)
            {
                snprintf(rows[count++], sizeof(rows[0]), "%s", kSymbolRows[r]);
            }
        }

        char typed = 0;
        // The keys' letters as large as a key's height lets them be.
        const float base = ImGui::GetStyle().FontSizeBase;
        ImGui::PushFont(NULL, fmaxf(base * 0.9f, fminf(base * 1.3f, base * 1.3f * key.y / (ImGui::GetFontSize() * 2.1f))));
        for (S32 r = 0; r < count; r++)
        {
            for (S32 k = 0; rows[r][k] != '\0'; k++)
            {
                char c = rows[r][k];
                if (IsLetter(c))
                {
                    // Capitals with Shift, or where the field takes no other.
                    const bool up = capitals || (l.cases ? sShift : !Lit(Lower(c)));
                    c = up ? Upper(c) : Lower(c);
                }
                const bool lit = Lit(c);
                // The key's id stays when Shift or the page changes its
                // character, so the controller's cursor stays on it; the
                // character is drawn on it (a '#' in a label would be read
                // as the id's start).
                const char text[2] = { c, '\0' };
                ImGui::PushID(r * 16 + k);
                ImGui::BeginDisabled(!lit);
                if (ImGui::Button("###key", key))
                {
                    typed = c;
                }
                const ImVec2 lo = ImGui::GetItemRectMin();
                const ImVec2 hi = ImGui::GetItemRectMax();
                ImGui::RenderTextClipped(lo, hi, text, text + 1, NULL, ImVec2(0.5f, 0.5f));
                char spot[8];
                snprintf(spot, sizeof(spot), "key:%c", c);
                NoteSpot(spot, lit);
                ImGui::EndDisabled();
                if (r == 0 && k == 0 && sCursor)
                {
                    ImGui::SetFocusID(ImGui::GetItemID(), ImGui::GetCurrentWindow());
                    ImGui::SetNavCursorVisible(true);
                    sCursor = false;
                }
                ImGui::PopID();
                if (rows[r][k + 1] != '\0')
                {
                    ImGui::SameLine();
                }
            }
        }
        ImGui::PopFont();
        return typed;
    }

    enum Wide
    {
        WIDE_SHIFT,
        WIDE_SYMBOLS,
        WIDE_SPACE,
        WIDE_DELETE,
        WIDE_CLEAR,
        WIDE_ENTER,
        WIDE_KEYBOARD,
        WIDE_DONE,
    };

    void DrawPad()
    {
        const Layout l = Plan();
        const U32 flags = sField.spec.flags;
        const char* done = sField.spec.done != NULL ? sField.spec.done : "Done";
        const S32 frame = ImGui::GetFrameCount();

        // Something above it grew or shrank while it is open (a game listed
        // once a search answers, the Co-op tab's checklist after 5 s): the
        // pad stays where it was on screen.
        const float top = ImGui::GetCursorPosY();
        float shifted = 0.0f;
        if (sSettle == 0 && sTopContent >= 0.0f && fabsf(top - sTopContent) > 0.5f)
        {
            shifted = top - sTopContent;
            ImGui::SetScrollY(ImGui::GetScrollY() + shifted);
        }
        sTopContent = top;
        const float padTop = ImGui::GetCursorScreenPos().y;
        const ImVec2 key = KeySize(l, fmaxf(padTop - sField.rect.Min.y, 0.0f));
        const float gap = floorf(key.y * 0.14f);
        sMoves += shifted != 0.0f ? 1 : 0;
        if (shifted != 0.0f)
        {
            sSpotsAway[sSpotNow] = true;
        }

        // The scroll above puts the pad back from the next frame on. In this
        // one it is drawn where it was (the flow under it goes on where it
        // would be), so a tap pressed or let go on this frame types the key
        // the finger aimed at: drawn `shifted` away, the key under the finger
        // was another one or none, and the tap was lost or typed that.
        const float x0 = ImGui::GetCursorScreenPos().x;
        if (shifted != 0.0f)
        {
            ImGui::SetCursorScreenPos(ImVec2(x0, padTop - shifted));
        }

        ImGui::PushID("tssmpad");
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(gap, gap));
        const char typed = DrawKeys(l, key);

        S32 wide[8];
        S32 n = 0;
        if (l.cases)
        {
            wide[n++] = WIDE_SHIFT;
        }
        if (l.symbols && l.letters)
        {
            wide[n++] = WIDE_SYMBOLS;
        }
        if (l.space)
        {
            wide[n++] = WIDE_SPACE;
        }
        wide[n++] = WIDE_DELETE;
        if (flags & iGui::PAD_CLEAR)
        {
            wide[n++] = WIDE_CLEAR;
        }
        if (flags & iGui::PAD_MULTILINE)
        {
            wide[n++] = WIDE_ENTER;
        }
        if (flags & iGui::PAD_KEYBOARD_KEY)
        {
            wide[n++] = WIDE_KEYBOARD;
        }
        wide[n++] = WIDE_DONE;
        // Across the widest row of keys.
        float total = (float)l.widest * key.x + (float)(l.widest - 1) * gap;
        // Never narrower than their words.
        float longest = 0.0f;
        for (S32 i = 0; i < n; i++)
        {
            static const char* const kWords[] = { "Shift", "ABC", "Space", "Delete", "Clear", "Enter", "Keyboard", "" };
            const char* text = wide[i] == WIDE_DONE ? done : kWords[wide[i]];
            longest = fmaxf(longest, ImGui::CalcTextSize(text).x + 2.0f * ImGui::GetStyle().FramePadding.x);
        }
        total = fmaxf(total, longest * (float)n + (float)(n - 1) * gap);
        const ImVec2 size((total - (float)(n - 1) * gap) / (float)n, floorf(key.y * 0.9f));
        bool pressed[8] = {};
        for (S32 i = 0; i < n; i++)
        {
            static const char* const kNames[] = { "Shift", "Symbols", "Space", "Delete",
                                                  "Clear", "Enter", "Keyboard", "Done" };
            const char* text = kNames[wide[i]];
            bool lit = false;
            if (wide[i] == WIDE_SHIFT)
            {
                lit = sShift;
            }
            else if (wide[i] == WIDE_SYMBOLS)
            {
                text = sSymbols ? "ABC" : "#+=";
                lit = sSymbols;
            }
            else if (wide[i] == WIDE_DONE)
            {
                text = done;
            }
            if (i > 0)
            {
                ImGui::SameLine();
            }
            if (lit)
            {
                ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
            }
            char label[48];
            snprintf(label, sizeof(label), "%s###wide%d", text, (int)wide[i]);
            pressed[i] = ImGui::Button(label, size);
            if (lit)
            {
                ImGui::PopStyleColor();
            }
            char spot[24];
            snprintf(spot, sizeof(spot), "key:%s", kNames[wide[i]]);
            NoteSpot(spot, true);
        }
        ImGui::PopStyleVar();
        HelpLine(l, done);
        ImGui::PopID();

        // As drawn, for the tests; then the field and the pad into view while
        // it settles (a few frames after it opens).
        ImGuiWindow* win = ImGui::GetCurrentWindow();
        sShownTop = padTop - shifted;
        sShownBottom = ImGui::GetItemRectMax().y;
        sFieldTop = sField.rect.Min.y;
        sFieldBottom = sField.rect.Max.y;
        sViewTop = win->InnerClipRect.Min.y;
        sViewBottom = win->InnerClipRect.Max.y;
        sDrawnFrame = frame;
        sKeyHigh = key.y;
        if (shifted != 0.0f)
        {
            // Back where the flow goes on, by an item (a pixel's), so the
            // window's size counts what follows as it will be.
            ImGui::SetCursorScreenPos(
                ImVec2(x0, ImGui::GetCursorScreenPos().y + shifted - ImGui::GetStyle().ItemSpacing.y - 1.0f));
            ImGui::Dummy(ImVec2(0.0f, 1.0f));
        }
        if (sSettle > 0)
        {
            sSettle--;
            float delta = 0.0f;
            if (sShownBottom > sViewBottom)
            {
                delta = sShownBottom - sViewBottom;
            }
            if (sFieldTop - delta < sViewTop)
            {
                delta = sFieldTop - sViewTop;
            }
            if (fabsf(delta) > 0.5f)
            {
                ImGui::SetScrollY(ImGui::GetScrollY() + delta);
            }
        }

        bool shift = false, symbols = false, del = false, clear = false, enter = false, keyboard = false;
        bool finish = false, close = false;
        for (S32 i = 0; i < n; i++)
        {
            if (!pressed[i])
            {
                continue;
            }
            switch (wide[i])
            {
            case WIDE_SHIFT: shift = true; break;
            case WIDE_SYMBOLS: symbols = true; break;
            case WIDE_SPACE: break;
            case WIDE_DELETE: del = true; break;
            case WIDE_CLEAR: clear = true; break;
            case WIDE_ENTER: enter = true; break;
            case WIDE_KEYBOARD: keyboard = true; break;
            case WIDE_DONE: finish = true; break;
            }
        }
        // A controller: B deletes (and on an empty field closes the pad), Y
        // is Shift (or the keyboard, on a pad without Shift that has it), X
        // the symbols, Start is done (not the Start that opened it, nor with
        // Back held: Back+Start closes the overlay). Routed here, so ImGui's
        // own B does not drop the cursor.
        if (ImGui::Shortcut(ImGuiKey_GamepadFaceRight, ImGuiInputFlags_RouteGlobal))
        {
            if (sField.buf == NULL || sField.buf[0] == '\0')
            {
                close = true;
            }
            else
            {
                del = true;
            }
        }
        if (ImGui::Shortcut(ImGuiKey_GamepadFaceUp, ImGuiInputFlags_RouteGlobal))
        {
            if (l.cases)
            {
                shift = true;
            }
            else if (flags & iGui::PAD_KEYBOARD_KEY)
            {
                keyboard = true;
            }
        }
        if (l.symbols && l.letters && ImGui::Shortcut(ImGuiKey_GamepadFaceLeft, ImGuiInputFlags_RouteGlobal))
        {
            symbols = true;
        }
        if (ImGui::Shortcut(ImGuiKey_GamepadStart, ImGuiInputFlags_RouteGlobal) &&
            !ImGui::IsKeyDown(ImGuiKey_GamepadBack) && frame != sOpenFrame)
        {
            finish = true;
        }

        if (typed != 0)
        {
            TypeChar(typed);
        }
        for (S32 i = 0; i < n; i++)
        {
            if (pressed[i] && wide[i] == WIDE_SPACE)
            {
                TypeChar(' ');
            }
        }
        if (enter)
        {
            TypeChar('\n');
        }
        if (shift)
        {
            sShift = !sShift;
        }
        if (symbols)
        {
            sSymbols = !sSymbols;
        }
        if (del)
        {
            DeleteChar();
        }
        if (clear)
        {
            ClearText();
        }
        if (keyboard)
        {
            if (iGui::PadFirst())
            {
                OpenSystem(sField.id, sField.label, "the pad's Keyboard");
            }
            else
            {
                // A computer: the real keyboard types in the field, the pad stays.
                sFocusId = sField.id;
                sSystemFrame = frame;
            }
        }
        if (finish && sOpen)
        {
            sDoneId = sField.id;
            sDoneFrame = frame;
            if (!(flags & iGui::PAD_KEEP_OPEN))
            {
                CloseNow(done);
            }
        }
        if (close && sOpen)
        {
            CloseNow("B on an empty field");
        }
    }

    // --- number fields --------------------------------------------------------------

    int IntFilter(ImGuiInputTextCallbackData* data)
    {
        const ImWchar c = data->EventChar;
        return ((c >= '0' && c <= '9') || c == '-') ? 0 : 1;
    }

    int FloatFilter(ImGuiInputTextCallbackData* data)
    {
        const ImWchar c = data->EventChar;
        return ((c >= '0' && c <= '9') || c == '-' || c == '.') ? 0 : 1;
    }

    // Tests: a number's - or + button, as "step-:" or "step+:" and the field's label.
    void NoteStep(const char* which, const char* field)
    {
        char spot[80];
        snprintf(spot, sizeof(spot), "%s%s", which, field);
        NoteSpot(spot, true);
    }

    // The text a number field's pad types into, while it is open for it.
    char sNumberText[32];
    ImGuiID sNumberId;

    // With PadFirst(): the number's field and its own - and + buttons. TRUE
    // when the number changed; `*v` is the new value.
    bool NumberField(const char* label, double* v, double step, bool real, const char* format)
    {
        ImGui::BeginGroup();
        ImGui::PushID(label);
        // The field's own label: the number's, hidden ("##UDP port").
        char field[72];
        snprintf(field, sizeof(field), "%s%s", strncmp(label, "##", 2) == 0 ? "" : "##", label);
        const ImGuiID id = ImGui::GetID(field);
        const ImGuiStyle& style = ImGui::GetStyle();
        const float button = ImGui::GetFrameHeight();
        const bool steps = step != 0.0;
        const float width = ImGui::CalcItemWidth() - (steps ? 2.0f * (button + style.ItemInnerSpacing.x) : 0.0f);

        char shown[32];
        if (real)
        {
            snprintf(shown, sizeof(shown), format, *v);
        }
        else
        {
            snprintf(shown, sizeof(shown), "%d", (int)*v);
        }
        static const iGui::PadSpec kNumber = { NULL, 16, iGui::PAD_CLEAR | iGui::PAD_APPLY_ON_LEAVE, NULL, NULL,
                                               NULL };
        char* buf = sNumberId == id ? sNumberText : shown;
        // A key the pad typed into this number's copy (last frame): the value
        // takes it at once, as ImGui's own InputInt does while it is typed in.
        // The field may stop being drawn, or Use or Start hosting read the
        // value, before any Done.
        const bool padTyped = sNumberId == id && sChangedId == id;
        ImGui::SetNextItemWidth(fmaxf(width, button));
        bool changed = false;
        const bool entered =
            iGui::TextField(field, NULL, buf, sizeof(sNumberText),
                            ImGuiInputTextFlags_CallbackCharFilter | ImGuiInputTextFlags_EnterReturnsTrue,
                            real ? FloatFilter : IntFilter, &kNumber);
        if (entered || (padTyped && buf == sNumberText))
        {
            char* end = NULL;
            const double typedValue = strtod(buf, &end);
            if (end != buf)
            {
                *v = typedValue;
                changed = true;
            }
            if (entered && buf == sNumberText)
            {
                sNumberId = 0;
            }
        }
        const bool mine = sOpen && sField.id == id;
        if (mine && sNumberId != id)
        {
            // The pad opened for it: it types into a copy of the value, kept
            // until its Done.
            sNumberId = id;
            snprintf(sNumberText, sizeof(sNumberText), "%s", shown);
            sField.buf = sNumberText;
            sField.size = sizeof(sNumberText);
        }
        else if (!mine && sNumberId == id)
        {
            sNumberId = 0; // closed without Done: the value has what was typed
        }
        if (steps)
        {
            ImGui::PushItemFlag(ImGuiItemFlags_ButtonRepeat, true);
            ImGui::SameLine(0.0f, style.ItemInnerSpacing.x);
            if (ImGui::Button("-", ImVec2(button, button)))
            {
                *v -= step;
                changed = true;
                // As InputScalar's own - and +: a repeat button is active from
                // its press, so a caller saves when it lets go
                // (IsItemDeactivatedAfterEdit), which needs the edit marked.
                ImGui::MarkItemEdited(ImGui::GetItemID());
                if (sNumberId == id)
                {
                    // The pad's copy is stale: it is taken again from the new
                    // value (as the caller keeps it) on the next frame.
                    sNumberId = 0;
                }
            }
            NoteStep("step-:", field);
            ImGui::SameLine(0.0f, style.ItemInnerSpacing.x);
            if (ImGui::Button("+", ImVec2(button, button)))
            {
                *v += step;
                changed = true;
                ImGui::MarkItemEdited(ImGui::GetItemID());
                if (sNumberId == id)
                {
                    sNumberId = 0;
                }
            }
            NoteStep("step+:", field);
            ImGui::PopItemFlag();
        }
        const char* end = ImGui::FindRenderedTextEnd(label);
        if (end != label)
        {
            ImGui::SameLine(0.0f, style.ItemInnerSpacing.x);
            ImGui::TextUnformatted(label, end);
        }
        ImGui::PopID();
        ImGui::EndGroup();
        return changed;
    }

    // --- tests: the driver ------------------------------------------------------------

    struct Step
    {
        S32 at;
        char action[16];
        char value[200];
    };
    const S32 kMaxSteps = 40;
    Step sSteps[kMaxSteps];
    S32 sStepCount, sStepPos;

    // A tap under way: SDL's mouse events as a touch screen sends them.
    S32 sTapStep;
    ImVec2 sTapAt;
    // A tap asked for, waiting for its target to be drawn.
    char sTapWant[72];
    S32 sTapSince;
    // Typing under way: the rest of the text, and page changes in a row.
    char sTypeText[200];
    size_t sTypePos;
    S32 sTypeTurns;
    // A virtual controller pressing buttons, 4 presents down and 4 up.
    SDL_Joystick* sVPad;
    SDL_JoystickID sVPadId;
    S32 sVPadButtons[64];
    S32 sVPadCount, sVPadPos, sVPadTick;

    void ReadTest()
    {
        const char* v = getenv("TSSM_GUI_PAD_TEST");
        sTest = (v != NULL && v[0] != '\0') ? 1 : 0;
        if (sTest != 1)
        {
            return;
        }
        // <present>:<action>=<value>; ... in order.
        char all[2048];
        snprintf(all, sizeof(all), "%s", v);
        for (char* s = strtok(all, ";"); s != NULL && sStepCount < kMaxSteps; s = strtok(NULL, ";"))
        {
            Step& st = sSteps[sStepCount];
            char* colon = strchr(s, ':');
            if (colon == NULL || atoi(s) <= 0)
            {
                continue;
            }
            st.at = atoi(s);
            char* a = colon + 1;
            char* eq = strchr(a, '=');
            st.value[0] = '\0';
            if (eq != NULL)
            {
                *eq = '\0';
                snprintf(st.value, sizeof(st.value), "%s", eq + 1);
            }
            snprintf(st.action, sizeof(st.action), "%s", a);
            sStepCount++;
        }
        printf("tssm: gui: pad test: %d steps\n", (int)sStepCount);
        fflush(stdout);
    }

    S32 VPadButton(const char* name)
    {
        static const struct
        {
            const char* name;
            S32 button;
        } kButtons[] = {
            { "a", SDL_GAMEPAD_BUTTON_SOUTH },       { "b", SDL_GAMEPAD_BUTTON_EAST },
            { "x", SDL_GAMEPAD_BUTTON_WEST },        { "y", SDL_GAMEPAD_BUTTON_NORTH },
            { "start", SDL_GAMEPAD_BUTTON_START },   { "back", SDL_GAMEPAD_BUTTON_BACK },
            { "up", SDL_GAMEPAD_BUTTON_DPAD_UP },    { "down", SDL_GAMEPAD_BUTTON_DPAD_DOWN },
            { "left", SDL_GAMEPAD_BUTTON_DPAD_LEFT }, { "right", SDL_GAMEPAD_BUTTON_DPAD_RIGHT },
        };
        for (size_t i = 0; i < sizeof(kButtons) / sizeof(kButtons[0]); i++)
        {
            if (strcmp(kButtons[i].name, name) == 0)
            {
                return kButtons[i].button;
            }
        }
        return -1;
    }

    void VPadStart(const char* value)
    {
        char seq[200];
        snprintf(seq, sizeof(seq), "%s", value);
        sVPadCount = 0;
        for (char* t = seq; t != NULL && *t != '\0' && sVPadCount < 64;)
        {
            char* dot = strchr(t, '.');
            if (dot != NULL)
            {
                *dot = '\0';
            }
            // name*N: N presses of it.
            S32 times = 1;
            char* star = strchr(t, '*');
            if (star != NULL)
            {
                *star = '\0';
                times = atoi(star + 1);
            }
            const S32 b = VPadButton(t);
            for (S32 i = 0; b >= 0 && i < times && sVPadCount < 64; i++)
            {
                sVPadButtons[sVPadCount++] = b;
            }
            t = dot != NULL ? dot + 1 : NULL;
        }
        SDL_VirtualJoystickDesc desc;
        SDL_INIT_INTERFACE(&desc);
        desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
        desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        desc.button_mask = (1u << SDL_GAMEPAD_BUTTON_COUNT) - 1u;
        desc.axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1u;
        desc.name = "TSSM pad test controller";
        sVPadId = SDL_AttachVirtualJoystick(&desc);
        sVPad = sVPadId != 0 ? SDL_OpenJoystick(sVPadId) : NULL;
        sVPadPos = 0;
        sVPadTick = -20; // ImGui's backend sees it first
        printf("tssm: gui: pad test: a virtual controller %s, %d presses\n",
               sVPad != NULL ? "plugged in" : "could not be plugged in", (int)sVPadCount);
        fflush(stdout);
    }

    void VPadStep()
    {
        if (sVPad == NULL)
        {
            return;
        }
        if (sVPadPos >= sVPadCount)
        {
            SDL_CloseJoystick(sVPad);
            SDL_DetachVirtualJoystick(sVPadId);
            sVPad = NULL;
            printf("tssm: gui: pad test: the virtual controller's presses are done\n");
            fflush(stdout);
            return;
        }
        if (sVPadTick < 0)
        {
            sVPadTick++;
            return;
        }
        SDL_SetJoystickVirtualButton(sVPad, sVPadButtons[sVPadPos], sVPadTick < 4);
        if (++sVPadTick >= 8)
        {
            sVPadTick = 0;
            sVPadPos++;
        }
    }

    // Tests (shift=, shiftdown=): space above the pad's field that grows or
    // shrinks to `sGrowTo` on the frame the next typed tap's release (or
    // press) reaches ImGui, as the Co-op tab's checklist does 5 s after it
    // opens. Until the pad closes.
    float sGrowTo = -1.0f;
    S32 sGrowStep; // the tap's step (after TapStep) on whose frame it happens: 4 the press, 6 the release
    bool sGrowArmed;
    float sGrown;

    // A key the typing tapped: whether the pad typed it. A tap that typed
    // nothing or another key is a dropped tap (said with the frames on which
    // what is above the pad moved meanwhile); a password's key is not named.
    char sTapKey;
    S32 sTapCount, sTapMoves;

    void TapTyped()
    {
        const bool one = sTypedCount == sTapCount + 1;
        char name[16];
        if (sField.secret)
        {
            snprintf(name, sizeof(name), "key:?");
        }
        else
        {
            snprintf(name, sizeof(name), "key:%s", sTapKey == '\n' ? "Enter" : sTapKey == ' ' ? "Space" : "");
            if (sTapKey != '\n' && sTapKey != ' ')
            {
                const size_t n = strlen(name);
                name[n] = sTapKey;
                name[n + 1] = '\0';
            }
        }
        const S32 moves = sMoves - sTapMoves;
        if (!one || sTypedLast != sTapKey)
        {
            char what[24];
            if (sTypedCount == sTapCount)
            {
                snprintf(what, sizeof(what), "nothing");
            }
            else if (sField.secret || sTypedLast < 32 || sTypedLast > 126 || sTypedLast == '\'')
            {
                snprintf(what, sizeof(what), "another key");
            }
            else
            {
                snprintf(what, sizeof(what), "'%c'", sTypedLast);
            }
            printf("tssm: gui: pad test: a tap on '%s' typed %s (what is above the pad moved on %d of its "
                   "frames)\n",
                   name, what, (int)moves);
            fflush(stdout);
        }
        else if (moves > 0)
        {
            printf("tssm: gui: pad test: a tap on '%s' typed its key while what is above the pad moved on %d of "
                   "its frames\n",
                   name, (int)moves);
            fflush(stdout);
        }
        sTapKey = 0;
    }

    // The tap's events, through the same path as a finger's (SDL's touch
    // mouse): the press with the move, then the release three presents later,
    // then four presents for the overlay to draw what it did.
    void TapStep()
    {
        SDL_Window* w = iGui::Window();
        if (sTapStep == 0 || w == NULL)
        {
            sTapStep = 0;
            return;
        }
        SDL_Event e;
        if (sTapStep == 1)
        {
            SDL_zero(e);
            e.motion.type = SDL_EVENT_MOUSE_MOTION;
            e.motion.timestamp = SDL_GetTicksNS();
            e.motion.windowID = SDL_GetWindowID(w);
            e.motion.which = SDL_TOUCH_MOUSEID;
            e.motion.x = sTapAt.x;
            e.motion.y = sTapAt.y;
            SDL_PushEvent(&e);
        }
        if (sTapStep == 1 || sTapStep == 4)
        {
            SDL_zero(e);
            e.button.type = sTapStep == 1 ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
            e.button.timestamp = SDL_GetTicksNS();
            e.button.windowID = SDL_GetWindowID(w);
            e.button.which = SDL_TOUCH_MOUSEID;
            e.button.button = SDL_BUTTON_LEFT;
            e.button.down = sTapStep == 1;
            e.button.clicks = 1;
            e.button.x = sTapAt.x;
            e.button.y = sTapAt.y;
            SDL_PushEvent(&e);
        }
        sTapStep = sTapStep >= 8 ? 0 : sTapStep + 1;
        if (sTapStep == 0 && sTapKey != 0)
        {
            TapTyped();
        }
    }

    // Asks for a tap on what the test names; TRUE once it started.
    bool TryTap(const char* name, S32 present, bool quiet = false)
    {
        const Spot* s = FindSpot(name);
        if (s == NULL || !s->visible)
        {
            snprintf(sScrollTo, sizeof(sScrollTo), "%s", name);
            return false;
        }
        sScrollTo[0] = '\0';
        sTapAt = ImVec2((s->rect.Min.x + s->rect.Max.x) * 0.5f, (s->rect.Min.y + s->rect.Max.y) * 0.5f);
        sTapStep = 1;
        if (!quiet)
        {
            printf("tssm: gui: pad test: present %d: a tap on '%s' at %.0f,%.0f (%s)\n", (int)present, name,
                   (double)sTapAt.x, (double)sTapAt.y, s->enabled ? "lit" : "greyed");
            fflush(stdout);
        }
        return true;
    }

    // The next key for the text being typed: the character's own key, or
    // Shift for a letter of the other case, or the other page.
    void TypeNext(S32 present)
    {
        if (sTypeText[sTypePos] == '\0')
        {
            sTypeText[0] = '\0';
            sTypePos = 0;
            printf("tssm: gui: pad test: present %d: typed on the pad\n", (int)present);
            fflush(stdout);
            return;
        }
        const char c = sTypeText[sTypePos] == '|' ? '\n' : sTypeText[sTypePos];
        char want[16];
        if (c == '\n' || c == ' ')
        {
            snprintf(want, sizeof(want), "key:%s", c == '\n' ? "Enter" : "Space");
        }
        else
        {
            snprintf(want, sizeof(want), "key:%c", c);
        }
        const Spot* s = FindSpot(want);
        if (s != NULL && s->enabled)
        {
            if (TryTap(want, present, true))
            {
                sTapKey = c;
                sTapCount = sTypedCount;
                sTapMoves = sMoves;
                sTypePos++;
                sTypeTurns = 0;
            }
            return;
        }
        char other[16];
        snprintf(other, sizeof(other), "key:%c", IsLetter(c) ? (Upper(c) == c ? Lower(c) : Upper(c)) : c);
        const Spot* o = IsLetter(c) ? FindSpot(other) : NULL;
        if (o != NULL && FindSpot("key:Shift") != NULL && sTypeTurns < 2)
        {
            sTypeTurns++;
            TryTap("key:Shift", present, true);
            return;
        }
        if (FindSpot("key:Symbols") != NULL && sTypeTurns < 2)
        {
            sTypeTurns++;
            TryTap("key:Symbols", present, true);
            return;
        }
        printf("tssm: gui: pad test: present %d: no key on the pad for the text's character %u; typing stopped\n",
               (int)present, (unsigned)sTypePos + 1);
        fflush(stdout);
        sTypeText[0] = '\0';
        sTypePos = 0;
    }

    void RunStep(const Step& st, S32 present)
    {
        const char* a = st.action;
        const char* v = st.value;
        if (strcmp(a, "tap") == 0)
        {
            snprintf(sTapWant, sizeof(sTapWant), "%s", v);
            sTapSince = present;
        }
        else if (strcmp(a, "type") == 0)
        {
            snprintf(sTypeText, sizeof(sTypeText), "%s", v);
            sTypePos = 0;
            sTypeTurns = 0;
            printf("tssm: gui: pad test: present %d: typing %u characters on the pad\n", (int)present,
                   (unsigned)strlen(v));
        }
        else if (strcmp(a, "vpad") == 0)
        {
            VPadStart(v);
        }
        else if (strcmp(a, "check") == 0)
        {
            const S32 last = 1 - sSpotNow;
            const Seen* seen = NULL;
            for (S32 i = 0; i < sSeenCount[last] && seen == NULL; i++)
            {
                if (strcmp(sSeen[last][i].label, v) == 0)
                {
                    seen = &sSeen[last][i];
                }
            }
            SDL_Window* w = iGui::Window();
            const bool system = w != NULL && SDL_TextInputActive(w);
            // ImGui's backend starts SDL's text input only in the window with
            // the keyboard focus: a test window behind another one (focus is
            // the desktop's) shows the overlay's request without SDL's state.
            const bool asks = ImGui::GetIO().WantTextInput;
            const bool focus = w != NULL && SDL_GetKeyboardFocus() == w;
            if (seen == NULL)
            {
                printf("tssm: gui: pad test: present %d: check '%s': not shown\n", (int)present, v);
            }
            else
            {
                printf("tssm: gui: pad test: present %d: check '%s': %u characters%s%s%s; the pad is %s; "
                       "the field %s; the system keyboard is %s (the overlay %s; the window %s the keyboard "
                       "focus)\n",
                       (int)present, v, (unsigned)seen->length, seen->password ? "" : ": \"",
                       seen->password ? "" : seen->text, seen->password ? "" : "\"",
                       iGui::PadOpenFor(v) ? "open for it" : (sOpen ? "open for another field" : "closed"),
                       seen->active ? "is being typed in" : "is not being typed in", system ? "on" : "off",
                       asks ? "asks for it" : "does not ask for it", focus ? "has" : "does not have");
            }
        }
        else if (strcmp(a, "match") == 0)
        {
            // match=<label>|<text>: whether the field reads that text (said
            // without either, so a password's test text stays out of the log).
            char label[72];
            snprintf(label, sizeof(label), "%s", v);
            char* bar = strchr(label, '|');
            const char* want = bar != NULL ? v + (bar - label) + 1 : "";
            if (bar != NULL)
            {
                *bar = '\0';
            }
            const S32 last = 1 - sSpotNow;
            const Seen* seen = NULL;
            for (S32 i = 0; i < sSeenCount[last] && seen == NULL; i++)
            {
                if (strcmp(sSeen[last][i].label, label) == 0)
                {
                    seen = &sSeen[last][i];
                }
            }
            printf("tssm: gui: pad test: present %d: match '%s': %s\n", (int)present, label,
                   seen == NULL                                             ? "not shown" :
                   seen->length == strlen(want) && seen->hash == Hash(want) ? "the field reads the text" :
                                                                              "the field reads something else");
        }
        else if (strcmp(a, "view") == 0)
        {
            float t, b, ft, fb, vt, vb;
            if (!iGui::PadShown(&t, &b, &ft, &fb, &vt, &vb))
            {
                printf("tssm: gui: pad test: present %d: view: no pad shown\n", (int)present);
            }
            else
            {
                const bool in = t >= vt - 0.5f && b <= vb + 0.5f && ft >= vt - 0.5f && fb <= vb + 0.5f &&
                                (fb <= t + 0.5f);
                // The keys' height against the shortest allowed, and the
                // lines a box of several lines shows, for the layout's rows.
                char lines[40] = "";
                if (sField.spec.flags & iGui::PAD_MULTILINE)
                {
                    snprintf(lines, sizeof(lines), "; the box shows %d lines", (int)sBoxLines);
                }
                printf("tssm: gui: pad test: present %d: view: the pad for '%s' and its field %s (field %.0f "
                       "to %.0f, pad %.0f to %.0f, the window shows %.0f to %.0f); keys %.0f tall, the shortest "
                       "%.0f%s\n",
                       (int)present, sField.label, in ? "are all in view, the pad under the field" :
                                                        "are NOT all in view",
                       ft, fb, t, b, vt, vb, (double)sKeyHigh, (double)LowestKey(), lines);
            }
        }
        else if (strcmp(a, "typed") == 0)
        {
            printf("tssm: gui: pad test: present %d: keys typed on the pad: %s\n", (int)present,
                   sTyped[0] != '\0' ? sTyped : "none");
            sTyped[0] = '\0';
        }
        else if (strcmp(a, "shot") == 0)
        {
            const char* dir = getenv("TSSM_CAPTURE_DIR");
            bool ok = dir != NULL && v[0] != '\0' && strlen(v) < 48;
            for (const char* c = v; ok && *c != '\0'; c++)
            {
                ok = (*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '-' || *c == '_';
            }
            if (ok)
            {
                char path[512];
                snprintf(path, sizeof(path), "%s/%s.png", dir, v);
                iGuiTestShot(path, false);
            }
            printf("tssm: gui: pad test: present %d: shot %s%s\n", (int)present, v, ok ? " asked for" : ": ignored");
        }
        else if (strcmp(a, "shift") == 0 || strcmp(a, "shiftdown") == 0)
        {
            // shift=<pixels>: the space above the open pad's field becomes
            // that tall on the frame the next typed key's release reaches
            // ImGui (shiftdown: its press), moving the field and the pad.
            sGrowTo = fmaxf((float)atof(v), 0.0f);
            sGrowStep = strcmp(a, "shift") == 0 ? 6 : 4;
            sGrowArmed = true;
            printf("tssm: gui: pad test: present %d: the space above the field becomes %.0f pixels on the next "
                   "key's %s\n",
                   (int)present, (double)sGrowTo, sGrowStep == 4 ? "press" : "release");
        }
        else if (strcmp(a, "close") == 0)
        {
            iGui::PadClose("the test closed it");
        }
        else if (strcmp(a, "text") == 0)
        {
            // What the system keyboard sends: characters for the field with
            // the keyboard's focus (ImGui's text input, as SDL's text events
            // reach it). Letters, digits and . : - only, so no secret is typed.
            bool ok = v[0] != '\0' && strlen(v) < 32;
            for (const char* c = v; ok && *c != '\0'; c++)
            {
                ok = IsLetter(*c) || (*c >= '0' && *c <= '9') || *c == '.' || *c == ':' || *c == '-';
            }
            if (ok)
            {
                ImGui::GetIO().AddInputCharactersUTF8(v);
            }
            printf("tssm: gui: pad test: present %d: the system keyboard's text %s\n", (int)present,
                   ok ? v : "ignored");
        }
        else if (strcmp(a, "saved") == 0)
        {
            // saved=<key>: the key's line in config.ini on disk (the file the
            // game wrote last), or that the file has none.
            const char* path = iConfigPath();
            FILE* f = path != NULL ? fopen(path, "rb") : NULL;
            char line[256];
            bool found = false;
            const size_t n = strlen(v);
            while (f != NULL && n > 0 && !found && fgets(line, sizeof(line), f) != NULL)
            {
                const char* p = line;
                while (*p == ' ' || *p == '\t')
                {
                    p++;
                }
                if (strncmp(p, v, n) == 0 && (p[n] == ' ' || p[n] == '='))
                {
                    found = true;
                    line[strcspn(line, "\r\n")] = '\0';
                    printf("tssm: gui: pad test: present %d: saved '%s': the file reads \"%s\"\n", (int)present,
                           v, p);
                }
            }
            if (f != NULL)
            {
                fclose(f);
            }
            if (!found)
            {
                printf("tssm: gui: pad test: present %d: saved '%s': not in the file\n", (int)present, v);
            }
        }
        else
        {
            printf("tssm: gui: pad test: '%s' is not one of the actions; ignored\n", a);
        }
        fflush(stdout);
    }
} // namespace

bool iGui::PadFirst()
{
#if defined(__ANDROID__) || defined(__SWITCH__)
    return true;
#else
    static int sForced = -1;
    if (sForced < 0)
    {
        const char* v = getenv("TSSM_GUI_TOUCH");
        sForced = (v != NULL && v[0] == '1') ? 1 : 0;
    }
    return sForced == 1;
#endif
}

ImGuiSliderFlags iGui::SliderFlags(ImGuiSliderFlags flags)
{
    return PadFirst() ? (flags | ImGuiSliderFlags_NoInput) : flags;
}

bool iGui::TextField(const char* label, const char* hint, char* buf, size_t size, ImGuiInputTextFlags flags,
                     ImGuiInputTextCallback filter, const PadSpec* spec, const ImVec2& multiline)
{
    static const PadSpec kPlain = { NULL, 0, 0, NULL, NULL, NULL };
    if (spec == NULL)
    {
        spec = &kPlain;
    }
    const bool lines = (spec->flags & PAD_MULTILINE) != 0;
    const bool first = PadFirst();
    const ImGuiID id = ImGui::GetID(label);
    const S32 frame = ImGui::GetFrameCount();

    if (sAsked[0] != '\0' && strcmp(sAsked, label) == 0)
    {
        Claim(id, label, buf, size, filter, spec);
    }
    bool target = sOpen && sField.id == id;
    const bool secret = (flags & ImGuiInputTextFlags_Password) != 0 || (spec->flags & PAD_SECRET) != 0;
    if (target)
    {
        sField.buf = buf;
        sField.size = size;
        sField.filter = filter;
        sField.spec = *spec;
        sField.frame = frame;
        sField.window = ImGui::GetCurrentWindow();
        sField.secret = secret;
    }
    const bool system = first && sSystemId == id;
    ImGuiInputTextFlags f = flags;
    if (first && !system)
    {
        // Shown, never typed in: the system keyboard opens only by its button.
        f |= ImGuiInputTextFlags_ReadOnly;
    }
    if (system)
    {
        sSystemFrame = frame;
    }
    if (sFocusId == id)
    {
        ImGui::SetKeyboardFocusHere();
        sFocusId = 0;
        sFocusEndId = id;
        sSystemFrame = frame; // the focus lands a frame or two later
    }
    // Tests: the space above the field (shift=).
    if (target && sGrown > 0.0f)
    {
        ImGui::Dummy(ImVec2(1.0f, sGrown));
    }
    // Something above the field grew or shrank this frame (DrawPad scrolls
    // it back from the next frame on): the field and its Keyboard button are
    // hit-tested where they were, as the pad's keys are, so a finger aimed at
    // the top row of keys does not land on the field that moved under it.
    ImGuiIO& io = ImGui::GetIO();
    const ImVec2 mouse = io.MousePos;
    if (target)
    {
        const float y = ImGui::GetCursorPosY();
        if (sSettle == 0 && sFieldContent >= 0.0f && fabsf(y - sFieldContent) > 0.5f &&
            ImGui::IsMousePosValid(&mouse))
        {
            io.MousePos.y += y - sFieldContent;
        }
        sFieldContent = y;
    }
    ImVec2 box = multiline;
    if (target)
    {
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImGui::GetStyleColorVec4(ImGuiCol_FrameBgActive));
        if (lines && first)
        {
            // Three lines while the pad types into it, so the box and the pad
            // fit on a phone's screen together (the end of the text shows);
            // fewer where the box and a pad of the shortest keys would not
            // (the row's spacing, and a pixel for its rounding, between them).
            const ImGuiStyle& style = ImGui::GetStyle();
            const float under = style.ItemSpacing.y + 1.0f + PadHeight(Plan(), LowestKey());
            const float view = ViewHeight();
            S32 n = 3;
            while (n > 1 && ImGui::GetTextLineHeight() * (float)n + 2.0f * style.FramePadding.y + under > view)
            {
                n--;
            }
            const float shown = ImGui::GetTextLineHeight() * (float)n + 2.0f * style.FramePadding.y;
            box.y = box.y > 0.0f ? fminf(box.y, shown) : shown;
            sBoxLines = (S32)((box.y - 2.0f * style.FramePadding.y) / ImGui::GetTextLineHeight() + 0.5f);
        }
    }
    bool r;
    if (lines)
    {
        r = ImGui::InputTextMultiline(label, buf, size, box, f, filter);
        if (target && sScrollEnd > 0)
        {
            // What the pad typed last is at the end: the box's own window
            // (the child InputTextMultiline draws in) scrolls down.
            ImGuiWindow* parent = ImGui::GetCurrentWindow();
            for (int i = 0; i < parent->DC.ChildWindows.Size; i++)
            {
                ImGuiWindow* child = parent->DC.ChildWindows[i];
                if (child != NULL && child->ChildId == id)
                {
                    ImGui::SetScrollY(child, FLT_MAX);
                }
            }
            sScrollEnd--;
        }
    }
    else if (hint != NULL)
    {
        r = ImGui::InputTextWithHint(label, hint, buf, size, f, filter);
    }
    else
    {
        r = ImGui::InputText(label, buf, size, f, filter);
    }
    if (target)
    {
        ImGui::PopStyleColor();
    }
    const bool activated = ImGui::IsItemActivated();
    const bool deactivated = ImGui::IsItemDeactivated();
    const bool afterEdit = ImGui::IsItemDeactivatedAfterEdit();
    const ImRect rect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
    NoteSpot(label, true);
    NoteField(label, buf, secret, ImGui::GetActiveID() == id);

    if (first && !system)
    {
        if (activated)
        {
            // A tap or A on the field: the pad, never the system keyboard.
            ImGui::ClearActiveID();
            ImGuiContext& g = *ImGui::GetCurrentContext();
            const bool pad = g.NavInputSource == ImGuiInputSource_Gamepad && g.NavCursorVisible;
            if (!(sOpen && sField.id == id))
            {
                char how[96];
                const int shownLength = (int)(ImGui::FindRenderedTextEnd(label) - label);
                snprintf(how, sizeof(how), "%s on %.*s",
                         pad                                                        ? "a controller's A" :
                         ImGui::GetIO().MouseSource == ImGuiMouseSource_TouchScreen ? "a tap" :
                                                                                      "a click",
                         shownLength > 0 ? shownLength : (int)strlen(label), label);
                PadOpen(label, pad, how);
                Claim(id, label, buf, size, filter, spec);
                sField.secret = secret;
                target = true;
            }
            else if (pad)
            {
                sCursor = true;
            }
            r = false;
        }
    }
    else
    {
        if (activated && sFocusEndId == id)
        {
            // Focus by a Keyboard button is ImGui's keyboard (nav) activation:
            // it selects the whole text (or keeps an old cursor), and the first
            // key from the keyboard would replace it. The keyboard goes on from
            // the text the pad typed: the cursor at its end, nothing selected.
            sFocusEndId = 0;
            ImGuiInputTextState* st = ImGui::GetInputTextState(id);
            if (st != NULL)
            {
                st->ReloadUserBufAndMoveToEnd();
            }
        }
        if (activated)
        {
            if (spec->keyboardOn != NULL)
            {
                spec->keyboardOn();
            }
            if (system)
            {
                // The system keyboard covers the lower half of a phone's
                // screen: the field goes to the top third.
                ImGui::SetScrollHereY(0.3f);
            }
        }
        if (deactivated)
        {
            if (spec->keyboardOff != NULL)
            {
                spec->keyboardOff();
            }
            if (system)
            {
                sSystemId = 0;
                printf("tssm: gui: pad: '%s' let go of the system keyboard; it reads %u characters\n", label,
                       (unsigned)strlen(buf));
                fflush(stdout);
            }
        }
        if (system && afterEdit && (spec->flags & PAD_APPLY_ON_LEAVE))
        {
            r = true;
        }
    }
    if (target)
    {
        sField.rect = rect;
    }

    if (first)
    {
        // The small button for the system keyboard.
        ImGui::SameLine();
        ImGui::PushID(label);
        ImGui::BeginDisabled(system);
        if (ImGui::SmallButton("Keyboard"))
        {
            OpenSystem(id, label, "its Keyboard button");
        }
        char spot[72];
        snprintf(spot, sizeof(spot), "kbd:%s", label);
        NoteSpot(spot, !system);
        ImGui::EndDisabled();
        ImGui::PopID();
    }
    io.MousePos = mouse;

    if (sDoneId == id)
    {
        sDoneId = 0;
        r = true;
    }
    if (sChangedId == id)
    {
        sChangedId = 0;
        if (!(flags & ImGuiInputTextFlags_EnterReturnsTrue))
        {
            r = true;
        }
    }
    return r;
}

bool iGui::IntField(const char* label, int* v, int step, int stepFast, ImGuiInputTextFlags flags)
{
    if (!PadFirst())
    {
        return ImGui::InputInt(label, v, step, stepFast, flags);
    }
    double d = (double)*v;
    if (NumberField(label, &d, (double)step, false, "%d"))
    {
        d = d < -2147483647.0 ? -2147483647.0 : (d > 2147483647.0 ? 2147483647.0 : d);
        *v = (int)d;
        return true;
    }
    return false;
}

bool iGui::FloatField(const char* label, float* v, float step, float stepFast, const char* format)
{
    if (!PadFirst())
    {
        return ImGui::InputFloat(label, v, step, stepFast, format);
    }
    double d = (double)*v;
    if (NumberField(label, &d, (double)step, true, format))
    {
        *v = (float)d;
        return true;
    }
    return false;
}

void iGui::PadOpen(const char* label, bool cursor, const char* how)
{
    if (sOpen && strcmp(sField.label, label) != 0)
    {
        CloseNow("another field's pad opened");
    }
    if (sSystemId != 0)
    {
        if (ImGui::GetActiveID() == sSystemId)
        {
            ImGui::ClearActiveID();
        }
        sSystemId = 0;
    }
    snprintf(sHow, sizeof(sHow), "%s", how != NULL ? how : "");
    sCursor = cursor;
    if (sOpen && strcmp(sField.label, label) == 0)
    {
        return;
    }
    snprintf(sAsked, sizeof(sAsked), "%s", label);
    sAskedFrame = ImGui::GetCurrentContext() != NULL ? ImGui::GetFrameCount() : 0;
}

void iGui::PadClose(const char* why)
{
    CloseNow(why);
    // The overlay closing (or a pad closed by its button) also ends typing
    // with the system keyboard: the field is the pad's again when it shows.
    DropSystem(why);
}

bool iGui::PadOpenFor(const char* label)
{
    return (sOpen && strcmp(sField.label, label) == 0) || (sAsked[0] != '\0' && strcmp(sAsked, label) == 0);
}

void iGui::PadHere()
{
    if (!sOpen || sField.buf == NULL || sField.frame != ImGui::GetFrameCount() ||
        sField.window != ImGui::GetCurrentWindow() || sDrawnFrame == ImGui::GetFrameCount())
    {
        return;
    }
    DrawPad();
}

bool iGui::PadAnyOpen()
{
    return sOpen || sAsked[0] != '\0';
}

const char* iGui::PadHow()
{
    return sHow;
}

void iGui::PadTypedReset()
{
    sTyped[0] = '\0';
}

const char* iGui::PadTyped()
{
    return sTyped;
}

bool iGui::PadShown(float* top, float* bottom, float* fieldTop, float* fieldBottom, float* viewTop,
                    float* viewBottom)
{
    if (!sOpen || sDrawnFrame < 0 || ImGui::GetCurrentContext() == NULL ||
        sDrawnFrame < ImGui::GetFrameCount() - 1)
    {
        return false;
    }
    *top = sShownTop;
    *bottom = sShownBottom;
    *fieldTop = sFieldTop;
    *fieldBottom = sFieldBottom;
    *viewTop = sViewTop;
    *viewBottom = sViewBottom;
    return true;
}

void iGui::PadFrame(S32 present)
{
    if (ImGui::GetCurrentContext() == NULL)
    {
        return;
    }
    const S32 frame = ImGui::GetFrameCount();
    // A field no longer drawn (another tab, a closed section): its pad goes.
    if (sOpen && sField.frame < frame - 3)
    {
        CloseNow("its field is not shown");
    }
    if ((sSystemId != 0 || sFocusId != 0 || sFocusEndId != 0) && sSystemFrame < frame - 3)
    {
        DropSystem("its field is not shown");
    }
    if (sAsked[0] != '\0' && frame - sAskedFrame > 30)
    {
        sAsked[0] = '\0';
    }
    if (sDoneId != 0 && frame - sDoneFrame > 3)
    {
        sDoneId = 0;
    }

    if (sTest < 0)
    {
        ReadTest();
    }
    if (sTest != 1)
    {
        return;
    }
    // Last frame's spots are what this frame's taps aim at.
    sSpotNow = 1 - sSpotNow;
    sSpotCount[sSpotNow] = 0;
    sSeenCount[sSpotNow] = 0;
    sSpotsAway[sSpotNow] = false;

    TapStep();
    VPadStep();
    if (sGrowArmed && sTapKey != 0 && sTapStep == sGrowStep)
    {
        sGrown = sGrowTo;
        sGrowArmed = false;
        printf("tssm: gui: pad test: present %d: the space above the field is now %.0f pixels (on the %s's frame)\n",
               (int)present, (double)sGrown, sGrowStep == 4 ? "press" : "release");
        fflush(stdout);
    }
    if (!sOpen)
    {
        sGrown = 0.0f;
    }
    if (sTapStep != 0 || sVPad != NULL)
    {
        return;
    }
    // A finger aims at what has been on screen, not at the one frame in
    // which what is above the pad moved: the next tap waits a frame.
    if (sSpotsAway[1 - sSpotNow])
    {
        return;
    }
    if (sTapWant[0] != '\0')
    {
        if (TryTap(sTapWant, present))
        {
            sTapWant[0] = '\0';
        }
        else if (present - sTapSince > 120)
        {
            printf("tssm: gui: pad test: present %d: no '%s' shown; no tap\n", (int)present, sTapWant);
            fflush(stdout);
            sTapWant[0] = '\0';
            sScrollTo[0] = '\0';
        }
        return;
    }
    if (sTypeText[0] != '\0')
    {
        TypeNext(present);
        return;
    }
    if (sStepPos < sStepCount && present >= sSteps[sStepPos].at)
    {
        RunStep(sSteps[sStepPos], present);
        sStepPos++;
    }
}
