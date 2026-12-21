### A timed-out test leaves no program of its own behind, 2026-12-21

Phase 14b, "A timed-out `execute_process` leaves its programs running".
**Closed.**

**The cause.** CMake 3.28 moved execute_process from KWSys Process onto
libuv (5420639a8d, "cmExecuteProcessCommand: Replace cmsysProcess with
cmUVProcessChain", v3.28.0-rc1), and from then on a TIMEOUT reported
"Process terminated due to timeout" and terminated nothing. CMake fixed it in
November 2025 (#27378, "execute_process: Restore termination of processes
on timeout", merge request !11408, backported to the 3.31 branch); this
machine's CMake, 3.31.8, has not got the fix, and CI's runners take whatever
CMake their image has. And the fix kills each command by its PID
(cmsysProcess_KillPID), so what those commands started - a script's own
programs, a client's server - is left either way. Searched: "cmake
execute_process TIMEOUT does not kill child process left running", and the
Kitware tracker for execute_process timeouts, grandchildren, process groups
and libuv; the commit and its merge read on the Fuchsia mirror (the
Kitware issue itself refuses automated reads).

**The fix: a leash, `glideslope_leash`** (tests/tools/leash.cpp, no
dependency). It runs one program in a group of its own - a process group on
POSIX, a job object with JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE on Windows - and
at its deadline ends the whole group (SIGTERM, then SIGKILL two seconds
later; TerminateJobObject on Windows), returning only once none of it is
left, with 124. It ends the group too when whoever ran it has gone (Linux's
PR_SET_PDEATHSIG, its parent changing, or on Windows its parent's handle),
so a script ended by ctest's timeout takes its programs with it; and a leash
killed outright on Windows closes its job, which ends everything in it.
Otherwise it exits as its program did, by code or by signal, having ended
anything the program left in its group.

**`glideslope_execute_process`** (tests/cmake/leash.cmake) takes
execute_process's arguments exactly, puts each COMMAND under the leash with
the TIMEOUT as its deadline, keeps CMake's own TIMEOUT 31 s later as a
backstop, and reads a leash's 124 as "Process terminated due to timeout" in
RESULT_VARIABLE and in its RESULTS_VARIABLE place, so every script's existing
timeout checks read as before. tests/CMakeLists.txt gives every test
GLIDESLOPE_LEASH, the leash's path; a script run by a script inherits it.

**Converted: 110 timed calls in 105 scripts, of the 106 scripts in
tests/cmake with a timed execute_process.** The one left out is
leash_check.cmake's own, which runs the leash directly to end a script from
outside. No shared helper (client.cmake, skip_or_fail.cmake,
port_lock.cmake, machine_stalls_check.cmake) has a timed call. The 400
execute_process calls with no TIMEOUT are not converted: giving them one is
the item "Multi-process test scripts without a time limit", and putting them
under the leash for ctest's timeout is a tail, added to the plan.

**The test**:
`a_test_that_times_out_leaves_no_program_of_its_own_behind`
(tests/cmake/leash_check.cmake, with leash_hung.cmake). Each hung program
holds a lock of its own for as long as it lives, says it is ready, and waits
for ever, so whether it still runs is read from its lock, with no PID or
name. (1) Two piped commands, the first with a grandchild started by plain
execute_process, under a 10 s TIMEOUT: the result reads as a timeout and all
three locks are free when the call returns. (2) A script whose call has no
TIMEOUT, with a program and its grandchild, ended from outside by a leash's
deadline, as ctest's timeout ends one: both are gone. A program that never
said it was ready fails the test, never passes it. A program left behind
does not stay: once the test lets go of the lock they wait on, the last of
them ends, and each above it after it.

**Watched fail.** Linux, CMake 3.31.8: with the leash taken out of
glideslope_execute_process (plain execute_process), red - "hung programs
a;a2;b are still running after the call returned (of 3)"; and with the
leash's parent-gone handling taken out, red on case 2 - "hung programs c2"
left, the grandchild, which is what CMake's own fix leaves. Windows
(windows-debug, CMake 3.31.6-msvc6), through tools/windows_build.sh: with
plain execute_process, red the same way - "hung programs a;a2;b are still
running after the call returned (of 3)", after CMake's own 41 s backstop.
Reverted, green on both (20 s on Linux, 22.5 s on Windows), and green again
on Windows after the red run, whose work directory, with the lock files the
orphans had held, was removed: they had gone once the test let go.

**Also run green on Linux debug**: the port, silence-timeout, closed-pipe
and skip-or-fail checks that read every script, and nine converted
multi-process tests (take-over at 100 ms, the impaired network at 100 ms,
the weather, the hand-over with no model, the runways' fetch, a window
client's server started again, the Taranaki DEM shot), and
`compiles_clean_under_clang`.
