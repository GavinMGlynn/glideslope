# The tests CI did not know the cost of (2027-01-02)

**Main's run 53160942240 went red with no test failing**: macOS debug's shard
1 of 13 was cut off at its 45 minutes with 150 of its 151 tests finished and
passed. The other twelve took 28 to 34 minutes for the same share of the
work, so that runner was slow. It is the first macOS shard cut off on main
since the shards were sized again (2026-12-22).

macOS debug runs on main alone, so its table of costs had fallen behind: 70
tests counted at 60 s each for want of a figure. They are measured now, and
508 others raised to their longer figure on three runs. At thirteen shards each
held 32.7 minutes of work, of the 33.75 the sizing allows (75% of 45), so
**macOS debug is at fourteen shards, 30.4 minutes each**: 1.4 times that, as
slow as the runner that was cut off, is 42.6. `macos-debug.known` is made
again, all 2,582 tests of the build, none awaiting measurement. The other tables have the tests they
lacked, 15 to 30 each.

**Windows clang is at eight shards, from seven.** With its 30 tests measured,
each of seven held 33.9 of the 33.75 minutes on a Windows machine, which
registers more tests than the Linux build these were first checked on (#614's
run 53182995262).

**Linux debug's table is as it was.** It holds each test's longest of 21 runs,
against slow runners (2026-12-31), and three runs would have lowered it. Its
nightly shards were at 44.9 of the 45 minutes the sizing allows, and the test
of her law lost by a slow frame, landed with this, took them to 45.1: it is
at nineteen shards, from eighteen.

## Verification

All seven `every_*_ci_test_shard_is_dealt_and_between_them_they_run_every_test_once`
pass, and
`every_test_macos_debug_runs_is_measured_in_its_cost_table_or_named_with_its_reason`.
Not shown: that no macOS shard is cut off again. A second one would be
a plan item.
