# Every cost table measured again; the circuit lessons in thirds

2026-12-12. Two open Phase 14a items move here; neither is ticked.

## The cost tables

`tools/ci_test_costs.py 48931101961 48953224459` - #537's and #538's green
full runs - measured every test those runs ran on linux-debug, linux-release,
macos-release, windows-clang, windows-debug and windows-release, the longer
of the two. The tool writes only what the runs ran, so its tables were merged
into the old ones by hand, not taken whole: a measured test takes its new
figure (the pieces' estimates from #537 and #538 among them, the copilot's
landing's 1,087 s now 560); a test the runs did not run - nightly, timing,
gust_sweep, or another system's - keeps its figure; the names the runs' own
logs said are no longer tests are taken out (37 from macos-release, 1 from
windows-debug), and so are the two wholes #538 split - the level go-around
and the Clang check - which #537's run still ran, so the merge had taken them
in as measured (from the review). macos-debug, which no pull request runs, is
not measured; it gains only the circuit thirds below. "Now" is each table's
count with the circuit thirds in.

| preset | measured | changed | stale out | now |
|---|---|---|---|---|
| linux-debug | 1,848 | 1,098 | 0 | 2,443 |
| linux-release | 1,853 | 660 | 0 | 2,448 |
| macos-release | 1,850 | 596 | 37 | 2,445 |
| windows-clang | 1,896 | 784 | 0 | 2,491 |
| windows-debug | 1,891 | 1,028 | 1 | 2,486 |
| windows-release | 1,896 | 837 | 0 | 2,491 |

## Every test a pull request runs, under ten minutes

With the tables measured, of the 1,846 tests a pull request runs on Linux
debug (not labelled timing, nightly or gust_sweep) one was over 600 s:
`an_instructor_demonstrates_a_circuit_and_hands_it_over`, 601 s on #538's run
(shard at 1.07 times its measured cost) and 424 s on #537's (1.06). Its
sibling `the_circuit_lesson_flown_by_the_book_leaves_an_empty_debrief` was
577. Both fly the fourteen aeroplanes taught the circuit; both are now three
pieces each in `pr_piece_families`, a third of the aeroplanes each, the
C172P's hand-over without a put-back in the piece that flies her. The
coverage test holds twelve tests in 36 pieces, 111 cases, and the fourteen
aeroplanes taught the circuit the wholes each required, with the C172P
among them, whose hand-over without a put-back the whole always flew. Locally 48 to 61 s a
piece. Their table figures are estimates: a third of the whole's, rounded up.
The next largest measured: 587 s (the person lining up under an AI aircraft
at 200 ft), 580 (four players joining on final).

**Seen red**: the instructor's last third left unregistered - "an_instructor_
demonstrates_a_circuit_and_hands_it_over: 4 cases dropped"; fifteen required
instead of fourteen - "the circuit lesson: 14 aeroplanes taught it, not
fourteen"; the C172P looked for as "c172q" - "the c172p is taught the
circuit" failed. All passed again once reverted.

## macOS shards' sizing

The item said macOS shards were sized as if three tests ran at once while
about 1.8 did. Over 141 green macOS shards of 13 runs (#537's and seven other
pull requests' full runs, five of main's), tests did overlap less than three
(2.2 on debug, 1.8 on release, in the middle) - but so did every system's
against its four, and the dealing already weighs a test that holds the
runner (RUN_SERIAL, PROCESSORS) at all of it: a macOS debug shard of 64
minutes' test time ran 26.1 against its 26.7 estimated. Real time over
estimate, in the middle: macos-debug 0.94, macos-release 1.02, the others
0.91 to 1.02; at worst 1.37 to 1.59 on every system. The worst macOS one,
1.43 (run 48664599677, macos-release 3/7, 41.9 of 45 minutes), dealt 38 tests
the table had not measured at 60 s each. No macOS shard was cut off at its
45-minute limit from 11-28 to 12-12: every macOS job over 45 minutes was a run
cancelled by a newer push.

The owner reworded the verification (2026-12-12): macOS release's table
measured again, nothing unmeasured or stale, and no macOS shard cut off at
its limit for a week of runs on main. Measured here, stale names out; the six
circuit thirds are estimates until a run measures them. Owed: those, then the
week.
