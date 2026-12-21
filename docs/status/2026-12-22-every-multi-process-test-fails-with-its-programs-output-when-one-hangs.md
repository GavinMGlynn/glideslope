### Every multi-process test fails with its programs' output when one hangs, 2026-12-22

Phase 14b, "Multi-process test scripts without a time limit". **Closed**: every one of the 133
calls in 118 scripts that run programs together was shown, on its real
script, failing with HUNG and each of its programs' outputs.

**What was there.** The 2026-12-04 count (85 scripts naming `--until-empty`,
eight with no TIMEOUT) undercounted: read call by call, 133 calls in 118
scripts run programs together - more than one COMMAND (a client|server
pipeline, a stub and the script it serves), or a server with
`--until-empty` - and only two of them had a time limit of their own
(server_hand_over_model.cmake's and leash_check.cmake's). The rest had at
most a warm-up's TIMEOUT. Of the eight named then, server_flags.cmake runs
no programs together (it names `--until-empty` as a flag `--dry-run` reads);
the other seven are among the 133.

**Searched first**: "cmake execute_process pipeline timeout capture output of
each command" and "ctest test timeout output lost killed test print partial
output". What there is: execute_process's documentation - OUTPUT_VARIABLE is
the last command's standard output only, one standard error pipe is shared
by every command, RESULTS_VARIABLE has each one's state - so a pipeline's
earlier programs' output is the next one's input and nowhere else; its advice
is one COMMAND per call, which a pipeline cannot be. For ctest, reports of a
timed-out test's output lost (CMake bug 10476, fixed in 2.8.7; Apache
DISPATCH-1535, open; a Stack Overflow question blaming unflushed buffers),
and no option to recover it. No helper for a hung pipeline turned up, so the
leash copies each program's outputs itself, as a `tee` would, and the
script says them before ctest's limit.

**The helper: `glideslope_run_programs`** (tests/cmake/leash.cmake), which
every one of those calls now is. It takes glideslope_execute_process's
arguments but TIMEOUT, and:
- **Its time limit is the test's own**: what is left of the test's ctest
  TIMEOUT since its script began, less 15 s to say so (10 s more per level of
  a script run by a script, so the innermost says first).
  tests/CMakeLists.txt gives every test `GLIDESLOPE_TEST_TIMEOUT`, its
  TIMEOUT or the presets' (read from CMakePresets.json). The limit is not
  derived call by call from each test's simulated bound: any figure shorter
  than ctest's is a guess at the slowest machine, and ctest ends the test
  there anyway - so this is the longest that still lets the test say why, and
  never shorter than a slow machine needs. A call may not set its own.
- **On a hang it fails saying HUNG**, each program's exit state, and the last
  64 KiB of each program's standard output and standard error under its own
  heading (on standard error verbatim, then a FATAL_ERROR naming it, whose
  call stack names the call), plus any SHOW_IF_HUNG file.
  server_hand_over_model.cmake's own budget and HUNG message are replaced by
  it, its client's `--heard` file shown.
- **The leash keeps what each program said**: `glideslope_leash --keep PATH`
  passes the program's two outputs on through pumps (a thread each) and
  writes the last 64 KiB of each to PATH.out and PATH.err as it exits; a
  reader gone stops the pump, so the program finds out as it would have.
  POSIX and Windows.
- **And stands in a program that hangs**: `--hang` runs, in PROGRAM's place,
  one that says on both outputs that it stands in for PROGRAM and waits until
  the deadline.

**The walk: every call site's hung path, on its real script**
(tools/hung_walk.py). `GLIDESLOPE_HUNG_WALK=K` makes a script's K-th
glideslope_run_programs call's last program the stand-in, with a 20 s
deadline; the calls before it run as always. The walk runs each script's
tests (depth 0, then depth 1 for scripts that run themselves or are run by
another) with K = 1, 2, ... until every call site in the script has failed
saying HUNG, every one of its programs' outputs under its heading, the
stand-in's words, and the site's own line in the call stack. A site no test
reaches fails the walk. It is too slow for pull requests (about 55 min here, four at once),
so it is a tool, run here; the pull requests hold the two tests below.

**The walk's result**, Linux debug, 2026-12-22: 133 of 133 call sites shown,
in three runs (the first found three gaps in the walk itself, each fixed and
the sites it had missed walked again): 126 in the first (1560 s); five in the
second (1237 s) - four reached only at depth 1, in the script a stub's
pipeline runs (client_quits_mid_refresh.cmake:102, server_stations.cmake:72,
server_tiles_arrive.cmake:87, window_joins_mid_change.cmake:70), and
server_window.cmake:66, which skips with no display though its walked call
opens no window (the window is the server's, which is the stand-in), so the
walk gives it a display that is not there; and server_started_again.cmake's
two in the third (527 s), whose report a script that ran it passes on
rewrapped - so a walked call also writes its report, as said, to
GLIDESLOPE_HUNG_WALK_REPORT. A depth-1 site costs about 885 s: its inner
script fails at once, and the outer pipeline's stub then waits out the
outer call's own budget before that call too says HUNG - which is the
helper doing what it says. Left out, with its reason in the walk:
hung_report_check.cmake, glideslope_run_programs' own test, whose children's
calls hang or are refused by its own making and which checks each report
itself.

**Two readers of every script taught the new name**: closed_pipes.cmake
(`every_program_a_test_pipes_into_another_outlives_the_reader_going`, red on
CI's first draft run: "found only ... 9 pipelines") and test_ports.cmake
(`every_fixed_test_port_lies_outside...`, red on Windows debug: "0 of them
were read in its calls") read glideslope_run_programs as the
execute_process it is; closed_pipes also ends a call's commands at
SHOW_IF_HUNG. Both green, with the silence-timeout and skip-or-fail checks.

**The tests.**
- `a_call_whose_programs_hang_fails_saying_hung_with_what_every_program_said`
  (hung_report_check.cmake): five cases, each a script of its own, read from
  outside: two programs, the second hanging on a grandchild, under a 30 s
  test limit - fails within 25 s, HUNG, each program's four lines under its
  own heading, exit 0 and the timeout, the shown file; the walk's stand-in;
  programs that end returning as glideslope_execute_process does; a call's
  own TIMEOUT refused; no GLIDESLOPE_TEST_TIMEOUT refused. About 18 s.
- `every_call_that_runs_programs_together_has_the_tests_time_limit_and_says_what_each_said_if_one_hangs`
  (hung_coverage.cmake): reads every call whole and fails on one that runs
  programs together and is not glideslope_run_programs, or a
  glideslope_run_programs with a TIMEOUT, but for its named exemptions
  (leash_check.cmake, whose pipeline is the leash's own timeout under test;
  hung_report_check.cmake's one refused TIMEOUT). It says "218 scripts read:
  119 run programs together, in 138 calls of glideslope_run_programs and 1
  exempt above; 383 calls run one program each", and fails if it reads under
  200 scripts, 115 scripts together or 130 calls.
- `every_program_a_tests_script_runs_is_on_the_leash...` now counts
  glideslope_run_programs as on the leash: 525 calls in 193 scripts.

**Watched fail.**
- The coverage test, with one of server_goodbye.cmake's calls planted back
  as glideslope_execute_process: red, "server_goodbye.cmake: a call that runs
  programs together (2 COMMAND) is glideslope_execute_process...". With
  `TIMEOUT 60` planted in it: red, "sets a TIMEOUT". On Windows, red on
  hung_report_check.cmake's refused TIMEOUT before its exemption was named.
- The report check, with the helper's `--keep` taken out: red, "hang: the
  first program's standard output is not said" - "(its leash kept nothing)".
- MSVC refused the first `fopen` (C4996), now an ofstream.
- Each reverted and green.

**Also run green**: on Linux debug, the leash and both coverage tests, the
report check and server_goodbye's; on Windows (windows-debug, through
tools/windows_build.sh) the report check (23 s), the leash's own test (50 s)
and a goodbye test.

**Hash.** `glideslope_cli selftest` untouched: no simulation code changed.
