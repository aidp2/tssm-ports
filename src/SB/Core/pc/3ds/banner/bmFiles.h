// The banner's sound and its file formats: the Macho Sound Pack clip (Xbox, GameCube or PS2) fitted to a
// banner, BCWAV, LZ11, CBMD (the .bnr) and SMDH (the .icn), and the icon from DEFAULT.XBE.
// Ports of the sound half of tools/3ds/banner_from_game_files.py, tools/3ds/icon_from_game_files.py,
// tools/3ds/smdh_names.py and the banner/SMDH parts of bannertool.
#pragma once

#include <string>
#include <vector>

#include "bmRw.h"
#include "bmUtil.h"

namespace bm
{
constexpr double kSoundLimitSec = 3.0;
constexpr double kSoundGainDb = -3.0;

// ---- the clip ----------------------------------------------------------------------------
constexpr int kClipFormatDsp = 0x10000;  // the GameCube's DSP ADPCM (the Xbox's is 0x69)
constexpr int kClipFormatPs2 = 0x10001;  // the PS2's PS-ADPCM, mono
struct Clip
{
    int format = 0, channels = 0, rate = 0, blockAlign = 0, bits = 0, dataSize = 0;
    Bytes data;
    std::string title, sound, soundId, package;
    // DSP ADPCM only: the sample frames that are real, and each channel's decoder state.
    int dspSamples = 0;
    int16_t dspCoef[2][16] = {};
    int16_t dspHist[2][2] = {};
};
// Extras > Macho Sound Pack > first clip, found the way the Extras screen finds it: Patrick's
// "How much of a man do I have to be?" (the banner's sound unless the player picks another).
void findMachoClip(const std::string& game, Release release, Clip& clip, Report& rep);
// SpongeBob's "We're meeen!", one of the five lines he says at random when he picks up Manliness
// Points in a fight (zEntPickup.cpp's ePlayerStreamSnd_GotManliness): PL/plsx's sound group
// onel_sb_got_manliness_sg, the way the player's one-liner table plays it, and its sound
// SBGLO_102a (the same group, order and sound in the Xbox, GameCube and PS2 files).
constexpr const char* kMenSoundGroup = "ONEL_SB_GOT_MANLINESS_SG";
constexpr const char* kMenSound = "SBGLO_102a.WAV";
void findMenClip(const std::string& game, Release release, Clip& clip, Report& rep);
// Per-channel samples of the clip (Xbox ADPCM, GameCube DSP ADPCM, PS2 PS-ADPCM, or 16-bit PCM).
std::vector<std::vector<int16_t>> decodeClip(const Clip& clip);
struct SoundFit
{
    double fullSec, startSec, endSec, keptSec;
    std::string note;
};
// Leading and trailing silence off, cut in a pause if still longer than the limit, -3 dB, a
// short fade. Mono in, mono out.
std::vector<int16_t> fitSound(const std::vector<int16_t>& mono, int rate, Report& rep, SoundFit& fit);

// ---- containers --------------------------------------------------------------------------
// A stereo 16-bit BCWAV of the same samples on both channels.
Bytes makeBcwav(const std::vector<int16_t>& mono, int rate);
Bytes lz11Compress(const Bytes& in);
// The banner: CBMD with the compressed CGFX and the BCWAV.
Bytes makeCbmd(const Bytes& cgfx, const Bytes& bcwav);

struct SmdhNames
{
    std::u16string shortName, longName, publisher;
};
// An SMDH with the same names in all 16 languages, written whole (64, 128 and 64 characters).
// `icon48` and `icon24` are RGBA pictures of 48x48 and 24x24.
Bytes makeSmdh(const SmdhNames& names, const Image& icon48, const Image& icon24, uint32_t flags,
               uint32_t regionLock);
// The same SMDH with its names (all 16 languages) replaced: its icons and flags stay.
Bytes smdhRenamed(const Bytes& smdh, const SmdhNames& names);
constexpr uint32_t kSmdhFlagVisible = 0x1, kSmdhFlagRecordUsage = 0x100, kSmdhFlagNoSaveBackups = 0x400,
                   kSmdhFlagNew3ds = 0x1000;
constexpr uint32_t kSmdhRegionFree = 0x7FFFFFFF;

// ---- the icon ----------------------------------------------------------------------------
// The life ring ($$XTIMAGE) from DEFAULT.XBE, or the save image ($$XSIMAGE) with `save`.
void iconFromXbe(const std::string& xbePath, bool save, Image& full, Report& rep);
// The GameCube disc's own banner picture (opening.bnr, 96x32), made square for the icon: all of
// it in the middle, with its own green above and below (use iconScaled with `whole`).
void iconFromBnr(const std::string& bnrPath, Image& full, Report& rep);
// The GameCube disc's memory-card save icon (SBGCIcon.tpl, a 32x32 character picture): the first
// picture of the file, as is.
void iconFromTpl(const std::string& tplPath, Image& full, Report& rep);
// SBGCIcon.tpl in the game folder (any case), or an empty string when there is none.
std::string findSaveIcon(const std::string& gameFiles);
// The same, for a small picture that has to grow (32 to 48): Lanczos-3 resampling on
// premultiplied colour, so edges stay clean and no blocks show; the picture's content is cut
// out first (its transparent margin goes) with a pixel of room.
Image iconScaledSmooth(const Image& full, int n, Report* rep);
// opening.bnr in the game folder (any case), or an empty string when there is none.
std::string findBnr(const std::string& gameFiles);
// The square the icon is taken from (the picture's content, or with `whole` all of a square
// picture), then area-averaged to n x n.
Image iconScaled(const Image& full, int n, Report* rep, bool whole = false);
// DEFAULT.XBE in the game folder (any case), or the given file; an empty string when there is none.
std::string findXbe(const std::string& gameFiles);

// A PNG (stored, not compressed) of an RGBA picture, for looking at the results.
Bytes pngBytes(const Image& im);
}  // namespace bm
