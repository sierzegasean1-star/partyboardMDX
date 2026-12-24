// Starts the game again the way it was started. On its own because windows.h does not get along with the game's headers.
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <iterator>
#include <string>
#else
#include <unistd.h>
#endif

namespace partyboard::net {

void start_again(int argc, char **argv) {
    (void)argc;
#ifdef _WIN32
    (void)argv;
    wchar_t path[MAX_PATH * 4];
    GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
    std::wstring command = GetCommandLineW();
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (CreateProcessW(path, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process)) {
        AllowSetForegroundWindow(process.dwProcessId);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
#elif defined(__linux__)
    execv("/proc/self/exe", argv);
#else
    execv(argv[0], argv);
#endif
}

}
