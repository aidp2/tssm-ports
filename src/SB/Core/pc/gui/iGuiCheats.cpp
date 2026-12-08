// The Cheats tab: the game's own cheats as switches and buttons, and the
// port's (iCheats.h, docs/CHEATS.md).
//
// The game's own are not settings. A click asks for one (iCheatsRequest); the
// game's own code does it on the next frame of a running level, and every
// switch here shows what the game holds, read each frame, so a code entered
// with the buttons shows too. Before the game, and at the title screen, they
// are listed and greyed.
//
// The port's are config.ini's [cheats] keys, changed and saved like any other
// setting, and applied from the next frame.

#include "imgui.h"

#include "gui/iGuiInternal.h"

#include "iCheats.h"
#include "iConfig.h"
#include "iPadPrompts.h"

#include <stdio.h>
#include <string.h>

namespace
{
    const ImVec4 kWarn(0.98f, 0.82f, 0.31f, 1.0f);

    // Every button the tab names follows the player's chosen glyphs (the owner,
    // 2026-12-04): the Xbox's X reads Square with PlayStation glyphs, a key with the
    // keyboard's. iCheatsButtonText keeps this platform's own name when the glyphs
    // cannot name one.
    const char* GlyphName(const char* row)
    {
        return iPadPromptsButtonText(row);
    }

    // `text` with its {row} buttons named; one of four buffers, so a few can be used at
    // once (a label and its help).
    const char* Named(const char* text)
    {
        static char sBuf[4][1024];
        static S32 sNext;
        char* out = sBuf[sNext];
        sNext = (sNext + 1) % 4;
        iCheatsButtonText(text, out, sizeof(sBuf[0]), GlyphName);
        return out;
    }

    void Warn(const char* text)
    {
        ImGui::PushStyleColor(ImGuiCol_Text, kWarn);
        ImGui::TextWrapped("%s", text);
        ImGui::PopStyleColor();
    }

    void Indented(const char* text, bool warn = false)
    {
        ImGui::Indent();
        if (warn)
        {
            Warn(text);
        }
        else
        {
            iGui::Note("%s", text);
        }
        ImGui::Unindent();
    }

    // "X X Y Y X Y Y X", each press named as the player's glyphs name the game's X and Y
    // buttons ("Square Square Triangle ..." with PlayStation glyphs).
    void SpacedCode(const char* code, char* out, size_t outSize)
    {
        size_t n = 0;
        out[0] = '\0';
        for (const char* c = code; *c != '\0'; c++)
        {
            const char* name = Named(*c == 'X' ? "{x}" : *c == 'Y' ? "{y}" : "?");
            const int w = snprintf(out + n, outSize - n, "%s%s", c != code ? " " : "", name);
            if (w < 0 || n + (size_t)w >= outSize)
            {
                break;
            }
            n += (size_t)w;
        }
    }

    // The code whose Enter button has been pressed once and now asks "for good?",
    // or -1. Only the codes that cannot be undone ask.
    S32 sArmed = -1;
    int sArmedFrame = 0;

    void GameCodes(const iCheatsStatus& status, bool usable)
    {
        // Nothing stays asked while the tab is away or the codes are greyed.
        const int frame = ImGui::GetFrameCount();
        if (!usable || frame - sArmedFrame > 1)
        {
            sArmed = -1;
        }
        sArmedFrame = frame;

        ImGui::Spacing();
        ImGui::TextUnformatted("Button codes");
#ifdef __ANDROID__
        iGui::Note("%s", Named("On the pause screen, hold {lt} and {rt} (L and R on the touch "
                               "controls) and press the eight buttons ({x} and {y}). That works as "
                               "it always has; a tap here does the same thing without the buttons. "
                               "A code that cannot be undone asks once more first."));
#else
        iGui::Note("%s", Named("On the pause screen, hold {lt} and {rt} and press the eight "
                               "buttons ({x} and {y}). That works as it always has; a click here "
                               "does the same thing without the buttons. A code that cannot be "
                               "undone asks once more first."));
#endif

        for (S32 i = 0; i < iCheatCodeCount(); i++)
        {
            const iCheatCode* code = iCheatCodeAt(i);
            const bool on = (status.gameFlags & code->flag) != 0;
            char spaced[128];
            SpacedCode(code->code, spaced, sizeof(spaced));

            ImGui::PushID(i);
            ImGui::BeginDisabled(!usable);
            if (code->toggles)
            {
                bool box = on;
                if (ImGui::Checkbox(code->name, &box))
                {
                    iCheatsRequest(iCHEAT_REQUEST_CODE, i);
                }
                iGui::TestClickTarget(code->name);
            }
            else
            {
                // Two steps, as these are saved with the game: the first press
                // asks, the second does it, and a press or click anywhere else
                // (or moving off the button with a controller) takes the
                // question back.
                const bool armed = sArmed == i;
                if (ImGui::Button(armed ? "Enter for good?###enter" : "Enter###enter"))
                {
                    if (armed)
                    {
                        iCheatsRequest(iCHEAT_REQUEST_CODE, i);
                        sArmed = -1;
                    }
                    else
                    {
                        sArmed = i;
                    }
                }
                else if (armed &&
                         (!ImGui::IsItemFocused() ||
                          ((ImGui::IsMouseClicked(ImGuiMouseButton_Left) ||
                            ImGui::IsMouseClicked(ImGuiMouseButton_Right)) &&
                           !ImGui::IsItemHovered())))
                {
                    sArmed = -1;
                }
                ImGui::SameLine();
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(code->name);
                if (on)
                {
                    ImGui::SameLine();
                    ImGui::TextColored(kWarn, "entered");
                }
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::TextDisabled("  %s", spaced);

            if (code->toggles)
            {
                char note[512];
                snprintf(note, sizeof(note), "%s %s", code->what, code->lasts);
                Indented(note);
            }
            else
            {
                // "For good ... cannot be undone" is a warning, and drawn as one.
                Indented(code->what);
                Indented(code->lasts, true);
            }
            // The double points code: its bit goes off again, its effect does not.
            if (code->flag == 0x40000 && !on && status.pointsMultiplier > 1)
            {
                Indented("Points are doubled now, and stay doubled until you quit the game.",
                         true);
            }
            ImGui::PopID();
        }
    }

    void GameExtras(const iCheatsStatus& status, bool usable)
    {
        ImGui::Spacing();
        ImGui::TextUnformatted("Extras screen");
        if (status.inGame)
        {
            iGui::Note("The costumes and functions of the pause menu's Extras screen, which opens "
                       "them one by one as you collect treasure chests. You have %u. A click here "
                       "is the Extras screen's own switch. All of them go off when you go back to "
                       "the title screen, as in the original.",
                       (unsigned)status.chests);
        }
        else
        {
            iGui::Note("The costumes and functions of the pause menu's Extras screen, which opens "
                       "them one by one as you collect treasure chests. A click here is the Extras "
                       "screen's own switch. All of them go off when you go back to the title "
                       "screen, as in the original.");
        }

        const bool unlocked = iCheatsInForce(iCHEAT_UNLOCK_EXTRAS);
        const S32 rows = iCheatsExtraRows();
        for (S32 i = 0; i < iCheatExtraCount(); i++)
        {
            const iCheatExtra* extra = iCheatExtraAt(i);

            // Its row of the game's list, once SB04.INI has been read.
            S32 row = -1;
            S32 chests = 0;
            bool on = false;
            for (S32 r = 0; r < rows; r++)
            {
                S32 type, id, needed;
                bool rowOn;
                if (iCheatsExtraRow(r, &type, &id, &needed, &rowOn) && type == extra->type &&
                    id == extra->id)
                {
                    row = r;
                    chests = needed;
                    on = rowOn;
                    break;
                }
            }

            // An item that is on can always be switched off: one switched on with
            // "Extras without treasure chests" is not left stuck when that goes off.
            const bool locked = row >= 0 && (U32)chests > status.chests && !unlocked;
            ImGui::PushID(100 + i);
            ImGui::BeginDisabled(!usable || row < 0 || (locked && !on));
            bool box = on;
            if (ImGui::Checkbox(extra->name, &box))
            {
                iCheatsRequest(iCHEAT_REQUEST_EXTRA, row);
            }
            iGui::TestClickTarget(extra->name);
            ImGui::EndDisabled();
            if (row >= 0)
            {
                ImGui::SameLine();
                if (locked && status.inGame)
                {
                    ImGui::TextColored(kWarn, "  needs %d treasure chests", (int)chests);
                }
                else
                {
                    ImGui::TextDisabled("  %d treasure chests", (int)chests);
                }
            }

            char note[512];
            snprintf(note, sizeof(note), "%s%s", extra->what,
                     extra->nextLevel ? " Shows from the next level you load." : "");
            Indented(note);
            ImGui::PopID();
        }
    }

    // --- the 0.9.9 port cheats: rows under headings, as the Settings tab's ---------------

#if defined(__3DS__) || defined(__SWITCH__) || defined(__ANDROID__)
    const bool kShortLabels = true;
#else
    const bool kShortLabels = false;
#endif

    bool BeginRows(const char* id)
    {
        if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingStretchProp))
        {
            return false;
        }
        ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthFixed,
                                ImGui::GetFontSize() * 11.0f);
        ImGui::TableSetupColumn("control", ImGuiTableColumnFlags_WidthStretch);
        return true;
    }

    void Row(const char* label)
    {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label);
        ImGui::TableSetColumnIndex(1);
    }

    // The n-th word of "a|b|c" into out.
    void Nth(const char* list, S32 n, char* out, size_t size)
    {
        const char* p = list;
        for (S32 i = 0; i < n && p != NULL; i++)
        {
            p = strchr(p, '|');
            p = p != NULL ? p + 1 : NULL;
        }
        if (p == NULL)
        {
            snprintf(out, size, "?");
            return;
        }
        const char* bar = strchr(p, '|');
        const int len = bar != NULL ? (int)(bar - p) : (int)strlen(p);
        snprintf(out, size, "%.*s", len, p);
    }

    // One cheat's control: the host's, greyed, while following one (unless it is
    // each player's own); else config.ini's, committed and applied at once.
    void CheatControl(S32 i, bool following, bool inGame)
    {
        const iCheatPortInfo* info = iCheatPortAt((iCheatPort)i);
        const bool host = following && iCheatsIsShared((iCheatPort)i);
        const S32 value = host ? iCheatsValue((iCheatPort)i) : iCheatsOwnValue((iCheatPort)i);
        ImGui::PushID(info->word);
        ImGui::BeginDisabled(host);
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 16.0f);
        if (info->kind == iCHEAT_KIND_SWITCH)
        {
            bool on = value != 0;
            if (ImGui::Checkbox("##on", &on) && !host)
            {
                iGui::Commit(info->key, on ? "on" : "off");
                iCheatsApply();
            }
            iGui::TestClickTarget(info->word);
        }
        else if (info->kind == iCHEAT_KIND_CHOICE)
        {
            char shown[64];
            Nth(info->choiceLabels, value, shown, sizeof(shown));
            const bool open = ImGui::BeginCombo("##choice", shown);
            if (!open)
            {
                iGui::TestClickTarget(info->word);
            }
            if (open)
            {
                for (S32 c = 0; c <= info->max; c++)
                {
                    char label[64], word[32];
                    Nth(info->choiceLabels, c, label, sizeof(label));
                    Nth(info->choices, c, word, sizeof(word));
                    if (ImGui::Selectable(label, c == value) && c != value && !host)
                    {
                        iGui::Commit(info->key, word);
                        iCheatsApply();
                    }
                }
                ImGui::EndCombo();
            }
        }
        else
        {
            int v = value;
            if (ImGui::SliderInt("##number", &v, 0, info->max, v == 0 ? "Off" : "%d",
                                 iGui::SliderFlags(ImGuiSliderFlags_AlwaysClamp)) &&
                !host)
            {
                iGui::CommitInt(info->key, v, false);
                iCheatsApply();
            }
            if (ImGui::IsItemDeactivatedAfterEdit() && !host)
            {
                iGui::CommitInt(info->key, v, true);
            }
        }
        ImGui::EndDisabled();
        if (i == iCHEAT_POINTS_BUTTON)
        {
            // The owner's answer 2: a button next to the box that gives the points. Each
            // player's own points, so a co-op guest's works too (the host decides only
            // whether the cheat is on). Taken on the game's next frame.
            ImGui::SameLine();
            ImGui::BeginDisabled(!inGame || !iCheatsInForce(iCHEAT_POINTS_BUTTON));
#if defined(__3DS__) || defined(__SWITCH__) || defined(__ANDROID__)
            if (ImGui::Button("+1,000"))
#else
            if (ImGui::Button("Give points"))
#endif
            {
                iCheatsRequest(iCHEAT_REQUEST_POINTS, ICHEATS_GIVE_POINTS);
            }
            iGui::TestClickTarget("Give points");
            ImGui::EndDisabled();
        }
        char help[1024];
        snprintf(help, sizeof(help), "%s%s%s%s", info->what, info->caution != NULL ? " " : "",
                 info->caution != NULL ? info->caution : "",
                 host ? " In co-op the host decides." : "");
        iGui::HelpMarker(Named(help));
        ImGui::PopID();
    }

    // A button choice under its cheat: each player's own. The D-pad's is offered only
    // while D-pad movement is off (Controls), as the D-pad walks otherwise.
    void ButtonChoice(const char* label, const char* key, const char* def, const char* padWord,
                      const char* defLabelText, const char* padLabel, const char* help)
    {
        // Copied: Named's buffers are reused below.
        char defLabel[96], altLabel[96];
        snprintf(defLabel, sizeof(defLabel), "%s", Named(defLabelText));
        snprintf(altLabel, sizeof(altLabel), "%s", Named(padLabel));
        Row(label);
        const bool dpadFree = iCheatsDpadFree();
        const bool pad = strcmp(iConfigGetString(key, def), padWord) == 0;
        ImGui::PushID(key);
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 16.0f);
        const bool open = ImGui::BeginCombo("##button", pad && dpadFree ? altLabel : defLabel);
        if (!open)
        {
            iGui::TestClickTarget(key);
        }
        if (open)
        {
            if (ImGui::Selectable(defLabel, !pad))
            {
                iGui::Commit(key, def);
            }
            iGui::TestClickTarget(defLabel);
            ImGui::BeginDisabled(!dpadFree);
            if (ImGui::Selectable(altLabel, pad))
            {
                iGui::Commit(key, padWord);
            }
            iGui::TestClickTarget(altLabel);
            ImGui::EndDisabled();
            ImGui::EndCombo();
        }
        char text[512];
        snprintf(text, sizeof(text), "%s%s", help,
                 dpadFree ? "" :
                            " The D-pad is offered once D-pad movement is off (Settings, "
                            "input.dpad_move_off).");
        iGui::HelpMarker(Named(text));
        ImGui::PopID();
    }

    void MorePortCheats(bool following, bool inGame)
    {
        ImGui::Spacing();
        ImGui::SeparatorText("More port cheats");
        iGui::Note("The community's codes, ported. Each is off until you turn it on, and "
                   "applies at once. In co-op the host decides them, except the character "
                   "switch and the buttons.");
        for (S32 g = iCHEAT_GROUP_HEALTH; g < iCHEAT_GROUP_COUNT; g++)
        {
            ImGui::PushID(g);
            const bool open = ImGui::CollapsingHeader(iCheatGroupName(g));
            iGui::TestClickTarget(iCheatGroupName(g));
            if (open)
            {
                char id[16];
                snprintf(id, sizeof(id), "rows%d", (int)g);
                if (BeginRows(id))
                {
                    for (S32 i = 0; i < iCHEAT_PORT_COUNT; i++)
                    {
                        const iCheatPortInfo* info = iCheatPortAt((iCheatPort)i);
                        if (info->group != g)
                        {
                            continue;
                        }
                        Row(kShortLabels ? info->shortName : Named(info->name));
                        CheatControl(i, following, inGame);
                        if (i == iCHEAT_QUICK_DEATH)
                        {
                            ButtonChoice(kShortLabels ? "Death button" : "Quick death button",
                                         "cheats.quick_death_button", "lrz", "dpad_down",
                                         "{lt}+{rt}+{back}", "D-pad down",
                                         "The buttons for Quick death. Each player's own.");
                        }
                        if (i == iCHEAT_CHARACTER_SWITCH)
                        {
                            ButtonChoice(kShortLabels ? "Switch button" : "Character switch button",
                                         "cheats.character_switch_button", "lb", "dpad_up",
                                         "{white} (tap)", "D-pad up",
                                         "The button for the character switch. Each player's "
                                         "own. On {white}, hold to dash (Enhancements) "
                                         "cannot use it too.");
                        }
                        if (i == iCHEAT_SPONGEBALL_SWAP)
                        {
                            ButtonChoice(kShortLabels ? "Ball button" : "SpongeBall swap button",
                                         "cheats.spongeball_swap_button", "rs", "dpad_right",
                                         "{right_stick}", "D-pad ({right})",
                                         "Each player chooses their own button.");
                        }
                    }
                    ImGui::EndTable();
                }
            }
            ImGui::PopID();
        }
    }

    void PortCheats(const iCheatsStatus& status, bool following)
    {
        ImGui::SeparatorText("Port cheats");
        iGui::Note("Cheats this port adds. Each one is off unless you turn it on here, is kept "
                   "in the settings file, and applies at once. None is in a save, but what two "
                   "of them give you is: the upgrades bought with Infinite upgrade points and "
                   "the Points button's points.");

        ImGui::BeginDisabled(following);
        if (ImGui::Button("Turn all port cheats off"))
        {
            iCheatsAllPortOff();
            iGui::SaveNow();
        }

        for (S32 i = 0; i < ICHEATS_PORT_WORD_CHEATS; i++)
        {
            const iCheatPortInfo* info = iCheatPortAt((iCheatPort)i);
            // While a host is followed the box shows what is in force.
            bool on = following ? iCheatsInForce((iCheatPort)i) :
                                  iConfigGetBool(info->key, FALSE) != 0;
            ImGui::PushID(200 + i);
            if (ImGui::Checkbox(Named(info->name), &on))
            {
                iGui::Commit(info->key, on ? "on" : "off");
                iCheatsApply();
            }
            iGui::TestClickTarget(info->word);
            Indented(Named(info->what));
            if (info->caution != NULL)
            {
                Indented(Named(info->caution), true);
            }
            if (i == iCHEAT_FLY && status.inGame && status.flying)
            {
                Indented(on ? "You are flying." :
                              Named("You are still flying: hold {white} and press {black} to land."),
                         true);
            }
            ImGui::PopID();
        }
        ImGui::EndDisabled();

        // Display only, so each co-op player keeps their own choice.
        bool health = iConfigGetBool("cheats.enemy_health", FALSE) != 0;
        if (ImGui::Checkbox("Enemy health", &health))
        {
            iGui::Commit("cheats.enemy_health", health ? "on" : "off");
        }
        iGui::TestClickTarget("enemy_health");
        Indented("Shows each enemy's health, such as 3/5, over its head. Hits and damage are "
                 "unchanged. The bosses keep their own health bars.");

        ImGui::Spacing();
        ImGui::BeginDisabled(following || !status.inGame || status.health == 0 ||
                             status.health >= status.maxHealth);
        if (ImGui::Button("Refill health"))
        {
            iCheatsRequest(iCHEAT_REQUEST_REFILL, 0);
        }
        ImGui::EndDisabled();
        if (status.inGame)
        {
            ImGui::SameLine();
            ImGui::TextDisabled("  %u of %u", (unsigned)status.health, (unsigned)status.maxHealth);
        }
        Indented("Once: the character you are playing gets full health. Works while a level is "
                 "running.");

        MorePortCheats(following, status.inGame);
    }
} // namespace

void iGui::DrawCheats()
{
    iCheatsStatus status;
    iCheatsGetStatus(&status);
    const bool following = iCheatsFollowing();
    const bool usable = status.inGame && !following;

    if (following)
    {
        Warn("Co-op: the host's cheats are in force in this game. The switches here are the "
             "host's to change.");
        ImGui::Spacing();
    }

    ImGui::SeparatorText("The game's own cheats");
    iGui::Note("The original game's cheats, done by the game's own code: they are saved, and "
               "forgotten, exactly as on the console.");
    if (!status.inGame)
    {
        Warn(InLauncher() ? "These work while a level is running: start the game, load or begin "
                            "a save, then open this window there." :
                            "These work while a level is running: load or begin a save first.");
    }
    GameCodes(status, usable);
    GameExtras(status, usable);

    ImGui::Spacing();
    PortCheats(status, following);
}
