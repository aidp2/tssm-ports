#include "iDesktopUpdateFiles.h"

#include <algorithm>
#include <fstream>
#include <system_error>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#ifdef __APPLE__
#include <stdio.h>
#endif
#endif

namespace DesktopUpdate
{
bool Regular(const fs::path& path)
{
    std::error_code error;
    return fs::is_regular_file(fs::symlink_status(path, error));
}

bool SafePath(const std::string& path)
{
    if (path.empty() || path.size() > 256 || path.front() == '/' || path.back() == '/')
    {
        return false;
    }
    size_t start = 0;
    while (start < path.size())
    {
        const size_t end = path.find('/', start);
        const auto part = path.substr(start, end - start);
        if (part.empty() || part == "." || part == ".." || part.back() == '.' || part.back() == ' ' ||
            part.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.- ()") !=
                std::string::npos)
        {
            return false;
        }
#ifdef _WIN32
        std::string base = part.substr(0, part.find('.'));
        while (!base.empty() && base.back() == ' ')
        {
            base.pop_back();
        }
        for (char& ch : base)
        {
            if (ch >= 'a' && ch <= 'z')
            {
                ch -= 'a' - 'A';
            }
        }
        if (base == "CON" || base == "PRN" || base == "AUX" || base == "NUL" ||
            (base.size() == 4 && base[3] >= '0' && base[3] <= '9' &&
             (base.compare(0, 3, "COM") == 0 || base.compare(0, 3, "LPT") == 0)))
        {
            return false;
        }
#endif
        if (end == std::string::npos)
        {
            return true;
        }
        start = end + 1;
    }
    return false;
}

bool ManagedFile(const std::string& path)
{
    if (!SafePath(path))
    {
        return false;
    }
#ifdef __APPLE__
    return path.compare(0, 9, "Contents/") == 0;
#else
    // Kept wide, so that a later release's new files go in too: what a package
    // may hold is in docs/DESKTOP-UPDATES.md ("What every release keeps"). The
    // player's own files beside the game (config.ini, mods/,
    // gamecontrollerdb.txt) are never among them.
    const auto ends = [&](const char* tail)
    {
        const size_t n = std::char_traits<char>::length(tail);
        return path.size() > n && path.compare(path.size() - n, n, tail) == 0;
    };
    const auto lower = [](std::string text)
    {
        for (char& ch : text)
        {
            if (ch >= 'A' && ch <= 'Z')
            {
                ch += 'a' - 'A';
            }
        }
        return text;
    };
    const size_t slash = path.find('/');
    if (slash == std::string::npos)
    {
        if (path == Program || path == Helper || path == Marker)
        {
            return true;
        }
        // A player's own, read from beside the game (iPadHostSDL.cpp).
        if (path == "gamecontrollerdb.txt")
        {
            return false;
        }
        // The texts, guides and the program's libraries.
        const std::string name = lower(path);
        for (const char* extension : {".txt", ".md", ".json"})
        {
            const size_t n = std::char_traits<char>::length(extension);
            if (name.size() > n && name.compare(name.size() - n, n, extension) == 0)
            {
                return true;
            }
        }
#ifdef _WIN32
        return ends(".dll") || ends(".bat");
#else
        return ends(".sh");
#endif
    }
    const std::string folder = path.substr(0, slash);
    if (path.find('/', slash + 1) != std::string::npos)
    {
        return false;
    }
    if (folder == "licenses")
    {
        return ends(".txt");
    }
#ifndef _WIN32
    // lib/libavcodec.so.63 and the like.
    if (folder == "lib")
    {
        return path.compare(slash + 1, 3, "lib") == 0 && path.find(".so", slash) != std::string::npos;
    }
#endif
    return false;
#endif
}

bool HasMarker(const fs::path& root)
{
    const auto marker = root / Marker;
    if (!Regular(marker))
    {
        return false;
    }
    std::ifstream input(marker);
    char bytes[64];
    if (!input.getline(bytes, sizeof(bytes)))
    {
        return false;
    }
    std::string line = bytes;
    if (!line.empty() && line.back() == '\r')
    {
        line.pop_back();
    }
    return line == MarkerText;
}

bool FlushFile(const fs::path& path)
{
#ifdef _WIN32
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        return false;
    }
    const bool flushed = FlushFileBuffers(file) != 0;
    CloseHandle(file);
    return flushed;
#else
    const int file = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (file < 0)
    {
        return false;
    }
    bool flushed = fsync(file) == 0;
#ifdef F_FULLFSYNC
    // fsync alone leaves it in the drive's own cache on a Mac.
    flushed = fcntl(file, F_FULLFSYNC) == 0 || flushed;
#endif
    close(file);
    return flushed;
#endif
}

namespace
{
// Over `to` when it is there, in one step. Both are on one volume.
void Move(const fs::path& from, const fs::path& to, std::error_code& error)
{
#ifdef _WIN32
    // A virus scanner can hold a file for a moment.
    for (int attempt = 0;; ++attempt)
    {
        error.clear();
        if (MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        {
            return;
        }
        error.assign(static_cast<int>(GetLastError()), std::system_category());
        if (attempt == 10 ||
            (error.value() != ERROR_SHARING_VIOLATION && error.value() != ERROR_ACCESS_DENIED))
        {
            return;
        }
        Sleep(100);
    }
#else
    fs::rename(from, to, error);
    if (!error)
    {
        FlushFile(to.parent_path());
    }
#endif
}

// Every regular file under `dir`, by its path there.
std::vector<fs::path> FilesIn(const fs::path& dir)
{
    std::vector<fs::path> files;
    std::error_code error;
    for (fs::recursive_directory_iterator it(dir, error), end; !error && it != end; it.increment(error))
    {
        if (!fs::is_directory(it->symlink_status()))
        {
            files.push_back(it->path().lexically_relative(dir));
        }
    }
    return files;
}
}

StageState ReadStage(const fs::path& stage)
{
    std::error_code error;
    if (!fs::is_directory(fs::symlink_status(stage, error)))
    {
        return StageState::None;
    }
    if (FilesIn(stage / "backup").empty())
    {
        return StageState::Leftover;
    }
    if (Regular(stage / UndoMark))
    {
        return StageState::Interrupted;
    }
    // The program is swapped last, so with nothing left to place it all went in.
    if (Regular(stage / "complete") || FilesIn(stage / "payload").empty())
    {
        return StageState::Installed;
    }
    return StageState::Interrupted;
}

bool StageLock::Take(const fs::path& stage)
{
    Release();
    const fs::path path = stage / "lock";
#ifdef _WIN32
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        return false;
    }
    handle = file;
#else
    const int file = open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (file < 0)
    {
        return false;
    }
    if (flock(file, LOCK_EX | LOCK_NB) != 0)
    {
        close(file);
        return false;
    }
    handle = file;
#endif
    return true;
}

void StageLock::Release()
{
#ifdef _WIN32
    if (handle)
    {
        CloseHandle(handle);
        handle = nullptr;
    }
#else
    if (handle >= 0)
    {
        close(handle);
        handle = -1;
    }
#endif
}

bool RestoreBackup(const fs::path& install, const fs::path& stage)
{
    const fs::path backup = stage / "backup";
    std::error_code ec;
#ifdef __APPLE__
    if (!fs::exists(install, ec) && fs::is_directory(backup / MacApp, ec))
    {
        fs::rename(backup / MacApp, install, ec);
        return !ec;
    }
    return false;
#else
    bool restored = true;
    // The program last, as it went in: with the old one back, all of it is.
    auto names = FilesIn(backup);
    std::stable_partition(names.begin(), names.end(), [](const fs::path& name) { return name != Program; });
    for (const auto& name : names)
    {
        if (!ManagedFile(name.generic_u8string()))
        {
            continue;
        }
        if (Regular(stage / "payload" / name))
        {
            // The new one never went in: the old one is still in its place.
            fs::remove(backup / name, ec);
            continue;
        }
        Move(backup / name, install / name, ec);
        if (ec)
        {
            // Windows keeps a library this process has loaded from being
            // replaced, but not from being moved away first.
            const fs::path aside = stage / "undone" / name;
            fs::create_directories(aside.parent_path(), ec);
            Move(install / name, aside, ec);
            Move(backup / name, install / name, ec);
            if (ec)
            {
                restored = false;
                std::error_code ignored;
                Move(aside, install / name, ignored);
            }
        }
    }
    return restored;
#endif
}

bool InstallFiles(const fs::path& install, const fs::path& stage, std::string& error)
{
    const fs::path payload = stage / "payload";
    const fs::path backup = stage / "backup";
    std::error_code ec;
#ifdef __APPLE__
    if (!HasMarker(install / "Contents/Resources") || !HasMarker(payload / "Contents/Resources") ||
        !fs::create_directory(backup, ec))
    {
        error = "The application or staged update is incomplete.";
        return false;
    }
    // One step where the disk can (APFS): there is always an application there.
    if (renamex_np(payload.c_str(), install.c_str(), RENAME_SWAP) == 0)
    {
        fs::rename(payload, backup / MacApp, ec);
        return true;
    }
    fs::rename(install, backup / MacApp, ec);
    if (ec)
    {
        error = "Could not move the installed application: " + ec.message();
        return false;
    }
    fs::rename(payload, install, ec);
    if (ec)
    {
        error = "Could not install the new application: " + ec.message();
        fs::rename(backup / MacApp, install, ec);
        if (ec)
        {
            error += ". Restore the application from the backup in .tssm-update.";
        }
        return false;
    }
    return true;
#else
    if (!HasMarker(install) || !HasMarker(payload) || !Regular(payload / Program))
    {
        error = "The installation or staged update is incomplete.";
        return false;
    }

    struct Change
    {
        fs::path name;
        bool saved = false;
        bool placed = false;
    };
    std::vector<Change> changes;
    for (const auto& entry : fs::recursive_directory_iterator(payload))
    {
        if (fs::is_directory(entry.symlink_status()))
        {
            continue;
        }
        const fs::path name = entry.path().lexically_relative(payload);
        if (!Regular(entry.path()) || !ManagedFile(name.generic_u8string()))
        {
            error = "The staged update contains an unexpected file.";
            return false;
        }
        changes.push_back({name});
    }

    // Check all destinations before moving anything. Package paths may only
    // cross the installation directory or its real lib/ and licenses/ folders.
    for (const auto& change : changes)
    {
        const fs::path dir = install / change.name.parent_path();
        auto status = fs::symlink_status(dir, ec);
        if (status.type() == fs::file_type::not_found)
        {
            ec.clear();
            fs::create_directory(dir, ec);
            status = fs::symlink_status(dir, ec);
        }
        if (ec || !fs::is_directory(status))
        {
            error = "An installation folder is missing, locked, or a link.";
            return false;
        }
        status = fs::symlink_status(install / change.name, ec);
        if (status.type() != fs::file_type::not_found && (ec || !fs::is_regular_file(status)))
        {
            error = "An update destination is not a regular file.";
            return false;
        }
    }

    if (!fs::create_directory(backup, ec))
    {
        error = "Could not create a backup folder for the update.";
        return false;
    }
    const auto fail = [&](const Change& change)
    {
        error = "Could not update " + change.name.generic_u8string() + " (error " +
                std::to_string(ec.value()) + "). Close every copy of the game, then try again.";
        bool restored = true;
        for (const auto& other : changes)
        {
            if (other.placed && !other.saved)
            {
                Move(install / other.name, payload / other.name, ec);
                restored = restored && !ec;
            }
        }
        if (!RestoreBackup(install, stage) || !restored)
        {
            error += " The original files are in the .tssm-update backup.";
        }
        return false;
    };

    // Copies of the files to be replaced, each named only once it is whole.
    for (auto& change : changes)
    {
        const fs::path target = install / change.name;
        if (!Regular(target))
        {
            continue;
        }
        const fs::path copy = stage / "copy";
        std::error_code ignored; // Windows does not rename over a read-only file
        fs::permissions(target, fs::perms::owner_write, fs::perm_options::add, ignored);
        fs::create_directories((backup / change.name).parent_path(), ec);
        if (!ec)
        {
            fs::copy_file(target, copy, fs::copy_options::overwrite_existing, ec);
        }
        if (!ec && !FlushFile(copy))
        {
            ec = std::make_error_code(std::errc::io_error);
        }
        if (!ec)
        {
            Move(copy, backup / change.name, ec);
        }
        if (ec)
        {
            return fail(change);
        }
        change.saved = true;
    }

    // Put the new executable in place only after the supporting files move.
    std::stable_partition(changes.begin(), changes.end(),
                          [](const Change& change) { return change.name != Program; });
    for (auto& change : changes)
    {
        Move(payload / change.name, install / change.name, ec);
        if (ec)
        {
            return fail(change);
        }
        change.placed = true;
    }
    return true;
#endif
}
}
