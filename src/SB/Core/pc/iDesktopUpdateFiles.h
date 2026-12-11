#ifndef IDESKTOPUPDATEFILES_H
#define IDESKTOPUPDATEFILES_H

#include <filesystem>
#include <atomic>
#include <string>
#include <vector>

struct iUpdateVersion;

namespace DesktopUpdate
{
namespace fs = std::filesystem;
inline constexpr const char* Stage = ".tssm-update";
inline constexpr const char* Marker = "tssm-update-package";
inline constexpr const char* MarkerText = "TSSM desktop update package 1";
inline constexpr const char* MacApp = "TSSM Dehydrated.app";
// In the update folder while tssm-update puts the old version back: until it
// is gone, the putting back is not finished.
inline constexpr const char* UndoMark = "undo";

#ifdef _WIN32
inline constexpr const char* Helper = "tssm-update.exe";
inline constexpr const char* Program = "tssm.exe";
#else
inline constexpr const char* Helper = "tssm-update";
inline constexpr const char* Program = "tssm";
#endif

bool Regular(const fs::path& path);
bool SafePath(const std::string& path);
bool ManagedFile(const std::string& path);
bool HasMarker(const fs::path& root);
// The verified archive's files for this system, in `payload`. On a failure the
// reason, when there are plain words for it, in `why`.
bool StageArchive(const fs::path& archive, const fs::path& payload, const iUpdateVersion& version,
                  const std::atomic<bool>& stop, std::string* why = nullptr);
// A program built for this system: Windows x64 or x86 as this one is, Linux
// x86-64, a Mac's.
bool ForThisSystem(const fs::path& program);
inline constexpr const char* WrongSystem = "The download is not for this system, so it was not installed.";

// On disk, whatever the system has cached.
bool FlushFile(const fs::path& path);

// Swaps the staged files in. Every file it replaces is first copied, whole, to
// stage/backup, and each swap is one rename over the old file: a file is the
// old one or the new one, never missing, and a power cut part way leaves what
// RestoreBackup needs. On a failure the old files are back.
bool InstallFiles(const fs::path& install, const fs::path& stage, std::string& error);

// Puts back the files InstallFiles replaced, the program last. False when one
// could not be.
bool RestoreBackup(const fs::path& install, const fs::path& stage);

// What an earlier run left in the update folder.
enum class StageState
{
    None,
    Leftover,    // nothing of the installation is in it
    Interrupted, // the swap, or putting the old files back, stopped part way: RestoreBackup
    Installed    // the new version is in, and the old one's files are kept
};
StageState ReadStage(const fs::path& stage);

// Who is using the update folder: the game from its download on, and the
// installer. Released when the process ends, however it ends.
class StageLock
{
public:
    ~StageLock() { Release(); }
    bool Take(const fs::path& stage);
    void Release();

private:
#ifdef _WIN32
    void* handle = nullptr;
#else
    int handle = -1;
#endif
};
}

#endif
