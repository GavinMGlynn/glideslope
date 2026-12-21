### Every multi-process test fails with its programs' output when one hangs, 2026-12-22

Phase 14b, "Multi-process test scripts without a time limit". **Closed**: every one of the 132
calls in 117 scripts that run programs together was shown, on its real
script, failing with HUNG and each of its programs' outputs (Linux; see
the walk for what it shows and does not).

**What was there.** The 2026-12-04 count (85 scripts naming `--until-empty`,
eight with no TIMEOUT) undercounted: read call by call, 132 calls in 117
scripts run programs together - more than one COMMAND (a client|server
pipeline, a stub and the script it serves), or a server with
`--until-empty` - and only two of them had a time limit of their own
(server_hand_over_model.cmake's and leash_check.cmake's). The rest had at
most a warm-up's TIMEOUT. Of the eight named then, server_flags.cmake runs
no programs together (it names `--until-empty` as a flag `--dry-run` reads);
the other seven are among the 132. (A first count of 133 in 118 read
cli_plan_flown.cmake's `"${COMMAND}"` as a keyword; its one program is
back on glideslope_execute_process.)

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
- **On a hang it fails saying HUNG**, each program's exit state, and the tail
  of each program's standard output and standard error under its own
  heading (on standard error verbatim, then a FATAL_ERROR naming it, whose
  call stack names the call), plus any SHOW_IF_HUNG file. **The report is
  kept under 96 KiB**, each output an equal share (at most the 64 KiB kept,
  at least 2 KiB), and the programs that did not end come first: ctest's
  JUnit file and dashboard keep only a failed test's first 300 KiB
  (`--test-output-size-failed`, 307200 bytes; CI writes JUnit). Measured
  here: a test printing 400 KB is shown whole on the console with
  `--output-on-failure`, and cut to its first 307 KB, its last lines lost,
  in `--output-junit`.
- **No time left is not a hang**: a call whose script's earlier work used
  the whole budget fails "no time left ... nothing has hung here".
- **Under plain `ctest`**, with no preset, a test with no TIMEOUT of its own
  has ctest's 1500 s default (or `--timeout`), and is still told the
  presets' 900 s, so it fails saying HUNG sooner than ctest would have
  ended it, never later; leash.cmake says so.
  server_hand_over_model.cmake's own HUNG message is replaced by it, its
  client's `--heard` file shown; its "no time for another hand-over"
  budget, which was 840 s written out, is now the test's limit less the
  same margin, from the same start.
- **The leash keeps what each program said**: `glideslope_leash --keep PATH`
  passes the program's two outputs on through pumps (a thread each) and
  writes the last 64 KiB of each to PATH.out and PATH.err as it exits; a
  reader gone stops the pump, so the program finds out as it would have.
  POSIX and Windows. Once its pumps have started it leaves only by
  `std::_Exit`, after writing them, on every path: a detached pump may
  still be in `keep()`, and returning from main would destroy what it
  writes to.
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
reaches fails the walk. A walked call also writes its report, as said, to
GLIDESLOPE_HUNG_WALK_REPORT, for a script whose caller passes it on
rewrapped (server_started_again.cmake's). server_window.cmake's test skips
with no display though its walked call opens no window (the window is the
server's, the stand-in), so the walk gives it a display that is not there. It
is too slow for pull requests (46 min here, four at once), so it is a tool,
run here; the pull requests hold the tests below.

**What the walk shows, and what not.** It shows each call's report: HUNG,
each program's exit state and outputs, the call named. It does not show the
budget against ctest's limit - its deadline is forced to 20 s - which
hung_report_check.cmake's cases and test_timeouts_given.cmake show instead.
Only the last program of each call is hung; the others run as they would.
Linux only: on Windows the report check, its seven cases, is green
(windows-debug, through tools/windows_build.sh), but the walk is not run
there - tools/windows_build.sh runs ctest by name in the Windows copy, and
the walk, a Python driver over about 260 test runs taking 46 min,
is not set up to run in it.

**The walk's result**: one run of the final tools/hung_walk.py over every
site, Linux debug, under the heavy lock, four tests at once, 2026-12-22:
"132 of 132 calls in 117 scripts shown failing with HUNG and every program's
output, in 2736 s". Seven sites were reached at depth 1, in a script that a
stub's pipeline or another script runs. A depth-1 site costs about 885 s:
the inner script fails at once, and the outer pipeline's stub then waits
out the outer call's own budget before that call also says HUNG, which is
the helper doing what it says. Earlier runs, made while the walk itself was
being fixed (reaching depth 1, the rewrapped report, the missing display),
are not counted. hung_report_check.cmake is left out, with its reason given
in the walk: it is glideslope_run_programs' own test, whose child scripts'
calls hang or are refused by its own making, and it checks each report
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
  (hung_report_check.cmake): seven cases, each a script of its own, read
  from outside: two programs, the second hanging on a grandchild, under a
  30 s test limit - fails within 25 s, HUNG, each program's four lines under
  its own heading, exit 0 and the timeout, the shown file; the walk's
  stand-in; programs that end returning as glideslope_execute_process does;
  **chatty**, the programs saying 150 KiB on three of their four outputs -
  the report under 120 KiB, the hung program first, every program's last
  words in it; **nested**, a call whose program is a script whose own call
  hangs - under a 40 s limit the inner says HUNG at 15 s, 10 s before the
  outer's deadline, and the outer returns; a call's own TIMEOUT refused; no
  GLIDESLOPE_TEST_TIMEOUT refused. About 50 s.
- `every_test_is_told_its_own_ctest_timeout_or_the_presets_when_it_has_none`
  (test_timeouts_given.cmake): reads the CTestTestfile ctest itself reads,
  each test's block from its add_test to the next; "2537 of 2537 tests told
  their own time limit: 809 their TIMEOUT, 1728 the presets' 900 s" on Linux,
  2580 of 2580 on Windows. Its first reading read none on CI's Windows
  runner, green here on both: that runner's CMake writes test names quoted
  ("...") where this machine's brackets them ([=[...]=]), which the
  reading's own report of the file showed. It reads both, shown on a copy
  of this machine's file with every name quoted.
- `every_call_that_runs_programs_together_has_the_tests_time_limit_and_says_what_each_said_if_one_hangs`
  (hung_coverage.cmake): reads every call whole and fails on one that runs
  programs together and is not glideslope_run_programs, or a
  glideslope_run_programs with a TIMEOUT, but for its named exemptions
  (leash_check.cmake, whose pipeline is the leash's own timeout under test;
  hung_report_check.cmake's one refused TIMEOUT). It asserts its figures
  exactly and says them: "219 of 219 scripts read: 139 calls of
  glideslope_run_programs in 118 scripts - the tests' 132 in 117 and
  hung_report_check.cmake's own 7 - and 1 exempt above; 385 calls run one
  program each". A call added or taken away moves them, and they move with
  it.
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
- The report check's chatty case, with the share and the order taken out:
  red, "its output is 197786 bytes, over the 120 KiB that keeps it whole".
  Its nested case, with the 10 s per level taken out: red, the outer call
  hung too ("HUNG: 1 program(s) ... within 25 s").
- The timeouts check, with one test's GLIDESLOPE_TEST_TIMEOUT made 900 in a
  copy of the CTestTestfile: red, "told 900 s, its ctest TIMEOUT is 300 s".
- On Windows, the nested case red twice on its own reading - its program
  names (cmake.exe) and a second's start - before it read them.
- MSVC refused the first `fopen` (C4996), now an ofstream.
- Each reverted and green.

**Also run green**: on Linux debug, the leash and both coverage tests, the
report check and server_goodbye's; on Windows (windows-debug, through
tools/windows_build.sh) the report check (51 s, all seven cases), the
coverage, timeouts and port checks, the leash's own test (49 s) and a
goodbye test. `compiles_clean_under_clang` green.

**Hash.** `glideslope_cli selftest` untouched: no simulation code changed.
