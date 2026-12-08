// The Codes tab (docs/CODES.md): the master switch, the list of every known
// code for the US GameCube game grouped by where it lives in the port, and "My
// codes", the player's own (codes.ini, Dolphin's format). iCodesState.h holds
// the state; this file only draws it.
//
// The list's ticks follow each row's route: a row the port has as a setting
// ticks that setting (the same key the other tabs change), a built-in code is
// added to My codes and turned on, and a row that does not run yet is greyed
// with the reason. Every button the tab names follows the player's chosen
// glyphs, as the Cheats tab's do.

#include "imgui.h"

#include "gui/iGuiInternal.h"

#include "iCheats.h"
#include "iCodes.h"
#include "iCodesState.h"
#include "iConfig.h"
#include "iExtras.h"
#include "iPadPrompts.h"
#include "iScreen.h"

#include <SDL3/SDL.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace
{
    const ImVec4 kWarn(0.98f, 0.82f, 0.31f, 1.0f);

#if defined(__3DS__) || defined(__SWITCH__) || defined(__ANDROID__)
    const bool kShortLabels = true;
#else
    const bool kShortLabels = false;
#endif

    // Dolphin's game settings files are on the PC; the handhelds keep codes.ini on
    // their card.
#if defined(__3DS__) || defined(__SWITCH__) || defined(__ANDROID__)
    const bool kImport = false;
#else
    const bool kImport = true;
#endif

    // `text` with its {row} buttons named by the chosen glyphs; one of four buffers.
    const char* Named(const char* text)
    {
        static char sBuf[4][1024];
        static S32 sNext;
        char* out = sBuf[sNext];
        sNext = (sNext + 1) % 4;
        iCheatsButtonText(text, out, sizeof(sBuf[0]), iPadPromptsButtonText);
        return out;
    }

    void Warn(const char* text)
    {
        ImGui::PushStyleColor(ImGuiCol_Text, kWarn);
        ImGui::TextWrapped("%s", text);
        ImGui::PopStyleColor();
    }

    void CommitKV(const char* key, const char* value)
    {
        iGui::Commit(key, value);
    }

    // After a list row changed settings: the cheats, the Xbox extras and the HUD's
    // place take theirs at once, as in their own tabs; every other setting is read
    // where it is used, or at the next start (kRestartKeys).
    void ApplyAfter(const iCodeListEntry* e)
    {
        if (strstr(e->set, "cheats.") != NULL)
        {
            iCheatsApply();
        }
        if (strstr(e->set, "extras.") != NULL)
        {
            iExtrasApply();
        }
        if (strstr(e->set, "video.ui=") != NULL && !iGui::InLauncher())
        {
            iScreenSetUIMode(iScreenUIModeFromName(iConfigGetString("video.ui", "pillarbox")));
        }
    }

    // The settings a list row can tick that take effect at the next start (their own
    // tabs say "restart" too).
    const char* const kRestartKeys[] = { "video.aspect", "game.intro_movies", "game.skip_startup" };

    // "restart" beside a row whose ticked settings wait for the next start.
    void RestartTags(const char* set)
    {
        for (size_t i = 0; i < sizeof(kRestartKeys) / sizeof(kRestartKeys[0]); i++)
        {
            char key[64], value[64];
            for (S32 n = 0; iCodeNthPair(set, n, key, sizeof(key), value, sizeof(value)); n++)
            {
                if (strcmp(key, kRestartKeys[i]) == 0)
                {
                    iGui::RestartTag(key);
                    break;
                }
            }
        }
    }

    // The tick a click asked a second time for ("it changes your save"): an id
    // ("WA-25", "mine:3"), cleared when the tab is away or something else is clicked.
    char sArmed[32];
    int sArmedFrame;

    bool Armed(const char* id)
    {
        return strcmp(sArmed, id) == 0;
    }

    void Arm(const char* id)
    {
        snprintf(sArmed, sizeof(sArmed), "%s", id);
    }

    // --- the list's rows ----------------------------------------------------------------

    enum RowKind
    {
        ROW_SETTING, // ticks settings
        ROW_GAME, // ticks the game's own cheats or Extras items
        ROW_ENGINE, // adds a built-in code to My codes
        ROW_POINTER, // a setting that is not on/off: names where it is
        ROW_NONE, // no tick: planned, not needed, two-player
    };

    RowKind KindOf(const iCodeListEntry* e)
    {
        switch (e->route)
        {
        case ICODE_ROUTE_SETTING:
        case ICODE_ROUTE_PLANNED_SETTING:
            return e->set[0] != '\0'  ? ROW_SETTING :
                   e->game[0] != '\0' ? ROW_GAME :
                   e->route == ICODE_ROUTE_SETTING && e->place[0] != '\0' ? ROW_POINTER :
                                                                            ROW_NONE;
        case ICODE_ROUTE_ENGINE:
        case ICODE_ROUTE_ENGINE_PLUS:
            return e->release == ICODE_RELEASE_099 && e->run != NULL ? ROW_ENGINE : ROW_NONE;
        default:
            return ROW_NONE;
        }
    }

    // The engine's verdict on a built-in row's code (at its default value), once.
    struct EngineCheck
    {
        bool done;
        bool runs;
        char why[192];
    };
    EngineCheck sEngine[256];

    const EngineCheck& CheckRow(S32 index, const iCodeListEntry* e)
    {
        EngineCheck& c = sEngine[index & 255];
        if (!c.done)
        {
            c.done = true;
            const std::string text = e->valueLabel[0] != '\0' ?
                                         iCodesFillValue(e->run, (U32)e->valueDefault) :
                                         std::string(e->run != NULL ? e->run : "");
            iGeckoLineReport reports[8];
            memset(reports, 0, sizeof(reports));
            const iGeckoCheckResult r = iGeckoCheck(text.c_str(), e->format, reports, 8);
            c.runs = r.status == IGECKO_CODE_RUNS || r.status == IGECKO_CODE_RUNS_AFTER_RESTART;
            c.why[0] = '\0';
            for (S32 i = 0; i < 8 && !c.runs; i++)
            {
                if (reports[i].line > 0 && reports[i].status != IGECKO_LINE_RUNS &&
                    reports[i].status != IGECKO_LINE_RUNS_SIDE_EFFECT &&
                    reports[i].status != IGECKO_LINE_NOT_NEEDED)
                {
                    snprintf(c.why, sizeof(c.why), "%s", reports[i].text);
                    break;
                }
            }
        }
        return c;
    }

    // Whether the game's own cheats of a row are all entered / its Extras item is on.
    bool GameOn(const iCodeListEntry* e, const iCheatsStatus& status, bool* forGood, S32* extraRow)
    {
        bool on = true;
        *forGood = false;
        *extraRow = -1;
        char kind[16], word[48];
        for (S32 n = 0; iCodeNthPair(e->game, n, kind, sizeof(kind), word, sizeof(word)); n++)
        {
            if (strcmp(kind, "code") == 0)
            {
                const iCheatCode* code = iCheatCodeAt(iCheatCodeFind(word));
                if (code != NULL)
                {
                    on = on && (status.gameFlags & code->flag) != 0;
                    *forGood = *forGood || !code->toggles;
                }
            }
            else
            {
                const iCheatExtra* extra = iCheatExtraFindWord(word);
                bool rowOn = false;
                for (S32 r = 0; extra != NULL && r < iCheatsExtraRows(); r++)
                {
                    S32 type, id, needed;
                    if (iCheatsExtraRow(r, &type, &id, &needed, &rowOn) && type == extra->type &&
                        id == extra->id)
                    {
                        *extraRow = r;
                        break;
                    }
                }
                on = on && *extraRow >= 0 && rowOn;
            }
        }
        return on;
    }

    void RequestGame(const iCodeListEntry* e, S32 extraRow)
    {
        char kind[16], word[48];
        for (S32 n = 0; iCodeNthPair(e->game, n, kind, sizeof(kind), word, sizeof(word)); n++)
        {
            if (strcmp(kind, "code") == 0)
            {
                iCheatsRequest(iCHEAT_REQUEST_CODE, iCheatCodeFind(word));
            }
            else if (extraRow >= 0)
            {
                iCheatsRequest(iCHEAT_REQUEST_EXTRA, extraRow);
            }
        }
    }

    // The row's tooltip: what it does, where it is, where it came from.
    void RowHelp(const iCodeListEntry* e)
    {
        char help[1400];
        snprintf(help, sizeof(help), "%s\n\n%s: %s.%s%s%s%s%s", Named(e->description), e->id,
                 iCodeSourceCredit(e->source), e->place[0] != '\0' ? "\nIn the port: " : "",
                 e->place, e->twins[0] != '\0' ? "\nThe same as or close to: " : "", e->twins,
                 e->changesSave ? "\nIt changes your save." : "");
        iGui::HelpMarker(help);
    }

    void DrawRow(S32 index, const iCodeListEntry* e, const iCheatsStatus& status, bool following)
    {
        ImGui::PushID(index);
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);

        const RowKind kind = KindOf(e);
        char state[256];
        state[0] = '\0';
        bool warn = false;

        if (kind == ROW_SETTING)
        {
            // A co-op guest: the host decides most of these, and the Settings and Cheats
            // tabs show what is in force; the list shows this game's own, so it waits.
            const bool host = following;
            bool on = iCodesSettingTicked(e);
            ImGui::BeginDisabled(host);
            if (ImGui::Checkbox("##tick", &on))
            {
                if (on && e->changesSave && !Armed(e->id))
                {
                    Arm(e->id);
                }
                else
                {
                    sArmed[0] = '\0';
                    iCodesSettingApply(e, on, -1, CommitKV);
                    ApplyAfter(e);
                }
            }
            ImGui::EndDisabled();
            snprintf(state, sizeof(state), "%s%s", host ? "in co-op, see " : "", e->place);
        }
        else if (kind == ROW_GAME)
        {
            bool forGood = false;
            S32 extraRow = -1;
            bool on = GameOn(e, status, &forGood, &extraRow);
            const bool usable = status.inGame && !following && (on ? !forGood : true) &&
                                (e->game[0] == 'c' || extraRow >= 0);
            ImGui::BeginDisabled(!usable);
            if (ImGui::Checkbox("##tick", &on))
            {
                if (forGood && !Armed(e->id))
                {
                    Arm(e->id);
                }
                else
                {
                    sArmed[0] = '\0';
                    RequestGame(e, extraRow);
                }
            }
            ImGui::EndDisabled();
            snprintf(state, sizeof(state), "%s%s", e->place,
                     status.inGame ? "" : " (while a level is running)");
        }
        else if (kind == ROW_ENGINE)
        {
            const EngineCheck& check = CheckRow(index, e);
            bool on = iCodesListTicked(index);
            ImGui::BeginDisabled((!check.runs && !on) || following);
            if (ImGui::Checkbox("##tick", &on))
            {
                if (on && e->changesSave && !Armed(e->id))
                {
                    Arm(e->id);
                }
                else
                {
                    sArmed[0] = '\0';
                    iCodesListSetTicked(index, on);
                }
            }
            ImGui::EndDisabled();
            if (following)
            {
                snprintf(state, sizeof(state), "a guest's codes wait until co-op ends");
            }
            else if (!check.runs)
            {
                snprintf(state, sizeof(state), "does not run yet: %s", check.why);
            }
            else if (e->valueLabel[0] != '\0')
            {
                snprintf(state, sizeof(state), "a code in My codes, with a value");
            }
            else
            {
                snprintf(state, sizeof(state), "a code in My codes");
            }
        }
        else
        {
            ImGui::BeginDisabled(true);
            bool off = false;
            ImGui::Checkbox("##tick", &off);
            ImGui::EndDisabled();
            if (kind == ROW_POINTER)
            {
                snprintf(state, sizeof(state), "set it in %s", e->place);
            }
            else if ((e->route == ICODE_ROUTE_PLANNED_SETTING || e->route == ICODE_ROUTE_SETTING) &&
                     e->release == ICODE_RELEASE_099)
            {
                snprintf(state, sizeof(state), "planned for 0.9.9, not in this build yet%s%s",
                         e->place[0] != '\0' ? " (" : "", e->place[0] != '\0' ? e->place : "");
                if (e->place[0] != '\0')
                {
                    strncat(state, ")", sizeof(state) - strlen(state) - 1);
                }
            }
            else if (e->route == ICODE_ROUTE_NOT_NEEDED)
            {
                snprintf(state, sizeof(state), "%s", e->why[0] != '\0' ? e->why : "not needed");
            }
            else if (e->route == ICODE_ROUTE_COOP)
            {
                snprintf(state, sizeof(state), "%s",
                         e->why[0] != '\0' ? e->why : "co-op covers two players");
            }
            else
            {
                const char* when = iCodeReleaseText(e->release);
                snprintf(state, sizeof(state), "%s%s%s", when[0] != '\0' ? when : "planned",
                         e->why[0] != '\0' ? ": " : "", Named(e->why));
            }
        }
        if (Armed(e->id))
        {
            snprintf(state, sizeof(state), "%s",
                     kind == ROW_GAME ? "Click again: for good, it changes your save." :
                                        "Click again: it changes your save.");
            warn = true;
        }

        ImGui::TableSetColumnIndex(1);
        ImGui::AlignTextToFramePadding();
        const bool live = kind == ROW_SETTING || kind == ROW_GAME ||
                          (kind == ROW_ENGINE && (CheckRow(index, e).runs || iCodesListTicked(index)));
        const char* label = Named(kShortLabels ? e->shortLabel : e->name);
        if (live)
        {
            ImGui::TextUnformatted(label);
        }
        else
        {
            ImGui::TextDisabled("%s", label);
        }
        ImGui::SameLine();
        ImGui::TextDisabled("%s", e->id);
        ImGui::SameLine();
        RowHelp(e);
        if (kind == ROW_SETTING)
        {
            RestartTags(e->set);
        }

        ImGui::TableSetColumnIndex(2);
        ImGui::AlignTextToFramePadding();
        // Wrapped in its column: a reason can be long.
        ImGui::PushStyleColor(ImGuiCol_Text, warn ? kWarn : ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrapped("%s", state);
        ImGui::PopStyleColor();
        if (e->changesSave && !warn && live)
        {
            ImGui::TextColored(kWarn, "changes your save");
        }
        ImGui::PopID();
    }

    char sFilter[96];

    bool Matches(const iCodeListEntry* e)
    {
        if (sFilter[0] == '\0')
        {
            return true;
        }
        return SDL_strcasestr(e->id, sFilter) != NULL || SDL_strcasestr(Named(e->name), sFilter) != NULL ||
               SDL_strcasestr(Named(e->shortLabel), sFilter) != NULL ||
               SDL_strcasestr(Named(e->description), sFilter) != NULL ||
               SDL_strcasestr(e->place, sFilter) != NULL;
    }

    bool InGroup(const iCodeListEntry* e, S32 group)
    {
        static const iCodeRoute kGroups[][2] = {
            { ICODE_ROUTE_SETTING, ICODE_ROUTE_SETTING },
            { ICODE_ROUTE_PLANNED_SETTING, ICODE_ROUTE_PLANNED_SETTING },
            { ICODE_ROUTE_ENGINE, ICODE_ROUTE_ENGINE_PLUS },
            { ICODE_ROUTE_PLANNED, ICODE_ROUTE_PLANNED },
            { ICODE_ROUTE_NOT_NEEDED, ICODE_ROUTE_NOT_NEEDED },
            { ICODE_ROUTE_COOP, ICODE_ROUTE_COOP },
        };
        return e->route == kGroups[group][0] || e->route == kGroups[group][1];
    }

    // TSSM_GUI_CODES_OPEN=1: every group open, for a capture (docs/GUI.md).
    bool OpenAll()
    {
        static int sOpen = -1;
        if (sOpen < 0)
        {
            const char* v = getenv("TSSM_GUI_CODES_OPEN");
            sOpen = v != NULL && v[0] == '1';
        }
        return sOpen != 0;
    }

    void KnownCodes(const iCheatsStatus& status, bool following)
    {
        ImGui::SeparatorText("Known codes");
        iGui::Note("Every known code for the US GameCube game, from the Heavy Iron Modding wiki "
                   "and Proboscis-2's mod kit, grouped by where it is in the port. Most are port "
                   "settings now: their tick is that setting, the same as in its own tab. A greyed "
                   "row says why it has no tick yet.");
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 14.0f);
        iGui::TextField("##filter", "filter", sFilter, sizeof(sFilter));
        iGui::PadHere();

        static const char* const kHelp[] = {
            "Their ticks are settings the port already has.",
            "Made by hand for the port, so they work with its other features and turn off "
            "cleanly.",
            "Run by the port's code engine, which changes only the game's data. Each one is "
            "added to My codes when you tick it.",
            "Not in the port yet.",
            "Things the port does not need.",
            "The mod kit's two-player patches for Dolphin: the port's co-op covers two players.",
        };
        for (S32 g = 0; g < 6; g++)
        {
            S32 count = 0;
            iCodeRoute route = ICODE_ROUTE_COUNT;
            for (S32 i = 0; i < iCodeListCount(); i++)
            {
                const iCodeListEntry* e = iCodeListAt(i);
                if (InGroup(e, g) && Matches(e))
                {
                    count++;
                    route = e->route;
                }
            }
            if (count == 0)
            {
                continue;
            }
            char header[96];
            snprintf(header, sizeof(header), "%s (%d)###group%d", iCodeRouteTitle(route), (int)count,
                     (int)g);
            if (OpenAll() || sFilter[0] != '\0')
            {
                ImGui::SetNextItemOpen(true);
            }
            if (!ImGui::CollapsingHeader(header, g == 2 ? ImGuiTreeNodeFlags_DefaultOpen : 0))
            {
                continue;
            }
            iGui::Note("%s", kHelp[g]);
            char id[16];
            snprintf(id, sizeof(id), "list%d", (int)g);
            if (!ImGui::BeginTable(id, 3, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg))
            {
                continue;
            }
            ImGui::TableSetupColumn("tick", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFrameHeight());
            ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthStretch, 1.2f);
            ImGui::TableSetupColumn("where", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            for (S32 i = 0; i < iCodeListCount(); i++)
            {
                const iCodeListEntry* e = iCodeListAt(i);
                if (InGroup(e, g) && Matches(e))
                {
                    DrawRow(i, e, status, following);
                }
            }
            ImGui::EndTable();
        }
    }

    // --- My codes -------------------------------------------------------------------------

    bool sAdding;
    char sAddText[32768];
    char sAddName[96];
    S32 sAddFormat; // 0 detect, 1 Gecko, 2 Action Replay
    char sMessage[400];
    bool sMessageWarn;
    char sNote[256];
    S32 sRequestFor = -1;

    void Message(const char* text, bool warn)
    {
        snprintf(sMessage, sizeof(sMessage), "%s", text);
        sMessageWarn = warn;
    }

    void AddBox(bool following)
    {
        ImGui::Indent();
        iGui::Note("Paste one code (\"04xxxxxx yyyyyyyy\" lines), or a block from a Dolphin game "
                   "settings file with [Gecko] or [ActionReplay] and $names. X digits are a value "
                   "you choose after adding it.");
        // On a phone and the Switch the code is typed on the pad: hex digits,
        // spaces and Enter at the end of the text (or pasted with the system
        // keyboard, its Keyboard button).
        static const iGui::PadSpec kCodeBox = { NULL, 0, iGui::PAD_MULTILINE | iGui::PAD_CLEAR, NULL, NULL, NULL };
        iGui::TextField("##code", NULL, sAddText, sizeof(sAddText), 0, NULL, &kCodeBox,
                        ImVec2(ImGui::GetFontSize() * 24.0f, ImGui::GetTextLineHeight() * 8.0f));
        iGui::PadHere();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 14.0f);
        iGui::TextField("##name", "name (for one code)", sAddName, sizeof(sAddName));
        iGui::PadHere();
        static const char* const kFormats[] = { "Detect the format", "Gecko", "Action Replay" };
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 14.0f);
        if (ImGui::BeginCombo("##format", kFormats[sAddFormat]))
        {
            for (S32 i = 0; i < 3; i++)
            {
                if (ImGui::Selectable(kFormats[i], sAddFormat == i))
                {
                    sAddFormat = i;
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::Button("Add"))
        {
            iCodesAdd result;
            const iGeckoFormat fmt = sAddFormat == 1 ? IGECKO_FORMAT_GECKO :
                                     sAddFormat == 2 ? IGECKO_FORMAT_AR :
                                                       IGECKO_FORMAT_UNKNOWN;
            const bool ok = iCodesAddText(sAddText, fmt, sAddName, &result);
            Message(result.message, !ok);
            if (ok && result.settingRow)
            {
                // A known code that is a port setting turns that on (if this build has it).
                const iCodeListEntry* e = iCodeListAt(result.entry);
                if (following && (iCodesSettingExists(e) || e->game[0] != '\0'))
                {
                    // A guest's settings wait (the host's are in force), as the list's ticks do.
                    char msg[400];
                    snprintf(msg, sizeof(msg), "This is %s: a port setting (%s). In co-op the host's "
                                               "settings are in force: turn it on after the session.",
                             e->id, e->place);
                    Message(msg, true);
                }
                else if (iCodesSettingExists(e))
                {
                    iCodeMatch match;
                    iCodesRecognise(sAddText, &match);
                    const S32 value = !match.values.empty() && !match.valueUnfilled ? (S32)match.values[0] : -1;
                    iCodesSettingApply(e, true, value, CommitKV);
                    ApplyAfter(e);
                    char msg[400];
                    snprintf(msg, sizeof(msg), "This is %s: a port setting, so it was turned on there "
                                               "(%s) instead of running as a code.",
                             e->id, e->place);
                    Message(msg, false);
                }
                else if (e->game[0] != '\0')
                {
                    // The game's own cheats: some are for good, so only a tick asks for them.
                    char msg[400];
                    snprintf(msg, sizeof(msg), "This is %s: the game's own cheat (%s). Tick it in the "
                                               "list while a level is running; it does not run as a "
                                               "code.",
                             e->id, e->place);
                    Message(msg, false);
                }
                else if (e->route == ICODE_ROUTE_SETTING && e->place[0] != '\0')
                {
                    char msg[400];
                    snprintf(msg, sizeof(msg), "This is %s: set it in %s. It does not run as a code.",
                             e->id, e->place);
                    Message(msg, false);
                }
                else
                {
                    char msg[400];
                    snprintf(msg, sizeof(msg), "This is %s: it will be a port setting (%s), which is "
                                               "not in this build yet. It does not run as a code.",
                             e->id, e->place[0] != '\0' ? e->place : "planned");
                    Message(msg, true);
                }
            }
            if (ok && !result.settingRow)
            {
                sAddText[0] = '\0';
                sAddName[0] = '\0';
            }
        }
        ImGui::Unindent();
    }

    void ImportButton()
    {
        if (!kImport)
        {
            return;
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(iGui::PickingFolder());
        if (ImGui::Button("Import from Dolphin"))
        {
            static const iGui::FileFilter kFilters[] = { { "Dolphin game settings (GGVE78.ini)", "ini" } };
            iGui::PickOpenFile("codes-import", NULL, kFilters, 1);
        }
        ImGui::EndDisabled();
        iGui::HelpMarker("Reads the codes of a Dolphin game settings file (its GameSettings folder, "
                         "GGVE78.ini) and adds them here, all off. Codes you have already are skipped.");
        char path[1024];
        if (iGui::PollFolder("codes-import", path, sizeof(path)))
        {
            char msg[400];
            const S32 n = iCodesImport(path, msg, sizeof(msg));
            Message(msg, n < 0);
        }
    }

    const char* StatusText(const iCodesMine& m, bool* warn)
    {
        static char text[320];
        *warn = false;
        if (m.match.exact && m.match.entry >= 0)
        {
            const iCodeListEntry* e = iCodeListAt(m.match.entry);
            if (e->route == ICODE_ROUTE_SETTING || e->route == ICODE_ROUTE_PLANNED_SETTING)
            {
                if (iCodesSettingExists(e))
                {
                    snprintf(text, sizeof(text), "%s, a port setting: its tick is that setting (%s).",
                             e->id, e->place);
                }
                else
                {
                    snprintf(text, sizeof(text), "%s, a port setting not in this build yet: it does "
                                                 "not run as a code.",
                             e->id);
                    *warn = true;
                }
                return text;
            }
        }
        const char* what = "Does not run";
        switch (m.check.status)
        {
        case IGECKO_CODE_RUNS:
            what = "Runs";
            break;
        case IGECKO_CODE_RUNS_AFTER_RESTART:
            what = "Runs after a restart";
            break;
        case IGECKO_CODE_PARTLY:
            what = "Partly in the port: does not run";
            *warn = true;
            break;
        default:
            *warn = true;
            break;
        }
        const char* why = "";
        for (size_t i = 0; i < m.reports.size(); i++)
        {
            if (m.reports[i].status != IGECKO_LINE_RUNS &&
                m.reports[i].status != IGECKO_LINE_RUNS_SIDE_EFFECT &&
                m.reports[i].status != IGECKO_LINE_NOT_NEEDED)
            {
                why = m.reports[i].text;
                break;
            }
        }
        snprintf(text, sizeof(text), "%s%s%s.", what, *warn && why[0] != '\0' ? ": " : "",
                 *warn ? why : "");
        return text;
    }

    bool Runs(const iCodesMine& m)
    {
        return m.check.status == IGECKO_CODE_RUNS || m.check.status == IGECKO_CODE_RUNS_AFTER_RESTART;
    }

    void DrawMine(S32 i, bool following)
    {
        const iCodesMine* m = iCodesMineAt(i);
        if (m == NULL)
        {
            return;
        }
        ImGui::PushID(1000 + i);
        const iCodeListEntry* row = m->match.entry >= 0 ? iCodeListAt(m->match.entry) : NULL;
        const bool settingRow = row != NULL && m->match.exact &&
                                (row->route == ICODE_ROUTE_SETTING ||
                                 row->route == ICODE_ROUTE_PLANNED_SETTING);
        const bool changesSave = m->check.changesSave || (row != NULL && m->match.exact && row->changesSave);
        char armId[32];
        snprintf(armId, sizeof(armId), "mine:%d", (int)i);

        bool on = settingRow && iCodesSettingExists(row) ? iCodesSettingTicked(row) : m->code.enabled;
        ImGui::BeginDisabled(!m->modOn || (settingRow && !iCodesSettingExists(row)) || following);
        if (ImGui::Checkbox("##on", &on))
        {
            if (on && changesSave && !Armed(armId))
            {
                Arm(armId);
            }
            else
            {
                sArmed[0] = '\0';
                if (settingRow)
                {
                    iCodesSettingApply(row, on, -1, CommitKV);
                    ApplyAfter(row);
                }
                iCodesSetEnabled(i, on);
            }
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::TextUnformatted(m->code.name.empty() ? "(no name)" : m->code.name.c_str());
        ImGui::SameLine();
        ImGui::TextDisabled("%s%s%s", iCodesFormatName(m->code.format), m->mod.empty() ? "" : ", from ",
                            m->mod.empty() ? "" : m->modName.c_str());
        if (!m->modOn)
        {
            ImGui::SameLine();
            ImGui::TextDisabled("(the mod is off)");
        }

        ImGui::Indent();
        bool warn = false;
        const char* status = StatusText(*m, &warn);
        if (warn)
        {
            ImGui::TextColored(kWarn, "%s", status);
        }
        else
        {
            iGui::Note("%s", status);
        }
        if (Armed(armId))
        {
            Warn("Click again: this code changes your save.");
        }
        else if (changesSave)
        {
            ImGui::TextColored(kWarn, "Changes your save.");
        }
        if (row != NULL && !settingRow)
        {
            if (m->match.exact)
            {
                iGui::Note("Known code %s%s (%s).", row->id, m->match.listVersion ? ", the list's version" : "",
                           Named(row->name));
            }
            else
            {
                char lines[160];
                lines[0] = '\0';
                for (size_t d = 0; d < m->match.differing.size() && d < 12; d++)
                {
                    char n[16];
                    snprintf(n, sizeof(n), "%s%d", d == 0 ? "" : ", ", (int)m->match.differing[d]);
                    strncat(lines, n, sizeof(lines) - strlen(lines) - 1);
                }
                iGui::Note("Close to known code %s (%s); line%s %s differ%s.", row->id, Named(row->name),
                           m->match.differing.size() == 1 ? "" : "s", lines,
                           m->match.differing.size() == 1 ? "s" : "");
            }
        }

        U32 max = 0;
        if (iCodesHasValueField(*m, &max))
        {
            const char* label = row != NULL && m->match.exact && row->valueLabel[0] != '\0' ?
                                    row->valueLabel :
                                    "Value (decimal)";
            S32 lo = row != NULL && m->match.exact && row->valueLabel[0] != '\0' ? row->valueMin : 0;
            S32 hi = row != NULL && m->match.exact && row->valueLabel[0] != '\0' ? row->valueMax :
                     max > 0x7FFFFFFFu                                         ? 0x7FFFFFFF :
                                                                                 (S32)max;
            int v = (int)m->code.value;
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8.0f);
            if (iGui::IntField(label, &v, 1, 10, ImGuiInputTextFlags_EnterReturnsTrue) ||
                ImGui::IsItemDeactivatedAfterEdit())
            {
                v = v < lo ? lo : v > hi ? hi : v;
                if ((U32)v != m->code.value || !m->code.hasValue)
                {
                    iCodesSetValue(i, (U32)v);
                }
            }
            iGui::PadHere();
        }

        if (!m->reports.empty() && ImGui::TreeNode("##lines", "What each line does"))
        {
            static const char* const kLine[] = { "runs", "runs, with a side effect", "needs a port patch",
                                                 "not needed", "unknown", "not a code line" };
            for (size_t r = 0; r < m->reports.size(); r++)
            {
                const iGeckoLineReport& rep = m->reports[r];
                const S32 st = (S32)rep.status;
                ImGui::TextWrapped("Line %d, %s: %s", (int)rep.line, st >= 0 && st < 6 ? kLine[st] : "?",
                                   rep.text);
            }
            ImGui::TreePop();
        }

        if (!Runs(*m) && !settingRow)
        {
            if (ImGui::SmallButton("Save a request file"))
            {
                sRequestFor = sRequestFor == i ? -1 : i;
            }
            iGui::HelpMarker("A text file with this code and what each line touches, for asking the "
                             "port's makers to support it. It holds the port's version and platform "
                             "and nothing about you.");
        }
        if (m->mod.empty())
        {
            char rmId[32];
            snprintf(rmId, sizeof(rmId), "rm:%d", (int)i);
            const bool asking = Armed(rmId);
            if (!Runs(*m) && !settingRow)
            {
                ImGui::SameLine();
            }
            if (ImGui::SmallButton(asking ? "Remove for good?" : "Remove"))
            {
                if (asking)
                {
                    sArmed[0] = '\0';
                    sRequestFor = -1;
                    iCodesRemove(i);
                    ImGui::Unindent();
                    ImGui::PopID();
                    return;
                }
                Arm(rmId);
            }
            if (asking)
            {
                ImGui::SameLine();
                ImGui::TextColored(kWarn, "Click again to take it out of codes.ini.");
            }
        }

        if (sRequestFor == i)
        {
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 20.0f);
            iGui::TextField("##note", "a note for the request (optional)", sNote, sizeof(sNote));
            ImGui::SameLine();
            const bool save = ImGui::Button("Save");
            iGui::PadHere();
            if (save)
            {
                char shown[256], why[256];
                if (iCodesSaveRequest(i, sNote, shown, sizeof(shown), why, sizeof(why)))
                {
                    char msg[400];
                    snprintf(msg, sizeof(msg),
                             "Saved %s. To ask for this code, attach that file to a new GitHub issue at "
                             "%s",
                             shown, ICODES_ISSUES_ADDRESS);
                    Message(msg, false);
                    sNote[0] = '\0';
                    sRequestFor = -1;
                }
                else
                {
                    Message(why, true);
                }
            }
            if (!kShortLabels)
            {
                ImGui::SameLine();
                if (ImGui::Button("Open the folder"))
                {
                    char folder[1024];
                    iCodesRequestFolder(folder, sizeof(folder));
                    iGui::OpenFolder(folder);
                }
            }
        }
        ImGui::Unindent();
        ImGui::Spacing();
        ImGui::PopID();
    }

    void MyCodes(bool following)
    {
        ImGui::SeparatorText("My codes");
        iGui::Note("Your own codes, kept in codes.ini in Dolphin's format (Dolphin's GGVE78.ini "
                   "works here too, and this file works in Dolphin). A code runs only when every "
                   "line of it can: the port's code engine changes the game's data, never its "
                   "program, and says what each line touches.");
#ifdef __3DS__
        iGui::Note("On the 3DS, put codes in codes.ini on the SD card (beside config.ini), in "
                   "Dolphin's format; they show here to turn on and off.");
#else
        const bool addPressed = ImGui::Button(sAdding ? "Close the code box" : "Add a code");
        iGui::TestClickTarget("Add a code");
        if (addPressed)
        {
            sAdding = !sAdding;
        }
        ImportButton();
        if (sAdding)
        {
            AddBox(following);
        }
#endif
        if (sMessage[0] != '\0')
        {
            if (sMessageWarn)
            {
                Warn(sMessage);
            }
            else
            {
                ImGui::TextWrapped("%s", sMessage);
            }
        }
        ImGui::Spacing();
        const S32 n = iCodesMineCount();
        if (n == 0)
        {
            iGui::Note("No codes yet.");
        }
        for (S32 i = 0; i < n; i++)
        {
            DrawMine(i, following);
        }
    }
} // namespace

void iGui::DrawCodes()
{
    iCheatsStatus status;
    iCheatsGetStatus(&status);
    const bool following = iCheatsFollowing();

    // Nothing stays asked a second time while the tab is away.
    const int frame = ImGui::GetFrameCount();
    if (frame - sArmedFrame > 1)
    {
        sArmed[0] = '\0';
    }
    sArmedFrame = frame;

    ImGui::SeparatorText("Codes");
    iGui::Note("Gecko and Action Replay codes for the GameCube game: the list of every known "
               "code, and your own.");
    bool on = iCodesOn();
    if (ImGui::Checkbox("Use codes", &on))
    {
        iCodesSetOn(on, CommitKV);
    }
    if (!on)
    {
        iGui::Note("Off: no code is read or runs, and the game is as without codes. Settings the "
                   "list points to are in their own tabs either way.");
        return;
    }
    if (following)
    {
        Warn("Co-op: the host's settings and cheats are in force, and your codes are off until "
             "the session ends. The ticks wait until then.");
    }
    const std::vector<std::string>& problems = iCodesProblems();
    for (size_t i = 0; i < problems.size(); i++)
    {
        Warn(problems[i].c_str());
    }

    KnownCodes(status, following);
    ImGui::Spacing();
    MyCodes(following);

    // TSSM_GUI_CODES_SCROLL=<0..1>: as TSSM_GUI_SAVES_SCROLL, for a capture (docs/GUI.md).
    static float sDebugScroll = -1.0f;
    if (sDebugScroll < 0.0f)
    {
        const char* scroll = getenv("TSSM_GUI_CODES_SCROLL");
        sDebugScroll = (scroll != NULL && scroll[0] != '\0') ? (float)atof(scroll) : 0.0f;
    }
    if (sDebugScroll > 0.0f)
    {
        ImGui::SetScrollY(ImGui::GetScrollMaxY() * (sDebugScroll > 1.0f ? 1.0f : sDebugScroll));
    }
}
