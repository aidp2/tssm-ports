// The Settings tab's Updates section, the line at the top of the window when
// an update is waiting, the same over the game, and the start-up glue
// (iUpdate.h; docs/DESKTOP-UPDATES.md). The desktop's, built only with
// TSSM_DESKTOP_UPDATE; the other systems have their own.
//
// Nothing connects unless the player asks: the "Check for updates" button, or
// the check at start-up, which is off until they turn it on.
//
// The section's rows are the Settings tab's: a label column, then the
// control. Buttons sit side by side while they fit; in a small window the
// restart popup is as wide as the window, its text wrapped.

#include "imgui.h"

#include "gui/iGuiInternal.h"

#include "iConfig.h"
#include "iDesktopUpdate.h"
#include "iUpdate.h"
#include "iWindow.h"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_timer.h>
#include <stdio.h>
#include <cstdlib>
#include <cstring>
#ifdef TSSM_DESKTOP_UPDATE_TEST
#include <thread>
#endif

#if !defined(TSSM_UPDATE_REPO) || !defined(TSSM_UPDATE_VERSION)
#error "CMakeLists.txt sets TSSM_UPDATE_REPO and TSSM_UPDATE_VERSION for this file"
#endif

namespace
{
    const char kRestartPopup[] = "Restart the game?###update_restart";

    bool sStarted;
    // iUpdateCreatePlatform had nothing: this copy cannot update itself.
    bool sNoPlatform;

    // Fewer than 32 lines' heights across: the 3DS's bottom screen.
    bool Narrow()
    {
        return ImGui::GetIO().DisplaySize.x < ImGui::GetFontSize() * 32.0f;
    }

    // A popup's window: on a narrow screen the screen's width, in the middle.
    ImGuiWindowFlags PopupFlags()
    {
        if (!Narrow())
        {
            return ImGuiWindowFlags_AlwaysAutoResize;
        }
        const ImGuiIO& io = ImGui::GetIO();
        ImGui::SetNextWindowPos(ImVec2(0.0f, io.DisplaySize.y * 0.5f), ImGuiCond_Always,
                                ImVec2(0.0f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(io.DisplaySize.x, 0.0f));
        return ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove;
    }

    // Before a button: on the line of the one before it when it still fits
    // there, else on the next.
    void NextTo(bool* sameLine, const char* label)
    {
        if (*sameLine)
        {
            const ImGuiStyle& style = ImGui::GetStyle();
            const float width =
                ImGui::CalcTextSize(label, NULL, true).x + style.FramePadding.x * 2.0f;
            const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
            if (ImGui::GetItemRectMax().x + style.ItemSpacing.x + width <= right)
            {
                ImGui::SameLine();
            }
        }
        *sameLine = true;
    }

    bool sRestartFailed;

    // The check at start-up is the one to tell the player about (UpdatesHud).
    bool sCheckedAtStart;

    const ImU32 kGood = IM_COL32(120, 220, 140, 255);
    const ImU32 kBad = IM_COL32(255, 120, 110, 255);

    // The last update did not go in, and no new one waits to.
    bool Failed(const iUpdateStatus& st)
    {
        return st.state != IUPDATE_DONE_RESTART && iDesktopUpdateResult()[0] != '\0';
    }

    void ColouredText(ImU32 colour, const char* text)
    {
        ImGui::PushStyleColor(ImGuiCol_Text, colour);
        ImGui::TextWrapped("%s", text);
        ImGui::PopStyleColor();
    }

    // The game's frames this run (iGui::UpdatesPresent).
    unsigned sPresents;

    // Every way the game ends but a crash comes here: the window's close and
    // the movie player's call exit() (rw/camera.cpp, iFMV.cpp) without the
    // game's own exit path, so iSystemExit's call is rarely reached. A run that
    // got ten seconds into the game ended the normal way: an update's old
    // files can go (iDesktopUpdate.h).
    void AtExit()
    {
        iDesktopUpdateShutdown(sPresents >= 600);
    }

    void DrawRestart()
    {
        if (!ImGui::BeginPopupModal(kRestartPopup, NULL, PopupFlags()))
        {
            return;
        }
        ImGui::PushTextWrapPos(Narrow() ? 0.0f : -1.0f);
        ImGui::TextUnformatted("Restart to install the update? Save your progress first.");
        ImGui::PopTextWrapPos();
        ImGui::Spacing();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false) ||
            ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false))
        {
            ImGui::CloseCurrentPopup();
        }
        ImGui::SetItemDefaultFocus();
        ImGui::SameLine();
        if (ImGui::Button("Restart"))
        {
            ImGui::CloseCurrentPopup();
            if (iUpdatePrepareRestart())
            {
                if (iGui::InLauncher())
                {
                    SDL_Event event = {};
                    event.type = SDL_EVENT_QUIT;
                    SDL_PushEvent(&event);
                }
                else
                {
                    iWindowRequestClose();
                    iGuiSetOpen(false);
                }
            }
            else
            {
                sRestartFailed = true;
            }
        }
        ImGui::EndPopup();
    }

    void Row(const char* label)
    {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label);
        ImGui::TableSetColumnIndex(1);
    }

    void Megabytes(uint64_t bytes, char* out, size_t outSize)
    {
        snprintf(out, outSize, "%.1f MB", (double)bytes / (1024.0 * 1024.0));
    }

    // Why this copy has no updater, for the player.
    const char* NoUpdaterReason()
    {
        const char* launcher = getenv("RECOMPLAUNCHER");
        if (launcher != NULL && launcher[0] != '\0' && strcmp(launcher, "0") != 0)
        {
            return "RecompLauncher keeps this copy up to date, so the game's own updates are off.";
        }
        const char* guest = getenv("TSSM_LOCAL_COOP");
        if (guest != NULL && guest[0] != '\0' && strcmp(guest, "0") != 0)
        {
            return "Local co-op's Player 2: updates are in Player 1's window.";
        }
        return "Updates are not available in this copy of the game.";
    }

#ifdef TSSM_DESKTOP_UPDATE_TEST
    // A test build only (CMake TSSM_DESKTOP_UPDATE_TEST, never a release):
    // TSSM_UPDATE_TEST_AUTO=restart or quit presses the buttons a player
    // would after the check at start-up: Download, then Restart now, or a
    // quit (tools/desktop/update_e2e.py).
    void TestDriver(bool restart)
    {
        iUpdateState last = IUPDATE_IDLE;
        for (int i = 0; i < 6000; i++)
        {
            iUpdateStatus st;
            iUpdateGetStatus(&st);
            if (st.state != last)
            {
                printf("tssm: update test: %s: %s\n", iUpdateStateName(st.state), st.message);
                fflush(stdout);
                last = st.state;
            }
            if (st.state == IUPDATE_AVAILABLE && !st.installAllowed)
            {
                printf("tssm: update test: not offered: %s\n", st.installBlocked);
                fflush(stdout);
                return;
            }
            if (st.state == IUPDATE_AVAILABLE && iUpdateCanDownload())
            {
                iUpdateDownload();
            }
            else if (st.state == IUPDATE_DONE_RESTART)
            {
                const bool armed = !restart || iUpdatePrepareRestart();
                printf("tssm: update test: %s\n", armed ? (restart ? "restart now" : "quit") : "the installer did not start");
                fflush(stdout);
                iWindowRequestClose();
                return;
            }
            else if (st.state == IUPDATE_UP_TO_DATE || st.state == IUPDATE_ERROR)
            {
                return;
            }
            SDL_Delay(50);
        }
    }
#endif
} // namespace

void iDesktopUpdateStartup()
{
    if (sStarted)
    {
        return;
    }
    sStarted = true;

    // One piece in the program, which the packagers check against the
    // package's name (tools/windows/package.py, tools/linux/package.sh,
    // tools/macos/package.sh).
    static const char kStamp[] = "TSSM desktop update version " TSSM_UPDATE_VERSION;
    printf("tssm: %s\n", kStamp);
    iUpdateSettings settings;
    settings.repo = TSSM_UPDATE_REPO;
    settings.currentVersion = TSSM_UPDATE_VERSION;
    iUpdatePlatform* platform = iUpdateCreatePlatform();
    if (platform == NULL)
    {
        sNoPlatform = true;
        return;
    }
    if (!iUpdateInit(platform, settings))
    {
        return;
    }
    atexit(AtExit);
    if (!iConfigGetBool("update.enabled", TRUE) || !iConfigGetBool("update.check_at_start", FALSE))
    {
        return;
    }
    printf("tssm: update: checking at start-up (update.check_at_start = on)\n");
    fflush(stdout);
    sCheckedAtStart = true;
    iUpdateCheck();
#ifdef TSSM_DESKTOP_UPDATE_TEST
    const char* autoUpdate = getenv("TSSM_UPDATE_TEST_AUTO");
    if (autoUpdate != NULL && (strcmp(autoUpdate, "restart") == 0 || strcmp(autoUpdate, "quit") == 0))
    {
        std::thread(TestDriver, strcmp(autoUpdate, "restart") == 0).detach();
    }
#endif
}

void iGui::UpdatesPresent()
{
    if (sPresents < 600)
    {
        sPresents++;
    }
}

void iGui::UpdatesNotice()
{
    if (!iUpdateReady())
    {
        return;
    }
    iUpdateStatus st;
    iUpdateGetStatus(&st);
    if (Failed(st))
    {
        ColouredText(kBad, iDesktopUpdateResult());
    }
    char text[128];
    if (st.state == IUPDATE_AVAILABLE)
    {
        snprintf(text, sizeof(text), "Version %s is available: Settings, Updates.", st.latestVersion);
        ColouredText(kGood, text);
    }
    else if (st.state == IUPDATE_DONE_RESTART)
    {
        ColouredText(kGood, st.message);
    }
}

// Over the game, once: an update found at start-up, or one that did not go in.
// False when there is nothing (more) to show.
bool iGui::UpdatesHud(const char* key, bool draw)
{
    static Uint64 sSince;
    const Uint64 kShownMs = 12000;
    const Uint64 kFadeMs = 2000;

    if (!iUpdateReady() || (sSince != 0 && SDL_GetTicks() - sSince >= kShownMs))
    {
        return false;
    }
    iUpdateStatus st;
    iUpdateGetStatus(&st);
    char text[160];
    if (Failed(st))
    {
        snprintf(text, sizeof(text), "The update was not installed (%s: Settings, Updates)", key);
    }
    else
    {
        if (!sCheckedAtStart || st.state != IUPDATE_AVAILABLE)
        {
            return false;
        }
        snprintf(text, sizeof(text), "Version %s is available (%s: Settings, Updates)",
                 st.latestVersion, key);
    }
    if (!draw)
    {
        return true;
    }
    if (sSince == 0)
    {
        sSince = SDL_GetTicks();
        printf("tssm: gui: update notice: %s\n", text);
        fflush(stdout);
    }
    const Uint64 left = kShownMs - (SDL_GetTicks() - sSince);
    const float alpha = left < kFadeMs ? (float)left / (float)kFadeMs : 1.0f;
    // The top, in the middle: co-op's lines have the corners.
    const ImVec2 size = ImGui::CalcTextSize(text);
    const float pad = ImGui::GetTextLineHeight() * 0.5f;
    const ImVec2 at((ImGui::GetIO().DisplaySize.x - size.x) * 0.5f, pad * 2.0f);
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    dl->AddRectFilled(ImVec2(at.x - pad, at.y - pad * 0.5f),
                      ImVec2(at.x + size.x + pad, at.y + size.y + pad * 0.5f),
                      IM_COL32(0, 20, 40, (int)(190 * alpha)), 4.0f);
    dl->AddText(at, IM_COL32(255, 255, 255, (int)(255 * alpha)), text);
    return true;
}

void iGui::SettingsUpdates()
{
#ifdef TSSM_DESKTOP_UPDATE_TEST
    // A test build's picture of this section (TSSM_GUI_CAPTURE): scrolled into view.
    if (getenv("TSSM_UPDATE_TEST_SHOW") != NULL)
    {
        ImGui::SetScrollHereY(0.0f);
    }
#endif
    ImGui::SeparatorText("Updates");
    if (!iUpdateReady())
    {
        if (sNoPlatform)
        {
            Note("%s", NoUpdaterReason());
        }
        else
        {
            Note("Updates are off: this build's version or repository is not one the updater "
                 "can use.");
        }
        return;
    }

    iUpdateStatus st;
    iUpdateGetStatus(&st);
    if (Failed(st))
    {
        ColouredText(kBad, iDesktopUpdateResult());
    }

    // The label column and its width as the rest of the Settings tab's.
    bool enabled = iConfigGetBool("update.enabled", TRUE) != 0;
    bool atStart = iConfigGetBool("update.check_at_start", FALSE) != 0;
    if (ImGui::BeginTable("updates", 2, ImGuiTableFlags_SizingStretchProp))
    {
        ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthFixed,
                                ImGui::GetFontSize() * 11.0f);
        ImGui::TableSetupColumn("control", ImGuiTableColumnFlags_WidthStretch);

        Row("This version");
        ImGui::TextUnformatted(st.currentVersion);

        Row("Updates");
        if (ImGui::Checkbox("Allow checks for new versions##update_enabled", &enabled))
        {
            Commit("update.enabled", enabled ? "on" : "off");
            if (!enabled)
            {
                iUpdateCancel();
            }
        }

        if (enabled)
        {
            Row("At start-up");
            if (ImGui::Checkbox("Check for updates when the game starts##update_at_start", &atStart))
            {
                Commit("update.check_at_start", atStart ? "on" : "off");
            }
        }
        ImGui::EndTable();
    }
    if (!enabled)
    {
        Note("The game does not look for new versions.");
        return;
    }

    // The buttons the state allows.
    bool sameLine = false;
    if (iUpdateCanCheck())
    {
        NextTo(&sameLine, "Check for updates");
        if (ImGui::Button("Check for updates"))
        {
            iUpdateCheck();
        }
    }
    if (iUpdateCanDownload())
    {
        char label[64];
        snprintf(label, sizeof(label), "Download %s", st.latestVersion);
        NextTo(&sameLine, label);
        if (ImGui::Button(label))
        {
            iUpdateDownload();
        }
    }
    if (iUpdateCanCancel())
    {
        NextTo(&sameLine, "Cancel##update_cancel");
        if (ImGui::Button("Cancel##update_cancel"))
        {
            iUpdateCancel();
        }
    }
    if (st.state == IUPDATE_DONE_RESTART && st.canRestart)
    {
        NextTo(&sameLine, "Restart now");
        if (ImGui::Button("Restart now"))
        {
            ImGui::OpenPopup(kRestartPopup);
        }
    }
    DrawRestart();

    // Where it is.
    if (st.state == IUPDATE_DOWNLOADING || st.state == IUPDATE_VERIFYING)
    {
        char done[32];
        char total[32];
        Megabytes(st.done, done, sizeof(done));
        Megabytes(st.assetSize, total, sizeof(total));
        char overlay[96];
        snprintf(overlay, sizeof(overlay), "%s of %s%s", done, total,
                 st.state == IUPDATE_VERIFYING ? " checked" : "");
        const float fraction =
            st.assetSize > 0 ? (float)((double)st.done / (double)st.assetSize) : 0.0f;
        ImGui::ProgressBar(fraction > 1.0f ? 1.0f : fraction, ImVec2(-1.0f, 0.0f), overlay);
    }
    if (st.message[0] != '\0')
    {
        ImU32 colour = ImGui::GetColorU32(ImGuiCol_Text);
        if (st.state == IUPDATE_ERROR)
        {
            colour = kBad;
        }
        else if (st.state == IUPDATE_AVAILABLE || st.state == IUPDATE_DONE_RESTART)
        {
            colour = kGood;
        }
        ColouredText(colour, st.message);
    }
    if (st.state == IUPDATE_AVAILABLE && !st.installAllowed && st.installBlocked[0] != '\0')
    {
        Note("%s", st.installBlocked);
    }
    if (st.state == IUPDATE_DONE_RESTART && sRestartFailed)
    {
        Note("The installer did not start. Quit the game to try it again.");
    }

    Note("Nothing is looked up until you select Check for updates, or turn on the check at "
         "start-up. New versions come from the Releases page on GitHub and go in when the game "
         "closes; your saves, settings and mods stay as they are.");
}
