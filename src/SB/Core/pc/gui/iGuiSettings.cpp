// The Settings tab, and the parts of it the launcher shows.
//
// Every control reads and writes config.ini through the port's config layer
// (iConfig.h): iConfigGet* for what is in force, iConfigSet and iConfigSave to
// change it. iConfigSave rewrites only the lines that changed and keeps the
// file's comments and layout, so a setting changed here and one typed into the
// file by hand are the same thing.
//
// A setting that the running game can take on the spot is applied on the spot,
// with the same call iSystem.cpp's ApplyConfig makes at startup. The rest --
// the renderer, the render size, anti-aliasing, the game's folder -- are fixed
// when the device opens; those are saved, tagged "restart", and take effect the
// next time the game starts. In the launcher nothing is applied at all: there
// is no window or device yet, and everything takes effect when it closes.

#include "imgui.h"

#include <SDL3/SDL.h>

#include "gui/iGuiInternal.h"

#include "iChallengeConfig.h"
#include "iCheats.h"
#include "iConfig.h"
#include "iDevExtras.h"
#include "iDrawDist.h"
#include "iEnemyTweaks.h"
#include "iExtras.h"
#include "iGameplayShared.h"
#include "iGhost.h"
#include "iHDRGlow.h"
#include "iHost.h"
#include "iPadTokens.h"
#include "iPadPrompts.h"
#include "iPlayerOpts.h"
#include "iSaveText.h"
#include "iScreen.h"
#include "iScreenWarp.h"
#include "iWindow.h"

#ifdef __3DS__
#include "3ds/iScreens3DS.h"
#include "3ds/c3d/rwc3d.h"
#include "3ds/i3DS.h"
#endif

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace
{
    char sSaveError[512];

    // The settings that only apply at startup, as they were when the overlay
    // came up.
    struct StartValue
    {
        const char* key;
        char value[512];
    };

    StartValue sStart[] = {
        { "assets.path", "" },          { "game.save_folder", "" },  { "video.backend", "" },
        { "video.width", "" },          { "video.height", "" },      { "video.msaa", "" },
        { "video.aspect", "" },         { "video.pipeline", "" },    { "video.mode", "" },
        { "input.touch_controls", "" }, { "game.intro_movies", "" }, { "game.skip_startup", "" },
    };

    const S32 kStartCount = (S32)(sizeof(sStart) / sizeof(sStart[0]));

    struct Choice
    {
        const char* value;
        const char* label;
    };

    // --- layout: a label column and a control column -------------------------

    bool BeginRows(const char* id)
    {
        if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingStretchProp))
        {
            return false;
        }
#ifdef __3DS__
        const float labelWidth = ImGui::GetFontSize() * 7.5f;
#else
        const float labelWidth = ImGui::GetFontSize() * 11.0f;
#endif
        ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthFixed, labelWidth);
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

    // A control that leaves room for the "restart" tag beside it.
    void ControlWidth()
    {
#ifdef __3DS__
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10.0f);
#else
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 16.0f);
#endif
    }

    // --- controls bound to a setting ------------------------------------------

    // `width`, when not 0, is the control's own width (a choice too long for the usual one).
    bool ChoiceCombo(const char* id, const char* key, const Choice* choices, S32 count,
                     const char* def, ImGuiComboFlags comboFlags = 0, float width = 0.0f)
    {
        const char* current = iConfigGetString(key, def);
        S32 selected = -1;
        for (S32 i = 0; i < count; i++)
        {
            if (SDL_strcasecmp(current, choices[i].value) == 0)
            {
                selected = i;
            }
        }

        bool changed = false;
        if (width > 0.0f)
        {
            ImGui::SetNextItemWidth(width);
        }
        else
        {
            ControlWidth();
        }
        if (ImGui::BeginCombo(id, selected >= 0 ? choices[selected].label : current, comboFlags))
        {
            for (S32 i = 0; i < count; i++)
            {
                const bool isSelected = i == selected;
                if (ImGui::Selectable(choices[i].label, isSelected) && !isSelected)
                {
                    iGui::Commit(key, choices[i].value);
                    changed = true;
                }
                if (isSelected)
                {
                    ImGui::SetItemDefaultFocus();
                }
            }
            ImGui::EndCombo();
        }
        return changed;
    }

    bool BoolSetting(const char* id, const char* key, bool def)
    {
        bool on = iConfigGetBool(key, def ? TRUE : FALSE) != 0;
        if (ImGui::Checkbox(id, &on))
        {
            iGui::Commit(key, on ? "on" : "off");
            return true;
        }
        return false;
    }

    // Saved when the slider is let go, not on every frame of the drag.
    bool IntSlider(const char* id, const char* key, int def, int lo, int hi, const char* format)
    {
        int value = iConfigGetInt(key, def);
        ControlWidth();
        const bool changed = ImGui::SliderInt(id, &value, lo, hi, format, iGui::SliderFlags(iGui::kSliderFlags));
        if (changed)
        {
            iGui::CommitInt(key, value, false);
        }
        if (ImGui::IsItemDeactivatedAfterEdit())
        {
            iGui::CommitInt(key, value, true);
        }
        return changed;
    }

    bool FloatSlider(const char* id, const char* key, float def, float lo, float hi,
                     const char* format, float* out)
    {
        float value = iConfigGetFloat(key, def);
        ControlWidth();
        const bool changed = ImGui::SliderFloat(id, &value, lo, hi, format, iGui::SliderFlags(iGui::kSliderFlags));
        if (changed)
        {
            iGui::CommitFloat(key, value, false);
        }
        if (ImGui::IsItemDeactivatedAfterEdit())
        {
            iGui::CommitFloat(key, value, true);
        }
        *out = value;
        return changed;
    }

    // --- the frame rate setting, as iSystem.cpp's ApplyDisplayRateConfig reads it

    S32 ResolveFrameRate(const char* rate)
    {
        if (SDL_strcasecmp(rate, "display") == 0)
        {
            return iWindowGetDisplayRefreshRate();
        }
        if (SDL_strcasecmp(rate, "off") == 0 || SDL_strcasecmp(rate, "unlimited") == 0 ||
            SDL_strcasecmp(rate, "none") == 0)
        {
            return 0;
        }
        S32 fps = atoi(rate);
        return fps < 0 ? 60 : fps;
    }

    // --- folder rows ---------------------------------------------------------

    // A path, a Browse button and, when `clearLabel` is given, a button that
    // empties the setting. The picked folder is committed when it arrives.
    void FolderRow(const char* tag, const char* key, const char* emptyText, const char* clearLabel)
    {
        const char* value = iConfigGetString(key, "");

        char picked[1024];
        if (iGui::PollFolder(tag, picked, sizeof(picked)))
        {
            iGui::Commit(key, picked);
            value = iConfigGetString(key, "");
        }

        ImGui::PushID(tag);
        const float buttons = ImGui::CalcTextSize("Browse...").x + ImGui::GetStyle().FramePadding.x * 2 +
                              (clearLabel != NULL ? ImGui::CalcTextSize(clearLabel).x +
                                                        ImGui::GetStyle().FramePadding.x * 2 +
                                                        ImGui::GetStyle().ItemSpacing.x :
                                                    0.0f) +
                              ImGui::GetStyle().ItemSpacing.x;

        char shown[1024];
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - buttons);
#if (defined(__linux__) && !defined(__ANDROID__)) || defined(__APPLE__)
        snprintf(shown, sizeof(shown), "%s", value);
        if (ImGui::InputTextWithHint("##path", emptyText, shown, sizeof(shown),
                                     ImGuiInputTextFlags_EnterReturnsTrue))
        {
            iGui::Commit(key, shown);
            value = iConfigGetString(key, "");
        }
#else
        snprintf(shown, sizeof(shown), "%s", value[0] != '\0' ? value : emptyText);
        ImGui::BeginDisabled(value[0] == '\0');
        ImGui::InputText("##path", shown, sizeof(shown), ImGuiInputTextFlags_ReadOnly);
        ImGui::EndDisabled();
#endif
        if (value[0] != '\0' && ImGui::BeginItemTooltip())
        {
            ImGui::TextUnformatted(value);
            ImGui::EndTooltip();
        }

        ImGui::SameLine();
        ImGui::BeginDisabled(iGui::PickingFolder());
        if (ImGui::Button("Browse..."))
        {
            iGui::PickFolder(tag, value);
        }
        ImGui::EndDisabled();

        if (clearLabel != NULL)
        {
            ImGui::SameLine();
            ImGui::BeginDisabled(value[0] == '\0');
            if (ImGui::Button(clearLabel))
            {
                iGui::Commit(key, "");
            }
            ImGui::EndDisabled();
        }
        ImGui::PopID();
    }
} // namespace

// --- committing ---------------------------------------------------------------------

void iGui::Commit(const char* key, const char* value, bool save)
{
    iConfigSet(key, value);
    if (!save)
    {
        return;
    }

    if (iConfigSave())
    {
        sSaveError[0] = '\0';
    }
    else
    {
        const char* path = iConfigPath();
        snprintf(sSaveError, sizeof(sSaveError),
                 "Could not write the settings to %s. Changes apply to this session only.",
                 path != NULL ? path : "config.ini (there is none: its folder is not writable)");
    }
}

void iGui::CommitInt(const char* key, int value, bool save)
{
    char text[32];
    snprintf(text, sizeof(text), "%d", value);
    Commit(key, text, save);
}

void iGui::CommitFloat(const char* key, float value, bool save)
{
    char text[32];
    snprintf(text, sizeof(text), "%.2f", value);
    Commit(key, text, save);
}

void iGui::Unset(const char* key)
{
    // Out of the file altogether, so the setting follows its default (for a
    // binding, the preset) instead of being pinned to today's value of it.
    iConfigUnset(key);
    SaveNow();
}

void iGui::SaveNow()
{
    if (iConfigSave())
    {
        sSaveError[0] = '\0';
    }
    else
    {
        snprintf(sSaveError, sizeof(sSaveError),
                 "Could not write the settings file. Changes apply to this session only.");
    }
}

const char* iGui::SaveError()
{
    return sSaveError[0] != '\0' ? sSaveError : NULL;
}

void iGui::SnapshotStartup()
{
    for (S32 i = 0; i < kStartCount; i++)
    {
        snprintf(sStart[i].value, sizeof(sStart[i].value), "%s", iConfigGetString(sStart[i].key, ""));
    }
}

bool iGui::ChangedSinceStartup(const char* key)
{
    for (S32 i = 0; i < kStartCount; i++)
    {
        if (strcmp(sStart[i].key, key) != 0)
        {
            continue;
        }

        const char* now = iConfigGetString(key, "");

        // Windowed and borderless switch live; only a move into or out of
        // exclusive fullscreen waits.
        if (strcmp(key, "video.mode") == 0)
        {
            return (SDL_strcasecmp(sStart[i].value, "fullscreen") == 0) !=
                   (SDL_strcasecmp(now, "fullscreen") == 0);
        }
        return SDL_strcasecmp(sStart[i].value, now) != 0;
    }
    return false;
}

bool iGui::AnyRestartPending()
{
    if (InLauncher())
    {
        return false;
    }
    for (S32 i = 0; i < kStartCount; i++)
    {
        if (ChangedSinceStartup(sStart[i].key))
        {
            return true;
        }
    }
    return false;
}

const char* iGui::RendererName()
{
    switch (iScreenGetBackend())
    {
    case iSCREENBACKEND_D3D9:
        return iScreenGetPipeline() == iSCREENPIPE_FIXED ? "Direct3D 9 (fixed function)" :
                                                           "Direct3D 9";
    case iSCREENBACKEND_D3D11:
        return "Direct3D 11";
    case iSCREENBACKEND_GL3:
        return "OpenGL 3";
    case iSCREENBACKEND_VULKAN:
        return "Vulkan";
    case iSCREENBACKEND_NULL:
        return "none";
    case iSCREENBACKEND_C3D:
        return "citro3d";
    default:
        return iScreenBackendName(iScreenGetBackend());
    }
}

// --- sections -----------------------------------------------------------------------

void iGui::SettingsGameFiles()
{
    ImGui::SeparatorText("Game files");

    // The folder the game will actually read: TSSM_ASSETS while it is set, the
    // setting otherwise, the working folder when the setting is empty.
    const char* env = getenv("TSSM_ASSETS");
    const bool overridden = env != NULL && env[0] != '\0';

#if TSSM_GUI_CONSOLE
    // iSwitch.cpp and i3DS.cpp set TSSM_ASSETS whenever the SD card's files
    // folder exists, and no player can change it; browsing would do nothing.
    ImGui::BeginDisabled(overridden);
#endif
    FolderRow("assets", "assets.path", "(not set: the folder the game starts in)", NULL);
#if TSSM_GUI_CONSOLE
    ImGui::EndDisabled();
#endif
#if (defined(__linux__) && !defined(__ANDROID__)) || defined(__APPLE__)
    Note("Type the folder path and press Enter, or use Browse.");
#endif
    RestartTag("assets.path");

    char why[512];
    const char* path = iConfigGetString("assets.path", "");
    const char* effective = overridden ? env : (path[0] != '\0' ? path : ".");
    const bool ok = CheckAssetFolder(effective, why, sizeof(why));
    ImGui::TextColored(ok ? ImVec4(0.55f, 0.90f, 0.55f, 1.0f) : ImVec4(1.0f, 0.55f, 0.45f, 1.0f),
                       "%s", ok ? "Ready." : "Not usable:");
    ImGui::SameLine();
    ImGui::TextWrapped("%s", why);
    if (overridden)
    {
#if TSSM_GUI_CONSOLE
        Note("The game reads %s on the SD card; the folder above is used only when that one is "
             "missing.",
             ShownPath(env));
#else
        Note("TSSM_ASSETS is set (%s) and is used instead of the folder above for as long as it "
             "is.",
             env);
#endif
    }
#ifdef __3DS__
    // The folder is fixed and filled on a PC (docs/3DS.md).
    Note("The files of your own Xbox, GameCube or PlayStation 2 disc: all three releases work. "
         "Xbox: the files at the top of the disc: boot.HIP, font.HIP, the level folders and "
         "FMV. GameCube: in Dolphin, right-click the game and choose Extract Entire Disc, then "
         "copy what is in its files folder. PlayStation 2: the files on the disc (7-Zip opens "
         "its ISO), as they are at its top, BOOT.HIP and SYSTEM.CNF among them. No game files "
         "come with the port.");
#else
    Note("Choose the extracted files from your own Xbox, GameCube or PlayStation 2 disc. "
         "For PlayStation 2, choose the folder containing SYSTEM.CNF and BOOT.HIP. Xbox: extract the "
         "files from your Xbox disc image (XISO) with an XISO extractor and choose the folder "
         "that directly holds boot.HIP, font.HIP and FMV. GameCube: in Dolphin, right-click the "
         "game and choose "
         "Extract Entire Disc, then choose its files folder, or the folder holding files and "
         "sys. A disc image (.iso, .rvz) is not read directly. No game files come with the "
         "port.");
#endif
}

void iGui::SettingsDisplay()
{
    ImGui::SeparatorText("Display");
    if (!BeginRows("display"))
    {
        return;
    }

    const bool live = !InLauncher();

    // The renderer: only what this build carries. The 3DS's one renderer
    // and its fixed picture (400 x 240, no anti-aliasing, always in step with
    // the screen) leave nothing to choose; About names the renderer.
#if defined(__3DS__)
#elif defined(__SWITCH__)
    Row("Renderer");
    ImGui::TextUnformatted("OpenGL 3");
#else
    {
        Choice choices[6];
        S32 n = 0;
        choices[n++] = { "auto", "Automatic" };
#ifdef RW_D3D11
        choices[n++] = { "d3d11", "Direct3D 11" };
#endif
#ifdef RW_D3D9
        choices[n++] = { "d3d9", "Direct3D 9" };
#endif
#ifdef RW_GL3
        choices[n++] = { "gl3", "OpenGL 3" };
#endif
#ifdef RW_VULKAN
        choices[n++] = { "vulkan", "Vulkan" };
#endif
        Row("Renderer");
        ChoiceCombo("##backend", "video.backend", choices, n, "auto");
        RestartTag("video.backend");
        if (live)
        {
            ImGui::SameLine();
            ImGui::TextDisabled("running: %s", RendererName());
        }
    }
#endif

#if !TSSM_GUI_CONSOLE
    // Window mode. Windowed and borderless are frames around the same surface
    // and switch live; exclusive fullscreen belongs to the device.
    {
        static const Choice kModes[] = { { "borderless", "Borderless fullscreen" },
                                         { "fullscreen", "Exclusive fullscreen" },
                                         { "windowed", "Window" } };
        Row("Window");
        if (ChoiceCombo("##mode", "video.mode", kModes, 3, "borderless") && live)
        {
            const char* mode = iConfigGetString("video.mode", "borderless");
            if (SDL_strcasecmp(mode, "windowed") == 0)
            {
                iWindowSetMode(iWINDOW_WINDOWED);
            }
            else if (SDL_strcasecmp(mode, "borderless") == 0)
            {
                iWindowSetMode(iWINDOW_BORDERLESS);
            }
        }
        RestartTag("video.mode");
    }
#endif

    // The picture's shape (iScreen.h, iScreenSizeForAspect). Like the size, it
    // applies at the next start: every screen camera is made at the render size.
    // The 3DS's is its top screen's, 400 x 240.
    const iScreenAspect aspect = iScreenAspectFromName(iConfigGetString("video.aspect", "wide"));
#ifndef __3DS__
    {
        static const Choice kAspects[] = { { "wide", "Widescreen (match window)" },
                                           { "4:3", "4:3 (original)" },
                                           { "custom", "Custom size" } };
        Row("Aspect ratio");
        ChoiceCombo("##aspect", "video.aspect", kAspects, 3, "wide");
        RestartTag("video.aspect");
        HelpMarker("Widescreen takes the display's shape and shows more of the world at the sides; "
                   "the menus stay in a centred 4:3 area, and the HUD goes where \"HUD position\" "
                   "says. The shape is taken when the game starts: a window resized or switched "
                   "afterwards shows bars until the next start.");
    }
#endif

#ifndef __3DS__
    // Render size for the two shapes: a height, and the width follows from it.
    if (aspect != iSCREENASPECT_CUSTOM)
    {
#ifdef __SWITCH__
        static const int kHeights[] = { 480, 720, 1080 };
#else
        static const int kHeights[] = { 480, 720, 960, 1080, 1440, 2160 };
#endif
        const S32 count = (S32)(sizeof(kHeights) / sizeof(kHeights[0]));

        const int w = iConfigGetInt("video.width", 640);
        const int h = iConfigGetInt("video.height", 480);

        S32 displayW = 0;
        S32 displayH = 0;
        const bool haveDisplay =
            iWindowGetDisplaySize(&displayW, &displayH) && displayW > 0 && displayH > 0;

        // "1280 x 720", as this shape makes it at that height.
        struct SizeLabel
        {
            char text[64];
            SizeLabel(iScreenAspect aspect, int w, int height, S32 displayW, S32 displayH,
                      const char* note)
            {
                S32 rw = 0;
                S32 rh = 0;
                iScreenSizeForAspect(aspect, w, height, displayW, displayH, &rw, &rh);
                snprintf(text, sizeof(text), "%d x %d%s", (int)rw, (int)rh, note);
            }
        };

        Row("Render size");
        ControlWidth();
        if (ImGui::BeginCombo(
                "##height",
                SizeLabel(aspect, w, h, displayW, displayH, h == 480 ? "  (original)" : "").text))
        {
            bool displayListed = !haveDisplay;
            for (S32 i = 0; i < count; i++)
            {
                const bool isDisplay = haveDisplay && kHeights[i] == displayH;
                displayListed |= isDisplay;
                const SizeLabel label(aspect, w, kHeights[i], displayW, displayH,
                                      kHeights[i] == 480 ? "  (original)" :
                                                           (isDisplay ? "  (this display)" : ""));
                if (ImGui::Selectable(label.text, kHeights[i] == h) && kHeights[i] != h)
                {
                    CommitInt("video.height", kHeights[i], true);
                }
            }
            if (!displayListed)
            {
                const SizeLabel label(aspect, w, displayH, displayW, displayH, "  (this display)");
                if (ImGui::Selectable(label.text, displayH == h) && displayH != h)
                {
                    CommitInt("video.height", displayH, true);
                }
            }
            ImGui::EndCombo();
        }
        RestartTag("video.height");
        Note("The picture is drawn at this size and scaled to the window, keeping its shape. "
             "Every frame costs more GPU time the bigger it is.");
    }
    // Render size, exactly, for the custom shape: the size of the picture,
    // which is then scaled to the window keeping its shape.
    else
    {
        static const struct
        {
            int w, h;
            const char* label;
        } kSizes[] = {
            { 640, 480, "640 x 480  (original)" },
            { 960, 720, "960 x 720" },
            { 1280, 960, "1280 x 960" },
            { 1440, 1080, "1440 x 1080" },
            { 1920, 1440, "1920 x 1440" },
            { 2880, 2160, "2880 x 2160" },
            { 1280, 720, "1280 x 720  (wide)" },
            { 1920, 1080, "1920 x 1080  (wide)" },
            { 2560, 1440, "2560 x 1440  (wide)" },
            { 3840, 2160, "3840 x 2160  (wide)" },
        };
        const S32 count = (S32)(sizeof(kSizes) / sizeof(kSizes[0]));

        const int w = iConfigGetInt("video.width", 640);
        const int h = iConfigGetInt("video.height", 480);

        S32 displayW = 0;
        S32 displayH = 0;
        const bool haveDisplay = iWindowGetDisplaySize(&displayW, &displayH) && displayW > 0;

        char preview[64];
        snprintf(preview, sizeof(preview), "%d x %d", w, h);
        for (S32 i = 0; i < count; i++)
        {
            if (kSizes[i].w == w && kSizes[i].h == h)
            {
                snprintf(preview, sizeof(preview), "%s", kSizes[i].label);
            }
        }

        static bool sCustom;
        static int sCustomSize[2];

        Row("Render size");
        ControlWidth();
        if (ImGui::BeginCombo("##size", preview))
        {
            for (S32 i = 0; i < count; i++)
            {
#ifdef __SWITCH__
                if (kSizes[i].w > 1920 || kSizes[i].h > 1080)
                {
                    continue;
                }
#endif
                const bool selected = kSizes[i].w == w && kSizes[i].h == h;
                if (ImGui::Selectable(kSizes[i].label, selected) && !selected)
                {
                    CommitInt("video.width", kSizes[i].w, false);
                    CommitInt("video.height", kSizes[i].h, true);
                    sCustom = false;
                }
            }
            if (haveDisplay)
            {
                char label[64];
                snprintf(label, sizeof(label), "%d x %d  (this display)", (int)displayW,
                         (int)displayH);
                if (ImGui::Selectable(label, w == displayW && h == displayH))
                {
                    CommitInt("video.width", displayW, false);
                    CommitInt("video.height", displayH, true);
                    sCustom = false;
                }
            }
#ifndef __SWITCH__
            // Typed sizes would open the system keyboard on the Switch.
            if (ImGui::Selectable("Other size...", sCustom))
            {
                sCustom = true;
                sCustomSize[0] = w;
                sCustomSize[1] = h;
            }
#endif
            ImGui::EndCombo();
        }
        if (ChangedSinceStartup("video.width") || ChangedSinceStartup("video.height"))
        {
            RestartTag(ChangedSinceStartup("video.width") ? "video.width" : "video.height");
        }

        if (sCustom)
        {
            if (iGui::PadFirst())
            {
                // Two number fields with the pad's digits (InputInt2 would open
                // the system keyboard).
                ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5.0f);
                iGui::IntField("##customw", &sCustomSize[0], 0, 0);
                ImGui::SameLine();
                ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5.0f);
                iGui::IntField("##customh", &sCustomSize[1], 0, 0);
            }
            else
            {
                ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10.0f);
                ImGui::InputInt2("##custom", sCustomSize);
            }
            ImGui::SameLine();
            if (ImGui::Button("Use"))
            {
                int cw = sCustomSize[0] < 320 ? 320 : (sCustomSize[0] > 15360 ? 15360 : sCustomSize[0]);
                int ch = sCustomSize[1] < 240 ? 240 : (sCustomSize[1] > 8640 ? 8640 : sCustomSize[1]);
                CommitInt("video.width", cw, false);
                CommitInt("video.height", ch, true);
                sCustom = false;
            }
            iGui::PadHere();
        }
        Note("4:3 sizes keep the original framing; wider ones show more at the sides. The picture "
             "is scaled to the window either way.");
    }

    {
        static const Choice kMsaa[] = { { "1", "Off" }, { "2", "2x" }, { "4", "4x" }, { "8", "8x" } };
        Row("Anti-aliasing");
        ChoiceCombo("##msaa", "video.msaa", kMsaa, 4, "1");
        RestartTag("video.msaa");

        // What the card gave for the request the game started with, when it
        // gave less: 8x is 4x on most phones.
        const S32 asked = iScreenMultiSample();
        const S32 granted = live ? iScreenMultiSampleGranted() : 0;
        if (granted > 1 && granted < asked)
        {
            Note("This GPU gives at most %dx, so %dx is drawn as %dx.", (int)granted, (int)asked,
                 (int)granted);
        }
        else if (granted == 1 && asked > 1)
        {
            Note("This GPU turned down %dx, so anti-aliasing is off.", (int)asked);
        }
        else
        {
            Note("Smooths edges, at a GPU cost in every frame that grows with the samples.");
        }
    }

#ifdef RW_D3D9
    {
        static const Choice kPipes[] = { { "auto", "Automatic" },
                                         { "shader", "Shaders" },
                                         { "fixed", "Fixed function (old GPUs)" } };
        Row("Direct3D 9 path");
        ChoiceCombo("##pipeline", "video.pipeline", kPipes, 3, "auto");
        RestartTag("video.pipeline");
    }
#endif

    {
        Row("Vertical sync");
        if (BoolSetting("##vsync", "video.vsync", true) && live)
        {
            iWindowSetVSync(iConfigGetBool("video.vsync", TRUE));
        }
    }
#endif

    // Frame rate cap: how fast the game runs, separate from vsync (iWindow.h).
    {
        const char* rate = iConfigGetString("video.framerate", "60");
        const S32 refresh = live ? iWindowGetDisplayRefreshRate() : 0;

        char displayLabel[64];
        if (refresh > 0)
        {
            snprintf(displayLabel, sizeof(displayLabel), "Display rate (%d)", (int)refresh);
        }
        else
        {
            snprintf(displayLabel, sizeof(displayLabel), "Display rate");
        }

#ifdef __3DS__
        // The screen's vblank paces the frames: 30 or 60 is all there is.
        const Choice choices[] = { { "30", "30" }, { "60", "60  (light scenes)" } };
        const S32 kChoices = 2;
        (void)displayLabel;
#else
        const Choice choices[] = { { "30", "30" },
                                   { "60", "60  (original)" },
                                   { "display", displayLabel },
                                   { "off", "No cap" } };
        const S32 kChoices = 4;
#endif
        Row("Frame rate cap");
        S32 selected = -1;
        for (S32 i = 0; i < kChoices; i++)
        {
            if (SDL_strcasecmp(rate, choices[i].value) == 0)
            {
                selected = i;
            }
        }
        char other[32];
        snprintf(other, sizeof(other), "%s fps", rate);
        ControlWidth();
        if (ImGui::BeginCombo("##fps", selected >= 0 ? choices[selected].label : other))
        {
            for (S32 i = 0; i < kChoices; i++)
            {
                if (ImGui::Selectable(choices[i].label, i == selected) && i != selected)
                {
                    Commit("video.framerate", choices[i].value);
                    if (live)
                    {
                        iWindowSetFrameRate(ResolveFrameRate(choices[i].value));
                    }
                }
            }
            ImGui::EndCombo();
        }
#ifdef __3DS__
        HelpMarker("How fast the game runs. The game was made for 60; the New 3DS holds 30 "
                   "everywhere and 60 only in light scenes.");
#else
        HelpMarker("How fast the game runs. The game was made for 60; vertical sync is a separate "
                   "question (whether a frame waits for the display).");

        // Above 60 every frame is drawn and simulated again, so the work, the
        // heat and the battery use go up with the rate. On a phone that is
        // the difference between staying cool and throttling (docs/GUI.md).
        const S32 resolved = ResolveFrameRate(rate);
        if (resolved > 60)
        {
            Note("%d frames a second is %.1f times the work of 60: the device runs hotter and "
                 "uses more power, and a phone can start dropping frames once it is warm. Movies "
                 "stay at 60.",
                 (int)resolved, resolved / 60.0);
        }
        else if (resolved == 0 && SDL_strcasecmp(rate, "display") != 0)
        {
            Note("No cap: as many frames as the display (or, with vertical sync off, the "
                 "hardware) allows, at the power that takes. Movies stay at 60.");
        }
#endif
    }

    // The enemies' clouds at frame rates other than 60 (iEnemyTweaks.h,
    // iOriginalRate.h; GitHub issue 2). Read where the clouds move, so a change
    // applies at once. Each game's own: in co-op the host's decides the hits.
    {
#ifdef __3DS__
        // The small screen: a short name, the usual width, a short note. No
        // co-op and no hold here; the cap is 30 or 60, so the original's
        // clouds grow at 30 rather than shrink.
        static const Choice kPaces[] = { { "original", "Original" },
                                         { "same_size", "Same size" },
                                         { "gamecube", "GameCube sizes" } };
        Row("Enemy clouds");
        ChoiceCombo("##enemyclouds", "gameplay.enemy_clouds", kPaces, 3, "same_size");
        HelpMarker("The Fogger's breath and the Slammer's dust. The original game makes them a "
                   "little every frame, so at 30 fps they grow; Original keeps that. Same size: "
                   "the size they have at 60. GameCube sizes: as Same size, and in the driving "
                   "levels, Bubble Blowing Baby Hunt and Google-Eyes and Smelly Knick Knacks the "
                   "GameCube's bigger clouds.");
        Note("At 30 fps the original game's enemy clouds grow. Same size keeps them as at 60; "
             "GameCube sizes uses the GameCube's bigger ones in its 30 fps levels.");
#else
        static const Choice kPaces[] = { { "original", "Original" },
                                         { "same_size", "Same size at every frame rate" },
                                         { "gamecube", "GameCube sizes" } };
        Row("Enemy clouds");
        // Wide enough for "Same size at every frame rate", which the usual width cuts.
        const float wide = ImGui::CalcTextSize(kPaces[1].label).x +
                           ImGui::GetStyle().FramePadding.x * 2.0f + ImGui::GetFrameHeight();
        ChoiceCombo("##enemyclouds", "gameplay.enemy_clouds", kPaces, 3, "same_size", 0,
                    wide > ImGui::GetFontSize() * 16.0f ? wide : ImGui::GetFontSize() * 16.0f);
        HelpMarker("The Fogger's breath and the Slammer's dust. The original game makes them a "
                   "little every frame, so above 60 fps they shrink and below it they grow; "
                   "Original keeps that. Same size: the size they have at 60, or at 30 where "
                   "\"30 fps levels\" (Xbox extras) holds a level at 30. GameCube sizes: as Same "
                   "size, and in the driving levels, Bubble Blowing Baby Hunt and Google-Eyes "
                   "and Smelly Knick Knacks the GameCube's bigger clouds, also when those levels "
                   "run faster. In co-op the host's choice decides the hits.");
        Note("Above 60 fps the original game's enemy clouds (the Fogger's breath, the "
             "Slammer's dust) shrink and can miss you. Same size keeps them as they are at "
             "60 fps. GameCube sizes also uses the GameCube's bigger clouds in the six levels "
             "it runs at 30 fps.");
#endif

        // TSSM_GUI_SCROLL_TO=enemy_clouds: the tab kept scrolled to here, for a capture
        // (docs/GUI.md).
        static int sScrollToClouds = -1;
        if (sScrollToClouds < 0)
        {
            const char* to = getenv("TSSM_GUI_SCROLL_TO");
            sScrollToClouds = to != NULL && strcmp(to, "enemy_clouds") == 0;
        }
        if (sScrollToClouds)
        {
            ImGui::SetScrollHereY(0.5f);
        }
    }

    {
        float fov = 75.0f;
        Row("Field of view");
        if (FloatSlider("##fov", "video.fov", 75.0f, 30.0f, 140.0f, "%.0f degrees", &fov) && live)
        {
            iScreenSetFOV(fov);
        }
    }

    // The console's screen passes (docs/RENDERING.md). Both are read every
    // frame, so they switch live.
    {
        Row("Glow");
        if (BoolSetting("##hdrglow", "video.hdr_glow", true) && live)
        {
            iHDRGlowSetEnabled(iConfigGetBool("video.hdr_glow", TRUE));
        }
    }

    {
        Row("Screen warp");
        if (BoolSetting("##screenwarp", "video.screen_warp", true) && live)
        {
            iScreenWarpSetEnabled(iConfigGetBool("video.screen_warp", TRUE));
        }
    }

    ImGui::EndTable();
}

#ifdef __3DS__
// Stereoscopic 3D (docs/3DS.md, "3D (the slider)"). Both rows apply at the
// next frame (rw::c3d's stereoSetMode and stereoSetDepth, c3dstereo.cpp); the
// slider still turns 3D on and all the way down is still 2D.
void iGui::Settings3D()
{
    ImGui::SeparatorText("3D");
    if (!BeginRows("stereo"))
    {
        return;
    }

    const bool live = !InLauncher();
    static const Choice kModes[] = { { "auto", "Auto" }, { "always", "Always" }, { "off", "Off" } };
    Row("3D");
    if (ChoiceCombo("##stereo", "video.stereo", kModes, 3, "auto") && live)
    {
        rw::c3d::stereoSetMode(iConfigGetString("video.stereo", "auto"));
    }
    HelpMarker("Auto turns 3D off by itself for a while where the game would stutter. Always "
               "keeps 3D on even where it runs slowly. Off is always 2D. The 3D slider sets how "
               "deep; all the way down is 2D.");

    Row("3D depth");
    if (IntSlider("##stereodepth", "video.stereo_depth", 50, 0, 100, "%d") && live)
    {
        rw::c3d::stereoSetDepth(iConfigGetInt("video.stereo_depth", 50));
    }
    ImGui::EndTable();

    const char* mode = iConfigGetString("video.stereo", "auto");
    if (SDL_strcasecmp(mode, "always") == 0)
    {
        Note("Always: keeps 3D on even where it runs slowly.");
    }
    else if (SDL_strcasecmp(mode, "off") == 0)
    {
        Note("Off: always 2D.");
    }
    else
    {
        Note("Auto: turns 3D off by itself for a while where the game would stutter.");
    }
}
#endif

void iGui::SettingsAudio()
{
    ImGui::SeparatorText("Audio");
#ifdef __3DS__
    // Started without the DSP firmware: no sound in this run (i3DS.cpp).
    if (const char* note = i3DSNoSoundText())
    {
        ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(250, 210, 80, 255));
        ImGui::TextWrapped("%s", note);
        ImGui::PopStyleColor();
    }
#endif
    if (!BeginRows("audio"))
    {
        return;
    }

    bool changed = false;
    Row("Master");
    changed |= IntSlider("##master", "audio.master_volume", 100, 0, 100, "%d%%");
    Row("Music");
    changed |= IntSlider("##music", "audio.music_volume", 100, 0, 100, "%d%%");
    Row("Sound effects");
    changed |= IntSlider("##sfx", "audio.sfx_volume", 100, 0, 100, "%d%%");
    Row("Movies");
    changed |= IntSlider("##movies", "audio.movie_volume", 100, 0, 100, "%d%%");
    ImGui::EndTable();

    if (changed)
    {
        ApplyAudio();
    }
    Note("Movies is the movies and the cutscenes. The game's own music and effects volumes, in "
         "its options menu, still apply on top of these.");
}

// --- Xbox extras ------------------------------------------------------------------

namespace
{
    const Choice kLooks[] = { { "xbox", "Xbox" }, { "gamecube", "GameCube" } };
    const Choice kWaterLooks[] = { { "xbox", "Xbox" },
                                   { "ps2", "PS2" },
                                   { "gamecube", "GameCube" } };

    // Whether a feature has a row here: this build has its Xbox version, and
    // the platform has been measured with it (the 3DS not yet: docs/EXTRAS.md).
    bool ExtrasRowShown(iExtrasFeature feature)
    {
#ifdef __3DS__
        (void)feature;
        return false;
#else
        return iExtrasBuilt(feature);
#endif
    }

    // "next level" after the control while the setting differs from the one
    // the current level loaded with; the RestartTag of a per-level feature.
    void NextLevelTag(iExtrasFeature feature)
    {
        if (iGui::InLauncher() || !iExtrasNeedsLevelLoad(feature))
        {
            return;
        }
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.98f, 0.82f, 0.31f, 1.0f), "next level");
        if (ImGui::BeginItemTooltip())
        {
            ImGui::TextUnformatted("Saved. Takes effect when the next level loads.");
            ImGui::EndTooltip();
        }
    }

    // Explain an unrecognized setting or why the
    // current level cannot give what the setting asks for.
    void ExtrasStatusNote(iExtrasFeature feature)
    {
        const char* bad = iExtrasBadValue(feature);
        if (bad != NULL)
        {
            ImGui::TextColored(ImVec4(0.98f, 0.82f, 0.31f, 1.0f),
                               "Unknown setting \"%s\". Using %s.",
                               bad, iExtrasOwnSetting(feature) == iEXTRAS_XBOX ? "Xbox" : "GameCube");
        }

        // Co-op: a guest's game runs these the host's way (iCoopExtras.cpp).
        if (iExtrasSessionHas(feature))
        {
            ImGui::TextColored(ImVec4(0.98f, 0.82f, 0.31f, 1.0f),
                               "Co-op: the host's choice (%s) is used while you are joined, so both "
                               "games run the same. Yours is back when the session ends.",
                               iExtrasSetting(feature) == iEXTRAS_XBOX ? "Xbox" : "GameCube");
        }

        char why[256];
        if (!iGui::InLauncher() && iExtrasStatus(feature, why, sizeof(why)))
        {
            ImGui::TextColored(ImVec4(0.98f, 0.82f, 0.31f, 1.0f), "%s", why);
        }
    }
} // namespace

void iGui::SettingsExtras()
{
    bool any = false;
    for (S32 i = 0; i < iEXTRAS_FEATURE_COUNT; i++)
    {
        any = any || ExtrasRowShown((iExtrasFeature)i);
    }
    if (!any)
    {
        return;
    }

    ImGui::SeparatorText("Xbox extras");
    Note("Choose the release to use for each effect. Water also has a PlayStation 2 option.");

    const bool live = !InLauncher();
    const char* all = NULL;
    if (ImGui::Button("All Xbox"))
    {
        all = "xbox";
    }
    ImGui::SameLine();
    if (ImGui::Button("All GameCube"))
    {
        all = "gamecube";
    }
    if (all != NULL)
    {
        for (S32 i = 0; i < iEXTRAS_FEATURE_COUNT; i++)
        {
            iConfigSet(iExtrasKey((iExtrasFeature)i), all);
        }
        SaveNow();
        if (live)
        {
            iExtrasApply();
        }
    }

    if (!BeginRows("extras"))
    {
        return;
    }

    if (ExtrasRowShown(iEXTRAS_GLOW))
    {
        // Read every frame, so it switches at once (iExtrasApply). video.hdr_glow
        // is the switch for both glows.
        const bool glowOn = iConfigGetBool("video.hdr_glow", TRUE) != 0;
        Row("Glow");
        ImGui::BeginDisabled(!glowOn);
        if (ChoiceCombo("##xglow", "extras.glow", kLooks, 2, "xbox") && live)
        {
            iExtrasApply();
        }
        ImGui::EndDisabled();
        Note("Xbox: a wide, soft glow, stronger in some levels. GameCube: the GameCube's "
             "tighter, fainter glow.");
        if (!glowOn)
        {
            ImGui::TextColored(ImVec4(0.98f, 0.82f, 0.31f, 1.0f), "Glow is off (Display).");
        }
        ExtrasStatusNote(iEXTRAS_GLOW);
    }

    if (ExtrasRowShown(iEXTRAS_SPOTLIGHTS))
    {
        Row("Spotlights");
        ChoiceCombo("##spotlights", "extras.spotlights", kLooks, 2, "xbox");
        NextLevelTag(iEXTRAS_SPOTLIGHTS);
        Note("Xbox: the moving spotlights in No Cheese!, Bubble Blowing Baby Hunt and Turn the "
             "Tables on Plankton are on, and every spotlight lights what it shines on and has a "
             "lamp flare. GameCube: those lights are off, and a spotlight is its cone only.");
        ExtrasStatusNote(iEXTRAS_SPOTLIGHTS);
    }

    if (ExtrasRowShown(iEXTRAS_CROWDS))
    {
        Row("Fish crowds");
        ChoiceCombo("##crowds", "extras.crowds", kLooks, 2, "xbox");
        NextLevelTag(iEXTRAS_CROWDS);
        Note("Xbox: the crowds in No Cheese! and Sandwich Driving 101 move. GameCube: they stand "
             "still.");
        ExtrasStatusNote(iEXTRAS_CROWDS);
    }

    if (ExtrasRowShown(iEXTRAS_WATER))
    {
        // Not live: a level hides its GameCube or Xbox water models as it is
        // built (iXboxWater.h).
        Row("Water");
        ChoiceCombo("##water", "extras.water", kWaterLooks, 3, "xbox");
        NextLevelTag(iEXTRAS_WATER);
        Note("Xbox: the tanks in Google-Eyes and Smelly Knick Knacks and the sea in Dennis Strikes "
             "Back have the Xbox release's water, with reflections, refraction and moving ripples "
             "(two more pictures drawn each frame for each water area, as large as the render "
             "size makes them). PS2: the PS2 release's water in the same places, a rolling wave "
             "surface with reflections and refraction. GameCube: the GameCube release's water. "
             "The Xbox water needs the Xbox files, the PS2 water the Xbox or PS2 files; both need "
             "shaders. Direct3D 9's fixed path uses the GameCube water.");
        ExtrasStatusNote(iEXTRAS_WATER);
    }

    if (ExtrasRowShown(iEXTRAS_GUITAR_DISTORTION))
    {
        // Read every frame, so it switches at once (iExtrasApply).
        Row("Sonic Wave Guitar");
        if (ChoiceCombo("##guitar", "extras.guitar_distortion", kLooks, 2, "xbox") && live)
        {
            iExtrasApply();
        }
        Note("Xbox: the screen swirls while you steer the wave. GameCube and PlayStation 2: no "
             "swirl. The swirl needs the Xbox files.");
        ExtrasStatusNote(iEXTRAS_GUITAR_DISTORTION);
    }

    if (ExtrasRowShown(iEXTRAS_FRAME_LOCK))
    {
        Row("30 fps levels");
        if (ChoiceCombo("##framelock", "extras.frame_lock", kLooks, 2, "xbox") && live)
        {
            iExtrasApply();
        }
        Note("Xbox: these levels run at your frame-rate cap. GameCube: the driving levels, Bubble "
             "Blowing Baby Hunt and Google-Eyes and Smelly Knick Knacks run at 30 frames a "
             "second. In both, the Patty Wagon drives as it does at 60 frames a second, as on the "
             "Xbox.");
        ExtrasStatusNote(iEXTRAS_FRAME_LOCK);
    }

    ImGui::EndTable();
}

namespace
{
    // A Gameplay changes switch (iGameplayShared.h). While a co-op host is followed it
    // shows the host's and is greyed; this game's own setting waits.
    void GameplaySwitch(const char* id, const char* key, iGameplayShared which, bool following)
    {
        if (following)
        {
            bool on = iGameplayInForce(which);
            ImGui::BeginDisabled();
            ImGui::Checkbox(id, &on);
            ImGui::EndDisabled();
            return;
        }
        BoolSetting(id, key, false);
    }
} // namespace

// Settings that change how the game plays ([gameplay], iGameplay.h), each off
// by default.
void iGui::SettingsGameplayChanges()
{
    ImGui::SeparatorText("Gameplay changes");
    // In co-op the host decides all but the Manliness sound, which is only heard.
    const bool following = iCheatsFollowing();
    if (following)
    {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.98f, 0.82f, 0.31f, 1.0f));
        ImGui::TextWrapped("Co-op: the host's gameplay changes are in force in this game. Your "
                           "own settings are back when the session ends.");
        ImGui::PopStyleColor();
    }
    if (!BeginRows("gameplay"))
    {
        return;
    }

    // Two settings, either alone (iGameplay.h): the cap, and the counter's sound.
#if defined(__3DS__)
    Row("Manliness cap");
    GameplaySwitch("Raise to max##manlinessmax", "gameplay.manliness_max",
                   iGAMEPLAY_MANLINESS_MAX, following);
#else
    Row("Manliness Points");
    GameplaySwitch("Raise Manliness Point cap to max##manlinessmax", "gameplay.manliness_max",
                   iGAMEPLAY_MANLINESS_MAX, following);
#endif
    HelpMarker("Raises the Manliness Points cap from 99,999 to 4,294,967,295, the most the "
               "game's counter can hold. Past 99,999, new points show at once instead of "
               "counting up. This changes the save's point count: a save keeps the bigger "
               "number. With this off it goes back down to 99,999: when the save loads, or, if "
               "you turn it off while playing, at the next point you get. In co-op the host "
               "decides.");

    Row("Manliness sound");
#if defined(__3DS__)
    BoolSetting("Mute##manlinessquiet", "gameplay.manliness_quiet", false);
#else
    BoolSetting("Mute Manliness Point sound##manlinessquiet", "gameplay.manliness_quiet", false);
#endif
    HelpMarker("The Manliness Points counter on the screen makes no sound as it counts new "
               "points up (or down). The points, the upgrade sound and every other sound are "
               "unchanged. Applies at once.");

    Row("Slide/drive health");
#ifdef __3DS__
    GameplaySwitch("Full health##slidedrivehealth", "gameplay.slide_drive_health",
                   iGAMEPLAY_SLIDE_DRIVE_HEALTH, following);
#else
    GameplaySwitch("Full health on sliding and driving levels##slidedrivehealth",
                   "gameplay.slide_drive_health", iGAMEPLAY_SLIDE_DRIVE_HEALTH, following);
#endif
    HelpMarker("On the sliding levels and in the Patty Wagon you have as much health as "
               "SpongeBob or Patrick, whichever has more (3 to 6, with health upgrades), instead "
               "of 3. The Patty Wagon then takes that many hits before it is wrecked. It applies "
               "when a level starts or restarts, or a save loads. In co-op the host decides.");

    // iPlayerMoves.h. Both are read as they are used, so they apply at once.
#ifdef __3DS__
    Row("Patrick air spin");
    GameplaySwitch("On##airspin", "game.patrick_air_spin", iGAMEPLAY_AIR_SPIN, following);
#else
    Row("Patrick's spin");
    GameplaySwitch("Patrick spins in midair##airspin", "game.patrick_air_spin", iGAMEPLAY_AIR_SPIN,
                   following);
#endif
    HelpMarker("Patrick can do his spin attack in the air. With the belly flop on the attack "
               "button (below), it spins the first time in a jump and belly flops the next "
               "time, during the spin or after it. Off: in the air it belly flops, as in the "
               "original. In co-op the host decides.");

    // Which button belly flops while the spin is on; greyed out while it is off. The game's R
    // is named as each platform's default layout shows it.
    const bool airSpin = following ? iGameplayInForce(iGAMEPLAY_AIR_SPIN)
                                   : iConfigGetBool("game.patrick_air_spin", FALSE) != 0;
#if defined(__3DS__)
#define FLOP_R "ZR"
#define FLOP_R_WHERE "the game's R"
    static const Choice kFlopButtons[] = { { "attack", "Attack" }, { "r", "ZR" } };
    Row("Belly flop");
#elif defined(__SWITCH__)
#define FLOP_R "ZR"
#define FLOP_R_WHERE "the game's R"
    static const Choice kFlopButtons[] = { { "attack", "Attack, after the spin" },
                                           { "r", "ZR (the mod kit's R)" } };
    Row("Belly flop button");
#elif defined(__ANDROID__)
#define FLOP_R "R"
#define FLOP_R_WHERE "the game's R; RT on a pad"
    static const Choice kFlopButtons[] = { { "attack", "Attack, after the spin" },
                                           { "r", "R (the mod kit's R)" } };
    Row("Belly flop button");
#else
#define FLOP_R "RT"
#define FLOP_R_WHERE                                                                           \
    "the game's R: ZR on a Switch pad, R2 on a PlayStation pad, R on a GameCube pad, E on "    \
    "the keyboard"
    static const Choice kFlopButtons[] = { { "attack", "Attack, after the spin" },
                                           { "r", "RT (the mod kit's R)" } };
    Row("Belly flop button");
#endif
    ImGui::BeginDisabled(!airSpin || following);
    if (following)
    {
        // The host's, shown only.
        ControlWidth();
        if (ImGui::BeginCombo("##flopbutton",
                              kFlopButtons[iGameplayInForce(iGAMEPLAY_FLOP_ON_R) ? 1 : 0].label))
        {
            ImGui::EndCombo();
        }
    }
    else
    {
        ChoiceCombo("##flopbutton", "game.patrick_flop_button", kFlopButtons, 2, "attack");
    }
    ImGui::EndDisabled();
    HelpMarker("With Patrick's spin on: the button that belly flops in the air. Attack: the "
               "attack button, the press after the spin. " FLOP_R ", as in the mod kit ("
               FLOP_R_WHERE "): " FLOP_R " belly flops, during a spin or without one, and the "
               "attack button spins again each time a spin ends, as SpongeBob's does. Where "
               FLOP_R " talks to Mindy or answers a prompt (a gate, portal or warp), it does "
               "that instead. With the spin off, the attack button belly flops, as in the "
               "original. In co-op the host decides.");
#undef FLOP_R
#undef FLOP_R_WHERE

    // iPlayerMoves.h. Read at each jump press during a smash, so it applies at once.
    Row("Patrick's smash");
#if defined(__3DS__) || defined(__SWITCH__) || defined(__ANDROID__)
    GameplaySwitch("Cancel with jump##smashcancel", "game.patrick_smash_cancel",
                   iGAMEPLAY_SMASH_CANCEL, following);
#else
    GameplaySwitch("Cancel Patrick's smash with jump##smashcancel", "game.patrick_smash_cancel",
                   iGAMEPLAY_SMASH_CANCEL, following);
#endif
    HelpMarker("Press jump during Patrick's smash (his belly flop from the air), before it "
               "lands, to stop it: he falls on with air control. The press is not a jump. On "
               "the way down he can still double jump if he had not before the smash, and "
               "Star Spin once; no second smash until he lands. Off: the original smash, "
               "which always lands. In co-op the host decides.");

    // In steps of 5%: 0 is off. A hand-typed value shows as iPlayerMoves.h reads it (1 to 4
    // as 5, above 50 as 50, others exactly); the slider sits on the nearest step up. A co-op
    // joiner's shows the host's, greyed.
    const int percent =
        following ? iGameplaySpringboardPercent() : iGameplayOwnSpringboardPercent();
    int steps = (percent + 4) / 5;
    char format[32];
    if (steps == 0)
    {
        snprintf(format, sizeof(format), "Off");
    }
    else
    {
        snprintf(format, sizeof(format), "%d%%%% higher", percent);
    }
#ifdef __3DS__
    Row("Springboards");
#else
    Row("Springboard bounce");
#endif
    ControlWidth();
    ImGui::BeginDisabled(following);
    if (ImGui::SliderInt("##springboost", &steps, 0, 10, format,
                         ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoInput) &&
        !following)
    {
        iGui::CommitInt("game.springboard_boost", 5 * steps, false);
    }
    if (ImGui::IsItemDeactivatedAfterEdit() && !following)
    {
        iGui::CommitInt("game.springboard_boost", 5 * steps, true);
    }
    ImGui::EndDisabled();
    HelpMarker("Press or hold jump when you hit a springboard, or at any time after that until "
               "you can jump again, and for at least a fifth of a second, to bounce this much "
               "higher. Only springboards that send you straight up; the ones that throw you "
               "toward a ledge keep their aim. Off: the original height. In co-op the host "
               "decides.");

    // iPlayerMoves.h. Read as each bash starts.
    Row("Bash");
#if defined(__3DS__) || defined(__SWITCH__) || defined(__ANDROID__)
    GameplaySwitch("Keep momentum##bashmomentum", "game.bash_momentum", iGAMEPLAY_BASH_MOMENTUM,
                   following);
#else
    GameplaySwitch("Keep momentum into bash##bashmomentum", "game.bash_momentum",
                   iGAMEPLAY_BASH_MOMENTUM, following);
#endif
    HelpMarker("A bash keeps your running speed while it rises. Off: the original bash, "
               "which stops you dead. In co-op the host decides.");

    // iPlayerMoves.h. Read at each bash press in the air, so it applies at once.
#if defined(__3DS__) || defined(__SWITCH__) || defined(__ANDROID__)
    Row("Air bash");
    GameplaySwitch("In midair##airbash", "game.spongebob_air_bash", iGAMEPLAY_AIR_BASH, following);
#else
    Row("SpongeBob's bash");
    GameplaySwitch("Bash in midair##airbash", "game.spongebob_air_bash", iGAMEPLAY_AIR_BASH,
                   following);
#endif
    HelpMarker("SpongeBob can bash in the air too: after a jump, a double jump, a fall or a "
               "springboard. It is the same bash, from where he is, once until he lands; a "
               "double jump he has not used yet still works after it. A springboard's "
               "sideways throw stops with the bash, unless the bash keeps momentum. Off: the "
               "bash only from the ground, as in the original. In co-op the host decides.");

    // iPlayerMoves.h. Read each frame of the wind-up, and at each bowl, so they apply at once.
    Row("SpongeBowl");
#if defined(__3DS__) || defined(__SWITCH__) || defined(__ANDROID__)
    GameplaySwitch("Instant##bowlinstant", "game.spongebowl_instant", iGAMEPLAY_BOWL_INSTANT,
                   following);
#else
    GameplaySwitch("Instant bowling##bowlinstant", "game.spongebowl_instant",
                   iGAMEPLAY_BOWL_INSTANT, following);
#endif
    HelpMarker("The ball leaves the moment you let go of the button (or the wind-up is full), "
               "with the power the wind-up has then and the way SpongeBob faces, without the "
               "rest of the wind-up and the toss. Off: the ball leaves at the end of the toss, "
               "as in the original. In co-op the host decides.");
    Row("");
#if defined(__3DS__) || defined(__SWITCH__) || defined(__ANDROID__)
    GameplaySwitch("Many balls##bowlmulti", "game.spongebowl_multiple", iGAMEPLAY_BOWL_MULTIPLE,
                   following);
#else
    GameplaySwitch("Multiple bowling balls##bowlmulti", "game.spongebowl_multiple",
                   iGAMEPLAY_BOWL_MULTIPLE, following);
#endif
    HelpMarker("Bowl again while a ball is still out: the one out rolls on to its own end (a "
               "hit, a wall, too far away), so several roll at once, with no limit of the "
               "port's. The button follows your upgrade: with the upgraded SpongeBowl it still "
               "sets your rolling ball off, as in the original. Off: one ball at a time, as in "
               "the original. In co-op the host decides, and each player sees the other's balls.");

    // iEnemyTweaks.h. Read as the enemies use them, so they apply at once. In co-op the
    // host's game runs the enemies, so a joiner's own settings do nothing until the session
    // ends: its rows say so instead.
    Row("Poppers");
    if (following)
    {
        ImGui::TextDisabled("Host decides");
    }
    else
    {
#ifdef __3DS__
        BoolSetting("Sneak past##poppersneak", "gameplay.popper_sneak", false);
#else
        BoolSetting("Don't notice sneaking from behind##poppersneak", "gameplay.popper_sneak",
                    false);
#endif
    }
    HelpMarker("A Popper that hasn't noticed you yet doesn't notice SpongeBob sneaking up behind "
               "it (tiptoeing or walking slowly, while the sneak sound plays). From the front, "
               "or running, it notices you as in the original. In co-op the host's game runs "
               "the enemies, so the host decides.");

    Row("Spinners");
    if (following)
    {
        ImGui::TextDisabled("Host decides");
    }
    else
    {
        BoolSetting("Get dizzy##spinnerdizzy", "gameplay.spinner_dizzy", false);
    }
    HelpMarker("A Spinner that spins for the seconds below without a break gets dizzy, with "
               "stars over its head, as when Patrick stuns it, and spins again once it "
               "recovers. Off: it spins for as long as you stay near it, as in the original. "
               "In co-op the host's game runs the enemies, so the host decides.");

    // Only while ticked. A number box: + and - work with a controller or touch, typing
    // needs a keyboard. Shown as the game reads it (iEnemySpinnerDizzySeconds).
    if (iEnemySpinnerDizzy() && !following)
    {
#ifdef __3DS__
        Row("Seconds");
#else
        Row("Seconds spinning");
#endif
        float seconds = iEnemySpinnerDizzySeconds();
        ControlWidth();
        bool changed = iGui::FloatField("##spinnerdizzysecs", &seconds, 1.0f, 5.0f, "%.1f");
        if (changed)
        {
            seconds = seconds < kEnemySpinnerDizzyMin ? kEnemySpinnerDizzyMin : seconds;
            seconds = seconds > kEnemySpinnerDizzyMax ? kEnemySpinnerDizzyMax : seconds;
            seconds = floorf(seconds * 10.0f + 0.5f) / 10.0f;
            iGui::CommitFloat("gameplay.spinner_dizzy_seconds", seconds, false);
        }
        // Saved once a held + or - is let go, or when a typed value is applied.
        if ((changed && !ImGui::IsItemActive()) || ImGui::IsItemDeactivatedAfterEdit())
        {
            iGui::SaveNow();
        }
        HelpMarker("How long a Spinner spins, from the moment it starts, before it gets "
                   "dizzy: 1 to 60 seconds, tenths count. 10 by default.");
        iGui::PadHere();
    }

    // TSSM_GUI_SCROLL_TO=spinners: the tab kept scrolled to here, for a capture (docs/GUI.md).
    static int sScrollToSpinners = -1;
    if (sScrollToSpinners < 0)
    {
        const char* to = getenv("TSSM_GUI_SCROLL_TO");
        sScrollToSpinners = to != NULL && strcmp(to, "spinners") == 0;
    }
    if (sScrollToSpinners)
    {
        ImGui::SetScrollHereY(0.5f);
    }

    ImGui::EndTable();
}

// Enhancements > Player options (iPlayerOpts.h): Proboscis-2's suggestions, each off by
// default. In co-op the host decides the Fogger size, the dash and the upgrades turned off
// (iGameplayShared.h's word); the two buttons are each player's own.
void iGui::SettingsPlayerOptions()
{
    ImGui::SeparatorText("Player options");
    const bool following = iCheatsFollowing();
    const U32 inForce = iGameplayOpts();
    if (following)
    {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.98f, 0.82f, 0.31f, 1.0f));
        ImGui::TextWrapped("Co-op: the host's Fogger size, dash and upgrades are in force in this "
                           "game. Your own settings are back when the session ends.");
        ImGui::PopStyleColor();
    }
    if (!BeginRows("playeropts"))
    {
        return;
    }

    // In steps of 5%, 0.25x to 4x; 1x is off. A hand-typed value shows as it is read.
    {
        const U32 hostPercent =
            (inForce & IGAMEPLAY_OPTS_FOGGER_MASK) >> IGAMEPLAY_OPTS_FOGGER_SHIFT;
        const int percent = following ? (hostPercent == 0 ? 100 : (int)hostPercent)
                                      : (int)iGameplayOwnFoggerPercent();
        int steps = (percent + 2) / 5;
        char format[32];
        if (steps == 20)
        {
            snprintf(format, sizeof(format), "1x (original)");
        }
        else
        {
            snprintf(format, sizeof(format), "%d.%02dx", steps * 5 / 100, steps * 5 % 100);
        }
        Row("Fogger size");
        ControlWidth();
        ImGui::BeginDisabled(following);
        if (ImGui::SliderInt("##foggersize", &steps, 5, 80, format,
                             ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoInput) &&
            !following)
        {
            iGui::CommitFloat("gameplay.fogger_size", 0.05f * (float)steps, false);
        }
        if (ImGui::IsItemDeactivatedAfterEdit() && !following)
        {
            iGui::CommitFloat("gameplay.fogger_size", 0.05f * (float)steps, true);
        }
        ImGui::EndDisabled();
        HelpMarker("Foggers are drawn this many times their size, from a quarter to four "
                   "times; 1x is the original. Only how they look changes: where they reach, see "
                   "and hit you is the same. With the Tiny Foggers cheat on, its small size is "
                   "the one scaled. In co-op the host decides.");
    }

    // Hold to dash, and its button (each player's own).
    {
        Row("Hold to dash");
        bool dash = following ? (inForce & IGAMEPLAY_OPTS_DASH) != 0
                              : iConfigGetBool("gameplay.hold_dash", FALSE) != 0;
        ImGui::BeginDisabled(following);
#if defined(__3DS__)
        if (ImGui::Checkbox("On##holddash", &dash) && !following)
#else
        if (ImGui::Checkbox("Run twice as fast while a button is held##holddash", &dash) &&
            !following)
#endif
        {
            iGui::Commit("gameplay.hold_dash", dash ? "on" : "off");
        }
        ImGui::EndDisabled();
        HelpMarker("While the dash button (below) is held, SpongeBob and Patrick run twice as "
                   "fast: the mod kit's Speed Shoes. A short tap of the button still does what it "
                   "did, so Back still opens the upgrade window. In menus, cutscenes and the "
                   "pause screen the button works as before. In co-op the host decides whether "
                   "it is on; each player picks their own button.");

        // Named as the player's button pictures name them (LB, L1, L, a key), as the Cheats
        // tab does; the Xbox's white and black are the bumpers on today's pads.
        char dashNames[3][32];
        iCheatsButtonText("{back}", dashNames[0], sizeof(dashNames[0]), iPadPromptsButtonText);
        iCheatsButtonText("{white}", dashNames[1], sizeof(dashNames[1]), iPadPromptsButtonText);
        iCheatsButtonText("{black}", dashNames[2], sizeof(dashNames[2]), iPadPromptsButtonText);
        const Choice kDashButtons[] = { { "back", dashNames[0] },
                                        { "lb", dashNames[1] },
                                        { "rb", dashNames[2] } };
        Row("Dash button");
        // White is offered only while the Cheats tab's character switch is not on it (its tap).
        const bool lbOffered = iPlayerOptsDashLbOffered();
        ImGui::BeginDisabled(!dash);
        {
            const char* current = iConfigGetString("gameplay.dash_button", "back");
            S32 selected = 0;
            for (S32 i = 0; i < 3; i++)
            {
                if (SDL_strcasecmp(current, kDashButtons[i].value) == 0)
                {
                    selected = i;
                }
            }
            ControlWidth();
            if (ImGui::BeginCombo("##dashbutton", kDashButtons[selected].label))
            {
                for (S32 i = 0; i < 3; i++)
                {
                    ImGui::BeginDisabled(i == 1 && !lbOffered);
                    if (ImGui::Selectable(kDashButtons[i].label, i == selected) && i != selected)
                    {
                        iGui::Commit("gameplay.dash_button", kDashButtons[i].value);
                    }
                    ImGui::EndDisabled();
                }
                ImGui::EndCombo();
            }
        }
        ImGui::EndDisabled();
        char dashHelp[640];
        iCheatsButtonText(
            lbOffered ?
                "The button held to dash. {back}, as in the mod kit (the GameCube's Z), is the "
                "default: a tap of it still opens the upgrade window. {white} and {black} pass "
                "through to the game while you dash, so what goes with them still works (the fly "
                "cheat's {white}+{black}, the character switch's {white} tap). While the Cheats "
                "tab's character switch is on {white}, {white} is not offered." :
                "The button held to dash. {back}, as in the mod kit (the GameCube's Z), is the "
                "default: a tap of it still opens the upgrade window. {white} is not offered "
                "while the Cheats tab's character switch uses it (a dash on it does nothing "
                "then). {white} and {black} pass through to the game while you dash.",
            dashHelp, sizeof(dashHelp), iPadPromptsButtonText);
        HelpMarker(dashHelp);
    }

    // The moves whose bought upgrade is turned off. The save keeps what was bought.
    {
        static const char* const kMoves[IGAMEPLAY_UPGRADE_MOVES] = {
            "Karate Spin", "Bash",       "SpongeBowl", "Sonic Wave",
            "Star Spin",   "Cartwheel",  "Smash",      "Throw",
        };
        for (S32 i = 0; i < IGAMEPLAY_UPGRADE_MOVES; i++)
        {
            Row(kMoves[i]);
            char id[48];
            bool off = following ? (inForce & (1u << i)) != 0
                                 : iConfigGetBool(iGameplayUpgradeKey(i), FALSE) != 0;
#if defined(__3DS__) || defined(__SWITCH__) || defined(__ANDROID__)
            snprintf(id, sizeof(id), "Upgrade off##upgradeoff%d", (int)i);
#else
            snprintf(id, sizeof(id), "Turn its upgrade off##upgradeoff%d", (int)i);
#endif
            ImGui::BeginDisabled(following);
            if (ImGui::Checkbox(id, &off) && !following)
            {
                iGui::Commit(iGameplayUpgradeKey(i), off ? "on" : "off");
            }
            ImGui::EndDisabled();
            const S32 level = iPlayerOptsBoughtLevel(i);
            if (level >= 0)
            {
                ImGui::SameLine();
                ImGui::TextDisabled(level >= 2 ? "(upgrade bought)" :
                                    level == 1 ? "(not upgraded)" :
                                                 "(not learned)");
            }
            if (i == 0)
            {
                HelpMarker("A ticked move plays as it did before its upgrade was bought, as long "
                           "as it stays ticked. The save keeps the upgrade and your points: only "
                           "this setting changes. Health upgrades are not here. The SpongeBowl "
                           "changes once no bowl is rolling. In co-op the host decides.");
            }
        }
    }

    // The game's own upgrade window, from the overlay.
    {
        Row("Upgrades window");
#if defined(__3DS__) || defined(__SWITCH__) || defined(__ANDROID__)
        BoolSetting("Button##upgradesbutton", "upgrades.menu_button", false);
#else
        BoolSetting("Upgrades button beside Resume##upgradesbutton", "upgrades.menu_button", false);
#endif
        HelpMarker("Adds an Upgrades button beside Resume at the bottom of this window. It "
                   "closes this window and opens the game's own upgrade window, as Back does in "
                   "play, so buying works exactly as there. It works while you are playing a "
                   "level, not paused.");
    }

    ImGui::EndTable();
}

namespace
{
    // A Challenges switch (iChallengeConfig.h). While a co-op host is followed it shows
    // the host's (`inForce`) and is greyed; this game's own setting waits.
    void ChallengeSwitch(const char* id, const char* key, bool inForce, bool following)
    {
        if (following)
        {
            bool on = inForce;
            ImGui::BeginDisabled();
            ImGui::Checkbox(id, &on);
            ImGui::EndDisabled();
            return;
        }
        BoolSetting(id, key, false);
    }
} // namespace

// Options for Mindy's challenges and the ring challenges ([rings], [time],
// iChallengeConfig.h), each off by default.
void iGui::SettingsChallenges()
{
    ImGui::SeparatorText("Challenges");
    // In co-op the host decides them all (iChallengeConfig.h).
    const bool following = iCheatsFollowing();
    if (following)
    {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.98f, 0.82f, 0.31f, 1.0f));
        ImGui::TextWrapped("Co-op: the host's challenge options are in force in this game. Your "
                           "own settings are back when the session ends.");
        ImGui::PopStyleColor();
    }
    if (!BeginRows("challenges"))
    {
        return;
    }

    // The 3DS, the Switch and Android get the short labels (small or far screens).
#if defined(__3DS__) || defined(__SWITCH__) || defined(__ANDROID__)
#define CHALLENGE_LABEL(longText, shortText) shortText
#else
#define CHALLENGE_LABEL(longText, shortText) longText
#endif

    // A slider from 1, the original, to the most rings the game can draw
    // (ICHALLENGE_MAX_NEXT_RINGS). Saved when it is let go.
    Row(CHALLENGE_LABEL("Rings shown at once", "Rings shown"));
    {
        // A co-op joiner's shows the host's, greyed.
        int rings = following ? iChallengeNextRings() : iChallengeOwnNextRings();
        char format[32];
        if (rings <= 1)
        {
            snprintf(format, sizeof(format), CHALLENGE_LABEL("1 (original)", "1 (orig.)"));
        }
        else
        {
            snprintf(format, sizeof(format), "%%d");
        }
        ControlWidth();
        ImGui::BeginDisabled(following);
        if (ImGui::SliderInt("##nextrings", &rings, 1, ICHALLENGE_MAX_NEXT_RINGS, format,
                             ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoInput) &&
            !following)
        {
            iGui::CommitInt("rings.next_rings", rings, false);
        }
        if (ImGui::IsItemDeactivatedAfterEdit() && !following)
        {
            iGui::CommitInt("rings.next_rings", rings, true);
        }
        ImGui::EndDisabled();
    }
    HelpMarker("How many rings of a ring challenge you see at once: the one to go through, "
               "bright, and the next ones, each a little darker. 1 is the original; 5 is the "
               "most the game can draw. It applies when a ring challenge starts. In co-op the "
               "host decides.");

    Row(CHALLENGE_LABEL("Ring checkpoints", "Checkpoints"));
    ChallengeSwitch(CHALLENGE_LABEL("Restart ring challenges at checkpoints##ringcp", "On##ringcp"),
                    "rings.checkpoints", iChallengeRingCheckpoints(), following);
    HelpMarker("Mindy's ring challenges in the Patty Wagon and sliding levels start again from "
               "the last checkpoint you passed, at the ring you had reached there, instead of "
               "from the start. The time keeps counting, so a restart never shortens it. In the "
               "sliding levels the checkpoints are the flags the level's other challenges use. "
               "The Patty Wagon levels have no checkpoints of their own, so there they are the "
               "six lap points around the course. The first ring after a restart gets extra "
               "time for starting from a standstill: 2 seconds more with the Patty Wagon, 4 "
               "seconds more sliding. The Sonic Wave Guitar's ring challenges have none: the "
               "wave always starts from SpongeBob. In co-op the host decides.");

    Row("No time limit");
    ChallengeSwitch(CHALLENGE_LABEL("Rings never run out##ringnolimit", "Rings##ringnolimit"),
                    "rings.no_time_limit", iChallengeNoTimeLimit(), following);
    HelpMarker("Rings never flash red or run out, and the Sonic Wave Guitar's wave keeps going "
               "during its ring challenge, so a ring challenge can't be lost on time. A clock "
               "shows how long you take, and your best time in each level shows at the finish. "
               "With ring checkpoints on, the time before a restart counts too. Best times are "
               "kept in a file beside your save slot, not in the save (in co-op, the host's). "
               "In co-op the host decides.");

    Row(CHALLENGE_LABEL("Time challenges", "Time"));
    ChallengeSwitch(CHALLENGE_LABEL("Show the Time and Macho Time times##timeboth",
                                    "Both times##timeboth"),
                    "time.show_both", iChallengeShowBoth(), following);
    HelpMarker("Mindy's Time Challenge also shows the Macho Time Challenge's time below its own "
               "timer, and the Macho Time Challenge the Time Challenge's. In co-op the host "
               "decides.");

    Row(CHALLENGE_LABEL("Both tokens", "Tokens"));
    ChallengeSwitch(CHALLENGE_LABEL("Both tokens from one run##timetokens", "One run##timetokens"),
                    "time.both_tokens", iChallengeBothTokens(), following);
    HelpMarker("Finishing the Time Challenge within the Macho Time Challenge's time wins both, "
               "in the Patty Wagon and the sliding levels. Macho Time's token is held until "
               "you have done the Ring Challenge, because Mindy gives the challenges in that "
               "order: when Macho Time would come up, she hands it over. The win is kept in a "
               "file beside your save slot until then. In co-op the host decides, and the "
               "host's game gives the token.");
#undef CHALLENGE_LABEL

    ImGui::EndTable();
}

namespace
{
    // A switch of the Developer tab. While a co-op host is followed, one the host
    // decides shows the host's and is greyed; this game's own setting waits.
    void DevSwitch(const char* id, iDevExtra extra, bool following)
    {
        if (following && iDevExtraHostDecides(extra))
        {
            bool on = iDevExtraInForce(extra);
            ImGui::BeginDisabled();
            ImGui::Checkbox(id, &on);
            ImGui::EndDisabled();
            return;
        }
        BoolSetting(id, iDevExtraKey(extra), false);
    }
} // namespace

// The Developer tab: the developers' own switches, left in the game and off in every
// release (iDevExtras.h). Each is held every frame of play, so it applies at once.
void iGui::DrawDeveloper()
{
    const bool following = iCheatsFollowing();
    if (following)
    {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.98f, 0.82f, 0.31f, 1.0f));
        ImGui::TextWrapped("Co-op: the host's Super Sonic Wave Guitar, Always Portal and "
                           "Character switch are in force in this game. Your own settings are "
                           "back when the session ends.");
        ImGui::PopStyleColor();
        ImGui::Spacing();
    }

    ImGui::SeparatorText("Developer extras");
    if (!BeginRows("developer"))
    {
        return;
    }

    Row("Sonic Wave Guitar");
#ifdef __3DS__
    DevSwitch("Super##superguitar", iDEVEXTRA_SUPER_GUITAR, following);
#else
    DevSwitch("Super Sonic Wave Guitar##superguitar", iDEVEXTRA_SUPER_GUITAR, following);
#endif
    HelpMarker("The stronger Sonic Wave Guitar the developers left in the game: the wave flies "
               "faster and turns more sharply, hits a wider area, and has a different look, "
               "bubble trail and a bigger blast. Its settings and both its textures are already "
               "in the game's files, but no button code ever switched it on. Not part of a "
               "save. Applies the next time you play the guitar. In co-op the host decides.");

    Row("Always Portal");
#ifdef __3DS__
    DevSwitch("On##alwaysportal", iDEVEXTRA_ALWAYS_PORTAL, following);
#else
    DevSwitch("Task warp always allowed##alwaysportal", iDEVEXTRA_ALWAYS_PORTAL, following);
#endif
    HelpMarker("The developers' \"Always Portal\" switch: the pause menu's task warp always "
               "works, even where the level would normally refuse it. That warp is the only "
               "thing in the game that reads it. Warping out of a place the level did not "
               "expect can leave a task unfinished: save first. Not part of a save. In co-op "
               "the host decides.");

    Row("Character switch");
#ifdef __3DS__
    DevSwitch("D-pad##charswitch", iDEVEXTRA_CHARACTER_SWITCH, following);
#else
    DevSwitch("Switch characters with the D-pad##charswitch", iDEVEXTRA_CHARACTER_SWITCH,
              following);
#endif
    HelpMarker("The developers' character switch: D-pad up plays SpongeBob, left Patrick, right "
               "SpongePat and down the Patty Wagon, in a level that has that character (not "
               "while carrying something). While it is on, the D-pad no longer walks. Warning: "
               "this may break a level. The original team never tried every character in "
               "every level, so a task may not start or finish, or you can get stuck: save "
               "first. Not part of a save. In co-op the host decides.");

    Row("TV safe area");
#ifdef __3DS__
    DevSwitch("Frame##safearea", iDEVEXTRA_SAFE_AREA, following);
#else
    DevSwitch("Show the safe-area frame##safearea", iDEVEXTRA_SAFE_AREA, following);
#endif
    HelpMarker("The developers' thin red frame around the part of the picture an old TV could "
               "cut off (85% of the screen), for checking that the HUD stays inside it. Each "
               "co-op player keeps their own.");

    ImGui::EndTable();
    Note("Switches the original developers left in the game. Off, the game plays as the "
         "original.");
}

// Replaying finished tasks ([replay], iReplay.h). Read when a task is chosen, so a change
// applies to the next one.
void iGui::SettingsReplay()
{
    ImGui::SeparatorText("Replay");
    if (!BeginRows("replay"))
    {
        return;
    }

#if defined(__3DS__) || defined(__SWITCH__) || defined(__ANDROID__)
    Row("Replay tasks");
#else
    Row("Replay finished tasks");
#endif
    // A co-op joiner starts no replay of its own (iReplay.h): the host decides.
    if (iCheatsFollowing())
    {
        ImGui::TextDisabled("Host decides");
    }
    else
    {
#if defined(__3DS__) || defined(__SWITCH__) || defined(__ANDROID__)
        BoolSetting("On##replaytasks", "replay.tasks", false);
#else
        BoolSetting("Start a finished task fresh##replaytasks", "replay.tasks", false);
#endif
    }
    HelpMarker("Pick a task you already have the token for in the pause menu's task select "
               "to play it again from its start (Mindy's challenges, bosses, side levels). "
               "Afterwards the level is as you left it, and only new progress and better "
               "times are kept. In co-op the host decides.");

    ImGui::EndTable();
}

namespace
{
    // The save screens' "Please don't turn off your Xbox console" (iSaveText.h).
    // Live: a line already loaded changes at once.
    void SaveTextRows()
    {
        Choice choices[ISAVETEXT_COUNT];
        char autoLabel[96];
        snprintf(autoLabel, sizeof(autoLabel), "Automatic (%s)",
                 iSaveTextChoiceLabel(iSaveTextPlatform()));
        for (S32 i = 0; i < ISAVETEXT_COUNT; i++)
        {
            choices[i].value = iSaveTextChoiceName((iSaveTextChoice)i);
            choices[i].label = i == ISAVETEXT_AUTO ? autoLabel : iSaveTextChoiceLabel((iSaveTextChoice)i);
        }

        // More than a combo's usual 8 rows: all of them at once.
        Row("Save screen text");
        if (ChoiceCombo("##savetext", "game.save_text", choices, ISAVETEXT_COUNT, "auto",
                        ImGuiComboFlags_HeightLarge))
        {
            iSaveTextApplyConfig();
        }

        bool ok = true;
        const char* value = iConfigGetString("game.save_text", "auto");
        const iSaveTextChoice choice = iSaveTextParse(value, &ok);
        if (!ok)
        {
            ImGui::TextColored(ImVec4(0.98f, 0.82f, 0.31f, 1.0f),
                               "config.ini has \"%s\" here, which is not one of these: Automatic "
                               "is used.",
                               value);
        }
        const iSaveTextChoice resolved = iSaveTextResolve(choice);
        if (resolved == ISAVETEXT_XBOX || resolved == ISAVETEXT_GAMECUBE)
        {
            iGui::Note("While saving: \"%s\" On the %s disc's files, its own lines exactly; on the "
                 "other disc's, these words in their place.",
                 iSaveTextSentence(resolved),
                 resolved == ISAVETEXT_XBOX ? "Xbox" : "GameCube");
        }
        else if (resolved == ISAVETEXT_PS2)
        {
            iGui::Note("While saving: \"Do not remove memory card (8MB) (for PlayStation 2) in "
                 "MEMORY CARD slot 1, or the DUALSHOCK 2 analog controller, or reset/switch off "
                 "the console.\" The US PS2 disc's own words, in place of either disc's.");
        }
        else
        {
            iGui::Note("While saving: \"%s\"", iSaveTextSentence(resolved));
        }
    }
} // namespace

void iGui::SettingsGame()
{
    ImGui::SeparatorText("Game");
    if (!BeginRows("game"))
    {
        return;
    }



    // The camera, sticks, triggers, mouse and touch settings belong to the
    // input layer, which applies them live (iPadControlsSetSetting): they are
    // on the Controls tab, in the launcher too.
    Row("Controls");
#ifdef __3DS__
    ImGui::TextDisabled("On the Controls tab.");
#else
    ImGui::TextDisabled("Camera speed, sticks, triggers, mouse and touch: the Controls tab.");
#endif

#if defined(__3DS__)
    SaveTextRows();

    // A line of its own: the path and its two buttons need the width.
    ImGui::EndTable();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Save folder");
    RestartTag("game.save_folder");
    FolderRow("saves", "game.save_folder", "(default: /3ds/tssm/saves)", "Default");
    return;
#else
    Row("Save folder");
#endif
#if defined(__SWITCH__)
    FolderRow("saves", "game.save_folder", "(default: /switch/tssm/saves)", "Default");
#else
    FolderRow("saves", "game.save_folder", "(default: the per-user data folder)", "Default");
#endif
    RestartTag("game.save_folder");

    SaveTextRows();

    ImGui::EndTable();
}

void iGui::SettingsInterface()
{
    ImGui::SeparatorText("This window");
    if (!BeginRows("interface"))
    {
        return;
    }

    {
        Row("Size");
        const char* scale = iConfigGetString("gui.scale", "auto");
        bool automatic = SDL_strcasecmp(scale, "auto") == 0;
        if (ImGui::Checkbox("Automatic##scaleauto", &automatic))
        {
            if (automatic)
            {
                Commit("gui.scale", "auto");
            }
            else
            {
                CommitFloat("gui.scale", AutoScale(Window()));
            }
        }
        if (!automatic)
        {
            float value = (float)atof(scale);
            ImGui::SameLine();
#ifdef __3DS__
            // About 10 to 16 pixels of text; the screen holds no more.
            const float lo = 0.625f;
            const float hi = 1.0f;
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6.0f);
#else
            const float lo = 0.5f;
            const float hi = 4.0f;
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10.0f);
#endif
            if (ImGui::SliderFloat("##scale", &value, lo, hi, "%.2fx", iGui::SliderFlags(iGui::kSliderFlags)))
            {
                CommitFloat("gui.scale", value, false);
            }
            if (ImGui::IsItemDeactivatedAfterEdit())
            {
                CommitFloat("gui.scale", value, true);
            }
        }
    }

#if !TSSM_GUI_CONSOLE
    {
        static const char* const kKeys[] = { "F1", "F2", "F3", "F4", "F5", "F6",
                                             "F7", "F8", "F9", "F10", "F12", "Insert" };
        const char* key = iConfigGetString("gui.key", "f1");
        Row("Open with");
        ControlWidth();
        if (ImGui::BeginCombo("##key", key))
        {
            for (size_t i = 0; i < sizeof(kKeys) / sizeof(kKeys[0]); i++)
            {
                const bool selected = SDL_strcasecmp(key, kKeys[i]) == 0;
                if (ImGui::Selectable(kKeys[i], selected) && !selected)
                {
                    Commit("gui.key", kKeys[i]);
                }
            }
            ImGui::EndCombo();
        }
        HelpMarker("F11 and Alt+Enter switch between a window and borderless fullscreen, and F8 is "
                   "taken, so neither is offered.");
    }
#endif

    Row("Controller");
#if defined(__3DS__)
    // Not a setting there: it is the only way to open this window.
    ImGui::TextUnformatted("START + SELECT open and close this menu");
    HelpMarker("Press them together; the game sees neither. START or SELECT alone reaches the "
               "game a moment later, so the pause menu and the upgrade window still open.");
#elif defined(__SWITCH__)
    // Not a setting there: it is the only way to open this window.
    ImGui::TextUnformatted("- and + open and close this window");
    HelpMarker("Hold -, then press +. The buttons stay hidden from the game until they are let go, "
               "so closing this window does not pause the game.");
#else
    if (iPadSwitchLabels())
    {
        BoolSetting("- and + open this window###combo", "gui.pad_combo", true);
        HelpMarker("Hold -, then press +. The buttons stay hidden from the game until they are "
                   "let go, so closing this window does not pause the game.");
    }
    else
    {
        BoolSetting("Back+Start opens this window###combo", "gui.pad_combo", true);
        HelpMarker("Hold Back, then press Start. The buttons stay hidden from the game until they "
                   "are let go, so closing this window does not pause the game.");
    }
#endif

#if !TSSM_GUI_CONSOLE
    // On the Switch the launcher shows only when the game's files are missing
    // (the 3DS has none).
    {
        static const Choice kLauncher[] = { { "auto", "Only when the game's files are missing" },
                                            { "always", "Every time" },
                                            { "never", "Never" } };
        Row("Launcher at startup");
        ChoiceCombo("##launcher", "gui.launcher", kLauncher, 3, "auto");
    }
#endif

    ImGui::EndTable();

    const char* path = iConfigPath();
    ImGui::Spacing();
    if (iConfigReadOnly())
    {
        ImGui::TextWrapped(
            "Local co-op, Player 2: this game reads Player 1's settings file and never writes it. "
            "Your name, character, costumes, name tag, camera, stick feel and rumble are kept for "
            "next time; any other change lasts until this game closes.");
    }
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("Settings file: %s",
                        path != NULL ? ShownPath(path) : "none (defaults only)");
#if !TSSM_GUI_CONSOLE
    if (path != NULL)
    {
        ImGui::SameLine();
        if (ImGui::SmallButton("Show"))
        {
            char dir[1024];
            snprintf(dir, sizeof(dir), "%s", path);
            char* slash = strrchr(dir, '/');
            char* back = strrchr(dir, '\\');
            if (back != NULL && (slash == NULL || back > slash))
            {
                slash = back;
            }
            if (slash != NULL)
            {
                *slash = '\0';
                OpenFolder(dir);
            }
        }
    }
#endif
}

void iGui::DrawEnhancements()
{
#ifdef _WIN32
    ImGui::SeparatorText("Window and taskbar icon");
    static char iconError[256];
    char picked[1024];
    if (PollFolder("window-icon", picked, sizeof(picked)))
    {
        if (iWindowSetPngIcon(Window(), picked))
        {
            Commit("gui.window_icon", picked);
            iconError[0] = '\0';
        }
        else
        {
            snprintf(iconError, sizeof(iconError), "%s", SDL_GetError());
        }
    }
    ImGui::BeginDisabled(PickingFolder());
    if (ImGui::Button("Choose a PNG..."))
    {
        static const FileFilter png[] = { { "PNG image", "png" } };
        PickOpenFile("window-icon", NULL, png, 1);
    }
    ImGui::EndDisabled();
    if (iConfigGetString("gui.window_icon", "")[0])
    {
        ImGui::SameLine();
        if (ImGui::Button("Use built-in icon"))
        {
            Commit("gui.window_icon", "");
            iWindowSetIcon(Window());
            iconError[0] = '\0';
        }
    }
    if (iconError[0]) ImGui::TextWrapped("%s", iconError);
#endif
    ImGui::SeparatorText("Startup");
    if (BeginRows("startup"))
    {
        Row("Startup screens");
#ifdef __3DS__
        BoolSetting("Skip all##startup", "game.skip_startup", false);
        RestartTag("game.skip_startup");
        HelpMarker("Skips the copyright screen and the logo movies when the game starts.");
#else
        BoolSetting("Skip the copyright screen and logo movies", "game.skip_startup", false);
        RestartTag("game.skip_startup");
#endif
        // The setting says "play" and the box says "skip", so it is clear by default.
        const bool skipLogos = iConfigGetBool("game.skip_startup", FALSE) != 0 ||
                               iConfigGetBool("game.skip_all_movies", FALSE) != 0;
        bool skip = skipLogos || iConfigGetBool("game.intro_movies", TRUE) == 0;
        Row("Logo movies");
        ImGui::BeginDisabled(skipLogos);
#ifdef __3DS__
        if (ImGui::Checkbox("Skip##intro", &skip))
#else
        if (ImGui::Checkbox("Skip the logo movies##intro", &skip))
#endif
        {
            iGui::Commit("game.intro_movies", skip ? "off" : "on");
        }
        RestartTag("game.intro_movies");
        ImGui::EndDisabled();

        Row("Movies");
#if defined(__3DS__) || defined(__SWITCH__) || defined(__ANDROID__)
        BoolSetting("Skip all##movies", "game.skip_all_movies", false);
#else
        BoolSetting("Skip all movies", "game.skip_all_movies", false);
#endif
        HelpMarker("Skips story movies and all other videos, including the startup logos.");
        ImGui::EndTable();
    }
    // Read where the distances are used (iDrawDist.h), so a change shows at once.
    ImGui::SeparatorText("View");
    if (BeginRows("view"))
    {
        Choice levels[iDRAWDIST_COUNT];
        const S32 count = iDrawDistMaxLevel() + 1;
        for (S32 i = 0; i < count; i++)
        {
            levels[i].value = iDrawDistName((iDrawDistLevel)i);
            levels[i].label = iDrawDistLabel((iDrawDistLevel)i);
        }
        Row("Draw distance");
        ChoiceCombo("##drawdist", "video.draw_distance", levels, count, "original");
        HelpMarker("How far away things stay in the picture. The game stops drawing scenery and "
                   "objects at a set distance, and that is where they disappear or pop in. 1.5x "
                   "to 4x draw them that much farther; Far draws everything up to where the view "
                   "or the level's fog ends. Fog stays as the level has it. Only the picture "
                   "changes: enemies, characters and the pickups the game acts on keep their own "
                   "distance, and the game works as before. Changes at once.");
        bool ok = true;
        const iDrawDistLevel set =
            iDrawDistParse(iConfigGetString("video.draw_distance", "original"), &ok);
        if (ok && set > iDrawDistMaxLevel())
        {
            Note("%s is used here: the farthest this console draws.",
                 iDrawDistLabel(iDrawDistMaxLevel()));
        }
        if (!ok)
        {
            ImGui::TextColored(ImVec4(0.98f, 0.82f, 0.31f, 1.0f),
                               "config.ini has \"%s\" here, which is not one of these: Original "
                               "is used.",
                               iConfigGetString("video.draw_distance", "original"));
        }
        ImGui::EndTable();
    }
    ImGui::SeparatorText("HUD");
    if (BeginRows("hud"))
    {
        const bool live = !InLauncher();
        const iScreenAspect aspect = iScreenAspectFromName(iConfigGetString("video.aspect", "wide"));
        // Where the HUD goes on a screen wider than 4:3; on a taller one it is at the
        // edges either way (iScreen.h, iHudAnchor.h). Read by every frame's draws, so
        // both switch live.
        static const Choice kUi[] = { { "pillarbox", "4:3 area (original)" },
                                      { "native", "Screen edges" } };
        Row("HUD position");
        if (ChoiceCombo("##ui", "video.ui", kUi, 2, "pillarbox") && live)
        {
            iScreenSetUIMode(iScreenUIModeFromName(iConfigGetString("video.ui", "pillarbox")));
        }
#ifdef __3DS__
        HelpMarker("Screen edges: the health goes to the top left corner of the top screen, the "
                   "manliness meter to the top right, the treasure chests to the bottom left, the "
                   "tokens, the nitro and the guitar's countdown to the bottom right, each as far "
                   "from its corner as on a 4:3 screen. Menus, talk boxes and the pause screen "
                   "stay in the 4:3 area.");
#else
        HelpMarker("On a screen wider than 4:3. Screen edges: the health goes to the top "
                   "left corner of the screen, the manliness meter to the top right, the treasure "
                   "chests to the bottom left, the tokens, the nitro and the guitar's countdown to "
                   "the bottom right, each as far from its corner as on a 4:3 screen. On a screen "
                   "taller than 4:3 (a phone held upright, a tall window) the HUD is always at the "
                   "top and bottom edges, whichever is chosen here, and the bosses' health bar "
                   "goes down with it. Menus, talk boxes and the pause screen stay in the 4:3 "
                   "area; on a tall screen, what slides out of that area is not seen, as on a 4:3 "
                   "TV.");
#endif

        // The HUD is at the edges of a screen taller than 4:3 whatever is chosen
        // above: the one drawn now, or in the launcher the size the game will
        // start at (iSystem.cpp's ApplyConfig: wide takes the display's shape, so
        // an upright display starts tall).
        bool tall = live && iScreenUITall();
        if (!live && aspect != iSCREENASPECT_4_3)
        {
            S32 shapeW = 0;
            S32 shapeH = 0;
            if (aspect == iSCREENASPECT_WIDE && !iWindowGetDisplaySize(&shapeW, &shapeH))
            {
                shapeW = 0;
                shapeH = 0;
            }
            S32 startW = 0;
            S32 startH = 0;
            iScreenSizeForAspect(aspect, iConfigGetInt("video.width", 640),
                                 iConfigGetInt("video.height", 480), shapeW, shapeH, &startW,
                                 &startH);
            tall = 4 * startH > 3 * startW;
        }
        if (tall)
        {
            Note("This screen is taller than 4:3: the HUD is at its top and bottom edges "
                 "whichever is chosen.");
        }

        if (tall ||
            iScreenUIModeFromName(iConfigGetString("video.ui", "pillarbox")) == iSCREENUI_NATIVE)
        {
            float margin = 0.0f;
            Row("HUD edge margin");
            const bool moved =
                FloatSlider("##uimargin", "video.ui_margin", 0.0f, 0.0f, 25.0f, "%.0f%%", &margin);
            if (moved && live)
            {
                iScreenSetUISafeMargin(0.01f * margin);
            }
            HelpMarker("How far short of the screen's edges the HUD stops, in percent of the "
                       "screen's width (of its height, on a screen taller than 4:3), for a TV "
                       "that cuts the edges of the picture off.");
            Row("HUD when paused");
            bool keep = iConfigGetBool("video.ui_edges_paused", FALSE) != 0;
#ifdef __3DS__
            if (ImGui::Checkbox("Stay at edges##uipause", &keep))
#else
            if (ImGui::Checkbox("Stay at the screen's edges##uipause", &keep))
#endif
            {
                iGui::Commit("video.ui_edges_paused", keep ? "on" : "off");
                if (live)
                {
                    iScreenSetUIPauseEdges(keep);
                }
            }
            HelpMarker("Off: while the game is paused the HUD moves in around the pause "
                       "screen, as the original draws it. On: it stays at the screen's edges.");
            if (live && !iScreenUIBoxed())
            {
                Note("This picture is 4:3: the HUD is already at its edges.");
            }
        }

        // Read each time the timer is drawn (iTweaks.h), so it changes at once.
        Row("Race timer");
#ifdef __3DS__
        BoolSetting("In 60ths##racetimer", "video.race_timer_60ths", false);
#else
        BoolSetting("In 60ths of a second##racetimer", "video.race_timer_60ths", false);
#endif
        HelpMarker("The timer of the races and timed challenges shows minutes, seconds and "
                   "60ths of a second, such as 1:05:30, instead of the original minutes and "
                   "seconds. Only the text changes: the times are the same.");
        ImGui::EndTable();
    }

    // The time trial ghost (iGhost.h). Read as a challenge starts, so a change counts from
    // the next start (turning it off hides a ghost at once).
    ImGui::SeparatorText("Time trials");
    if (BeginRows("timetrials"))
    {
#if defined(__3DS__) || defined(__SWITCH__) || defined(__ANDROID__)
        Row("Ghost");
        BoolSetting("Race my best##ghost", "ghost.time_trial", false);
#else
        Row("Time trial ghost");
        BoolSetting("Race against my best run##ghost", "ghost.time_trial", false);
#endif
        HelpMarker("In Mindy's races, a see-through copy of your best run to race against.");

#ifdef IGHOST_COOP
        // Only a build with co-op (iGhost.h): not the 3DS, not TSSM_COOP=OFF.
        static const Choice kCoopGhost[] = { { "fastest", "Fastest player" },
                                             { "mine", "My own" } };
        Row("Co-op ghost");
        bool hostMine = false;
        bool hostKnown = false;
        if (iGhostCoopHostChoice(&hostMine, &hostKnown))
        {
            // A guest: the host's choice is the session's from the moment it
            // joins (until the host's has come, "The host's"); this game's own
            // waits, and is editable again once it leaves.
            ImGui::BeginDisabled();
            ControlWidth();
            if (ImGui::BeginCombo("##ghostcoophost",
                                  hostKnown ? kCoopGhost[hostMine ? 1 : 0].label : "The host's"))
            {
                ImGui::EndCombo();
            }
            ImGui::EndDisabled();
        }
        else
        {
            ChoiceCombo("##ghostcoop", "ghost.coop", kCoopGhost, 2, "fastest");
        }
        HelpMarker("Whose ghost both players race in co-op. The host decides.");
#endif

        // How many the save in use has, looked up once a second; deleting asks twice.
        static double sCountAt = -10.0;
        static S32 sCount = -1;
        static double sConfirmUntil = 0.0;
        const double now = ImGui::GetTime();
        if (InLauncher())
        {
            sCount = -1;
        }
        else if (now - sCountAt > 1.0)
        {
            sCountAt = now;
            sCount = iGhostSavedCount();
        }
#if defined(__3DS__) || defined(__SWITCH__) || defined(__ANDROID__)
        Row("Saved");
#else
        Row("Saved ghosts");
#endif
        if (sCount < 0)
        {
            ImGui::TextDisabled(InLauncher() ? "Shown in the game" : "No save in use yet");
        }
        else if (now < sConfirmUntil)
        {
            if (ImGui::Button("Yes, delete##ghostclearyes"))
            {
                iGhostClearSaved();
                sConfirmUntil = 0.0;
                sCountAt = -10.0;
            }
            ImGui::SameLine();
            if (ImGui::Button("Keep##ghostclearno"))
            {
                sConfirmUntil = 0.0;
            }
        }
        else
        {
            ImGui::BeginDisabled(sCount == 0);
            char label[64];
            snprintf(label, sizeof(label), "Delete %d##ghostclear", (int)sCount);
            if (ImGui::Button(label))
            {
                sConfirmUntil = now + 5.0;
            }
            ImGui::EndDisabled();
        }
        HelpMarker("Deletes the ghosts saved beside the save you are playing.");
        ImGui::EndTable();
    }

    // The bosses' own cameras (iTweaks.h): a box ticked keeps the player's
    // camera in that fight.
    ImGui::SeparatorText("Camera");
    if (BeginRows("camera"))
    {
        struct BossRow
        {
            const char* label;
            const char* id;
            const char* key;
            const char* help;
        };
        static const BossRow kBosses[] = {
            { "Frogfish", "##ffcam", "camera.frogfish_cam_off",
              "Keeps your own camera in the Frogfish fight, instead of the boss camera that "
              "holds the Frogfish in view, and skips the camera's swing to the tongue." },
            { "Dennis (first)", "##den1cam", "camera.dennis1_cam_off",
              "Keeps your own camera in the first Dennis fight, instead of the boss camera "
              "that holds Dennis in view." },
            { "Dennis (second)", "##den2cam", "camera.dennis2_cam_off",
              "Keeps your own camera in the second Dennis fight, instead of the boss camera "
              "that holds Dennis in view." },
            { "King Neptune", "##neptcam", "camera.neptune_cam_off",
              "Keeps your own camera in the King Neptune fight, instead of the boss camera "
              "that holds Neptune in view. The view through his trident's scope, when he "
              "aims, stays as it is." },
        };
        for (size_t i = 0; i < sizeof(kBosses) / sizeof(kBosses[0]); i++)
        {
            Row(kBosses[i].label);
            char id[64];
#ifdef __3DS__
            snprintf(id, sizeof(id), "Own camera%s", kBosses[i].id);
#else
            snprintf(id, sizeof(id), "Keep my camera (no boss camera)%s", kBosses[i].id);
#endif
            BoolSetting(id, kBosses[i].key, false);
            HelpMarker(kBosses[i].help);
        }
        ImGui::EndTable();
        Note("Changed during a fight, it is in force by the time you retry the fight.");
    }
#ifdef __3DS__
    // The 3D mode and depth sit with the other things the console adds.
    ImGui::Spacing();
    Settings3D();
    ImGui::Spacing();
    ImGui::SeparatorText(k3DSScreensName);
    BoolSetting(k3DSBigHUDName, k3DSBigHUDKey, false);
    HelpMarker(k3DSBigHUDDescription);
    BoolSetting(k3DSTwoScreenMenusName, k3DSTwoScreenMenusKey, false);
    HelpMarker(k3DSTwoScreenMenusDescription);
#endif
    ImGui::Spacing();
    SettingsExtras();
    ImGui::Spacing();
    SettingsGameplayChanges();
    ImGui::Spacing();
    SettingsPlayerOptions();
    ImGui::Spacing();
    SettingsChallenges();
    ImGui::Spacing();
    SettingsReplay();

    // TSSM_GUI_ENHANCEMENTS_SCROLL=<0..1>: as TSSM_GUI_SAVES_SCROLL, for a capture of the
    // rows below the first screenful (docs/GUI.md, debug switches).
    static float sDebugScroll = -1.0f;
    if (sDebugScroll < 0.0f)
    {
        const char* scroll = getenv("TSSM_GUI_ENHANCEMENTS_SCROLL");
        sDebugScroll = (scroll != NULL && scroll[0] != '\0') ? (float)atof(scroll) : 0.0f;
    }
    if (sDebugScroll > 0.0f)
    {
        ImGui::SetScrollY(ImGui::GetScrollMaxY() * (sDebugScroll > 1.0f ? 1.0f : sDebugScroll));
    }
}

void iGui::DrawSettings()
{
    // In the launcher the game's files come first: without them there is no
    // Play, and on a first run they are the one thing to do.
    if (InLauncher())
    {
        SettingsGameFiles();
        ImGui::Spacing();
    }
    SettingsDisplay();
    ImGui::Spacing();
    SettingsAudio();
    ImGui::Spacing();
    SettingsGame();
    if (!InLauncher())
    {
        ImGui::Spacing();
        SettingsGameFiles();
    }
    ImGui::Spacing();
    SettingsInterface();
#ifdef TSSM_UPDATE
    ImGui::Spacing();
    SettingsUpdates();
#ifdef __3DS__
    ImGui::Spacing();
    SettingsBanner();
#endif
#endif
}
