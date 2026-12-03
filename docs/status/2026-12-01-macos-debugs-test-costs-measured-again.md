### macOS debug's test costs measured again, 2026-12-01

**Not finished.** The table now measures 2,280 of the 2,339 tests of the
build; 57 are named as never run on macOS debug, and 2 newer than every run
the table was measured from (this check itself, and
`a_cli_landing_her_vertically_with_a_gear_stated_is_refused`) await
measurement (see below), to be measured by the next full macOS debug run. The
plan item stays open for them. These are #458's own figures; landed on train
#485 with #483's and #484's three new tests, the check reads 2,342 tests, 5
awaiting.

**What was wrong.** 110 of macOS debug's tests were in no table and each
counted 60 s.

**Measured.** `tools/ci_test_costs.py --finished` over nine runs, the longest
figure kept: full runs 46356690698 and 46310080671 (every non-sweep test),
and scheduled runs for each sweep day (Mon 43983673373, Tue 45314548432,
Wed 45725279071, Thu 44632773031, Fri 45915804120, Sat 46196280043, Sun
46317841938), since a debug preset runs one seventh of the gust sweep a
night. Only `tests/ci_costs/macos-debug.txt` was kept from the tool's
output; the other presets' tables are untouched. (The Monday and Thursday
runs were red or cut off on other jobs; their macOS debug shards' finished
tests are counted.)

**The check.** `every_test_macos_debug_runs_is_measured_in_its_cost_table_or_named_with_its_reason`
(`tests/cmake/macos_debug_costs.cmake`): every test of the build is in the
table, or `macos-debug.exempt` names it as one macOS debug never runs (Vulkan
tests, Linux-only server tests, the five `timing` tests debug runs leave
out) ; a test not in `macos-debug.known` (the build's tests when the table was
measured) is new, passes, and is printed by name as awaiting measurement, so a
test-adding PR stays green; a known test that is unmeasured fails. A `never`
line that matches nothing fails. It states the space (when first written: 2,305 tests, 2,245 measured, 56
never run, 4 awaiting; now 2,339, 2,280, 57 and 2, below). **A known gap,
accepted:** a test missing from `macos-debug.known` passes as awaiting, said
only in the check's output, until `known` is made again. **Registered on
Linux alone**: `known` and the exempt file are written against a Linux
build's list, and on Windows and macOS two tests the exempt file names are
not registered, so there it failed (the train's full run, #485).

**Seen red.** With one entry removed from a copy of the table it failed
("1 tests are unmeasured"); with the entry removed from `macos-debug.known` as well the test is only
listed as awaiting and the check passes. All reverted.

**Not changed.** No simulation code; the selftest hash is untouched.

**Re-measured, 2026-12-02.** Nightly 46848519764 (a dispatch) has no macOS
debug jobs, so the table was measured again from main's full runs that do:
46806641994 (d7020ad8, one shard red), 46768295507 and 46727274571, the
longest figure kept beside the earlier nine runs'. That measured the three
tests of #451 and #452. `macos-debug.known` was made again from the rebased
build. Of 2,339 tests: 2,280 measured, 57 never run on macOS debug, 2
awaiting measurement (this check itself, and
`a_cli_landing_her_vertically_with_a_gear_stated_is_refused`, newer than those
runs). At ten shards the dealing held 38.2 minutes of work each on a Linux
listing, over the 33.75 a shard may hold; the size is asserted only on a macOS
host, so the Linux check could not say (I first reported 37.6 and called it
fine; it was not). ci.yml now deals macOS debug in 13: 29.4 on the Linux
listing, about 31.7 with Metal's 50 tests, which it lacks. The first full run
on macOS asserts it. The plan item stays open for the two.

**Windows debug's table, on the train (#485).** Its shard 3/13 ran past its
45 minutes three times running (run 46948186269, the last with Actions
healthy) and was cut off with its tests passing: two tests new to the table
since it was measured, costed at 60 s, took 270 s each, and 444 others had
grown. `tools/ci_test_costs.py --finished` over the train's runs 46928273374
and 46891719116, merged into the table: each test the longer of its figure
and theirs, 45 new to it, 444 raised, a test those runs did not run keeping
its figure (the tool alone keeps only what the runs ran, and would have
dropped the 596 the night's runs alone run). On Windows, the full run that
followed (46984394714) found each of 13 shards holding 34.1 minutes of work a
night's way, over three quarters of 45: Windows debug goes to 14. Its Linux
debug shard 10/15 was cut off at 60 on the same take-over tests, so Linux
debug's table was measured the same way (44 new, 537 raised): 42.3 minutes a
shard at most at 15, a night's way, inside 45; and nightly.yml's repeat job,
those figures five times over, held 96.0 a shard at 10, over 90: it goes to
12, about 80. Train #485's full run 46998374353 passed with them: on Windows,
its shard check held the 14 to three quarters of 45.
Train #487's full run 47008659778 found windows-clang's 6 shards each holding
33.8 minutes of work a night's way, over 33.75, with 44 unmeasured tests, this
train's among them, at 60 s each: windows-clang goes to 7, about 29 each.
