// What the 3DS runs for "Make my banner" and "Put back the standard look" (plain C++; the
// console's screens, AM and the SD card's file names come in through MakerHost): the settings
// file, the choice of the game's .cia to rebuild from, and the run itself:
//   find the game's .cia (the running title's own id and version) and check it is whole
//   make the banner and the icon from the player's game files (or keep the standard ones)
//   rebuild the .cia with them and stream it to the installer.
// No .cia is ever written to a file.
#pragma once

#include <string>
#include <vector>

#include "bmCia.h"
#include "bmFiles.h"
#include "bmMaker.h"
#include "bmUtil.h"

namespace bm
{
// sdmc:/3ds/tssm/banner-maker.ini
struct MakerSettings
{
    std::string anim = "patty_wagon_drive.anm";
    int iconSource = 0;  // BannerOptions::IconSource: 0 automatic, 1 Xbox life ring, 2 GameCube save icon, 3 disc banner
    int nameKind = 0;    // 0 the build's own name (TSSM Dehydrated), 1 the full name, 2 nameText
    std::string nameText;  // UTF-8
    int sound = 0;         // BannerOptions::Sound: 0 Patrick's "How much of a man...", 1 SpongeBob's "We're meeen!"
    // What the last run recorded: the game version it made the title for, and the SHA-256
    // (hex) of the icon and banner it installed, which the updater compares with the installed
    // title's own before it replaces a title that has the player's own art.
    std::string builtFor, iconSha, bannerSha;
    // A start-up run that was tried for this version (so a failed one is not tried at every start).
    std::string triedFor;

    bool read(const std::string& path);  // false when the file is not there
    bool write(const std::string& path, std::string& why) const;
};

// UTF-8 to UTF-16, leniently (bad bytes become '?'); at most `maxChars` UTF-16 units.
std::u16string utf8ToU16(const std::string& s, size_t maxChars);
// The names the HOME Menu shows for the settings' choice. `buildName` is the build's own.
SmdhNames namesFor(const MakerSettings& s, const std::string& buildName);

struct MakerHost
{
    virtual ~MakerHost() {}
    virtual void say(const char* line) = 0;  // what is being done, in plain words
    virtual void progress(const char* what, uint64_t done, uint64_t total) = 0;
    // The installer. begin: nullptr and `why` when it cannot start. A sink that begin gave is
    // ended by exactly one of finish (true: installed) or cancel.
    virtual ByteSink* beginInstall(std::string& why) = 0;
    virtual bool finishInstall(ByteSink* sink, std::string& why) = 0;
    virtual void cancelInstall(ByteSink* sink) = 0;
    // The "icon" or "banner" line of the running title's romfs:/update/art.txt: the SHA-256 the
    // release shipped with. False when there is none.
    virtual bool packedArt(const char* what, char hex[65]) = 0;
};

struct MakerJob
{
    enum Mode { Make, Standard } mode = Make;
    MakerSettings settings;
    std::string gameFiles;  // Make: the player's game files
    std::string buildName;  // "TSSM Dehydrated"
    uint64_t titleId = 0;
    uint16_t titleVersion = 0;   // the installed title's version now
    uint16_t sourceVersion = 0;  // the running build's own (the release .cia's) version
    std::vector<std::string> ciaCandidates;  // files that may be the game's own .cia
};

struct MakerResult
{
    bool ok = false;
    std::string message;  // plain words: what happened, or what is wrong and what to do
    std::string iconSha, bannerSha;
    std::string source;      // the .cia the run used, once one was picked
    bool pastCheck = false;  // the .cia passed its check and the heavy steps began
};

MakerResult runMaker(const MakerJob& job, MakerHost& host);

// Which of the files is the game's own .cia for this title id and version (whole and unmodified
// in the way that matters: the right title and version, and a NoCrypto NCCH). Empty and a
// sentence in `why` when none is.
std::string pickSourceCia(const std::vector<std::string>& candidates, uint64_t titleId, uint16_t titleVersion,
                          std::string& why);

// A ByteSource over a file (stdio, so it works on the 3DS's SD card too).
class FileByteSource : public ByteSource
{
public:
    explicit FileByteSource(const std::string& path);
    ~FileByteSource() override;
    bool ok() const { return f_ != nullptr; }
    uint64_t size() override { return size_; }
    bool read(uint64_t off, void* dst, size_t n) override;

private:
    void* f_ = nullptr;
    uint64_t size_ = 0;
    uint64_t pos_ = 0;
};
}  // namespace bm
