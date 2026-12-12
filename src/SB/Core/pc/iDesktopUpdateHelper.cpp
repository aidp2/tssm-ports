// Standalone so the game and its libraries can be replaced after they exit.
//   tssm-update <install> <pid>        when the game ends: install, start the game
//   tssm-update <install> <pid> quit   when the game ends: install
//   tssm-update                        run by the player: put the old version back
#include "iDesktopUpdateFiles.h"

#include <chrono>
#include <cstdlib>
#include <cstdio>
#include <fstream>
#include <iostream>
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

fs::path ProgramIn(const fs::path& install)
{
#ifdef __APPLE__
    return install / "Contents/MacOS/tssm";
#elif defined(_WIN32)
    return install / Program;
#else
    return install / "run.sh";
#endif
}

int Apply(const fs::path& helper, const fs::path& install, unsigned long pid, bool relaunch)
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
    // The game held this until it ended. A copy started since has it now.
    StageLock lock;
    bool locked = lock.Take(stage);
    for (int i = 0; i < 100 && !locked; ++i)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        locked = lock.Take(stage);
    }
    if (!locked)
    {
        return 1;
    }
    std::string error;
    bool installed = false;
    try
    {
        installed = InstallFiles(install, stage, error);
    }
    catch (const std::exception& exception)
    {
        error = exception.what();
        RestoreBackup(install, stage);
    }
    log << (installed ? "The desktop update was installed." : error) << '\n';
    log.close();
    if (installed)
    {
        std::ofstream(stage / "complete").close();
    }
    lock.Release();
    // The new version, or after a failure the old one, which says why.
    const fs::path program = ProgramIn(install);
    if (relaunch && (!Regular(program) || !Launch(program)))
    {
        return 1;
    }
    return installed ? 0 : 1;
}

#ifndef __APPLE__
int PutBack(const fs::path& self)
{
    if (self.filename() != Helper)
    {
        return 1;
    }
    const fs::path install = self.parent_path();
    const fs::path stage = install / Stage;
    const StageState state = ReadStage(stage);
    if (state != StageState::Interrupted && state != StageState::Installed)
    {
        puts("There is no update to undo. Updates are in the game's Settings.");
        return 0;
    }
    StageLock lock;
    if (!lock.Take(stage))
    {
        puts("Close the game, then run this again.");
        return 1;
    }
    if (state == StageState::Installed)
    {
        printf("Put back the version from before the last update? (y/n) ");
        fflush(stdout);
        std::string answer;
        if (!std::getline(std::cin, answer) || (answer[0] != 'y' && answer[0] != 'Y'))
        {
            return 0;
        }
    }
    // Said on disk first: stopped part way, the game's next start finishes it.
    {
        std::ofstream mark(stage / UndoMark);
        mark << "Putting the old version back\n";
        mark.close();
        if (!mark || !FlushFile(stage / UndoMark))
        {
            puts("Could not write in the update folder. Close the game, then run this again.");
            return 1;
        }
        FlushFile(stage);
    }
    if (!RestoreBackup(install, stage))
    {
        puts("Some files could not be put back. Close the game, then run this again.");
        return 1;
    }
    std::error_code error;
    fs::remove(stage / "complete", error);
    fs::remove(stage / "result.txt", error);
    fs::remove(stage / UndoMark, error);
    lock.Release();
    puts("The old version is back.");
    Launch(ProgramIn(install));
    return 0;
}
#endif
}

#ifdef _WIN32
int wmain(int argc, wchar_t** argv)
{
    if (argc == 1)
    {
        wchar_t self[32768];
        const DWORD count = GetModuleFileNameW(nullptr, self, 32768);
        const int result = count && count < 32768 ? PutBack(fs::path(self)) : 1;
        // Started from Explorer, the window would close on the words.
        DWORD processes[2];
        if (GetConsoleProcessList(processes, 2) == 1)
        {
            puts("Press Enter to close.");
            getchar();
        }
        return result;
    }
    if (argc != 3 && argc != 4)
    {
        return 1;
    }
    return Apply(fs::path(argv[0]), fs::path(argv[1]), std::wcstoul(argv[2], nullptr, 10), argc == 3);
}
#else
int main(int argc, char** argv)
{
#ifndef __APPLE__
    if (argc == 1)
    {
        std::error_code error;
        return PutBack(fs::read_symlink("/proc/self/exe", error));
    }
#endif
    if (argc != 3 && argc != 4)
    {
        return 1;
    }
    return Apply(fs::path(argv[0]), fs::path(argv[1]), std::strtoul(argv[2], nullptr, 10), argc == 3);
}
#endif
