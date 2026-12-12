# The divert test in two; the circuit thirds measured

2026-12-13. Two open Phase 14a items move here; neither is ticked.

## The circuit thirds measured

#539's green full run, 48979358929, measured the six circuit-lesson thirds
(`tools/ci_test_costs.py 48979358929`, in a scratch copy; only the six figures
taken into the tables). On linux-debug, in seconds:

| third | by the book | the instructor's |
|---|---|---|
| first | 79 | 121 |
| middle | 101 | 104 |
| last | 132 | 195 |

Every other table took its six figures too (macos-release 6 to 9 s), but for
macos-debug, which no pull request runs; its estimates stay.

## The diversion with her hold out of reach, in two

The same run put one pull-request test over 600 s on linux-debug:
`an_ai_aircraft_whose_hold_is_out_of_her_reach_diverts_to_another_runway_kept_apart_the_slowest_and_the_fastest`,
604 s. Its figure has been 476 to 860 s on three runs, so the watch
(2026-12-12) ends here: it is split, as its sibling with nowhere to divert
was, into one test for each aircraft behind the person's C172P -
`the_slowest_whose_hold_is_out_of_her_reach_diverts_to_another_runway_kept_apart`
and `the_fastest_...`. It is a thirteenth family in `pr_piece_families`, so
`the_pieces_a_pull_request_runs_between_them_fly_every_case_of_their_whole_test_once`
asserts the two fly its two cases once between them; it now asserts
thirteen families in 38 pieces. The whole is no longer registered, and its
1,800 s time limit is taken off; the pieces have the pull-request pieces'.

Locally, on linux-debug three at once: the slowest 127 s, the fastest 71 s,
the coverage test 22 s, all passed.

**Seen red:** the fastest piece pointed at the slowest
(`one_of_two(0)`): the coverage test failed with "1 cases dropped, 1 flown
twice, 0 outside its space"; reverted.

Each table's estimate for each piece is half the longer of its whole's
figure there and on run 48979358929, rounded up (linux-debug 302 s each,
from 604; macos-debug, not run there, half its own), until a green run
measures them; the whole is taken out of all seven tables (from the review:
half the table's older 477 was too low).

## What is owed

- **Every test a pull request runs under 10 minutes on Linux debug**: the
  two diversion pieces measured under 600 s on a green run, then ticked.
- **macOS shard sizing**: the same two measured in macos-release's table;
  then the week of runs on main with no macOS shard cut off.
