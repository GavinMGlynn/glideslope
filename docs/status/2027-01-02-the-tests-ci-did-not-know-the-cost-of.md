# The tests CI did not know the cost of (2027-01-02)

**Main's run 53160942240 went red with no test failing**: macOS debug's shard
1 of 13 was cut off at its 45 minutes with 150 of its 151 tests finished and
passed. The other twelve took 28 to 34 minutes for the same share of the
work, so that runner was slow. It is the first macOS shard cut off on main
since the shards were sized again (2026-12-22).

macOS debug runs on main alone, so its table of costs had fallen behind: 70
tests counted at 60 s each for want of a figure. They are measured now, and
508 others raised to their longer figure on three runs. Each shard holds 32.7
minutes of work by the table, of 45. The other tables have the tests they
lacked, 15 to 30 each.

**Linux debug's table is as it was.** It holds each test's longest of 21 runs,
against slow runners (2026-12-31), and three runs would have lowered it. Its
nightly shards are at 44.9 of the 45 minutes the sizing allows, so the next
long test there needs a nineteenth shard.

## Verification

All seven `every_*_ci_test_shard_is_dealt_and_between_them_they_run_every_test_once`
pass. Not shown: that no macOS shard is cut off again. A second one would be
a plan item.
