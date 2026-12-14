# Every pull-request test measured under ten minutes on Linux debug

2026-12-13. Ticks the Phase 14a item "Every test a pull request runs takes
under 10 minutes on CI's Linux debug". It also gives the macOS item a fully
measured table, so that item's week starts from this landing.

## What was split

On 2026-12-13 the owner set a line of 500 s rather than 600, for headroom on
slow runners. Every PR test measured over 500 s on a recent green run was
split into pieces that between them fly every case of the whole once, with
the coverage asserted:

- **#540:** the diversion with her hold out of reach, in two.
- **#541:** the J-3 Cub's learnt landing in the most headwind, in two halves
  of her gate's corners. Lesson piece 11, as every forty-second lesson from
  11 and from 32, with a new test that the lesson pieces fly all 42 lessons
  once.
- **#542:** seven tests of tests/unit/test_lesson.cpp in pieces, and two
  that were already pieces split a flight each. Its coverage test asserts
  20 families in 59 pieces.

The status files of 2026-12-13 hold the details.

**Two stay whole, by the owner's decision.** Neither has an honest split:

- `four_players_joining_on_final_...` is the only run that flies the fourth
  place, which comes after three landings in a row.
- The copilot's recorded landing is one question and one landing.

Running their servers at twice real time was tried and taken back. It pins
the predicting clients at their pacing ceiling, which the server avoids
itself when a predicting client is present. If either goes over 600 s, it
becomes its own item.

## Measured

`tools/ci_test_costs.py 49077332548 49100324691` measured #542's two green
full runs. Both ran #542 on top of #541. The longer of the two figures was
merged by hand into each table:

- A measured test takes its new figure, every piece's estimate among them.
- A test not run there (nightly, timing, gust_sweep, or another system's)
  keeps its figure.
- No shard warned of a gone or unmeasured test.
- macos-debug is not measured, because no pull request runs it.

| preset | measured | changed | now |
|---|---|---|---|
| linux-debug | 1,868 | 1,130 | 2,461 |
| linux-release | 1,873 | 649 | 2,466 |
| macos-release | 1,870 | 552 | 2,463 |
| windows-clang | 1,916 | 772 | 2,509 |
| windows-debug | 1,911 | 1,029 | 2,504 |
| windows-release | 1,916 | 764 | 2,509 |

**Verification:** the 1,868 tests ctest lists without the labels nightly,
timing or gust_sweep are all in linux-debug.txt, and all are under 600 s.
The longest are the two left whole, at 588 and 562 s.

## Watched

Six more tests measured 500 to 555 s on these runs. Their shards ran at
0.58 to 1.15 times measured cost, and the slowest diversion piece ran 282 s
on #540's run and 555 s here. A line at 500 moves with the runners. The
owner ruled (2026-12-13) that 500 s was the line for this split round, not a
standing rule: the item ticks at its own 600 s, and these six are watched,
not split again. One that goes over 600 s becomes its own item:

- the slowest diversion piece (555 s)
- the slowest behind a person's fastest who stays (531 s)
- the 737-300 and A320 handed over after lift-off (515 s)
- the F-22A's orbit heading north (510 s)
- the F-15C and F-35B handed over (503 s)
- two going around together behind the slowest (500 s)

## The macOS item

macos-release's table is now fully measured, with nothing estimated or
gone. The owner's week of runs on main with no macOS shard cut off at its
limit counts from this landing.
