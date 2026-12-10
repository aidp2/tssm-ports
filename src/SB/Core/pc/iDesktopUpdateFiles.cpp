#include "iDesktopUpdateFiles.h"

#include <algorithm>
#include <fstream>
#include <system_error>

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
    if (path == Program || path == Helper || path == Marker || path == "recomplauncher.json" ||
        path == "README.txt" || path == "LEGAL-NOTICE.md" || path == "THIRD-PARTY-NOTICES.txt")
    {
        return true;
    }
    if (path.compare(0, 9, "licenses/") == 0 && path.find('/', 9) == std::string::npos)
    {
        return path.size() > 13 && path.compare(path.size() - 4, 4, ".txt") == 0;
    }
#ifdef _WIN32
    if (path == "HOSTING.txt" || path == "JOINING.txt" || path == "LAN.txt" || path == "Local co-op.bat")
    {
        return true;
    }
    constexpr const char* libraries[] = {"avcodec-", "avformat-", "avutil-", "swresample-", "swscale-"};
    const std::string extension = ".dll";
    if (path.size() < extension.size() || path.compare(path.size() - extension.size(), extension.size(), extension) != 0)
    {
        return false;
    }
#else
    if (path == "run.sh")
    {
        return true;
    }
    constexpr const char* libraries[] = {"lib/libavcodec.so.", "lib/libavformat.so.", "lib/libavutil.so.",
                                         "lib/libswresample.so.", "lib/libswscale.so."};
    const std::string extension;
#endif
    for (const char* library : libraries)
    {
        if (path.compare(0, std::char_traits<char>::length(library), library) == 0)
        {
            const size_t start = std::char_traits<char>::length(library);
            const std::string version = path.substr(start, path.size() - start - extension.size());
            return !version.empty() && version.find_first_not_of("0123456789") == std::string::npos;
        }
    }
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
    // Put the new executable in place only after the supporting files move.
    std::stable_partition(changes.begin(), changes.end(),
                          [](const Change& change) { return change.name != Program; });
    for (auto& change : changes)
    {
        const fs::path target = install / change.name;
        if (Regular(target))
        {
            fs::create_directories((backup / change.name).parent_path(), ec);
            if (!ec)
            {
                fs::rename(target, backup / change.name, ec);
                change.saved = !ec;
            }
        }
        if (!ec)
        {
            fs::rename(payload / change.name, target, ec);
            change.placed = !ec;
        }
        if (ec)
        {
            error = "Could not update " + change.name.generic_u8string() + ": " + ec.message();
            bool restored = true;
            for (auto it = changes.rbegin(); it != changes.rend(); ++it)
            {
                const fs::path dest = install / it->name;
                if (it->placed)
                {
                    fs::rename(dest, payload / it->name, ec);
                    restored = restored && !ec;
                }
                if (it->saved)
                {
                    fs::rename(backup / it->name, dest, ec);
                    restored = restored && !ec;
                }
            }
            if (!restored)
            {
                error += ". The original files are in the .tssm-update backup.";
            }
            return false;
        }
    }
    return true;
#endif
}
}
