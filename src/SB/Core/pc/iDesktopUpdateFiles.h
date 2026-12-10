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
bool StageArchive(const fs::path& archive, const fs::path& payload, const iUpdateVersion& version,
                  const std::atomic<bool>& stop);
bool InstallFiles(const fs::path& install, const fs::path& stage, std::string& error);
}

#endif
