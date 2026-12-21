// orphan - start a program, and once FILE exists leave it: exit at once,
// neither waiting for it nor ending it.
//
//   glideslope_orphan FILE -- PROGRAM [ARGUMENT...]
//
// For tests/cmake/leash_check.cmake: a parent that goes without a word, as
// a script killed by its PID goes (CMake's own timeout since #27378 kills
// each command by PID; a person's kill; a crash), so that glideslope_leash
// is shown to end its programs on noticing its parent gone - not because a
// signal or a job reached it too. FILE is what the program's own programs
// write once they are running, so the leash is left only when there is
// something for it to end. It waits for FILE with no time limit: the test's
// TIMEOUT is the bound. Exits 0, 2 on bad arguments, 127 if PROGRAM cannot
// be started.

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <string>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "command_line.hpp"
#else
#include <cerrno>
#include <cstring>
#include <unistd.h>
#endif

namespace {

void wait_for(const std::filesystem::path& file) {
    std::error_code ignored;
    while (!std::filesystem::exists(file, ignored)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
}

}  // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
    if (argc < 4 || std::wstring(argv[2]) != L"--") {
        std::fputs("usage: glideslope_orphan FILE -- PROGRAM [ARGUMENT...]\n", stderr);
        return 2;
    }
    std::wstring line = glideslope::test_tools::command_line(3, argc, argv);
    STARTUPINFOW startup{};
    startup.cb = static_cast<DWORD>(sizeof startup);
    PROCESS_INFORMATION child{};
    if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr,
                        &startup, &child)) {
        std::fprintf(stderr, "glideslope_orphan: cannot run %ls (%lu)\n", argv[3],
                     GetLastError());
        return 127;
    }
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    wait_for(argv[1]);
    return 0;
}
#else
int main(int argc, char** argv) {
    if (argc < 4 || std::string(argv[2]) != "--") {
        std::fputs("usage: glideslope_orphan FILE -- PROGRAM [ARGUMENT...]\n", stderr);
        return 2;
    }
    const pid_t child = fork();
    if (child < 0) {
        std::perror("glideslope_orphan: fork");
        return 127;
    }
    if (child == 0) {
        execvp(argv[3], &argv[3]);
        std::fprintf(stderr, "glideslope_orphan: cannot run %s: %s\n", argv[3],
                     std::strerror(errno));
        _exit(127);
    }
    wait_for(argv[1]);
    return 0;
}
#endif
