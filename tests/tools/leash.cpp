// leash - run one program, and everything it starts, on a leash: at its
// deadline, or when whoever ran the leash has gone, all of them end, and the
// leash returns only once they have.
//
//   glideslope_leash [--seconds S] -- PROGRAM [ARGUMENT...]
//
// **Why**: CMake's execute_process TIMEOUT reports a timeout and leaves the
// programs running. Since CMake 3.28 moved execute_process onto libuv
// (5420639a8d, v3.28.0-rc1) it has terminated nothing on a timeout; CMake's
// fix (#27378, November 2025) kills each command it started by its PID, which
// still leaves whatever those started - a script's own programs - behind. A
// timed-out test here left its server holding its port, and once the heavy
// lock, for half an hour (docs/status/2026-12-04-...). This puts the program
// in a group of its own - a process group on POSIX, a job object on Windows -
// and ends the whole group, never a pattern of names.
//
// **It exits as the program did**: with its exit code, or by its signal.
// At the deadline it ends the group and exits 124 (timeout(1)'s), which
// tests/cmake/leash.cmake reads as CMake's own "Process terminated due to
// timeout". With no --seconds there is no deadline, only the leash.
//
// **Whoever ran it gone**: a test killed by ctest's timeout, or a script that
// carried on past CMake's own. On Linux the kernel tells it (PR_SET_PDEATHSIG);
// on macOS and as well on Linux it sees its parent change; on Windows it waits
// on its parent's handle, and a leash killed outright closes its job, which
// ends everything in it (JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE). The program
// itself, on Linux, is told by the kernel when the leash is killed outright.
//
// **Ended gently, then not**: on POSIX the group is sent SIGTERM, and SIGKILL
// two seconds later if any of it is still there; the leash returns when none
// is. Windows' job is terminated at once. Anything left in the group after
// the program has exited normally is ended the same way.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <tlhelp32.h>

#include "command_line.hpp"
#else
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif
#endif

namespace {

constexpr int timed_out_code = 124;

using Clock = std::chrono::steady_clock;

int usage() {
    std::fputs("usage: glideslope_leash [--seconds S] -- PROGRAM [ARGUMENT...]\n", stderr);
    return 2;
}

std::optional<double> seconds_from(std::string_view text) {
    std::string copy(text);
    char* end = nullptr;
    const double s = std::strtod(copy.c_str(), &end);
    // Finite, and at most a year: anything longer is a mistake, and the
    // deadline's arithmetic is only defined for what the clock can hold.
    if (end == copy.c_str() || *end != '\0' || !std::isfinite(s) || s < 0.0 ||
        s > 365.0 * 24.0 * 3600.0) {
        return std::nullopt;
    }
    return s;
}

#ifdef _WIN32

HANDLE open_parent() {
    const DWORD self = GetCurrentProcessId();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) {
        return nullptr;
    }
    PROCESSENTRY32W entry{};
    entry.dwSize = static_cast<DWORD>(sizeof entry);
    DWORD parent = 0;
    for (BOOL more = Process32FirstW(snap, &entry); more; more = Process32NextW(snap, &entry)) {
        if (entry.th32ProcessID == self) {
            parent = entry.th32ParentProcessID;
            break;
        }
    }
    CloseHandle(snap);
    return parent == 0 ? nullptr : OpenProcess(SYNCHRONIZE, FALSE, parent);
}

HANDLE the_job = nullptr;

BOOL WINAPI on_console_event(DWORD) {
    if (the_job != nullptr) {
        TerminateJobObject(the_job, 1);
    }
    return FALSE;
}

// Until nothing in the job is running, or five seconds.
void wait_for_empty(HANDLE job) {
    const auto give_up = Clock::now() + std::chrono::seconds(5);
    while (Clock::now() < give_up) {
        JOBOBJECT_BASIC_ACCOUNTING_INFORMATION info{};
        if (!QueryInformationJobObject(job, JobObjectBasicAccountingInformation, &info,
                                       static_cast<DWORD>(sizeof info), nullptr) ||
            info.ActiveProcesses == 0) {
            return;
        }
        Sleep(10);
    }
}

int run(std::optional<double> seconds, int first, int argc, wchar_t** argv) {
    std::wstring line = glideslope::test_tools::command_line(first, argc, argv);
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (job == nullptr) {
        std::fprintf(stderr, "glideslope_leash: cannot make a job (%lu)\n", GetLastError());
        return 127;
    }
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits,
                                 static_cast<DWORD>(sizeof limits))) {
        std::fprintf(stderr, "glideslope_leash: cannot limit the job (%lu)\n", GetLastError());
        return 127;
    }
    the_job = job;
    SetConsoleCtrlHandler(on_console_event, TRUE);
    HANDLE parent = open_parent();

    STARTUPINFOW startup{};
    startup.cb = static_cast<DWORD>(sizeof startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    startup.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    PROCESS_INFORMATION child{};
    if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE, CREATE_SUSPENDED, nullptr,
                        nullptr, &startup, &child)) {
        std::fprintf(stderr, "glideslope_leash: cannot run %ls (%lu)\n", argv[first],
                     GetLastError());
        return 127;
    }
    if (!AssignProcessToJobObject(job, child.hProcess)) {
        std::fprintf(stderr, "glideslope_leash: cannot put %ls in its job (%lu)\n", argv[first],
                     GetLastError());
        TerminateProcess(child.hProcess, 127);
        return 127;
    }
    ResumeThread(child.hThread);
    CloseHandle(child.hThread);

    DWORD wait_ms = INFINITE;
    if (seconds) {
        const double ms = *seconds * 1000.0;
        wait_ms = ms >= 4.0e9 ? INFINITE - 1 : static_cast<DWORD>(ms);
    }
    HANDLE waits[2] = {child.hProcess, parent};
    const DWORD count = parent == nullptr ? 1 : 2;
    const DWORD woke = WaitForMultipleObjects(count, waits, FALSE, wait_ms);
    if (woke == WAIT_OBJECT_0) {
        DWORD code = 1;
        GetExitCodeProcess(child.hProcess, &code);
        TerminateJobObject(job, 1);
        wait_for_empty(job);
        return static_cast<int>(code);
    }
    TerminateJobObject(job, timed_out_code);
    WaitForSingleObject(child.hProcess, 5000);
    wait_for_empty(job);
    if (woke == WAIT_TIMEOUT) {
        std::fprintf(stderr, "glideslope_leash: %ls timed out after %g s; it and all it started "
                             "are ended\n",
                     argv[first], *seconds);
        return timed_out_code;
    }
    return 1;
}

#else

volatile std::sig_atomic_t told_to_stop = 0;
// Written to by the signal handlers, so the wait wakes as soon as the
// program ends or the leash is told to stop, not at its next look.
int wake[2] = {-1, -1};

void on_signal(int sig) {
    const int saved = errno;
    if (sig != SIGCHLD) {
        told_to_stop = sig;
    }
    const char byte = 1;
    if (write(wake[1], &byte, 1) < 0) {
        // Full already: the wait wakes anyway.
    }
    errno = saved;
}

// Until a signal, or ms milliseconds.
void wait_for_signal(int ms) {
    pollfd fd{wake[0], POLLIN, 0};
    if (poll(&fd, 1, ms) > 0) {
        char drain[64];
        while (read(wake[0], drain, sizeof drain) > 0) {
        }
    }
}

void nap() {
    timespec ten_ms{0, 10'000'000};
    nanosleep(&ten_ms, nullptr);
}

// Reap the program if it has gone; true once the group has nobody left in it.
bool group_gone(pid_t group, bool& reaped, int& status) {
    if (!reaped && waitpid(group, &status, WNOHANG) == group) {
        reaped = true;
    }
    return reaped && killpg(group, 0) != 0 && errno == ESRCH;
}

bool wait_group(pid_t group, bool& reaped, int& status, std::chrono::milliseconds limit) {
    const auto give_up = Clock::now() + limit;
    while (!group_gone(group, reaped, status)) {
        if (Clock::now() >= give_up) {
            return false;
        }
        nap();
    }
    return true;
}

void end_group(pid_t group, bool& reaped, int& status) {
    killpg(group, SIGTERM);
    if (!wait_group(group, reaped, status, std::chrono::seconds(2))) {
        killpg(group, SIGKILL);
        wait_group(group, reaped, status, std::chrono::seconds(5));
    }
}

[[noreturn]] void exit_as(int status) {
    if (WIFSIGNALED(status)) {
        const int sig = WTERMSIG(status);
        std::signal(sig, SIG_DFL);
        sigset_t just;
        sigemptyset(&just);
        sigaddset(&just, sig);
        sigprocmask(SIG_UNBLOCK, &just, nullptr);
        raise(sig);
        std::_Exit(128 + sig);
    }
    std::_Exit(WIFEXITED(status) ? WEXITSTATUS(status) : 1);
}

int run(std::optional<double> seconds, int first, int argc, char** argv) {
    (void)argc;
    const pid_t parent = getppid();
    if (pipe(wake) != 0) {
        std::perror("glideslope_leash: pipe");
        return 127;
    }
    for (const int fd : wake) {
        fcntl(fd, F_SETFD, FD_CLOEXEC);
        fcntl(fd, F_SETFL, O_NONBLOCK);
    }
    struct sigaction stop{};
    stop.sa_handler = on_signal;
    stop.sa_flags = SA_NOCLDSTOP;
    sigemptyset(&stop.sa_mask);
    for (const int sig : {SIGTERM, SIGINT, SIGHUP, SIGCHLD}) {
        sigaction(sig, &stop, nullptr);
    }
#ifdef __linux__
    prctl(PR_SET_PDEATHSIG, SIGTERM);
#endif
    if (getppid() != parent) {
        return 1;
    }
    const pid_t leash = getpid();
    const pid_t child = fork();
    if (child < 0) {
        std::perror("glideslope_leash: fork");
        return 127;
    }
    if (child == 0) {
        setpgid(0, 0);
        struct sigaction plain{};
        plain.sa_handler = SIG_DFL;
        sigemptyset(&plain.sa_mask);
        for (const int sig : {SIGTERM, SIGINT, SIGHUP, SIGCHLD}) {
            sigaction(sig, &plain, nullptr);
        }
#ifdef __linux__
        prctl(PR_SET_PDEATHSIG, SIGKILL);
#endif
        if (getppid() != leash) {
            _exit(1);
        }
        execvp(argv[first], argv + first);
        std::fprintf(stderr, "glideslope_leash: cannot run %s: %s\n", argv[first],
                     std::strerror(errno));
        _exit(127);
    }
    setpgid(child, child);

    std::optional<Clock::time_point> deadline;
    if (seconds) {
        deadline = Clock::now() + std::chrono::duration_cast<Clock::duration>(
                                      std::chrono::duration<double>(*seconds));
    }
    int status = 0;
    bool reaped = false;
    for (;;) {
        if (waitpid(child, &status, WNOHANG) == child) {
            reaped = true;
            // Whatever it left in its group goes with it.
            if (killpg(child, 0) == 0) {
                end_group(child, reaped, status);
            }
            exit_as(status);
        }
        if (told_to_stop != 0 || getppid() != parent) {
            const int sig = told_to_stop != 0 ? static_cast<int>(told_to_stop) : SIGTERM;
            end_group(child, reaped, status);
            std::signal(sig, SIG_DFL);
            raise(sig);
            return 128 + sig;
        }
        // A look at least every tenth of a second, for a parent gone with no
        // signal to say so (macOS); sooner for the deadline or a signal.
        int ms = 100;
        if (deadline) {
            const auto now = Clock::now();
            if (now >= *deadline) {
                end_group(child, reaped, status);
                std::fprintf(stderr,
                             "glideslope_leash: %s timed out after %g s; it and all it started "
                             "are ended\n",
                             argv[first], *seconds);
                return timed_out_code;
            }
            const auto left =
                std::chrono::duration_cast<std::chrono::milliseconds>(*deadline - now).count();
            ms = static_cast<int>(std::min<long long>(ms, left + 1));
        }
        wait_for_signal(ms);
    }
}

#endif

}  // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
    using Arg = std::wstring_view;
    auto narrow = [](Arg a) {
        std::string s;
        for (const wchar_t c : a) {
            s += static_cast<char>(c < 128 ? c : L'?');
        }
        return s;
    };
#else
int main(int argc, char** argv) {
    using Arg = std::string_view;
    auto narrow = [](Arg a) { return std::string(a); };
#endif
    std::optional<double> seconds;
    int i = 1;
    for (; i < argc; ++i) {
        const Arg arg = argv[i];
        if (narrow(arg) == "--") {
            ++i;
            break;
        }
        if (narrow(arg) == "--seconds" && i + 1 < argc) {
            seconds = seconds_from(narrow(argv[++i]));
            if (!seconds) {
                return usage();
            }
            continue;
        }
        return usage();
    }
    if (i >= argc) {
        return usage();
    }
    return run(seconds, i, argc, argv);
}
