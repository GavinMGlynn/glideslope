// leash - run one program, and everything it starts, on a leash: at its
// deadline, or when whoever ran the leash has gone, all of them end, and the
// leash returns only once they have.
//
//   glideslope_leash [--seconds S] [--keep PATH] [--hang] -- PROGRAM [ARGUMENT...]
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
//
// **--keep PATH: what it said, kept** (tests/cmake/leash.cmake's
// glideslope_run_programs). The program's standard output and standard error
// pass through the leash to where they were going, and the last 64 KiB of
// each is written to PATH.out and PATH.err as the leash exits - at its
// deadline, or on the program's end, and on POSIX told to stop; not when it
// is killed outright. So a pipeline's first program, whose output is the next one's
// input, can still be shown when one of them hangs. Where the output was
// going stops reading (a pipe's reader gone), the leash stops reading the
// program's too, so the program finds that out as it would have.
//
// **--hang: a stand-in that hangs**, for showing a test's hung path
// (glideslope_run_programs' walk). PROGRAM is not run: in its place a program
// that says, on both its outputs, that it stands in for PROGRAM, and then
// waits for ever, until the deadline ends it as it would end PROGRAM.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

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
    std::fputs("usage: glideslope_leash [--seconds S] [--keep PATH] [--hang] -- PROGRAM "
               "[ARGUMENT...]\n",
               stderr);
    return 2;
}

// **What the program said, its last 64 KiB of each output**, kept by the
// pumps (one thread for each output) and written out as the leash exits.
constexpr std::size_t kept_bytes = 64 * 1024;

struct Kept {
    std::string text;
    bool ended = false;
};

struct Keeping {
    std::string path;  // empty: nothing is kept
    std::mutex lock;
    std::condition_variable changed;
    Kept out;
    Kept err;
};

Keeping keeping;

void keep(Kept& kept, const char* bytes, std::size_t count) {
    const std::lock_guard<std::mutex> hold(keeping.lock);
    kept.text.append(bytes, count);
    if (kept.text.size() > 2 * kept_bytes) {
        kept.text.erase(0, kept.text.size() - kept_bytes);
    }
}

void ended(Kept& kept) {
    {
        const std::lock_guard<std::mutex> hold(keeping.lock);
        kept.ended = true;
    }
    keeping.changed.notify_all();
}

// Once both outputs have ended, or two seconds: an output whose far end has
// stopped reading, or that something outside the group still holds, is
// written as far as it got.
void write_kept() {
    if (keeping.path.empty()) {
        return;
    }
    std::unique_lock<std::mutex> hold(keeping.lock);
    keeping.changed.wait_for(hold, std::chrono::seconds(2),
                             [] { return keeping.out.ended && keeping.err.ended; });
    for (const auto& [kept, ending] : {std::pair<const Kept*, const char*>{&keeping.out, ".out"},
                                       std::pair<const Kept*, const char*>{&keeping.err, ".err"}}) {
        const std::string name = keeping.path + ending;
        std::ofstream file(name, std::ios::binary | std::ios::trunc);
        const std::size_t from =
            kept->text.size() > kept_bytes ? kept->text.size() - kept_bytes : 0;
        file.write(kept->text.data() + from,
                   static_cast<std::streamsize>(kept->text.size() - from));
        if (!file) {
            std::fprintf(stderr, "glideslope_leash: cannot keep %s\n", name.c_str());
        }
    }
}

// **Out, at once, once the outputs are written**: the pumps are detached and
// may still be in keep(), so the leash never returns from main or calls
// exit() after they have started - either would destroy `keeping` under
// them. Its own streams are flushed first.
[[noreturn]] void leave(int code) {
    std::fflush(stdout);
    std::fflush(stderr);
    std::_Exit(code);
}

constexpr const char* stand_in_says =
    "glideslope_leash: standing in for %s, which hangs: nothing is run, and nothing ends "
    "until the deadline\n";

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

// Copy one output of the program on to where it was going, and keep it.
void pump(HANDLE from, HANDLE to, Kept& kept) {
    char bytes[4096];
    for (;;) {
        DWORD count = 0;
        if (!ReadFile(from, bytes, static_cast<DWORD>(sizeof bytes), &count, nullptr) ||
            count == 0) {
            break;
        }
        keep(kept, bytes, count);
        DWORD offset = 0;
        bool forwarding = true;
        while (offset < count) {
            DWORD wrote = 0;
            if (!WriteFile(to, bytes + offset, count - offset, &wrote, nullptr) || wrote == 0) {
                forwarding = false;
                break;
            }
            offset += wrote;
        }
        if (!forwarding) {
            // Its reader has gone: the program finds that out at its next write.
            break;
        }
    }
    CloseHandle(from);
    ended(kept);
}

// A pipe whose write end the program inherits, and whose read end the leash keeps.
bool output_pipe(HANDLE& read_end, HANDLE& write_end) {
    SECURITY_ATTRIBUTES inherit{};
    inherit.nLength = static_cast<DWORD>(sizeof inherit);
    inherit.bInheritHandle = TRUE;
    if (!CreatePipe(&read_end, &write_end, &inherit, 0)) {
        return false;
    }
    return SetHandleInformation(read_end, HANDLE_FLAG_INHERIT, 0) != 0;
}

int be_hung(const wchar_t* program) {
    std::string name;
    for (const wchar_t* c = program; *c != L'\0'; ++c) {
        name += *c < 128 ? static_cast<char>(*c) : '?';
    }
    for (std::FILE* out : {stdout, stderr}) {
        std::fprintf(out, stand_in_says, name.c_str());
        std::fflush(out);
    }
    for (;;) {
        Sleep(INFINITE);
    }
}

int run(std::optional<double> seconds, bool hang, int first, int argc, wchar_t** argv) {
    std::wstring line = glideslope::test_tools::command_line(first, argc, argv);
    if (hang) {
        // Itself, as the stand-in: --be-hung PROGRAM.
        wchar_t self[32768];
        const DWORD length = GetModuleFileNameW(nullptr, self, 32768);
        if (length == 0 || length >= 32768) {
            std::fprintf(stderr, "glideslope_leash: cannot find itself (%lu)\n", GetLastError());
            return 127;
        }
        wchar_t be_hung_flag[] = L"--be-hung";
        wchar_t* stand_in[] = {self, be_hung_flag, argv[first]};
        line = glideslope::test_tools::command_line(0, 3, stand_in);
    }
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
    HANDLE out_read = nullptr;
    HANDLE out_write = nullptr;
    HANDLE err_read = nullptr;
    HANDLE err_write = nullptr;
    if (!keeping.path.empty()) {
        if (!output_pipe(out_read, out_write) || !output_pipe(err_read, err_write)) {
            std::fprintf(stderr, "glideslope_leash: cannot make a pipe (%lu)\n", GetLastError());
            return 127;
        }
        startup.hStdOutput = out_write;
        startup.hStdError = err_write;
    }
    PROCESS_INFORMATION child{};
    if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE, CREATE_SUSPENDED, nullptr,
                        nullptr, &startup, &child)) {
        std::fprintf(stderr, "glideslope_leash: cannot run %ls (%lu)\n", argv[first],
                     GetLastError());
        return 127;
    }
    if (!keeping.path.empty()) {
        CloseHandle(out_write);
        CloseHandle(err_write);
        std::thread(pump, out_read, GetStdHandle(STD_OUTPUT_HANDLE), std::ref(keeping.out))
            .detach();
        std::thread(pump, err_read, GetStdHandle(STD_ERROR_HANDLE), std::ref(keeping.err))
            .detach();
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
        write_kept();
        leave(static_cast<int>(code));
    }
    TerminateJobObject(job, timed_out_code);
    WaitForSingleObject(child.hProcess, 5000);
    wait_for_empty(job);
    write_kept();
    if (woke == WAIT_TIMEOUT) {
        std::fprintf(stderr, "glideslope_leash: %ls timed out after %g s; it and all it started "
                             "are ended\n",
                     argv[first], *seconds);
        leave(timed_out_code);
    }
    leave(1);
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

// Copy one output of the program on to where it was going, and keep it.
void pump(int from, int to, Kept& kept) {
    // The signals are the main thread's to wake on.
    sigset_t all;
    sigfillset(&all);
    pthread_sigmask(SIG_BLOCK, &all, nullptr);
    char bytes[4096];
    for (;;) {
        const ssize_t count = read(from, bytes, sizeof bytes);
        if (count < 0 && errno == EINTR) {
            continue;
        }
        if (count <= 0) {
            break;
        }
        const auto size = static_cast<std::size_t>(count);
        keep(kept, bytes, size);
        std::size_t offset = 0;
        while (offset < size) {
            const ssize_t wrote = write(to, bytes + offset, size - offset);
            if (wrote < 0 && errno == EINTR) {
                continue;
            }
            if (wrote <= 0) {
                break;
            }
            offset += static_cast<std::size_t>(wrote);
        }
        if (offset < size) {
            // Its reader has gone: the program finds that out at its next write.
            break;
        }
    }
    close(from);
    ended(kept);
}

[[noreturn]] void exit_as(int status) {
    write_kept();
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

int run(std::optional<double> seconds, bool hang, int first, int argc, char** argv) {
    (void)argc;
    const pid_t parent = getppid();
    if (pipe(wake) != 0) {
        std::perror("glideslope_leash: pipe");
        return 127;
    }
    // The program's outputs, when they are kept: pipes to the pumps.
    int out[2] = {-1, -1};
    int err[2] = {-1, -1};
    struct sigaction pipe_was{};
    if (!keeping.path.empty()) {
        if (pipe(out) != 0 || pipe(err) != 0) {
            std::perror("glideslope_leash: pipe");
            return 127;
        }
        for (const int fd : {out[0], out[1], err[0], err[1]}) {
            fcntl(fd, F_SETFD, FD_CLOEXEC);
        }
        // A reader gone is a pump's write failing, not the leash's end; the
        // program is given back what it had.
        struct sigaction ignore{};
        ignore.sa_handler = SIG_IGN;
        sigemptyset(&ignore.sa_mask);
        sigaction(SIGPIPE, &ignore, &pipe_was);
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
        if (out[1] != -1) {
            sigaction(SIGPIPE, &pipe_was, nullptr);
            if (dup2(out[1], STDOUT_FILENO) < 0 || dup2(err[1], STDERR_FILENO) < 0) {
                _exit(127);
            }
        }
        if (hang) {
            char said[4096];
            const int length = std::snprintf(said, sizeof said, stand_in_says, argv[first]);
            const auto size =
                std::min(sizeof said - 1, static_cast<std::size_t>(std::max(length, 0)));
            for (const int fd : {STDOUT_FILENO, STDERR_FILENO}) {
                if (write(fd, said, size) < 0) {
                    // Nowhere to say it: it hangs all the same.
                }
            }
            for (;;) {
                pause();
            }
        }
        execvp(argv[first], argv + first);
        std::fprintf(stderr, "glideslope_leash: cannot run %s: %s\n", argv[first],
                     std::strerror(errno));
        _exit(127);
    }
    setpgid(child, child);
    if (out[1] != -1) {
        close(out[1]);
        close(err[1]);
        std::thread(pump, out[0], STDOUT_FILENO, std::ref(keeping.out)).detach();
        std::thread(pump, err[0], STDERR_FILENO, std::ref(keeping.err)).detach();
    }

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
            write_kept();
            std::signal(sig, SIG_DFL);
            raise(sig);
            leave(128 + sig);
        }
        // A look at least every tenth of a second, for a parent gone with no
        // signal to say so (macOS); sooner for the deadline or a signal.
        int ms = 100;
        if (deadline) {
            const auto now = Clock::now();
            if (now >= *deadline) {
                end_group(child, reaped, status);
                write_kept();
                std::fprintf(stderr,
                             "glideslope_leash: %s timed out after %g s; it and all it started "
                             "are ended\n",
                             argv[first], *seconds);
                leave(timed_out_code);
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
#ifdef _WIN32
    if (argc == 3 && narrow(argv[1]) == "--be-hung") {
        return be_hung(argv[2]);
    }
#endif
    std::optional<double> seconds;
    bool hang = false;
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
        if (narrow(arg) == "--keep" && i + 1 < argc) {
            keeping.path = narrow(argv[++i]);
            if (keeping.path.empty()) {
                return usage();
            }
            continue;
        }
        if (narrow(arg) == "--hang") {
            hang = true;
            continue;
        }
        return usage();
    }
    if (i >= argc) {
        return usage();
    }
    return run(seconds, hang, i, argc, argv);
}
