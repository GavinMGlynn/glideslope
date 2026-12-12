# Every test a pull request runs, under ten minutes on Linux debug (2026-12-12)

**The scope** (the owner, 2026-12-12): every test a pull request runs - not
labelled nightly, timing or gust_sweep - takes under 10 minutes (600 s) on
CI's Linux debug. Nightly and gust-sweep tests are out of it. A slow runner
takes 0.56 to 1.25 times the table's figure
(2026-12-12-a-slowed-ci-runner-is-told-from-a-test-that-hangs.md), so a
piece is aimed at about 480 s of table.

**Before**: fifteen such tests over 600 s in `tests/ci_costs/linux-debug.txt`
(`ctest -N -LE "timing|nightly|gust_sweep"` against the table, 1,808 tests).

## What changed

**Nine in-process tests that walked a space are pieces**
(`pr_piece_families`, end of `tests/unit/test_lesson.cpp`). A piece is a
slice - each of `firsts` with each of `seconds`, in each of `whens` (a
situation, or a bearing) - flown by the very function the whole was flown
by, which asserts every case of its slice flown. Each piece prints how many
of its whole's cases it holds.

| Whole (table, s) | Pieces | Cases a piece | Estimate a piece, s |
|---|---|---|---|
| a circuit gives way to a person straight in ... each with each (1,503) | 6: the one in the circuit x the situation | 2 of 12 | 251 |
| two going around together, the slowest, the C172P and the fastest (1,289) | 3: the one ahead | 3 of 9 | 430 |
| a circuit and a straight-in or a departure ... each with each (1,019) | 3: the situation | 4 of 12 | 340 |
| behind a person who stays in the circuit ... each with each (947) | 4: the pair | 1 of 4 | 237 |
| going around beside rising ground (925) | 3: thirds of the 16 taught the approach | 6, 5, 5 of 16 | 347, 290, 290 |
| the one behind whose leader goes around again (851) | 2: the C172P ahead, the C172P behind | 2 of 4 | 426 |
| on raised ground, climbing before her hold (755) | 2: the person's aircraft | 2 of 4 | 378 |
| behind a person who flies away down the approach (686) | 2: the person's aircraft | 2 of 4 | 343 |
| nowhere to divert, behind a person told to leave (610) | 2: the one behind | 1 of 2 | 305 |

**Coverage is asserted**: `the_pieces_a_pull_request_runs_between_them_fly_every_case_of_their_whole_test_once`
states each whole's space independently of its pieces (the slowest and the
fastest each with each in all three situations; the four racetrack pairs
by name; every aeroplane taught the approach), and holds the union of the
pieces' slices to it - nothing dropped, nothing twice, nothing outside -
with every piece registered once and the whole no longer registered: 9
tests, 27 pieces, 67 cases. `the_tests_of_a_person_flying_away_fly_every_bearing_once`
counts down-the-approach as flown when its pieces are all registered.
**Seen red**: the racetrack's second piece cut to the Cub alone and the
rising-ground thirds made to overlap (`<=` for `==`) - it failed with "1
cases dropped" and "11 flown twice", and passed again once reverted.

**Every lesson** is 21 pieces of two (`EVERY=21`), not seven of six: each
piece holds lessons k and k + 21, two exercises three apart, at most one a
circuit - and two of the lessons of the every-seventh piece k mod 7 (778 to
927 s). Each still asserts how many it flew of how many it holds. Fourteen
new ports, from those no test claims (`every_fixed_test_port_lies_outside_...`
green; 24883, the first pick, was another test's `${PORT} + 4`).

**The copilot's landing as recorded** stayed 1,060 s of the session's clock
after its route - a wait on time; real-time-bound, it took 1,075 to 1,087 s
on every preset. The CLI's new `--copilot-until-at-rest` leaves once the
route has her at rest (under 0.1 m/s for two seconds of the session's
clock, as `--until-landed` asks of a learnt landing); 1,060 s is now only
the most it waits, for a model asked now that flies a waypoint first. The
test asserts the client left on that event. Played back she stops 501 s in,
so the test is about 515 s - estimated as the table's figure less the 572 s
no longer waited.

## Figures

Estimated, not measured, until a green run measures them: each piece its
whole's figure times its share of the cases, rounded up; a lesson piece a
third of its every-seventh piece's figure and 20 s for its own start; the
landing its figure less 572 s (the tables' header line, 2026-12-12, says
so). The largest PR-run figure in linux-debug is then 587 s (two tests
untouched here), the largest piece 430 s.

## Left

The figures are estimates until CI has measured them: the item stays open
until a green run's figures put every PR-run test under 600 s on Linux
debug.
