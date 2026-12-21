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
left, with 124. It ends the group too when it is told to stop (SIGTERM,
SIGINT, SIGHUP) and when whoever ran it has gone without a word (Linux's
PR_SET_PDEATHSIG, its parent changing, or on Windows its parent's handle);
and a leash killed outright on Windows closes its job, which ends
everything in it. Otherwise it exits as its program did, by code or by
signal, having ended anything the program left in its group. It wakes on
the program's end at once (SIGCHLD to a pipe it polls), not at its next
look; a deadline that is not a finite number of seconds up to a year is
refused.

**`glideslope_execute_process`** (tests/cmake/leash.cmake) takes
execute_process's arguments exactly, puts each COMMAND under the leash with
the TIMEOUT as its deadline, keeps CMake's own TIMEOUT 31 s later as a
backstop, and reads a leash's 124 as "Process terminated due to timeout" in
RESULT_VARIABLE and in its RESULTS_VARIABLE place, so every script's existing
timeout checks read as before. Where it differs is said there: a program's
own exit of 124 would read as a timeout (none of this project's exits so),
and a program that cannot be started exits 127 rather than CMake's "No such
file or directory" (no script reads that). tests/CMakeLists.txt gives every
test GLIDESLOPE_LEASH, the leash's path; a script run by a script inherits
it.

**Converted: every call, timed or not** - 514 calls in 191 scripts are on
the leash (111 of them have a TIMEOUT, and two are leash_check.cmake's own),
so a script ended from outside takes its programs with it too. Of the 192
scripts in tests/cmake with a call, two keep three plain ones, each named
with its reason by the coverage test:
leash_check.cmake (its ctest and its orphan must not be on a leash of their
own, or that leash would end what only the leash under test should) and
leash_hung.cmake (its grandchild is started plainly: it is what the leash is
shown to end). Giving the untimed calls a TIMEOUT, so that a hang reports
both outputs, is the next item, "Multi-process test scripts without a time
limit", and is not done here. Two texts made untrue are put right:
server_hand_over_model.cmake's HUNG message and comment, which said the
programs might be left, and skip_or_fail_check.cmake's, which named the
timeout's text as execute_process's own.

**The tests.**
- `a_test_that_times_out_leaves_no_program_of_its_own_behind`
  (tests/cmake/leash_check.cmake, with leash_hung.cmake and the new
  tests/tools/orphan.cpp). Each hung program holds a lock of its own for as
  long as it lives, says it is ready, and waits for ever, so whether it still
  runs is read from its lock, with no PID or name. (1) **Its own timeout**:
  two piped commands, the first with a grandchild started by plain
  execute_process, under a 30 s TIMEOUT: the result reads as a timeout and
  all three locks are free when the call returns. (2) **ctest's timeout**: a
  ctest project of one test, written there, whose script runs a program and
  its grandchild with no TIMEOUT, ended at the test's 15 s: both gone within
  30 s. ctest ends a timed-out test's whole tree itself (its
  TIMEOUT_SIGNAL_NAME documentation says so): with the leash's own ending
  taken out - stop handling and parent-gone both - this case stayed green,
  so it pins the situation and not the leash. (3) **Its parent gone without
  a word**, as a script killed by its PID goes (CMake's own timeout since
  its fix, a person's kill, a crash): glideslope_orphan starts a leash on a
  program and its grandchild and exits once they are running, signalling
  nobody; both must be gone within 30 s. A program that never said it was
  ready fails the test, never passes it. A program left behind does not
  stay: once the test lets go of the lock they wait on, the last of them
  ends, and each above it after it.
- `every_program_a_tests_script_runs_is_on_the_leash_but_for_the_named_exemptions`
  (tests/cmake/leash_coverage.cmake): reads every script in tests/cmake, and
  fails on a plain execute_process outside its exemptions, an exemption
  with none, or a script whose first glideslope_execute_process comes before
  its include of leash.cmake (server_planner_stations.cmake's did, in the
  branch it runs itself again by: "Unknown CMake command", its stub left
  waiting, until this rule and the include moved up in eight scripts); it
  says "517 calls in 192 of 216 scripts read: 514 on the leash,
  3 plain in the exemptions above", and fails if it reads fewer than 200
  scripts or 500 calls.

**Watched fail.**
- Linux, CMake 3.31.8: with plain execute_process in glideslope_execute_process,
  red on case 1 - "hung programs a;a2;b are still running after the call
  returned (of 3)". With the leash's parent-gone handling taken out
  (PR_SET_PDEATHSIG and the parent check; the stop handling kept), red on
  case 3 - "hung programs e;e2 are still running 30 s after the call
  returned (of 2)". With a plain execute_process planted in
  server_flags.cmake, the coverage test red - "server_flags.cmake: 1 plain
  execute_process"; and with server_planner_stations.cmake's include put
  back after its inner branch, red - "leash.cmake is not included before its
  first glideslope_execute_process".
- Windows (windows-debug, CMake 3.31.6-msvc6), through
  tools/windows_build.sh: with plain execute_process, red on case 1 the same
  way, after CMake's own 41 s backstop. With the leash's wait on its
  parent's handle taken out, red on case 3 - "its parent gone: hung programs
  e;e2 are still running 30 s after the call returned", cases 1 and 2 green.
- Each reverted and green on both, and green again on Windows after each red
  run, whose work directory, with the lock files the left programs had
  held, was removed: they had gone once the test let go.

**Also run green on Linux debug**: the cheapest test of each of the 152
scripts whose tests cost a minute or less on CI (one, the planner under the
stations, hung on the late include above and was green once it moved), one
test of each of the eight scripts whose include moved, the port,
silence-timeout, closed-pipe and skip-or-fail checks that read every
script, and `compiles_clean_under_clang`. On Windows, both new tests green
(51 s).
