// The banner maker: the player's game files (Xbox, GameCube or PS2) in, the HOME Menu banner (.bnr)
// and icon (.icn) out.
// What tools/3ds/banner_from_game_files.py and icon_from_game_files.py do, in plain C++.
#pragma once

#include <string>

#include "bmFiles.h"
#include "bmModel.h"
#include "bmUtil.h"

namespace bm
{
struct BannerOptions
{
    std::string gameFiles;
    std::string anim = "patty_wagon_drive.anm";
    bool fit = true;  // fit the loop between the HOME Menu's bars (false: scale and offset below)
    double scale = kBannerScale;
    V3 offset = {kBannerOffset[0], kBannerOffset[1], kBannerOffset[2]};
    double topMargin = kFitTop, bottomMargin = kFitBottom;
    SmdhNames names;  // empty short name: "TSSM Dehydrated"
    bool wantIcon = true;
    // Which picture the icon is made from. Auto: the Xbox's life ring, and with GameCube files the
    // disc's save icon (SBGCIcon.tpl), then its banner picture (opening.bnr) if that is missing.
    // With PS2 files there is none: the standard icon stays, whatever is chosen.
    enum IconSource { kIconAuto = 0, kIconXbe = 1, kIconGcSave = 2, kIconGcBanner = 3 };
    int iconSource = kIconAuto;
    // The banner's sound: Patrick's "How much of a man do I have to be?" (the Macho Sound Pack's
    // first clip) or SpongeBob's "We're meeen!" (a Manliness Points line).
    enum Sound { kSoundPatrick = 0, kSoundSpongeBob = 1 };
    int sound = kSoundPatrick;
    int forceRelease = -1;  // 0 Xbox, 1 GameCube, 2 PS2: the maker checks the files are that one
    bool previews = false;  // also fill BannerResult::previews
};

struct BannerResult
{
    Bytes cgfx, bcwav, bnr, icn;
    Bytes icon48png, icon24png, iconSourcePng;  // the last: the whole picture the icon is cut from
    Release release = Release::Xbox;
    std::vector<Bytes> previews;  // PNGs of four frames of the rigid parts (the banner camera)
    double scale = 0;
    V3 offset = {0, 0, 0};
    // What the maker held at its biggest, by buffer, for the report.
    size_t peakModelBytes = 0;
};

void makeBanner(const BannerOptions& opt, BannerResult& res, Report& rep);

// Whether the game files in `game` are the PlayStation 2 release's (PL/PLY2.HIP's PLAT chunk). Their
// animations start "SKB1" like the Xbox's, so makeBanner asks this first. False when the file is
// missing or unreadable.
bool ps2GameFiles(const std::string& game);
}  // namespace bm
