#ifndef IGUIINTERNAL_H
#define IGUIINTERNAL_H

// Shared between the GUI's own files, and nothing else. ImGui before types.h:
// types.h defines NULL, TRUE and `null` as macros, which no ImGui header
// expects to meet.
#include "imgui.h"

#include <types.h>

#include <stddef.h>

#include <vector>

#include "gui/iGui.h"

struct SDL_Window;

// A console with no desktop (the Switch, the 3DS): the overlay is made for a
// controller and a touch screen, shows nothing that would open a folder, a
// link or the system keyboard, and its Quit returns to the menu
// TSSM_GUI_HOMEBREW names (on the 3DS, i3DSMenuName: the .cia's HOME Menu or
// the .3dsx's Homebrew Launcher).
#if defined(__SWITCH__) || defined(__3DS__)
#define TSSM_GUI_CONSOLE 1
#else
#define TSSM_GUI_CONSOLE 0
#endif
#ifdef __3DS__
#include "3ds/i3DS.h"
#else
#define TSSM_GUI_HOMEBREW "Homebrew Menu"
#endif

namespace iGui
{
    // --- where the GUI is drawing ----------------------------------------------

    // The window the current ImGui context belongs to: the launcher's, or the
    // game's once the overlay is up. Dialogs are parented to it.
    SDL_Window* Window();
    void SetWindow(SDL_Window* window);

    // TRUE in the launcher: nothing may be applied live, because there is no
    // game window or device yet, and nothing needs a restart to apply.
    bool InLauncher();
    void SetInLauncher(bool on);

    // --- look ---------------------------------------------------------------------

    // The overlay's scale: [gui] scale, or for "auto" the display's content
    // scale, raised for a large window so the text is readable from a sofa.
    float AutoScale(SDL_Window* window);

    // Fonts and colours, once per context; then the size, whenever it changes.
    void SetupContext();
    void ApplyScale(float scale);

    // --- settings -------------------------------------------------------------------

    // iConfigSet, and iConfigSave unless `save` is false -- a slider being
    // dragged sets on every frame and saves once, when it is let go. A save
    // that fails is remembered and shown at the top of the window.
    void Commit(const char* key, const char* value, bool save = true);
    void CommitInt(const char* key, int value, bool save = true);
    void CommitFloat(const char* key, float value, bool save = true);
    void Unset(const char* key);
    void SaveNow();
    const char* SaveError();

    // The values the startup-only settings had when the overlay came up, so
    // the Settings tab can say which changes wait for a restart.
    void SnapshotStartup();
    bool ChangedSinceStartup(const char* key);
    bool AnyRestartPending();

    // The Settings tab, and its sections on their own for the launcher.
    void DrawSettings();
    void DrawEnhancements();
    void SettingsGameFiles();
    void SettingsDisplay();
#ifdef __3DS__
    void Settings3D(); // the 3D mode and depth
#endif
    void SettingsExtras();
    void SettingsGameplayChanges();
    void SettingsPlayerOptions();
    void SettingsChallenges();
    void SettingsReplay();
    void SettingsAudio();
    void SettingsGame();
    void SettingsInterface();

    // The Updates section, the line at the top of the window when an update
    // waits, and the start-up check (gui/iGuiUpdates.cpp; TSSM_UPDATE only).
    void SettingsUpdates();
    void UpdatesNotice();
    void UpdatesStartup();
#if defined(__3DS__) && defined(TSSM_UPDATE)
    // The HOME Menu banner section (gui/iGuiBanner.cpp), and each frame's call that opens the
    // name keyboard outside the drawing.
    void SettingsBanner();
    void BannerFrame();
#endif
#ifdef __3DS__
    // Each of the game's frames: starts the check at start-up once the
    // start-up loads are done.
    void UpdatesFrame();
    // TRUE while a newer version waits to be taken (the bottom screen says so).
    bool UpdateWaiting();
#endif

    // The other tabs.
    void DrawControls();
    void DrawSaves();
    void DrawMods();
    void DrawCoop();
    // Every frame, overlay open or not: ends the list's search once the Co-op
    // tab is no longer drawn.
    void CoopFrame();

    // The co-op HUD layer (name tag, notices): drawn on every frame while co-op
    // is on, overlay open or not, into the foreground draw list. No input.
    void DrawCoopHud();
    void DrawCheats();
    void DrawCodes();
    void DrawDeveloper();
    void DrawAbout();

    // --- the tabs -------------------------------------------------------------------

    // Every tab, in order, for the overlay and the launcher alike
    // (gui/iGuiTabs.cpp): a tab added to the list -- the co-op builds' Co-op,
    // Cheats -- is in both, with every setting it has.
    struct Tab
    {
        const char* name;  // TSSM_GUI_TAB's word for it, and capture names
        const char* label; // on the tab
        // Draws the tab: the module's own panel when one was set
        // (iGuiSetPanel), the built-in one otherwise.
        void (*draw)();
        // In the launcher, before the game runs: NULL when the tab works there,
        // else the one line that says why it is greyed. NULL for no check.
        const char* (*notBeforeGame)();
    };
    S32 TabCount();
    const Tab& TabAt(S32 index);
    // The index of the tab TSSM_GUI_TAB names this way, or -1.
    S32 TabFind(const char* name, size_t length);

    // The controllers the input backend has open, handed to ImGui's SDL3
    // backend in its manual mode, so it navigates with them without opening
    // or closing anything itself. Once a frame, to see one plugged in.
    void UseOpenGamepads();

    // The launcher, before the game: the save folder as config.ini has it now
    // (the game sets it at startup), and whether another copy of the game is
    // running on it (*holder its process id, 0 when unknown).
    bool SaveFolderInUse(U32* holder);

    // The running renderer as a player would name it: "Direct3D 11".
    const char* RendererName();

    // Another module's panel, or NULL.
    iGuiPanelFn Panel(iGuiPanel panel, void** user);

    // Pushes the audio settings to the listener, if one is registered.
    void ApplyAudio();

    // --- tests ---------------------------------------------------------------------

    // TSSM_GUI_CLICK=<present>:<label>[,...] (docs/GUI.md): from that present on, a
    // real left click -- SDL's mouse events, pushed into the queue as a mouse's are -- on
    // the overlay button with that label, once it is drawn (scrolled to first). Called
    // right after each button a test may click; nothing happens without the variable.
    void TestClickTarget(const char* label);

    // --- small widgets ----------------------------------------------------------

    // "(?)" with `text` as its tooltip.
    void HelpMarker(const char* text);

    // A modal's Cancel: Esc, and on a console the controller's back button.
    bool BackPressed();

    // Every slider's flags. On a console a held button must not turn a
    // slider into a text field: that opens the system keyboard.
#if TSSM_GUI_CONSOLE
    const ImGuiSliderFlags kSliderFlags = ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoInput;
#else
    const ImGuiSliderFlags kSliderFlags = ImGuiSliderFlags_AlwaysClamp;
#endif

    // The controller's open-the-overlay combo by its buttons' names: "Back+Start",
    // on the Switch (iPadSwitchLabels) "- and +", on the 3DS "START + SELECT".
    const char* PadComboName();

    // A dimmed line of explanation under a control.
    void Note(const char* fmt, ...);

    // A path as the player sees it: on the 3DS without the "sdmc:" device
    // prefix (the SD card in a card reader); as it is elsewhere.
    const char* ShownPath(const char* path);

    // A highlighted "applies after a restart" tag after the last item, when
    // `key` differs from the value the session started with.
    void RestartTag(const char* key);

    // --- the game's files -------------------------------------------------------

    // Whether `dir` holds the game's files: boot.HIP and FONT.HIP, in any case,
    // from the Xbox, GameCube or PlayStation 2 release, directly or (a GameCube disc extracted
    // with Dolphin) in its files folder. `why` gets a sentence either way.
    bool CheckAssetFolder(const char* dir, char* why, size_t whySize);

    // --- folders and files --------------------------------------------------------

    // The system's folder picker, through SDL. Asynchronous: the answer
    // arrives on a later frame, and PollFolder hands it over once, tagged with
    // the `tag` it was asked with so the caller knows which field it was for.
    // Where the system has no dialogs (the Switch), or with
    // TSSM_FILE_PICKER=builtin, the GUI's own browser answers instead
    // (iGuiFilePicker.h), through the same PollFolder.
    void PickFolder(const char* tag, const char* start);
    bool PickingFolder();
    bool PollFolder(const char* tag, char* out, size_t outSize);

    // The same for a file to open or a file to save to; the answer comes
    // through PollFolder too, and PickingFolder is true while any of the three
    // dialogs is open (there is one at a time). `pattern` is SDL's:
    // extensions without the dot, ';'-separated ("gci;gcs"), or "*".
    struct FileFilter
    {
        const char* name;
        const char* pattern;
    };
    void PickOpenFile(const char* tag, const char* start, const FileFilter* filters, int count);
    void PickSaveFile(const char* tag, const char* start, const FileFilter* filters, int count);

    // The answer to the request open now: a path, or NULL for Cancel. For the
    // GUI's own browser (iGuiFilePicker.cpp).
    void AnswerPick(const char* path);

    // A whole file in or out, through SDL's file streams, so a path the
    // system's dialog answered with works whatever it is (an Android
    // content:// URI included). `why` gets a sentence on failure.
    bool ReadWholeFile(const char* path, std::vector<unsigned char>& out, char* why,
                       size_t whySize);
    bool WriteWholeFile(const char* path, const unsigned char* data, size_t n, char* why,
                        size_t whySize);

    // Opens `path` in the system's file browser.
    void OpenFolder(const char* path);

    // --- typing: the on-screen keyboard (gui/iGuiPad.cpp, docs/GUI.md "Typing") ---

    // TRUE on Android and the Switch, and on a computer started with
    // TSSM_GUI_TOUCH=1 (the phone's layout, for tests): every text field
    // types with the port's own on-screen keyboard (the pad), and a small
    // Keyboard button beside each field opens the system's keyboard instead.
    // FALSE elsewhere: the fields take the real keyboard, as they always have.
    bool PadFirst();

    // How a field's pad behaves (PadSpec::flags).
    enum
    {
        PAD_CAPITALS = 1u << 0,       // letters are capitals; no Shift (a join code)
        PAD_SHIFT_FIRST = 1u << 1,    // Shift is on by itself while the field is empty (a name)
        PAD_MULTILINE = 1u << 2,      // drawn with InputTextMultiline; the pad has Enter
        PAD_CLEAR = 1u << 3,          // the pad has Clear
        PAD_KEYBOARD_KEY = 1u << 4,   // the pad has Keyboard (the system keyboard), Y on a controller
        PAD_KEEP_OPEN = 1u << 5,      // Done does not close the pad (the code pad's Join)
        PAD_SKIP_DASHES = 1u << 6,    // Delete also takes the dashes and spaces before the last character
        PAD_APPLY_ON_LEAVE = 1u << 7, // with the system keyboard, leaving the field after an edit is Done too
        PAD_SECRET = 1u << 8,         // the text never reaches a test's log (a join code)
    };
    struct PadSpec
    {
        ImGuiInputTextCallback keys; // which keys are lit; NULL: the field's own filter
        size_t max;                  // the most characters the pad types; 0: what the field holds
        U32 flags;
        const char* done;            // the Done key's word; NULL: "Done"
        void (*keyboardOn)();        // the field took the system keyboard (its type, ...)
        void (*keyboardOff)();       // and let go of it
    };

    // A text field. On a computer this is ImGui::InputText (WithHint, or
    // Multiline with `multiline` as its size when spec has PAD_MULTILINE),
    // unchanged. With PadFirst() it is shown read-only: a tap or a
    // controller's A on it opens the pad for it (drawn by PadHere), and the
    // small Keyboard button after it opens the system keyboard in it. TRUE as
    // ImGui's would be, and when the pad's Done is pressed for it (an edit
    // from the pad counts as a change for a field without EnterReturnsTrue).
    bool TextField(const char* label, const char* hint, char* buf, size_t size,
                   ImGuiInputTextFlags flags = 0, ImGuiInputTextCallback filter = NULL,
                   const PadSpec* spec = NULL, const ImVec2& multiline = ImVec2(0.0f, 0.0f));

    // Number fields: ImGui::InputInt and InputFloat on a computer. With
    // PadFirst(), a read-only field whose pad has the digits (and - and .),
    // with + and - buttons of their own when `step` is not 0; TRUE when the
    // pad's Done, a typed value or a button changed the number.
    bool IntField(const char* label, int* v, int step = 1, int stepFast = 100,
                  ImGuiInputTextFlags flags = 0);
    bool FloatField(const char* label, float* v, float step, float stepFast, const char* format);

    // A slider's flags: with PadFirst(), no typing into it (a held A or a
    // double tap would open the system keyboard over it).
    ImGuiSliderFlags SliderFlags(ImGuiSliderFlags flags);

    // The pad, for the field whose label this is, once that field is drawn
    // (`cursor`: the controller's cursor starts on its first key; `how` for
    // the log). One pad at a time: opening it for one field closes it for
    // another.
    void PadOpen(const char* label, bool cursor, const char* how);
    void PadClose(const char* why);
    // Whether the pad is open (or asked to open) for the field with this label.
    bool PadOpenFor(const char* label);
    // How the pad last opened, in words ("a tap", "a controller's A", ...), for logs.
    const char* PadHow();
    // Whether the pad is open (or asked to open) for any field.
    bool PadAnyOpen();
    // Draws the open pad here, if its field was drawn in this window in this
    // frame: right under the row with its field, so the pad never covers it.
    void PadHere();
    // Once a present, before the overlay is drawn: TSSM_GUI_PAD_TEST.
    void PadFrame(S32 present);
    // Tests: the keys the pad typed since the reset; the pad as last drawn
    // (screen lines of the pad, of its field and of the part of the window
    // shown). FALSE when no pad was drawn in the last frame.
    void PadTypedReset();
    const char* PadTyped();
    bool PadShown(float* top, float* bottom, float* fieldTop, float* fieldBottom, float* viewTop,
                  float* viewBottom);

    // --- debug captures -----------------------------------------------------------

    // RGBA rows in, an RGB PNG out (alpha is the frame's, and means nothing
    // on screen). Uncompressed, so it needs no zlib.
    bool WritePNG(const char* path, const unsigned char* rgba, int width, int height,
                  int stride);
} // namespace iGui

#endif
