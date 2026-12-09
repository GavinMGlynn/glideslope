# 2026-12-09: every test macOS debug runs is measured

**What now works.** macOS debug's tests are dealt to its shards by what each
was measured to take, and none is counted at the 60 s given to an unknown one.

`main`'s full run 48196435226 (green, its 13 macOS debug shards included)
measured 1,786 tests, 17 of them for the first time. 589 it did not run, the
gust sweep's among them, keep the figures of the earlier runs the table's
header names, the nights' included. Where both have a figure the longer is
kept. Eight names no longer tests are dropped.

It is `main`'s run on a push, not a night's: a night runs the same macOS debug
tests and adds the gust sweep, whose figures were already from nights.

**Verification.**
`every_test_macos_debug_runs_is_measured_in_its_cost_table_or_named_with_its_reason`:
of 2,383 tests of the build, 2,325 measured, 58 never run on macOS debug, each
with its reason, and 0 awaiting measurement. The 58th is that test itself,
which Linux alone registers. Seen red with one measured test taken out of the
table.

Those are the tests of `main` at b6a46b11, the code that run ran. A test newer
than it is listed as awaiting measurement until the table is measured again,
since macOS debug runs on no pull request. The speed capture's two
(2026-12-09-stovl-capture-told) land with this and are the first.
