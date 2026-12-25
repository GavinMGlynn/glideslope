# The quit-mid-refresh tests run nightly only (2026-12-26)

Both cases of `client_quits_mid_refresh.cmake`, on every GPU driver, are
labelled nightly and named in `tests/cmake/nightly_tests.cmake` (nine
entries now). Each failed on CI twice for one cause: the quit during a
refresh ended more than 2 s after the control's quit did. All four were on 2026-12-25 (UTC); the stalled case's two were two jobs of one run, on two Linux builds, the same symptom as the 429 case's in two runs. That the four share a cause is not shown, only that each ended late the same way.

| Case | Run | Job | Control, quit (ms) |
|---|---|---|---|
| 429 | 51759781200 (#593) | ubuntu linux-debug | 774, 3005 |
| 429 | 51801822465 (#594) | macos-release (Metal) | 1386, 3952 |
| stalled | 51801822465 (#594) | rocky linux-release | 643, 2934 |
| stalled | 51801822465 (#594) | ubuntu linux-debug | 903, 3042 |

## Not cloud drift

Three of the four are on #594's full run, so its client was measured
against main's on the development machine (Linux debug, Vulkan), two runs
each, main's `src/` checked out and the client alone rebuilt:

| Client | 429: control, quit | stalled: control, quit |
|---|---|---|
| main | 503, 487 / 531, 535 | 524, 1224 / 499, 1240 |
| #594 | 518, 489 / 528, 591 | 492, 1234 / 488, 1250 |

They measure alike. The stalled quit's 0.7 s past its control is there on
main too; on a runner it grew past 2 s. The cause is not named.

## Per-driver names in the nightly list

These tests are made once per GPU driver, so the list says each by its
name up to `_on_` and a `*`. `ci_shards.cmake` takes that for every
driver's test of the build it checks (at least one, or it fails) and
still wants exactly the labelled tests. With the stalled case left
unlabelled the check failed: "9 nightly entries expected, 9 named; 8
tests labelled". Put back, it passes.

## Coming back

The Phase 12a item **The quit-mid-refresh tests come back to pull
requests**: once they pass seven nights in a row, or the cause is named
and fixed.
