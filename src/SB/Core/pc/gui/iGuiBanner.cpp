// The Settings tab's "HOME Menu banner" section (3DS, built with the updater): the button that
// makes this console's HOME Menu show a 3D banner and an icon made from the player's own game
// files, the name choice, and the button that puts the standard look back. The work itself is
// 3ds/i3DSBanner.cpp's: it runs at the next start, before the game's memory is taken. Each frame
// also drives the quiet download of the game's install file after an update (BannerFrame).
//
// A .3dsx has no HOME Menu title, so there the section only says so.

#include "imgui.h"

#include "gui/iGuiInternal.h"

#include "3ds/i3DSBanner.h"

#include "iFile.h"
#include "iWindow.h"

#include <float.h>
#include <stdio.h>
#include <string.h>

namespace
{
    const char kMakePopup[] = "Make your banner?###banner_make";
    const char kStandardPopup[] = "Put back the standard look?###banner_standard";
    const char kDeletePopup[] = "Delete the install file?###banner_delete";

    bool sChecked;
    int sAvailable = -1; // asked once: whether this is the installed title
    // The settings as the file has them, read when the section is first drawn and after each change
    // (not every frame: the file is on the SD card).
    i3DSBannerState sState;
    bool sStateLoaded;
    bool sKept;  // the file the game keeps (3ds/tssm/game.cia) is there: it can be deleted
    bool sReady; // the game's install file is on the SD card (else the run downloads it)
    int sQuietSeen = -1; // the quiet download's state when the two above were last asked
    bool sKeyboard; // the name keyboard is wanted: opened at the next frame, outside drawing
    bool sFailed;

    // Whether the game files in use are the PlayStation 2 release's: they have no icon picture the
    // maker reads. Asked once: the files are the ones iFileInit took at startup, and each ask reads
    // boot.HIP on the SD card.
    bool Ps2Files()
    {
        static int sPs2 = -1;
        if (sPs2 < 0)
        {
            const char* release = iFileAssetPlatform(NULL);
            sPs2 = release != NULL && strcmp(release, "PS2") == 0 ? 1 : 0;
        }
        return sPs2 != 0;
    }

    void Check()
    {
        sReady = i3DSBannerSourceReady() != 0;
        sKept = i3DSBannerKeptFile() != 0;
        sChecked = true;
    }

    // A popup's window as wide as the bottom screen, in the middle.
    void PopupBox()
    {
        const ImGuiIO& io = ImGui::GetIO();
        ImGui::SetNextWindowPos(ImVec2(0.0f, io.DisplaySize.y * 0.5f), ImGuiCond_Always,
                                ImVec2(0.0f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(io.DisplaySize.x, 0.0f));
    }

    // The yes/no box: true when the player said yes.
    bool Confirm(const char* id, const char* text)
    {
        bool yes = false;
        PopupBox();
        if (ImGui::BeginPopupModal(id, NULL, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove))
        {
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextUnformatted(text);
            ImGui::PopTextWrapPos();
            ImGui::Spacing();
            if (ImGui::Button("Cancel") || iGui::BackPressed())
            {
                ImGui::CloseCurrentPopup();
            }
            ImGui::SetItemDefaultFocus();
            ImGui::SameLine();
            if (ImGui::Button("Go ahead"))
            {
                ImGui::CloseCurrentPopup();
                yes = true;
            }
            ImGui::EndPopup();
        }
        return yes;
    }
} // namespace

void iGui::BannerFrame()
{
    i3DSBannerQuietFrame(iGuiIsOpen() ? 1 : 0);
    if (!sKeyboard)
    {
        return;
    }
    sKeyboard = false;
    i3DSBannerState st;
    i3DSBannerGetState(&st);
    char out[160];
    if (i3DSMakerKeyboard(st.nameText, out, sizeof(out)))
    {
        snprintf(st.nameText, sizeof(st.nameText), "%s", out);
        st.nameKind = 2;
        i3DSBannerSetState(&st);
        sState = st;
    }
}

void iGui::SettingsBanner()
{
    ImGui::SeparatorText("HOME Menu banner");
    if (sAvailable < 0)
    {
        sAvailable = i3DSBannerAvailable() ? 1 : 0;
    }
    if (sAvailable == 0)
    {
        Note("A .3dsx has no HOME Menu banner. Install the .cia version of the game to make "
             "one.");
        return;
    }
    const int quiet = i3DSBannerQuietState();
    if (!sChecked || quiet != sQuietSeen)
    {
        Check(); // again when the quiet download has saved the file (or given up)
        sQuietSeen = quiet;
    }

    if (!sStateLoaded)
    {
        i3DSBannerGetState(&sState);
        sStateLoaded = true;
    }
    i3DSBannerState st = sState;

    ImGui::TextWrapped("Gives this console's HOME Menu a 3D Patty Wagon banner and an icon, made "
                       "from your own game files.");
    ImGui::TextWrapped("The result is for this console only. Do not share it.");
    if (st.made && st.behind == 0)
    {
        Note("Made for version %s. After an update the game makes it again by itself when it starts "
             "(about 1-2 minutes, then the console restarts).",
             st.builtFor);
    }
    else if (st.behind == 1 && st.autoTried)
    {
        Note("This update put back the standard look, and making your banner again by itself did not "
             "work. Make my banner tries again now.");
    }
    else if (st.behind == 1 && sReady)
    {
        Note("This update put back the standard look. Your banner is made again by itself at the next "
             "start (about 1-2 minutes, then the console restarts). Make my banner does it now.");
    }
    else if (st.behind == 1)
    {
        Note("This update put back the standard look. Your banner comes back by itself at a later start "
             "(it downloads the install file once, while you play). Make my banner does it now.");
    }
    else if (st.behind == 2)
    {
        Note("Your banner was made for version %s, so this version shows the standard look. Make my "
             "banner makes it for this version.",
             st.builtFor);
    }

    ImGui::Spacing();
    ImGui::TextUnformatted("Name on the HOME Menu");
    bool changed = false;
    if (ImGui::RadioButton("TSSM Dehydrated##banner_name0", st.nameKind == 0))
    {
        st.nameKind = 0;
        changed = true;
    }
    if (ImGui::RadioButton("The whole game name##banner_name1", st.nameKind == 1))
    {
        st.nameKind = 1;
        changed = true;
    }
    if (ImGui::RadioButton("My own name##banner_name2", st.nameKind == 2))
    {
        st.nameKind = 2;
        changed = true;
    }
    if (st.nameKind == 1)
    {
        Note("The SpongeBob SquarePants Movie");
    }
    if (st.nameKind == 2)
    {
        ImGui::TextWrapped("%s", st.nameText[0] != '\0' ? st.nameText : "(no name typed yet)");
        if (ImGui::Button("Type a name##banner_type"))
        {
            sKeyboard = true; // BannerFrame opens the keyboard, outside the drawing
        }
    }

    ImGui::Spacing();
    static const char* const kIcons[] = { "Automatic", "Xbox: the life ring", "GameCube: the save icon",
                                          "GameCube: the disc's banner picture" };
    // The PS2 files have no icon picture: the maker keeps the standard icon whatever is chosen.
    static const char* const kPs2Icons[] = { "Automatic (the standard icon)" };
    const bool ps2 = Ps2Files();
    const char* const* icons = ps2 ? kPs2Icons : kIcons;
    const int numIcons = ps2 ? 1 : 4;
    ImGui::TextUnformatted("Icon picture");
    if (ImGui::BeginCombo("##banner_icon",
                          icons[st.iconSource >= 0 && st.iconSource < numIcons ? st.iconSource : 0]))
    {
        for (int i = 0; i < numIcons; i++)
        {
            if (ImGui::Selectable(icons[i], st.iconSource == i))
            {
                st.iconSource = i;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    if (ps2)
    {
        Note("The PlayStation 2 files have no icon picture: the icon stays the standard one.");
    }

    ImGui::Spacing();
    // The sound the HOME Menu plays when the game is chosen there; both are in all three releases.
    static const char* const kSounds[] = { "Patrick: How much of a man...", "SpongeBob: We're meeen!" };
    ImGui::TextUnformatted("Banner sound");
    ImGui::SameLine();
    iGui::HelpMarker("What the HOME Menu plays when the game is picked there. Patrick: \"How much of a "
                     "man do I have to be?\" (the Macho Sound Pack's first clip). SpongeBob: \"We're "
                     "meeen!\" (one of the lines he says at random when he picks up Manliness "
                     "Points). Both come from your own game files. A change is used the next time the "
                     "banner is made: when you press Make my banner, or by itself at a start after an "
                     "update.");
    ImGui::SetNextItemWidth(-FLT_MIN); // the whole line, so the quote is not cut
    if (ImGui::BeginCombo("##banner_sound", kSounds[st.sound == 1 ? 1 : 0]))
    {
        for (int i = 0; i < 2; i++)
        {
            if (ImGui::Selectable(kSounds[i], (st.sound == 1 ? 1 : 0) == i))
            {
                st.sound = i;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    if (changed)
    {
        i3DSBannerSetState(&st);
        sState = st;
    }

    ImGui::Spacing();
    // When the game's install file is not on the card, Make my banner fetches it first, and after an
    // update the quiet download does.
    Note(sReady ? "Install file: ready." : "Install file: will be downloaded when needed (about 5 MB).");
    if (sKept)
    {
        if (ImGui::Button("Delete the install file##banner_delete"))
        {
            ImGui::OpenPopup(kDeletePopup);
        }
        ImGui::SameLine();
        iGui::HelpMarker("The game's own install file (about 5 MB), kept so your banner can be made again "
                         "after updates. Deleting it frees the space. While you have a banner, each "
                         "update keeps a new copy; if it is missing, the game downloads it again when "
                         "it needs it.");
    }
    if (ImGui::Button("Make my banner##banner_make"))
    {
        Check();
        ImGui::OpenPopup(kMakePopup);
    }
    if (ImGui::Button("Put back the standard look##banner_standard"))
    {
        Check();
        ImGui::OpenPopup(kStandardPopup);
    }

    if (Confirm(kDeletePopup, "The game downloads it again when it needs it (about 5 MB)."))
    {
        i3DSBannerDeleteKept();
        Check();
    }
    char popup[420];
    snprintf(popup, sizeof(popup),
             "The game closes, %smakes the banner from your game files (a minute or two, "
             "with progress on the screens), and the console restarts. Progress since the last "
             "save is lost. Do not turn the console off while it works.",
             sReady ? "" : "downloads its install file (about 5 MB, needs the internet), ");
    if (Confirm(kMakePopup, popup))
    {
        i3DSBannerSetState(&st);
        if (i3DSBannerRequestRun(0))
        {
            iWindowRequestClose();
            iGuiSetOpen(false);
        }
        else
        {
            sFailed = true;
        }
    }
    char popupStd[420];
    snprintf(popupStd, sizeof(popupStd),
             "The game closes, %sputs the usual HOME Menu icon, banner and name back, and "
             "the console restarts. Progress since the last save is lost. Your banner settings "
             "are forgotten.",
             sReady ? "" : "downloads its install file (about 5 MB, needs the internet), ");
    if (Confirm(kStandardPopup, popupStd))
    {
        if (i3DSBannerRequestRun(1))
        {
            iWindowRequestClose();
            iGuiSetOpen(false);
        }
        else
        {
            sFailed = true;
        }
    }
    if (sFailed)
    {
        Note("The SD card did not take the request. Nothing was changed.");
    }
    Note("It reads your game files from the SD card. Nothing made from them is saved as a file.");
}
