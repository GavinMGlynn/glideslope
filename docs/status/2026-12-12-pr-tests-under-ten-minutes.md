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
The whole rising-ground test asserted exactly one flying boat among those
taught the approach; its pieces check only their own slice's, so the
coverage test now counts the flying boats of the whole space and fails
unless there is one (from the review). Seen red with two required: "1
flying boats taught the approach, not one"; green again once reverted.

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
the most it waits, for a model asked now that flies a waypoint first. Flown
by the AI means her route's controller or the learnt landing the server
hands her to at its gate (`Controller::learnt_landing`), unwrecked. The
test asserts the client left on that event. Played back, on this machine's
linux-debug she stopped on the runway 500 s in and was at rest 554 s in -
she taxis on before she is still - and the test took 558 s, against 1,087
on CI before; estimated at 568 s, the table's figure less the 519 s no
longer waited. It flies in real time, so a slow runner adds little: the
1,075 s it waited before took 1,077 to 1,087 s on every preset.

## Figures

Estimated, not measured, until a green run measures them: each piece its
whole's figure times its share of the cases, rounded up; a lesson piece
54% of its every-seventh piece's figure where it holds a circuit (seven of
the 21) and 25% where not; the landing its figure less 572 s (the tables'
header line, 2026-12-12, says so). The largest PR-run figure in
linux-debug is then 587 s (two tests untouched here); the largest piece
501 s, the circuit lesson piece of the old 927 s piece, and the largest of
the 27 in-process pieces 430 s.

**Measured on this machine's linux-debug**, four at once (CI's runners
took 2.2 to 3.4 times these for the wholes), every piece passing:

| Pieces | Local s each |
|---|---|
| a circuit and a straight-in or a departure, by situation | 142, 154, 178 |
| two going around together, behind the slowest, the C172P, the fastest | 172, 144, 144 |
| the racetrack, C172P ahead / C172P behind | 130, 133 |
| on raised ground, the person's slowest / fastest | 122, 137 |
| flying away down the approach, the person's slowest / fastest | 170, 145 |
| nowhere to divert, the slowest / the fastest behind | 168, 105 |
| rising ground, first / middle / last third | 111, 101, 58 |
| a person straight in or departing, six pieces | 60 to 96 |
| behind a person who stays, four pairs | 100 to 150 |
| every twenty-first lesson from 4, 11, 18 (the old piece 4's, 927 s on CI) | 91, 205, 90 |

The lesson pieces are not even: the one holding the circuit took 53% of
the three, which is where the 54% above comes from - about 490 s on CI's
figure for the heaviest, under 600 but over the 480 a slow runner's 1.25
leaves room for.

## Left

The figures are estimates until CI has measured them: the item stays open
until a green run's figures put every PR-run test under 600 s on Linux
debug. The seven circuit lesson pieces (estimated 421 to 501 s) are the
nearest; if a run puts one past 600, the circuit lesson wants a piece of
its own.
