// The overlay: its ImGui context, how it opens and closes, what it does to the
// game's input, and the window it draws. See iGui.h.
//
// **Where it runs.** The game's loop is retail's, and the port's per-frame
// obligations hang off the present for that reason (rw/camera.cpp says so at
// length). The overlay does the same: iGuiRender.cpp hooks librw's present, and
// Frame() below builds one ImGui frame there, after the game has finished
// drawing its own. Nothing runs per frame while the overlay is closed except
// that hook asking whether it is open.
//
// **How events reach it.** SDL has one event queue per process and two readers
// already -- iWindowPump takes the window's range, iPadHostPoll the
// controllers' -- each taking only its own (iWindowSDL.cpp explains why). A
// third reader would have to steal from one of them. So the overlay does not
// read the queue: it WATCHES it (SDL_AddEventWatch), seeing every event as it
// is queued, on the main thread, during whichever SDL_PumpEvents queued it, and
// leaves the queue exactly as it was for the readers that own it. An event
// queued on another thread -- on Android every touch, key and mouse event,
// which SDL's Java half pushes from the UI thread -- is copied and handled at
// the next Frame instead.

#include "imgui.h"
#include "imgui_impl_sdl3.h"

#include <SDL3/SDL.h>

#include "gui/iGuiInternal.h"
#include "gui/iGuiRender.h"

#include "iConfig.h"
#include "iCoop.h"
#include "iHost.h"
#include "iPadControls.h"
#include "iPadHost.h"
#include "iPlayerOpts.h"
#include "iScreen.h"
#ifdef TSSM_UPDATE
#include "iUpdate.h"
#endif
#include "iWindow.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// gui/iGuiSelfTest.cpp: presents frames of a test picture with the overlay
// open, for TSSM_GUI_SELFTEST. Separate because it speaks RenderWare.
void iGuiSelfTestRun(S32 frames);

namespace
{
    // The tabs are iGui::TabAt's (gui/iGuiTabs.cpp), shared with the launcher;
    // TSSM_GUI_TAB's list holds at most this many.
    const S32 kMaxTabList = 16;

    ImGuiContext* sContext;
    SDL_Window* sWindow;
    SDL_ThreadID sMainThread;

    bool sReady;
    bool sOpen;
    bool sJustOpened;

    // Asked for by a key or a tap inside the event watch, and applied at the
    // next frame, where the ImGui frame is not half built.
    bool sToggle;

    SDL_Scancode sKey = SDL_SCANCODE_F1;
    bool sPadCombo = true;
    bool sComboHeld;

    // Three fingers down within a moment of each other toggle the overlay on a
    // touch screen. "Within a moment" so that a thumb resting on the on-screen
    // stick and two buttons pressed beside it -- three fingers, held -- does
    // not.
    S32 sFingers;
    U64 sFirstFingerAt;
    const U64 kFingerWindowNs = 250000000ull;

    float sScale;

    // The co-op HUD layer's own clock, for the frames it draws alone.
    U64 sHudLastNs;

    // Buttons held when the overlay closed, hidden from the game until let go.
    U32 sLatch[IPAD_MAX_CONTROLLERS];
    bool sLatchArm[IPAD_MAX_CONTROLLERS];
    iPadHostState sQuiet[IPAD_MAX_CONTROLLERS];

    S32 sSelectTab = -1;

    iGuiPanelFn sPanelFn[IGUI_PANEL_COUNT];
    void* sPanelUser[IGUI_PANEL_COUNT];
    iGuiAudioFn sAudio;

    // --- TSSM_GUI_* debug switches; docs/GUI.md lists them -------------------
    bool sCycleTabs;
    S32 sCaptureTab = -1;
    // TSSM_GUI_TAB as a list ("saves,mods"), captured in that order.
    S32 sTabList[kMaxTabList];
    S32 sTabListCount;
    S32 sTabListPos;
    // TSSM_GUI_OPEN_AT: open at this present instead of at startup, so a
    // capture can show the overlay over the game rather than the boot.
    S32 sOpenAt;
    S32 sPresents;
    S32 sOpenFrames;
    S32 sCaptureAfter = 30;
    char sCapturePattern[480];
    bool sCapturing;
    bool sCapturesFinished;
    bool sExitWhenCaptured;
    // TSSM_GUI_CLOSE=1: close the overlay once its captures are written, so
    // the game goes on in view (tools/coop_test.py).
    bool sCloseWhenCaptured;
    // TSSM_GUI_HUD_CAPTURE=<n>:<file.png>: the window with the co-op HUD layer
    // (overlay closed) at present n.
    S32 sHudCaptureAt;
    char sHudCapturePath[480];
    // iGuiTestShot: one picture at a time, a few frames after it is asked
    // for, so what the test just did is on screen.
    char sShotPath[480];
    bool sShotHud;
    bool sShotArmed;
    S32 sShotWait;
    // TSSM_GUI_CLICK (iGui::TestClickTarget): the clicks asked for, and the one under way.
    struct TestClick
    {
        S32 at;
        char label[48];
        bool done;
    };
    const S32 kMaxTestClicks = 8;
    TestClick sTestClicks[kMaxTestClicks];
    S32 sTestClickCount;
    S32 sTestClickStep;
    ImVec2 sTestClickAt;

    // Events queued on a thread other than the main one, kept for the next
    // Frame. On Android that is every touch, key and mouse event: SDL's Java
    // half pushes them from the UI thread (onNativeTouch and the rest in
    // SDL_android.c), so the watch sees them there, where neither the finger
    // count nor ImGui may be touched. On the desktop SDL_PumpEvents queues
    // everything on the main thread and this stays empty.
    //
    // The array is only emptied by Frame, so it must not fill between two of
    // them. A finger held on the stick sends a motion event every few
    // milliseconds, and a level load is seconds without a Frame: that used to
    // fill it, the FINGER_UP that came after was dropped, and the finger count
    // stayed above zero for the rest of the run, so three fingers never
    // toggled the overlay again. So (Defer): while the overlay is closed only
    // the events HandleEvent acts on are kept, motion while it is open is
    // merged into the motion before it, and a full array gives up a motion
    // event to keep anything else. Frame also corrects the count from SDL's
    // own (FingersDown).
    struct Deferred
    {
        SDL_Event event;
        // The text of a text event, whose own pointer SDL frees after the
        // watch returns.
        char text[64];
    };

    const S32 kDeferredMax = 256;
    SDL_Mutex* sDeferredLock;
    Deferred sDeferred[kDeferredMax];
    S32 sDeferredCount;
    // Events the array had no room for since the last Frame, which reports
    // them.
    S32 sDeferredDropped;

    // sOpen as the event watch reads it, from the thread the event came on.
    SDL_AtomicInt sOpenForWatch;

    // ---------------------------------------------------------------------------

    void SetOpen(bool open);
    void ReadConfig();
    void HandleEvent(SDL_Event* e);
    void HandleDeferred();

    // Back and Start held together on any open controller. The physical
    // buttons, not the game's bindings: rebinding Start to something else must
    // not leave the overlay unreachable.
    bool PadComboHeld()
    {
        bool held = false;

        int n = 0;
        SDL_JoystickID* ids = SDL_GetGamepads(&n);
        if (ids != NULL)
        {
            for (int i = 0; i < n && !held; i++)
            {
                SDL_Gamepad* pad = SDL_GetGamepadFromID(ids[i]);
                if (pad != NULL && SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_BACK) &&
                    SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_START))
                {
                    held = true;
                }
            }
            SDL_free(ids);
        }

        return held;
    }

    void UpdateScale()
    {
        const float scale = iGui::AutoScale(sWindow);
        if (scale != sScale)
        {
            sScale = scale;
            iGui::ApplyScale(scale);
        }
    }

    // --- the debug switches -------------------------------------------------

    void CapturePathFor(S32 tab, char* out, size_t size)
    {
        const char* name = iGui::TabAt(tab).name;
        if (strstr(sCapturePattern, "%s") != NULL)
        {
            snprintf(out, size, sCapturePattern, name);
            return;
        }

        if (!sCycleTabs)
        {
            snprintf(out, size, "%s", sCapturePattern);
            return;
        }

        // One file per tab: "name.png" becomes "name_settings.png".
        const char* dot = strrchr(sCapturePattern, '.');
        if (dot == NULL)
        {
            snprintf(out, size, "%s_%s.png", sCapturePattern, name);
        }
        else
        {
            snprintf(out, size, "%.*s_%s%s", (int)(dot - sCapturePattern), sCapturePattern, name,
                     dot);
        }
    }

    void ReadDebugSwitches()
    {
        // One tab, "all", or a list: "saves,mods".
        const char* tab = getenv("TSSM_GUI_TAB");
        if (tab != NULL && tab[0] != '\0')
        {
            if (SDL_strcasecmp(tab, "all") == 0)
            {
                for (S32 i = 0; i < iGui::TabCount() && sTabListCount < kMaxTabList; i++)
                {
                    sTabList[sTabListCount++] = i;
                }
            }
            else
            {
                const char* c = tab;
                while (*c != '\0' && sTabListCount < kMaxTabList)
                {
                    const char* comma = strchr(c, ',');
                    const size_t len = comma != NULL ? (size_t)(comma - c) : strlen(c);
                    const S32 i = iGui::TabFind(c, len);
                    if (i >= 0)
                    {
                        sTabList[sTabListCount++] = i;
                    }
                    c = comma != NULL ? comma + 1 : c + len;
                }
            }
            if (sTabListCount > 0)
            {
                sTabListPos = 0;
                sCaptureTab = sTabList[0];
                sCycleTabs = sTabListCount > 1;
            }
        }

        const char* openAt = getenv("TSSM_GUI_OPEN_AT");
        if (openAt != NULL && atoi(openAt) > 0)
        {
            sOpenAt = atoi(openAt);
        }

        const char* capture = getenv("TSSM_GUI_CAPTURE");
        if (capture != NULL && capture[0] != '\0')
        {
            snprintf(sCapturePattern, sizeof(sCapturePattern), "%s", capture);
            sCapturing = true;
        }

        const char* after = getenv("TSSM_GUI_CAPTURE_FRAMES");
        if (after != NULL && atoi(after) > 0)
        {
            sCaptureAfter = atoi(after);
        }

        const char* exitWhen = getenv("TSSM_GUI_EXIT");
        sExitWhenCaptured = exitWhen != NULL && atoi(exitWhen) != 0;
        const char* closeWhen = getenv("TSSM_GUI_CLOSE");
        sCloseWhenCaptured = closeWhen != NULL && atoi(closeWhen) != 0;

        const char* hud = getenv("TSSM_GUI_HUD_CAPTURE");
        const char* colon = hud != NULL ? strchr(hud, ':') : NULL;
        if (colon != NULL && atoi(hud) > 0 && colon[1] != '\0')
        {
            sHudCaptureAt = atoi(hud);
            snprintf(sHudCapturePath, sizeof(sHudCapturePath), "%s", colon + 1);
        }

        if (sCaptureTab >= 0)
        {
            sSelectTab = sCaptureTab;
        }

        const char* clicks = getenv("TSSM_GUI_CLICK");
        while (clicks != NULL && *clicks != '\0' && sTestClickCount < kMaxTestClicks)
        {
            TestClick& c = sTestClicks[sTestClickCount];
            int at = 0;
            if (sscanf(clicks, "%d:%47[^,]", &at, c.label) == 2 && at > 0)
            {
                c.at = at;
                c.done = false;
                sTestClickCount++;
            }
            clicks = strchr(clicks, ',');
            clicks = clicks != NULL ? clicks + 1 : NULL;
        }
    }

    // TSSM_GUI_CLICK: the click under way, through the same events as a real mouse's
    // (the press, then the release three presents later).
    void TestClickStep()
    {
        if (sTestClickStep == 0 || sWindow == NULL)
        {
            sTestClickStep = 0;
            return;
        }
        SDL_Event e;
        if (sTestClickStep == 1)
        {
            SDL_zero(e);
            e.motion.type = SDL_EVENT_MOUSE_MOTION;
            e.motion.timestamp = SDL_GetTicksNS();
            e.motion.windowID = SDL_GetWindowID(sWindow);
            e.motion.x = sTestClickAt.x;
            e.motion.y = sTestClickAt.y;
            SDL_PushEvent(&e);
        }
        if (sTestClickStep == 1 || sTestClickStep == 4)
        {
            SDL_zero(e);
            e.button.type =
                sTestClickStep == 1 ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
            e.button.timestamp = SDL_GetTicksNS();
            e.button.windowID = SDL_GetWindowID(sWindow);
            e.button.button = SDL_BUTTON_LEFT;
            e.button.down = sTestClickStep == 1;
            e.button.clicks = 1;
            e.button.x = sTestClickAt.x;
            e.button.y = sTestClickAt.y;
            SDL_PushEvent(&e);
            printf("tssm: gui: test click: present %d: mouse button %s at %.0f %.0f\n",
                   (int)sPresents, sTestClickStep == 1 ? "down" : "up", (double)sTestClickAt.x,
                   (double)sTestClickAt.y);
            fflush(stdout);
        }
        sTestClickStep = sTestClickStep >= 4 ? 0 : sTestClickStep + 1;
    }

    // TSSM_GUI_CLICK: a click due whose button was not drawn for 120 presents is given up.
    void TestClickExpire()
    {
        for (S32 i = 0; i < sTestClickCount; i++)
        {
            TestClick& c = sTestClicks[i];
            if (!c.done && sPresents == c.at + 120)
            {
                c.done = true;
                printf("tssm: gui: test click: no '%s' button drawn by present %d; no click\n",
                       c.label, (int)sPresents);
                fflush(stdout);
            }
        }
    }

    // Before a frame is drawn (`hud`: with the overlay closed): arms the test
    // shot that is due, and lets it go once written.
    void ShotStep(bool hud)
    {
        if (sShotArmed)
        {
            if (iGuiRenderCaptureDone())
            {
                sShotArmed = false;
                sShotPath[0] = '\0';
                iGuiRenderRequestCapture(NULL);
            }
            return;
        }
        // Not over another capture: the debug one waits for its frame.
        if (sShotPath[0] == '\0' || sShotHud != hud || sHudCaptureAt < 0 ||
            (!hud && sCapturing && !sCapturesFinished))
        {
            return;
        }
        if (sShotWait > 0)
        {
            sShotWait--;
            return;
        }
        iGuiRenderRequestCapture(sShotPath);
        sShotArmed = true;
    }

    // After each frame the overlay drew: take the capture that is due, move to
    // the next tab, and stop when every tab asked for has been written.
    void DebugStep()
    {
        if (!sCapturing || sCapturesFinished)
        {
            return;
        }

        sOpenFrames++;

        if (iGuiRenderCaptureDone())
        {
            iGuiRenderRequestCapture(NULL);
            if (sCycleTabs && sTabListPos + 1 < sTabListCount)
            {
                sCaptureTab = sTabList[++sTabListPos];
                sSelectTab = sCaptureTab;
                sOpenFrames = 0;
            }
            else
            {
                sCapturesFinished = true;
                if (sExitWhenCaptured)
                {
                    printf("tssm: gui: captures written; TSSM_GUI_EXIT set, exiting\n");
                    fflush(stdout);
                    exit(0);
                }
                if (sCloseWhenCaptured)
                {
                    printf("tssm: gui: captures written; TSSM_GUI_CLOSE set, closing the overlay\n");
                    fflush(stdout);
                    sToggle = sOpen;
                }
            }
            return;
        }

        // The frame after this one is the one written: requested now, drawn and
        // read back at the next present.
        if (sOpenFrames == sCaptureAfter)
        {
            char path[512];
            CapturePathFor(sCaptureTab >= 0 ? sCaptureTab : 0, path, sizeof(path));
            iGuiRenderRequestCapture(path);
        }
    }

    // --- the window ---------------------------------------------------------------

    void DrawQuitPopup()
    {
        if (ImGui::BeginPopupModal("Quit the game?", NULL, ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::TextUnformatted(
                iGui::TouchWords() ? "Quit the game? Progress since the last save is lost." :
                                     "Quit to the desktop? Progress since the last save is lost.");
            ImGui::Spacing();
            if (ImGui::Button("Quit"))
            {
                iWindowRequestClose();
                SetOpen(false);
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
            {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
    }

    void DrawOverlay()
    {
        ImGuiIO& io = ImGui::GetIO();
        ImGuiStyle& style = ImGui::GetStyle();

        // The game, dimmed, so the window reads as in front of it.
        ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0.0f, 0.0f), io.DisplaySize,
                                                      IM_COL32(0, 10, 25, 130));

        const float margin = 12.0f * sScale;
        ImVec2 size(io.DisplaySize.x - 2.0f * margin, io.DisplaySize.y - 2.0f * margin);
        if (size.x > 1040.0f * sScale)
        {
            size.x = 1040.0f * sScale;
        }
        if (size.y > 720.0f * sScale)
        {
            size.y = 720.0f * sScale;
        }

        ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f),
                                ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(size, ImGuiCond_Always);
        if (sJustOpened)
        {
            ImGui::SetNextWindowFocus();
            sJustOpened = false;
        }

        // The tab scrolls, not the window: its height is set to fit.
        const ImGuiWindowFlags flags = ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
                                       ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                       ImGuiWindowFlags_NoScrollbar |
                                       ImGuiWindowFlags_NoScrollWithMouse;

        // A phone's build reads as made for it (and TSSM_GUI_TOUCH=1 shows
        // that on a desktop). The ### id keeps the window the same one
        // whatever the name says.
        const bool touch = iGui::TouchWords();
        char title[192];
#ifdef __ANDROID__
        snprintf(title, sizeof(title), "%s###tssm_overlay", iHostDisplayTitle());
#else
        snprintf(title, sizeof(title),
                 touch ? "%s###tssm_overlay" : "%s  |  PC port###tssm_overlay",
                 iHostDisplayTitle());
#endif
        // For the log, which tools/title_test.py reads: each name it is shown with.
        static const char* sLoggedTitle = "";
        if (strcmp(sLoggedTitle, iHostDisplayTitle()) != 0)
        {
            sLoggedTitle = iHostDisplayTitle();
            printf("tssm: gui: overlay titled %s\n", sLoggedTitle);
            fflush(stdout);
        }
        if (ImGui::Begin(title, NULL, flags))
        {
            if (iGui::SaveError() != NULL)
            {
                ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(255, 120, 110, 255));
                ImGui::TextWrapped("%s", iGui::SaveError());
                ImGui::PopStyleColor();
            }
#ifdef TSSM_UPDATE
            iGui::UpdatesNotice();
#endif
            if (iGui::AnyRestartPending())
            {
                ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(250, 210, 80, 255));
                ImGui::TextWrapped("Changes marked \"restart\" apply the next time the game "
                                   "starts. Everything else has already taken effect.");
                ImGui::PopStyleColor();
            }

            // Below the tab's child: a separator and the row of buttons.
            const float footer = ImGui::GetFrameHeight() + 2.0f * style.ItemSpacing.y + 4.0f;

            if (ImGui::BeginTabBar("tabs"))
            {
                for (S32 t = 0; t < iGui::TabCount(); t++)
                {
                    const iGui::Tab& tab = iGui::TabAt(t);
                    const ImGuiTabItemFlags tabFlags =
                        (sSelectTab == t) ? ImGuiTabItemFlags_SetSelected : 0;
                    if (ImGui::BeginTabItem(tab.label, NULL, tabFlags))
                    {
                        ImGui::BeginChild("tab", ImVec2(0.0f, -footer), ImGuiChildFlags_NavFlattened);
                        tab.draw();
                        ImGui::EndChild();
                        ImGui::EndTabItem();
                    }
                }
                ImGui::EndTabBar();
            }
            sSelectTab = -1;

            ImGui::Separator();

            if (ImGui::Button("Resume"))
            {
                SetOpen(false);
            }
            iGui::TestClickTarget("Resume");
            // Enhancements > Player options' Upgrades button (iPlayerOpts.h): closes this and
            // opens the game's own upgrade window, as Back does in play.
            if (iConfigGetBool("upgrades.menu_button", FALSE) && !iGui::InLauncher())
            {
                ImGui::SameLine();
                ImGui::BeginDisabled(!iPlayerOptsUpgradeWindowReady());
                if (ImGui::Button("Upgrades"))
                {
                    printf("tssm: gui: Upgrades button pressed (%s)\n",
                           iPlayerOptsUpgradeWindowReady() ? "ready" : "not ready");
                    iPlayerOptsQueueUpgradeWindow();
                    SetOpen(false);
                }
                iGui::TestClickTarget("Upgrades");
                ImGui::EndDisabled();
            }
            ImGui::SameLine();
            if (ImGui::Button("Quit game"))
            {
                ImGui::OpenPopup("Quit the game?");
            }
            iGui::TestClickTarget("Quit game");
            DrawQuitPopup();

            const char* keyName = SDL_GetScancodeName(sKey);
            ImGui::SameLine();
            if (touch)
            {
                // Short: a phone's row is narrower than a PC's.
                ImGui::TextDisabled("Close: three fingers at once%s.",
                                    sPadCombo ? ", or Back+Start on a controller" : "");
            }
            else
            {
                ImGui::TextDisabled("%s, Esc%s: close. The game takes no input while this is open.",
                                    (keyName != NULL && keyName[0] != '\0') ? keyName : "F1",
                                    sPadCombo ? ", Back+Start" : "");
            }
        }
        ImGui::End();

        if (sOpen && ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !ImGui::IsAnyItemActive() &&
            !ImGui::IsPopupOpen(NULL, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
        {
            SetOpen(false);
        }
    }

    // How many fingers SDL has down, on every touch device.
    S32 FingersDown()
    {
        S32 total = 0;
        int devices = 0;
        SDL_TouchID* ids = SDL_GetTouchDevices(&devices);
        for (int i = 0; ids != NULL && i < devices; i++)
        {
            int fingers = 0;
            SDL_Finger** list = SDL_GetTouchFingers(ids[i], &fingers);
            SDL_free(list);
            total += fingers;
        }
        SDL_free(ids);
        return total;
    }

    // With the overlay closed: the co-op HUD layer alone, while co-op is on
    // (iCoop.h). Nothing else, and no input: the SDL backend is left alone (it
    // would capture the mouse and change the cursor under the game's mouse
    // camera), so the display size and the time step are set here.
    bool HudFrame()
    {
        if (!iCoopHudActive())
        {
            return false;
        }

        ImGui::SetCurrentContext(sContext);
        UpdateScale();
        ImGuiIO& io = ImGui::GetIO();
        int w = 0, h = 0, pw = 0, ph = 0;
        SDL_GetWindowSize(sWindow, &w, &h);
        SDL_GetWindowSizeInPixels(sWindow, &pw, &ph);
        if (w <= 0 || h <= 0)
        {
            return false;
        }
        io.DisplaySize = ImVec2((float)w, (float)h);
        io.DisplayFramebufferScale = ImVec2((float)pw / (float)w, (float)ph / (float)h);
        const U64 now = SDL_GetTicksNS();
        io.DeltaTime = sHudLastNs != 0 && now > sHudLastNs ? (float)((now - sHudLastNs) / 1e9) : 1.0f / 60.0f;
        if (io.DeltaTime <= 0.0f || io.DeltaTime > 1.0f)
        {
            io.DeltaTime = 1.0f / 60.0f;
        }
        sHudLastNs = now;

        if (sHudCaptureAt > 0 && sPresents >= sHudCaptureAt && !sShotArmed)
        {
            sHudCaptureAt = -1;
            iGuiRenderRequestCapture(sHudCapturePath);
        }
        else if (sHudCaptureAt < 0 && iGuiRenderCaptureDone())
        {
            // Written: cleared, so TSSM_GUI_CAPTURE's own capture later does
            // not take this one for its own.
            sHudCaptureAt = 0;
            iGuiRenderRequestCapture(NULL);
        }
        else
        {
            ShotStep(true);
        }

        iGuiRenderNewFrame();
        ImGui::NewFrame();
        iGuiRenderBackground();
        iGui::DrawCoopHud();
        ImGui::Render();
        return true;
    }

    // One frame, at the present. See iGuiRender.h.
    bool Frame()
    {
        HandleDeferred();

        // The finger count is kept from DOWN and UP events, and one release
        // that never arrived would leave it high for the rest of the run, with
        // the three-finger toggle dead. Lowered to what SDL has down, never
        // raised: a DOWN still in the queue for the next frame is counted
        // when it is handled, and raising the count for it now would count it
        // twice.
        if (sFingers > 0)
        {
            const S32 down = FingersDown();
            if (down < sFingers)
            {
                sFingers = down;
            }
        }

        sPresents++;
        iGui::CoopFrame();
        TestClickStep();
        TestClickExpire();
        if (sOpenAt > 0 && sPresents == sOpenAt)
        {
            printf("tssm: gui: TSSM_GUI_OPEN_AT=%d reached\n", (int)sOpenAt);
            SetOpen(true);
        }

        if (sToggle)
        {
            sToggle = false;
            SetOpen(!sOpen);
        }
        if (!sOpen)
        {
            return HudFrame();
        }

        ImGui::SetCurrentContext(sContext);
        ReadConfig();
        iGui::UseOpenGamepads();
        UpdateScale();
        ShotStep(false);

        iGuiRenderNewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();

        iGuiRenderBackground();
        iGui::PadFrame(sPresents);
        DrawOverlay();
        if (iCoopHudActive())
        {
            iGui::DrawCoopHud();
        }

        ImGui::Render();

        DebugStep();

        // Closed by a button on this frame: the frame is finished, but there
        // is nothing to show.
        return sOpen;
    }

    void SetOpen(bool open)
    {
        if (!sReady || open == sOpen)
        {
            return;
        }

        sOpen = open;
        SDL_SetAtomicInt(&sOpenForWatch, open ? 1 : 0);
        ImGui::SetCurrentContext(sContext);
        ImGuiIO& io = ImGui::GetIO();

        // The mouse camera holds the cursor in relative mode; the overlay
        // needs it back while it is open (iPadControls.h).
        iPadControlsSetMouseCapture(!open);

        if (open)
        {
            // Whatever ImGui last heard is stale: it has been deaf since it
            // closed. Start from nothing held and the mouse where it is.
            io.ClearEventsQueue();
            io.ClearInputKeys();
            io.ClearInputMouse();

            float x = 0.0f;
            float y = 0.0f;
            SDL_GetMouseState(&x, &y);
            io.AddMousePosEvent(x, y);

            sJustOpened = true;
            printf("tssm: gui: overlay open\n");
        }
        else
        {
            for (S32 p = 0; p < IPAD_MAX_CONTROLLERS; p++)
            {
                sLatchArm[p] = true;
            }

            SDL_StopTextInput(sWindow);
            iGui::PadClose("the overlay closed");
            SDL_SetCursor(SDL_GetDefaultCursor());
            iGuiRenderReleaseVolatile();
            printf("tssm: gui: overlay closed\n");
        }
        fflush(stdout);
    }

    // Whether an event can be kept past the watch: its payload is plain values,
    // or a text Deferred copies. Drops, clipboard updates, IME candidate lists
    // and user events point at memory the overlay cannot keep, and it needs
    // none of them.
    bool Deferrable(const SDL_Event* e)
    {
        switch (e->type)
        {
        case SDL_EVENT_TEXT_EDITING_CANDIDATES:
        case SDL_EVENT_CLIPBOARD_UPDATE:
        case SDL_EVENT_DROP_FILE:
        case SDL_EVENT_DROP_TEXT:
        case SDL_EVENT_DROP_BEGIN:
        case SDL_EVENT_DROP_COMPLETE:
        case SDL_EVENT_DROP_POSITION:
            return false;
        default:
            return e->type < SDL_EVENT_USER;
        }
    }

    // The events HandleEvent acts on with the overlay closed. The rest only
    // reach ImGui, which sees nothing while it is closed.
    bool NeededWhileClosed(const SDL_Event* e)
    {
        switch (e->type)
        {
        // Not a repeat, which HandleEvent ignores: a key held through a
        // level load repeats a few dozen times a second and would fill the
        // array as motion did.
        case SDL_EVENT_KEY_DOWN:
            return !e->key.repeat;
        case SDL_EVENT_FINGER_DOWN:
        case SDL_EVENT_FINGER_UP:
        case SDL_EVENT_FINGER_CANCELED:
        case SDL_EVENT_WINDOW_RESIZED:
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
        case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
        case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
        case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
        case SDL_EVENT_WINDOW_MINIMIZED:
        case SDL_EVENT_WINDOW_MAXIMIZED:
        case SDL_EVENT_WINDOW_RESTORED:
            return true;
        default:
            return false;
        }
    }

    // The events that come many to a frame, of which only the latest
    // position matters.
    bool IsMotion(const SDL_Event* e)
    {
        switch (e->type)
        {
        case SDL_EVENT_FINGER_MOTION:
        case SDL_EVENT_MOUSE_MOTION:
        case SDL_EVENT_PEN_MOTION:
        case SDL_EVENT_JOYSTICK_AXIS_MOTION:
        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
            return true;
        default:
            return false;
        }
    }

    // Folds `e` into `into` when both are motion of one finger, mouse, pen or
    // axis, so the later position stands for both.
    bool MergeMotion(SDL_Event* into, const SDL_Event* e)
    {
        if (into->type != e->type)
        {
            return false;
        }

        switch (e->type)
        {
        case SDL_EVENT_FINGER_MOTION:
            if (into->tfinger.touchID != e->tfinger.touchID ||
                into->tfinger.fingerID != e->tfinger.fingerID)
            {
                return false;
            }
            {
                const float dx = into->tfinger.dx + e->tfinger.dx;
                const float dy = into->tfinger.dy + e->tfinger.dy;
                *into = *e;
                into->tfinger.dx = dx;
                into->tfinger.dy = dy;
            }
            return true;

        case SDL_EVENT_MOUSE_MOTION:
            if (into->motion.which != e->motion.which)
            {
                return false;
            }
            {
                const float xrel = into->motion.xrel + e->motion.xrel;
                const float yrel = into->motion.yrel + e->motion.yrel;
                *into = *e;
                into->motion.xrel = xrel;
                into->motion.yrel = yrel;
            }
            return true;

        case SDL_EVENT_PEN_MOTION:
            if (into->pmotion.which != e->pmotion.which)
            {
                return false;
            }
            *into = *e;
            return true;

        case SDL_EVENT_JOYSTICK_AXIS_MOTION:
            if (into->jaxis.which != e->jaxis.which || into->jaxis.axis != e->jaxis.axis)
            {
                return false;
            }
            *into = *e;
            return true;

        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
            if (into->gaxis.which != e->gaxis.which || into->gaxis.axis != e->gaxis.axis)
            {
                return false;
            }
            *into = *e;
            return true;

        default:
            return false;
        }
    }

    // Keeps an event from another thread for the next Frame. Under the lock.
    void Defer(const SDL_Event* e)
    {
        if (SDL_GetAtomicInt(&sOpenForWatch) == 0 && !NeededWhileClosed(e))
        {
            return;
        }

        const bool motion = IsMotion(e);
        if (motion && sDeferredCount > 0 && MergeMotion(&sDeferred[sDeferredCount - 1].event, e))
        {
            return;
        }

        if (sDeferredCount == kDeferredMax)
        {
            // Full. Motion is the one kind that can be lost without leaving
            // anything stuck: the next motion event puts the position right,
            // where a lost release leaves a finger down or a key held.
            S32 victim = -1;
            if (!motion)
            {
                for (S32 i = 0; i < sDeferredCount; i++)
                {
                    if (IsMotion(&sDeferred[i].event))
                    {
                        victim = i;
                        break;
                    }
                }
            }
            if (victim < 0)
            {
                sDeferredDropped++;
                return;
            }
            SDL_memmove(&sDeferred[victim], &sDeferred[victim + 1],
                        sizeof(Deferred) * (size_t)(sDeferredCount - victim - 1));
            sDeferredCount--;
            sDeferredDropped++;
        }

        Deferred& d = sDeferred[sDeferredCount++];
        d.event = *e;
        d.text[0] = '\0';
        if (e->type == SDL_EVENT_TEXT_INPUT && e->text.text != NULL)
        {
            SDL_strlcpy(d.text, e->text.text, sizeof(d.text));
        }
        else if (e->type == SDL_EVENT_TEXT_EDITING && e->edit.text != NULL)
        {
            SDL_strlcpy(d.text, e->edit.text, sizeof(d.text));
        }
    }

    bool SDLCALL EventWatch(void*, SDL_Event* e)
    {
        // Events another thread pushes are watched on that thread, and nothing
        // in HandleEvent is thread-safe: kept for the main thread's next Frame.
        if (SDL_GetCurrentThreadID() != sMainThread)
        {
            if (sDeferredLock == NULL || !Deferrable(e))
            {
                return true;
            }

            SDL_LockMutex(sDeferredLock);
            Defer(e);
            SDL_UnlockMutex(sDeferredLock);
            return true;
        }

        HandleEvent(e);
        return true;
    }

    void HandleDeferred()
    {
        if (sDeferredLock == NULL)
        {
            return;
        }

        // Taken out under the lock and handled after it, so the UI thread is
        // never kept waiting on ImGui.
        static Deferred batch[kDeferredMax];
        SDL_LockMutex(sDeferredLock);
        const S32 n = sDeferredCount;
        SDL_memcpy(batch, sDeferred, sizeof(Deferred) * (size_t)n);
        sDeferredCount = 0;
        const S32 dropped = sDeferredDropped;
        sDeferredDropped = 0;
        SDL_UnlockMutex(sDeferredLock);

        if (dropped > 0)
        {
            printf("tssm: gui: %d input events from another thread did not fit before this "
                   "frame\n",
                   (int)dropped);
        }

        for (S32 i = 0; i < n; i++)
        {
            SDL_Event& e = batch[i].event;
            if (e.type == SDL_EVENT_TEXT_INPUT)
            {
                e.text.text = batch[i].text;
            }
            else if (e.type == SDL_EVENT_TEXT_EDITING)
            {
                e.edit.text = batch[i].text;
            }
            HandleEvent(&e);
        }
    }

    void HandleEvent(SDL_Event* e)
    {
        switch (e->type)
        {
        case SDL_EVENT_KEY_DOWN:
            if (!e->key.repeat && e->key.scancode == sKey)
            {
                sToggle = !sToggle;
                return;
            }
            break;

        // The event's own time, not the time it is handled: a deferred event
        // arrives a frame late, and three of them together.
        case SDL_EVENT_FINGER_DOWN:
            if (sFingers == 0)
            {
                sFirstFingerAt = e->common.timestamp;
            }
            sFingers++;
            if (sFingers == 3 && e->common.timestamp - sFirstFingerAt < kFingerWindowNs)
            {
                sToggle = !sToggle;
            }
            break;

        case SDL_EVENT_FINGER_UP:
        case SDL_EVENT_FINGER_CANCELED:
            if (sFingers > 0)
            {
                sFingers--;
            }
            break;

        // Every change after which librw may reset a D3D9 device.
        case SDL_EVENT_WINDOW_RESIZED:
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
        case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
        case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
        case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
        case SDL_EVENT_WINDOW_MINIMIZED:
        case SDL_EVENT_WINDOW_MAXIMIZED:
        case SDL_EVENT_WINDOW_RESTORED:
            iGuiRenderReleaseVolatile();
            break;

        default:
            break;
        }

        if (sOpen)
        {
            ImGui::SetCurrentContext(sContext);
            ImGui_ImplSDL3_ProcessEvent(e);
        }
    }

    void ReadConfig()
    {
        const char* key = iConfigGetString("gui.key", "f1");
        SDL_Scancode code = SDL_GetScancodeFromName(key);
        if (code == SDL_SCANCODE_UNKNOWN)
        {
            printf("tssm: gui: [gui] key '%s' is not a key SDL knows; using F1\n", key);
            code = SDL_SCANCODE_F1;
        }
        sKey = code;
        sPadCombo = iConfigGetBool("gui.pad_combo", TRUE) != 0;
    }
} // namespace

// --- the overlay's interface ------------------------------------------------------

void iGuiInit()
{
    if (sReady)
    {
        return;
    }

    // The game's window. There is exactly one by now: iWindowSDL.cpp made it
    // under Direct3D, librw under OpenGL.
    int count = 0;
    SDL_Window** windows = SDL_GetWindows(&count);
    sWindow = (windows != NULL && count > 0) ? windows[0] : NULL;
    SDL_free(windows);
    if (sWindow == NULL)
    {
        printf("tssm: gui: no window to draw the overlay on; overlay off\n");
        fflush(stdout);
        return;
    }

    sMainThread = SDL_GetCurrentThreadID();

    IMGUI_CHECKVERSION();
    sContext = ImGui::CreateContext();
    ImGui::SetCurrentContext(sContext);
    iGui::SetWindow(sWindow);
    iGui::SetInLauncher(false);
    iGui::SetupContext();

    bool platform;
    switch (iScreenGetBackend())
    {
    case iSCREENBACKEND_GL3:
        platform = ImGui_ImplSDL3_InitForOpenGL(sWindow, SDL_GL_GetCurrentContext());
        break;
    case iSCREENBACKEND_VULKAN:
        platform = ImGui_ImplSDL3_InitForVulkan(sWindow);
        break;
    default:
        platform = ImGui_ImplSDL3_InitForD3D(sWindow);
        break;
    }

    const char* renderer = "none";
    if (!platform || !iGuiRenderInit(Frame, &renderer))
    {
        printf("tssm: gui: the overlay cannot draw on %s yet; overlay off\n", renderer);
        fflush(stdout);
        if (platform)
        {
            ImGui_ImplSDL3_Shutdown();
        }
        ImGui::DestroyContext(sContext);
        sContext = NULL;
        sWindow = NULL;
        return;
    }

    ImGui_ImplSDL3_SetGamepadMode(ImGui_ImplSDL3_GamepadMode_Manual, NULL, 0);
    sDeferredLock = SDL_CreateMutex();
    SDL_AddEventWatch(EventWatch, NULL);

    ReadConfig();
    iGui::SnapshotStartup();
    iGui::ApplyAudio();
    sReady = true;

    printf("tssm: gui: overlay ready (%s, Dear ImGui %s); %s%s opens it\n", renderer,
           IMGUI_VERSION, SDL_GetScancodeName(sKey), sPadCombo ? " or Back+Start" : "");
    fflush(stdout);

    ReadDebugSwitches();

#ifdef TSSM_UPDATE
    // The Updates section's core, and the check at start-up when the player
    // turned it on.
    iGui::UpdatesStartup();
#endif

    const char* open = getenv("TSSM_GUI_OPEN");
    if (((open != NULL && atoi(open) != 0) || sCapturing) && sOpenAt <= 0)
    {
        SetOpen(true);
    }

    // Started to join with no password ([coop] mode = join, --join): the
    // overlay opens on the Co-op tab to ask for it.
    if (iCoopNeedsPassword() && !sOpen)
    {
        sSelectTab = iGui::TabFind("coop", 4);
        SetOpen(true);
    }

    const char* selftest = getenv("TSSM_GUI_SELFTEST");
    if (selftest != NULL && atoi(selftest) > 0)
    {
        if (!sOpen)
        {
            SetOpen(true);
        }
        iGuiSelfTestRun(atoi(selftest));
    }
}

void iGuiShutdown()
{
    if (!sReady)
    {
        return;
    }

#ifdef TSSM_UPDATE
    iUpdateShutdown();
#endif

    // SDL holds its watch lock while a watch runs, so none is running on
    // another thread once this returns.
    SDL_RemoveEventWatch(EventWatch, NULL);
    SDL_DestroyMutex(sDeferredLock);
    sDeferredLock = NULL;
    sDeferredCount = 0;
    sDeferredDropped = 0;
    SDL_SetAtomicInt(&sOpenForWatch, 0);
    ImGui::SetCurrentContext(sContext);
    iGuiRenderShutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext(sContext);

    sContext = NULL;
    sWindow = NULL;
    sReady = false;
    sOpen = false;
}

bool iGuiIsOpen()
{
    return sOpen;
}

void iGuiSetOpen(bool open)
{
    SetOpen(open);
}

void iGui::TestClickTarget(const char* label)
{
    if (sTestClickStep != 0)
    {
        return;
    }
    for (S32 i = 0; i < sTestClickCount; i++)
    {
        TestClick& c = sTestClicks[i];
        if (c.done || sPresents < c.at || strcmp(c.label, label) != 0)
        {
            continue;
        }
        if (!ImGui::IsItemVisible())
        {
            // Scrolled out of the tab's view: brought into it, clicked on a later present.
            ImGui::SetScrollHereY(0.5f);
            return;
        }
        const ImVec2 lo = ImGui::GetItemRectMin();
        const ImVec2 hi = ImGui::GetItemRectMax();
        sTestClickAt = ImVec2((lo.x + hi.x) * 0.5f, (lo.y + hi.y) * 0.5f);
        sTestClickStep = 1;
        c.done = true;
        printf("tssm: gui: test click: present %d: '%s' drawn at %.0f,%.0f-%.0f,%.0f (%s)\n",
               (int)sPresents, label, (double)lo.x, (double)lo.y, (double)hi.x, (double)hi.y,
               (ImGui::GetItemFlags() & ImGuiItemFlags_Disabled) ? "greyed out" : "enabled");
        fflush(stdout);
        return;
    }
}

void iGuiTestShot(const char* path, bool hud)
{
    if (path == NULL || sShotArmed)
    {
        return;
    }
    snprintf(sShotPath, sizeof(sShotPath), "%s", path);
    sShotHud = hud;
    sShotWait = 4;
}

const iPadHostState* iGuiFilterPad(S32 port, const iPadHostState* host)
{
    if (!sReady || host == NULL || port < 0 || port >= IPAD_MAX_CONTROLLERS)
    {
        return host;
    }

    if (port == 0 && sPadCombo)
    {
        const bool held = PadComboHeld();
        if (held && !sComboHeld)
        {
            SetOpen(!sOpen);
        }
        sComboHeld = held;
    }

    if (sOpen)
    {
        // Present and idle: the game neither moves nor reports the pad gone.
        iPadHostState* quiet = &sQuiet[port];
        memset(quiet, 0, sizeof(*quiet));
        quiet->connected = host->connected;
        return quiet;
    }

    if (sLatchArm[port])
    {
        sLatchArm[port] = false;
        sLatch[port] = host->buttons;
    }

    if (sLatch[port] != 0)
    {
        sLatch[port] &= host->buttons;
        if (sLatch[port] != 0)
        {
            iPadHostState* masked = &sQuiet[port];
            *masked = *host;
            masked->buttons &= ~sLatch[port];
            return masked;
        }
    }

    return host;
}

void iGuiSetPanel(iGuiPanel panel, iGuiPanelFn draw, void* user)
{
    if (panel < 0 || panel >= IGUI_PANEL_COUNT)
    {
        return;
    }
    sPanelFn[panel] = draw;
    sPanelUser[panel] = draw != NULL ? user : NULL;
}

void iGuiSetAudioListener(iGuiAudioFn fn)
{
    sAudio = fn;
    iGui::ApplyAudio();
}

// --- shared with the other GUI files ----------------------------------------------

iGuiPanelFn iGui::Panel(iGuiPanel panel, void** user)
{
    if (panel < 0 || panel >= IGUI_PANEL_COUNT)
    {
        return NULL;
    }
    if (user != NULL)
    {
        *user = sPanelUser[panel];
    }
    return sPanelFn[panel];
}

void iGui::ApplyAudio()
{
    if (sAudio == NULL)
    {
        return;
    }

    sAudio(iConfigGetInt("audio.master_volume", 100) / 100.0f,
           iConfigGetInt("audio.music_volume", 100) / 100.0f,
           iConfigGetInt("audio.sfx_volume", 100) / 100.0f,
           iConfigGetInt("audio.movie_volume", 100) / 100.0f);
}
