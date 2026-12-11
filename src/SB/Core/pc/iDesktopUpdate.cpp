#include "iDesktopUpdateFiles.h"
#include "iDesktopUpdate.h"
#include "iUpdate.h"

#include <SDL3/SDL.h>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <set>

#ifdef _WIN32
#if !defined(_M_X64) && !defined(_M_IX86) && !defined(__x86_64__) && !defined(__i386__)
#error The desktop release updater supports x86 and x64 Windows.
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace
{
using namespace DesktopUpdate;

std::string SystemTool(const char* name)
{
#ifdef _WIN32
    wchar_t path[32768];
    const UINT count = GetWindowsDirectoryW(path, static_cast<UINT>(std::size(path)));
    if (count == 0 || count >= std::size(path))
    {
        return {};
    }
    const fs::path windows(path);
    const std::string exe = std::string(name) + ".exe";
    // A 32-bit game on 64-bit Windows finds the native inbox tools here.
    const fs::path native = windows / "Sysnative" / exe;
    std::error_code error;
    return (fs::is_regular_file(native, error) ? native : windows / "System32" / exe).u8string();
#else
    return std::string("/usr/bin/") + name;
#endif
}

bool HaveTool(const char* name)
{
    const std::string path = SystemTool(name);
    std::error_code error;
    return !path.empty() && fs::is_regular_file(fs::u8path(path), error);
}

class Child
{
public:
    // `systemTool`: curl, tar or codesign, which get the system's libraries.
    explicit Child(const std::vector<std::string>& args, bool background = false,
                   const std::string& folder = {}, bool systemTool = true)
    {
        std::vector<const char*> argv;
        for (const auto& arg : args)
        {
            argv.push_back(arg.c_str());
        }
        argv.push_back(nullptr);
        const auto properties = SDL_CreateProperties();
        SDL_SetPointerProperty(properties, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, argv.data());
        SDL_SetBooleanProperty(properties, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, background);
        if (!folder.empty())
        {
            SDL_SetStringProperty(properties, SDL_PROP_PROCESS_CREATE_WORKING_DIRECTORY_STRING,
                                  folder.c_str());
        }
        SDL_SetNumberProperty(properties, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
        SDL_SetNumberProperty(properties, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER,
                              background ? SDL_PROCESS_STDIO_NULL : SDL_PROCESS_STDIO_APP);
        SDL_SetNumberProperty(properties, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_NULL);
        SDL_Environment* environment = nullptr;
#ifndef _WIN32
        // The game's own libraries (run.sh), or a launcher's such as Steam's
        // runtime, are not for /usr/bin's programs.
        if (systemTool)
        {
            environment = SDL_CreateEnvironment(true);
            if (environment)
            {
                SDL_UnsetEnvironmentVariable(environment, "LD_LIBRARY_PATH");
                SDL_UnsetEnvironmentVariable(environment, "LD_PRELOAD");
                SDL_UnsetEnvironmentVariable(environment, "DYLD_LIBRARY_PATH");
                SDL_UnsetEnvironmentVariable(environment, "DYLD_INSERT_LIBRARIES");
                SDL_SetPointerProperty(properties, SDL_PROP_PROCESS_CREATE_ENVIRONMENT_POINTER, environment);
            }
        }
#else
        (void)systemTool;
#endif
        process = SDL_CreateProcessWithProperties(properties);
        SDL_DestroyProperties(properties);
        if (environment)
        {
            SDL_DestroyEnvironment(environment);
        }
        if (process && !background)
        {
            out = SDL_GetProcessOutput(process);
        }
        detached = background;
    }

    ~Child()
    {
        if (process)
        {
            if (!detached && !SDL_WaitProcess(process, false, nullptr))
            {
                SDL_KillProcess(process, true);
                SDL_WaitProcess(process, true, nullptr);
            }
            SDL_DestroyProcess(process);
        }
    }

    Child(const Child&) = delete;
    Child& operator=(const Child&) = delete;

    iUpdateNet Read(void* data, size_t size, size_t* got, int timeout, iUpdateSink* sink = nullptr,
                    const std::atomic<bool>* stop = nullptr)
    {
        *got = 0;
        if (!out)
        {
            return IUPDATE_NET_CONNECT;
        }

        const Uint64 deadline = SDL_GetTicks() + timeout;
        for (;;)
        {
            if ((sink && sink->Cancelled()) || (stop && stop->load()))
            {
                return IUPDATE_NET_CANCELLED;
            }
            *got = SDL_ReadIO(out, data, size);
            if (*got != 0)
            {
                return IUPDATE_NET_OK;
            }
            int code = 0;
            if (SDL_WaitProcess(process, false, &code))
            {
                exitCode = code;
                // The child can close stdout between the read and the wait.
                *got = SDL_ReadIO(out, data, size);
                if (*got != 0 || code == 0)
                {
                    return IUPDATE_NET_OK;
                }
                switch (code)
                {
                case 6: return IUPDATE_NET_DNS;
                case 7: return IUPDATE_NET_CONNECT;
                case 28: return IUPDATE_NET_TIMEOUT;
                case 35: return IUPDATE_NET_TLS;
                case 60: return IUPDATE_NET_CERT;
                default: return IUPDATE_NET_LOST;
                }
            }
            if (SDL_GetTicks() >= deadline)
            {
                return IUPDATE_NET_TIMEOUT;
            }
            SDL_Delay(20);
        }
    }

    bool Started() const { return process != nullptr; }
    // How it ended, once Read has seen it end; -1 before.
    int ExitCode() const { return exitCode; }

private:
    SDL_Process* process = nullptr;
    SDL_IOStream* out = nullptr;
    bool detached = false;
    int exitCode = -1;
};

#ifdef TSSM_DESKTOP_UPDATE_TEST
// A test build only (CMake TSSM_DESKTOP_UPDATE_TEST, never a release): with
// TSSM_UPDATE_TEST_SERVER=http://127.0.0.1:<port>, https://<host><path> is
// asked of that server as /<host><path> (tools/desktop/update_server.py).
std::string TestServer()
{
    const char* server = getenv("TSSM_UPDATE_TEST_SERVER");
    return server && strncmp(server, "http://127.0.0.1:", 17) == 0 ? server : "";
}
#else
std::string TestServer() { return {}; }
#endif

std::string RequestUrl(const iUpdateRequest& req)
{
    const std::string server = TestServer();
    return (server.empty() ? std::string("https://") : server + "/") + req.host + req.path;
}

std::vector<std::string> CurlArgs(const iUpdateRequest& req, bool revokeBestEffort)
{
    std::vector<std::string> args = {SystemTool("curl"), "-q", "--silent", "--http1.1", "--globoff", "--raw",
                                     "--include", "--suppress-connect-headers", "--proto",
                                     TestServer().empty() ? "=https" : "=http",
                                     "--connect-timeout", "20", "--speed-limit", "1", "--speed-time", "20",
                                     "--user-agent", kUpdateUserAgent,
                                     "--header", std::string("Accept: ") + req.accept,
                                     "--header", "Accept-Encoding: identity",
                                     "--header", "Connection: close"};
    if (revokeBestEffort)
    {
        args.push_back("--ssl-revoke-best-effort");
    }
    args.push_back("--url");
    args.push_back(RequestUrl(req));
    return args;
}

class CurlStream : public iUpdateStream
{
public:
    CurlStream(const iUpdateRequest& req, iUpdateSink* sink, bool revokeBestEffort = false)
        : request(req), sink(sink), curl(CurlArgs(req, revokeBestEffort))
    {
    }

    // curl writes the request itself. The shared HTTP reader handles the
    // headers and body curl emits in raw mode, including chunked framing.
    iUpdateNet Write(const void*, size_t) override { return IUPDATE_NET_OK; }
    iUpdateNet Read(void* data, size_t size, size_t* got) override
    {
        const iUpdateNet net = curl.Read(data, size, got, request.timeoutMs, sink);
        received = received || *got != 0;
        return net;
    }

    bool Received() const { return received; }
    int ExitCode() const { return curl.ExitCode(); }

private:
    iUpdateRequest request;
    iUpdateSink* sink;
    Child curl;
    bool received = false;
};

std::string ArchivePrefix(const iUpdateVersion& version, const char* platform)
{
    char text[64];
    iUpdateFormatVersion(version, text, sizeof(text));
    return std::string(kUpdateAssetPrefix) + text + platform;
}

// Windows' own tar reads its arguments in the PC's code page, which cannot
// spell every folder's name: it runs in the archive's folder and gets the bare
// name.
#ifdef _WIN32
std::string TarFolder(const fs::path& archive) { return archive.parent_path().u8string(); }
std::string TarName(const fs::path& archive) { return archive.filename().u8string(); }
#else
std::string TarFolder(const fs::path&) { return {}; }
std::string TarName(const fs::path& archive) { return archive.u8string(); }
#endif

// The archive's entries, one a line: their names, or with `verbose` the long
// form, whose first letter is the entry's type ('-' a file, 'l' a symbolic
// link, 'h' a hard link, 'd' a folder).
bool ReadIndex(const fs::path& archive, std::vector<std::string>& lines, bool verbose,
               const std::atomic<bool>& stop)
{
    Child tar({SystemTool("tar"), verbose ? "-tvf" : "-tf", TarName(archive)}, false, TarFolder(archive));
    std::string listing;
    std::array<char, 4096> buffer;
    for (;;)
    {
        size_t got;
        if (tar.Read(buffer.data(), buffer.size(), &got, kUpdateTimeoutMs, nullptr, &stop) != IUPDATE_NET_OK ||
            listing.size() + got > (verbose ? 512 : 128) * 1024)
        {
            return false;
        }
        if (got == 0)
        {
            break;
        }
        listing.append(buffer.data(), got);
    }
    for (size_t pos = 0; pos < listing.size();)
    {
        const auto eol = listing.find('\n', pos);
        std::string line = listing.substr(pos, eol - pos);
        pos = eol == std::string::npos ? listing.size() : eol + 1;
        if (!line.empty() && line.back() == '\r')
        {
            line.pop_back();
        }
        lines.push_back(std::move(line));
    }
    return true;
}

std::string Lower(std::string value)
{
    for (char& ch : value)
    {
        if (ch >= 'A' && ch <= 'Z')
        {
            ch += 'a' - 'A';
        }
    }
    return value;
}

// The name as tar matches it: a "./" part, an empty one and a '/' at the end
// do not count.
std::string Clean(const std::string& member)
{
    std::string clean;
    size_t start = 0;
    while (start <= member.size())
    {
        size_t end = member.find('/', start);
        if (end == std::string::npos)
        {
            end = member.size();
        }
        const std::string part = member.substr(start, end - start);
        if (!part.empty() && part != ".")
        {
            if (!clean.empty())
            {
                clean += '/';
            }
            clean += part;
        }
        start = end + 1;
    }
    return clean;
}

// `empty`: whether the file may have no bytes (a text may; a program may not).
bool StageMember(const fs::path& archive, const std::string& member, const fs::path& target, bool empty,
                 uint64_t& total, const std::atomic<bool>& stop)
{
    fs::create_directories(target.parent_path());
    // Stream a single exact member. tar never gets an extraction directory
    // and never picks the filesystem name, type, times, or permissions.
    Child tar({SystemTool("tar"), "-xOf", TarName(archive), "--", member}, false, TarFolder(archive));
    std::ofstream output(target, std::ios::binary | std::ios::trunc);
    if (!output)
    {
        return false;
    }
    std::array<char, 32768> buffer;
    for (;;)
    {
        size_t got;
        if (tar.Read(buffer.data(), buffer.size(), &got, kUpdateTimeoutMs, nullptr, &stop) != IUPDATE_NET_OK ||
            total + got > 256ull * 1024 * 1024)
        {
            return false;
        }
        if (got == 0)
        {
            output.close();
            if (!output || (!empty && fs::file_size(target) == 0) || !FlushFile(target))
            {
                return false;
            }
#ifndef _WIN32
            const std::string file = target.filename().string();
            if (file == Program || file == Helper || target.extension() == ".sh" ||
                target.extension() == ".dylib" || target.parent_path().filename() == "lib")
            {
                fs::permissions(target, fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec,
                                fs::perm_options::add);
            }
#endif
            return true;
        }
        total += got;
        output.write(buffer.data(), static_cast<std::streamsize>(got));
        if (!output)
        {
            return false;
        }
    }
}

#ifdef __APPLE__
bool SignedBundle(const fs::path& app)
{
    Child codesign({"/usr/bin/codesign", "--verify", "--strict", "--deep", app.u8string()});
    std::array<char, 4096> buffer;
    size_t got;
    do
    {
        if (codesign.Read(buffer.data(), buffer.size(), &got, kUpdateTimeoutMs) != IUPDATE_NET_OK)
        {
            return false;
        }
    } while (got != 0);
    return true;
}
#endif

} // namespace

bool DesktopUpdate::ForThisSystem(const fs::path& program)
{
    std::ifstream input(program, std::ios::binary);
    unsigned char head[64] = {};
    if (!input.read(reinterpret_cast<char*>(head), sizeof(head)))
    {
        return false;
    }
#ifdef _WIN32
    // MZ, then the PE header's machine: x64 or x86, as this program is.
    if (head[0] != 'M' || head[1] != 'Z')
    {
        return false;
    }
    const uint32_t at = head[0x3c] | head[0x3d] << 8 | head[0x3e] << 16 | static_cast<uint32_t>(head[0x3f]) << 24;
    unsigned char pe[6] = {};
    if (at > 64 * 1024 || !input.seekg(at) || !input.read(reinterpret_cast<char*>(pe), sizeof(pe)))
    {
        return false;
    }
    const unsigned machine = pe[4] | pe[5] << 8;
    return pe[0] == 'P' && pe[1] == 'E' && pe[2] == 0 && pe[3] == 0 &&
           machine == (sizeof(void*) == 8 ? 0x8664u : 0x14cu);
#elif defined(__APPLE__)
    // Universal (cafebabe) or this machine's alone; the signature check does the rest.
    const uint32_t magic = static_cast<uint32_t>(head[0]) << 24 | head[1] << 16 | head[2] << 8 | head[3];
    return magic == 0xcafebabeu || magic == 0xcffaedfeu;
#else
    // ELF, 64-bit, little-endian, x86-64.
    return head[0] == 0x7f && head[1] == 'E' && head[2] == 'L' && head[3] == 'F' && head[4] == 2 &&
           head[5] == 1 && (head[18] | head[19] << 8) == 62;
#endif
}

bool DesktopUpdate::StageArchive(const fs::path& archive, const fs::path& payload, const iUpdateVersion& version,
                                 const std::atomic<bool>& stop, std::string* why)
{
    std::vector<std::string> entries;
    std::vector<std::string> details;
    if (!ReadIndex(archive, entries, false, stop) || !ReadIndex(archive, details, true, stop) ||
        entries.size() != details.size())
    {
        return false;
    }
#ifdef _WIN32
    (void)version;
    const std::string prefix;
#elif defined(__APPLE__)
    const std::string prefix = ArchivePrefix(version, "-macOS/") + MacApp + "/";
#else
    const std::string prefix = ArchivePrefix(version, "-Linux-x86_64/");
#endif

    // tar -x takes every entry whose name is the member's, "./" or not, and
    // every entry under it: how many each name stands for.
    std::map<std::string, int> uses;
    for (const auto& entry : entries)
    {
        const std::string key = Lower(Clean(entry));
        ++uses[key];
        for (size_t slash = key.find('/'); slash != std::string::npos; slash = key.find('/', slash + 1))
        {
            ++uses[key.substr(0, slash)];
        }
    }

    std::vector<std::pair<std::string, std::string>> members; // as in the archive, as installed
    std::set<std::string> names;
    for (size_t i = 0; i < entries.size(); ++i)
    {
        const std::string& member = entries[i];
        const std::string clean = Clean(member);
        // Folders are made as their files need them.
        if (member.empty() || member.front() == '/' || member.back() == '/' || details[i].compare(0, 1, "d") == 0 ||
            clean.compare(0, prefix.size(), prefix) != 0)
        {
            continue;
        }
        std::string name = clean.substr(prefix.size());
        if (!ManagedFile(name))
        {
            continue;
        }
        // The only entry by its name, and a file: a link's bytes would be
        // its target's name, or nothing.
        const std::string& line = details[i];
        const std::string tail = " " + member;
        if (uses[Lower(clean)] != 1 || line.empty() || line[0] != '-' || line.size() <= tail.size() ||
            line.compare(line.size() - tail.size(), tail.size(), tail) != 0)
        {
            return false;
        }
        if (!names.insert(Lower(name)).second || members.size() >= 128)
        {
            return false;
        }
        members.emplace_back(member, std::move(name));
    }

#ifdef __APPLE__
    const std::string executable = "Contents/MacOS/tssm";
    const std::string helper = std::string("Contents/MacOS/") + Helper;
    const fs::path markerRoot = payload / "Contents/Resources";
    const std::string marker = Lower(std::string("Contents/Resources/") + Marker);
    if (names.count("contents/info.plist") != 1 || names.count("contents/_codesignature/coderesources") != 1)
    {
        return false;
    }
#else
    const std::string executable = Program;
    const std::string helper = Helper;
    const fs::path markerRoot = payload;
    const std::string marker = Marker;
    // Which libraries the program needs is the package's own business: a
    // later release can drop or add one (docs/DESKTOP-UPDATES.md).
#ifndef _WIN32
    if (names.count("run.sh") != 1)
    {
        return false;
    }
#endif
#endif
    if (names.count(Lower(executable)) != 1 || names.count(Lower(helper)) != 1 || names.count(marker) != 1)
    {
        return false;
    }
    uint64_t total = 0;
    for (const auto& member : members)
    {
        const std::string key = Lower(member.second);
        const bool empty = key != Lower(executable) && key != Lower(helper) && key != marker;
        if (!StageMember(archive, member.first, payload / member.second, empty, total, stop))
        {
            return false;
        }
    }
    if (!HasMarker(markerRoot) || !Regular(payload / executable) || !Regular(payload / helper))
    {
        return false;
    }
    if (!ForThisSystem(payload / executable) || !ForThisSystem(payload / helper))
    {
        if (why)
        {
            *why = WrongSystem;
        }
        return false;
    }
#ifdef __APPLE__
    return SignedBundle(payload);
#else
    return true;
#endif
}

namespace
{
// Whether this process can make and remove files in `dir`.
bool Writable(const fs::path& dir)
{
#ifdef _WIN32
    HANDLE probe = CreateFileW((dir / ".tssm-update-check").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                               FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (probe == INVALID_HANDLE_VALUE)
    {
        return false;
    }
    CloseHandle(probe);
    return true;
#else
    return access(dir.c_str(), W_OK | X_OK) == 0;
#endif
}

fs::path InstallRoot()
{
    const char* base = SDL_GetBasePath();
    if (!base)
    {
        return {};
    }
    auto path = fs::u8path(base);
    if (path.filename().empty())
    {
        path = path.parent_path();
    }
#ifdef __APPLE__
    if (path.filename() != "Resources" || path.parent_path().filename() != "Contents")
    {
        return {};
    }
    path = path.parent_path().parent_path();
#endif
    return path;
}

class DesktopPlatform final : public iUpdatePlatform
{
public:
    DesktopPlatform() : install(InstallRoot())
    {
        if (install.empty())
        {
            return;
        }
#ifdef __APPLE__
        stage = install.parent_path() / Stage;
        markerRoot = install / "Contents/Resources";
        installedHelper = install / "Contents/MacOS" / Helper;
#else
        stage = install / Stage;
        markerRoot = install;
        installedHelper = install / Helper;
#endif
        result = Recover();
        if (!result.empty())
        {
            printf("tssm: desktop update: %s\n", result.c_str());
        }
    }

    const char* AssetSuffix() override
    {
#ifdef _WIN32
        return sizeof(void*) == 8 ? "-Windows-x64.zip" : "-Windows-x86.zip";
#elif defined(__APPLE__)
        return "-macOS.zip";
#else
        return "-Linux-x86_64.tar.gz";
#endif
    }

    iUpdateNet Get(const iUpdateRequest& req, iUpdateSink* sink, char* detail, size_t detailSize) override
    {
        if (!HaveTool("curl"))
        {
            snprintf(detail, detailSize, "no %s", SystemTool("curl").c_str());
            return IUPDATE_NET_NO_CLIENT;
        }
        CurlStream stream(req, sink);
        const iUpdateNet net = iUpdateHttpGet(&stream, req, sink, detail, detailSize);
#ifdef _WIN32
        // Windows' curl (Schannel) refuses a certificate whose revocation it
        // cannot look up: an antivirus's HTTPS scanning, or a network that
        // blocks the lookup. Once more without insisting on the lookup; a
        // revoked certificate is still refused. curl before 7.70 does not
        // know the option and ends with 2: the first answer stands.
        if (net == IUPDATE_NET_TLS && !stream.Received())
        {
            char again[256];
            again[0] = '\0';
            CurlStream retry(req, sink, true);
            const iUpdateNet second = iUpdateHttpGet(&retry, req, sink, again, sizeof(again));
            if (retry.ExitCode() != 2 || retry.Received())
            {
                snprintf(detail, detailSize, "%s", again);
                return second;
            }
        }
#endif
        return net;
    }

    bool InstallAllowed(char* why, size_t size) override
    {
#ifdef TSSM_UPDATE_KEEP_OWN_BUILD
        snprintf(why, size, "Use your own build recipe to keep this copy's name and icon.");
        return false;
#endif
        if (install.empty() || !HasMarker(markerRoot) || !Regular(installedHelper))
        {
            snprintf(why, size, "Install updates from an official desktop package in a writable folder.");
            return false;
        }
        if (!HaveTool("tar"))
        {
            snprintf(why, size, "This system has no tar program, which installing updates needs. Download "
                                "the new version from the Releases page.");
            return false;
        }
        // Told now, before a download: the installer could not finish here.
        if (!Writable(stage.parent_path()))
        {
#ifdef _WIN32
            snprintf(why, size, "This copy is in a folder the game cannot change, such as Program Files. "
                                "Move the game's folder somewhere of your own, such as Documents, and update "
                                "from there, or download the new version from the Releases page.");
#elif defined(__APPLE__)
            snprintf(why, size, "This app is in a folder the game cannot change. Move it to Applications, "
                                "open it from there and update again, or download the new version from the "
                                "Releases page.");
#else
            snprintf(why, size, "This copy is in a folder the game cannot change. Move the game's folder "
                                "somewhere of your own and update from there, or download the new version "
                                "from the Releases page.");
#endif
            return false;
        }
        return true;
    }

    bool DownloadPath(char* out, size_t size, char* why, size_t whySize) override
    {
        if (!ownsStage)
        {
            Recover();
        }
        if (ownsStage)
        {
            RemoveStage();
        }
        std::error_code error;
        if (!fs::create_directory(stage, error))
        {
            snprintf(why, whySize, "Could not open the update folder (.tssm-update). Check the folder's "
                                   "permissions, and that no other copy of the game is updating.");
            return false;
        }
#ifndef _WIN32
        fs::permissions(stage, fs::perms::owner_all, fs::perm_options::replace, error);
        if (error)
        {
            fs::remove(stage, error);
            snprintf(why, whySize, "Could not make the update folder private.");
            return false;
        }
#endif
        if (!lock.Take(stage))
        {
            snprintf(why, whySize, "Could not open the update folder.");
            return false;
        }
        ownsStage = true;
        const std::string path = (stage / "download").u8string();
        if (path.size() >= size)
        {
            snprintf(why, whySize, "The installation path is too long.");
            return false;
        }
        memcpy(out, path.c_str(), path.size() + 1);
        return true;
    }

    bool Install(const char* path, const iUpdateVersion& version, char* why, size_t size) override
    {
        try
        {
#ifdef __APPLE__
            if (!SignedBundle(install))
            {
                snprintf(why, size, "This application bundle has been modified. Update your copy manually.");
                return false;
            }
#endif
            std::string reason;
            if (StageArchive(fs::u8path(path), stage / "payload", version, stopping, &reason))
            {
                staged = true;
                return true;
            }
            snprintf(why, size, "%s", reason.empty() ? "The download could not be unpacked, so it was not "
                                                       "installed. Nothing was changed."
                                                     : reason.c_str());
        }
        catch (const std::exception& error)
        {
            snprintf(why, size, "Could not stage the update: %s", error.what());
        }
        return false;
    }

    bool CanRestart() override { return staged && !launched; }
    bool InstallsOnRestart() override { return true; }

    bool PrepareRestart() override { return StartHelper(true); }

    void Stop() override { stopping = true; }

    const char* Result() const { return result.c_str(); }

    // The game is ending; `played`: the normal way, after running.
    void Cleanup(bool played)
    {
        if (staged && !launched)
        {
            // Quit without Restart now: the update goes in all the same.
            StartHelper(false);
        }
        if (ownsStage && !launched && (played || !updated))
        {
            RemoveStage();
        }
    }

private:
    // What an earlier run or the installer left in the update folder: the game
    // can have been ended at any point of an update. What to tell the player.
    std::string Recover()
    {
        const StageState state = ReadStage(stage);
        if (state == StageState::None || !lock.Take(stage))
        {
            return {};
        }
        ownsStage = true;
        if (state == StageState::Installed)
        {
            // The old files stay until the new version has ended a run
            // normally: tssm-update can put them back (Cleanup).
            updated = true;
            printf("tssm: desktop update: the new version is in\n");
            return {};
        }
        std::string line;
        if (state == StageState::Interrupted)
        {
            // tssm-update was putting the old version back.
            const bool undo = Regular(stage / UndoMark);
            if (!RestoreBackup(install, stage))
            {
                lock.Release();
                ownsStage = false;
                return undo ? "Putting the old version back stopped part way and could not be finished. "
                              "Close the game and run tssm-update in its folder."
                            : "The last update stopped part way and the old files could not be put back. "
                              "Close the game and run tssm-update in its folder.";
            }
            if (undo)
            {
                RemoveStage();
                return "Putting the old version back stopped part way. It is finished now: restart the "
                       "game to play the old version.";
            }
            line = "It stopped part way, and the old files were put back.";
        }
        else
        {
            std::ifstream input(stage / "result.txt");
            std::getline(input, line);
        }
        RemoveStage();
        return line.empty() ? line : "The update was not installed. " + line;
    }

    void RemoveStage()
    {
        staged = false;
        updated = false;
        std::error_code error;
        // The Windows helper can still be exiting while the new game starts.
        for (int attempt = 0; attempt < 20; ++attempt)
        {
            fs::remove(stage / Helper, error);
            if (!error)
            {
                break;
            }
            SDL_Delay(25);
        }
        // Everything but the lock while it is held: a helper still waiting
        // for it then finds nothing to install, never half a folder.
        const bool helperGone = !error;
        if (helperGone)
        {
            std::vector<fs::path> entries;
            for (fs::directory_iterator it(stage, error), end; !error && it != end; it.increment(error))
            {
                if (it->path().filename() != "lock")
                {
                    entries.push_back(it->path());
                }
            }
            for (const auto& entry : entries)
            {
                fs::remove_all(entry, error);
            }
        }
        lock.Release();
        ownsStage = false;
        if (helperGone)
        {
            fs::remove_all(stage, error);
        }
    }

    bool StartHelper(bool relaunch)
    {
        const fs::path helper = stage / Helper;
        std::error_code error;
        fs::copy_file(installedHelper, helper, fs::copy_options::overwrite_existing, error);
        if (error)
        {
            return false;
        }
#ifdef _WIN32
        const auto pid = GetCurrentProcessId();
#else
        const auto pid = getpid();
#endif
        std::vector<std::string> args = {helper.u8string(), install.u8string(), std::to_string(pid)};
        if (!relaunch)
        {
            args.push_back("quit");
        }
        // Not a system tool: it starts the game again with the game's own surroundings.
        Child child(args, true, {}, false);
        launched = child.Started();
        return launched;
    }

    fs::path install;
    fs::path stage;
    fs::path markerRoot;
    fs::path installedHelper;
    std::atomic<bool> stopping{false};
    StageLock lock;
    std::string result;
    bool ownsStage = false;
    bool updated = false;
    bool staged = false;
    bool launched = false;
};

std::unique_ptr<DesktopPlatform> platform;
}

iUpdatePlatform* iUpdateCreatePlatform()
{
    const char* launcher = getenv("RECOMPLAUNCHER");
    const char* localGuest = getenv("TSSM_LOCAL_COOP");
    if ((launcher && *launcher && strcmp(launcher, "0") != 0) ||
        (localGuest && *localGuest && strcmp(localGuest, "0") != 0))
    {
        return nullptr;
    }
    try
    {
        platform = std::make_unique<DesktopPlatform>();
        return platform.get();
    }
    catch (const std::exception& error)
    {
        printf("tssm: could not initialize desktop updates: %s\n", error.what());
        return nullptr;
    }
}

void iDesktopUpdateShutdown(bool played)
{
    iUpdateShutdown();
    if (platform)
    {
        platform->Cleanup(played);
    }
}

const char* iDesktopUpdateResult()
{
    return platform ? platform->Result() : "";
}

FILE* iDesktopUpdateOpen(const char* path, const char* mode)
{
#ifdef _WIN32
    return _wfopen(fs::u8path(path).c_str(), *mode == 'r' ? L"rb" : L"wb");
#else
    return fopen(path, mode);
#endif
}

void iDesktopUpdateRemove(const char* path)
{
    std::error_code error;
    fs::remove(fs::u8path(path), error);
}
