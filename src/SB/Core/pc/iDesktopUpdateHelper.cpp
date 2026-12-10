// Standalone so the game and its libraries can be replaced after they exit.
#include "iDesktopUpdateFiles.h"

#include <chrono>
#include <cstdlib>
#include <fstream>
#include <thread>
#include <cwchar>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <cerrno>
#include <signal.h>
#include <spawn.h>
#include <unistd.h>
extern char** environ;
#endif

namespace
{
using namespace DesktopUpdate;

bool WaitForGame(unsigned long pid)
{
#ifdef _WIN32
    HANDLE game = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(pid));
    if (!game)
    {
        return GetLastError() == ERROR_INVALID_PARAMETER;
    }
    const bool exited = WaitForSingleObject(game, 60000) == WAIT_OBJECT_0;
    CloseHandle(game);
    return exited;
#else
    for (int i = 0; i < 600; ++i)
    {
        if (kill(static_cast<pid_t>(pid), 0) != 0)
        {
            return errno == ESRCH;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    return false;
#endif
}

bool Launch(const fs::path& program)
{
#ifdef _WIN32
    std::wstring command = L"\"" + program.wstring() + L"\"";
    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process = {};
    if (!CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, FALSE,
                        0, nullptr, nullptr, &startup, &process))
    {
        return false;
    }
    CloseHandle(process.hProcess);
    CloseHandle(process.hThread);
    return true;
#else
    std::string command = program.string();
    char* args[] = {command.data(), nullptr};
    pid_t process;
    return posix_spawn(&process, program.c_str(), nullptr, nullptr, args, environ) == 0;
#endif
}

int Apply(const fs::path& helper, const fs::path& install, unsigned long pid)
{
    const fs::path stage = helper.parent_path();
    if (stage.filename() != Stage ||
#ifdef __APPLE__
        install.extension() != ".app" || install.parent_path() != stage.parent_path() ||
#else
        install != stage.parent_path() ||
#endif
        !pid)
    {
        return 1;
    }
    std::ofstream log(stage / "result.txt");
    if (!log)
    {
        return 1;
    }
    if (!WaitForGame(pid))
    {
        log << "The previous game process did not close. No files were installed.\n";
        return 1;
    }
    std::string error;
    try
    {
        const fs::path workingDirectory = fs::current_path();
#ifdef __APPLE__
        const fs::path program = install / "Contents/MacOS/tssm";
#elif defined(_WIN32)
        const fs::path program = install / Program;
#else
        const fs::path program = install / "run.sh";
#endif
        if (!InstallFiles(install, stage, error))
        {
            log << error << '\n';
            log.close();
            // An empty backup means moves were rolled back. The old game can
            // start again and clear the staging folder after showing the result.
            std::error_code ec;
            const fs::path backup = stage / "backup";
            bool stillHasBackup = fs::exists(backup, ec);
            if (stillHasBackup && !ec)
            {
                stillHasBackup = false;
                for (const auto& entry : fs::recursive_directory_iterator(backup))
                {
                    if (!entry.is_directory())
                    {
                        stillHasBackup = true;
                        break;
                    }
                }
            }
            if (!ec && !stillHasBackup && Regular(program))
            {
                std::ofstream(stage / "complete").close();
            }
            return 1;
        }
        log << "The desktop update was installed.\n";
        log.close();
        std::ofstream(stage / "complete").close();
        std::error_code ec;
        fs::current_path(workingDirectory, ec);
        if (!Launch(program))
        {
            std::ofstream(stage / "result.txt", std::ios::app) << "Open the game again to play.\n";
            return 1;
        }
    }
    catch (const std::exception& exception)
    {
        log << exception.what() << '\n';
        return 1;
    }
    return 0;
}
}

#ifdef _WIN32
int wmain(int argc, wchar_t** argv)
{
    if (argc != 3)
    {
        return 1;
    }
    return Apply(fs::path(argv[0]), fs::path(argv[1]), std::wcstoul(argv[2], nullptr, 10));
}
#else
int main(int argc, char** argv)
{
    if (argc != 3)
    {
        return 1;
    }
    return Apply(fs::path(argv[0]), fs::path(argv[1]), std::strtoul(argv[2], nullptr, 10));
}
#endif
