### macOS shards: a week on main without one cut off, and macOS release's table measured whole, 2026-12-22

Phase 14a, "macOS shards are sized as if three tests ran at once; about 1.8
do", is ticked. Its verification, the owner's (2026-12-12): macOS release's
cost table measured again with nothing in it unmeasured or stale, and no
macOS shard cut off at its limit for a week of runs on main.

**The week.** The item's last change landed on main on 2026-12-14 at 12:14
UTC (b2ea21e7). Since then main has had 52 ci.yml runs, and they ran 683
macOS test jobs (first 2026-12-14 12:28, last 2026-12-22 04:57 UTC): 679
passed and 4 failed. None of the 683 was cancelled or cut off. The longest
took 41.6 minutes, against the jobs' 45-minute limit (macOS debug 8/13 of
run 50479836396). The next longest were 38.9 and 38.2 (macOS release 6/7
and 5/7 of run 50380039848). Each of the 4 failures was one test, failing
well inside the limit:

- 50529959687 and 50479836396: the F-35B's both-ends law at her full
  loading, moved to the nightly by its own pull request;
- 50282525071: `a_client_slower_to_prepare_than_the_servers_timeout_...`;
- 49925498234: the F-22A against a server held up.

(Main's macOS debug build of run 51000423753 failed cloning a submodule, an
infrastructure failure; it ran no tests.)

**The table.** `tools/ci_test_costs.py 51017347683 50979975917 50671481697`:
#586's and #585's green full runs, and main's green scheduled run of
2026-12-20, which runs the gust sweep and the nightly-labelled tests. It
measured 2,535 tests, and every line is a measured figure; the estimates of
2026-12-13 to 12-21, about 25 of them, are gone. Checked against ctest's
list of tests (Linux's names, `_on_vulkan` read as macOS's `_on_metal`):

- nothing ctest runs on macOS lacks a figure; the three tests it lacks
  (`every_test_macos_debug_runs_is_measured_...`,
  `the_server_links_no_display_library`,
  `the_server_runs_with_no_display_and_refuses_a_window_there`) are inside
  `if(CMAKE_SYSTEM_NAME STREQUAL "Linux")` and never run there;
- no name in the table is a test no longer.

The other presets' tables were written by the same run and put back
unchanged; they are not this item's.

**Verification.** The shard tests for every preset deal from the new table,
and they pass.
