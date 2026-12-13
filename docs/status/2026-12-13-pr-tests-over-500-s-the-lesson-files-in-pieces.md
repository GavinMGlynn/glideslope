# Pull-request tests over 500 s on Linux debug, in pieces: the lesson file's

2026-12-13. Part of the Phase 14a item that every test a pull request runs
take under 600 s on CI's Linux debug runners, with headroom: runners run at
0.68x to 1.20x, so each test measured over 500 s is split into pieces that
between them fly exactly its cases. Not ticked here: the pieces are
estimated, not yet measured on a green run.

## The splits

Seven tests of tests/unit/test_lesson.cpp, each a new family in
`pr_piece_families`. The longest recent Linux debug figure is given for each:

| whole (s) | split | pieces |
|---|---|---|
| no plan, within 2 ft from 75 s (606) | thirds of the 15 landplanes, both heights each | `the_{first,middle,last}_third_of_the_landplanes_given_a_take_off_with_no_plan_are_within_2_ft_of_their_height_from_75_s_after_the_hand_over` |
| a person rolling under an AI aircraft at 200 ft (586) | halves, by the AI aircraft | `a_person_who_lines_up_and_rolls_under_the_{slowest,fastest}_at_200_ft_lifts_off_inside_the_minimum_of_her` |
| no plan, 3,000 ft for ten minutes (581) | thirds of the 15 landplanes | `the_{first,middle,last}_third_of_the_landplanes_given_a_take_off_to_3000_ft_and_no_plan_hold_it_for_ten_minutes` |
| no stall in moderate turbulence (543) | thirds of the 16 aeroplanes of the catalogue | `the_ai_pilot_notices_no_stall_in_the_{first,middle,last}_third_of_the_catalogue_cruising_or_climbing_in_moderate_turbulence` |
| twenty knots fast at the gate (532) | thirds of the 16 taught the approach, the flying boat named in hers | `the_{first,middle,last}_third_of_the_approaches_twenty_knots_fast_at_the_gate_go_around_and_land` |
| too high for the zone (525) | the same thirds | `the_{first,middle,last}_third_of_the_approaches_too_high_to_touch_down_in_the_zone_go_around_and_land` |
| an AI departure behind a person who stays (524) | halves, by the person's aircraft | `the_slowest_and_the_fastest_departing_behind_a_persons_{slowest,fastest}_who_stays_in_the_circuit_depart_kept_apart` |

And two pieces that were not one flight, as they had been taken to be:

- `the_slowest_behind_a_persons_slowest_who_stays_in_the_circuit_leaves_it_kept_apart`
  (555 s) flew two flights: the person staying for the whole run, and
  staying until the one behind holds and then landing. Each is now a piece
  - `..._who_stays_in_the_circuit_for_good_leaves_it_kept_apart` and
  `..._who_stays_in_the_circuit_until_she_holds_leaves_it_and_lands_after_her_kept_apart`.
  The family's space gains the two ways she stays as its third dimension
  (8 cases, not 4); the other three pairs keep a piece each, both flights.
- `an_ai_aircraft_behind_a_persons_slowest_who_flies_away_down_the_approach_comes_back_and_lands_kept_apart`
  (547 s) flew the slowest and the fastest behind her. Each is now a piece:
  `the_{slowest,fastest}_behind_a_persons_slowest_who_flies_away_down_the_approach_comes_back_and_lands_kept_apart`.

No check is weakened. Each whole's function takes its slice (`only`, or the
pair lists); the counts a whole held of its space - 15 landplanes, 16
aeroplanes in the catalogue, one flying boat taught the approach - are held
in the coverage test, which now asserts twenty families in 59 pieces. The
wholes are no longer registered, out of the unit list, and their 1,800 or
3,600 s time limits taken off; the pieces have the pull-request pieces'
1,800 s.

## Verified

Locally on linux-debug, four at once: every one of the 23 new pieces passed
(399 s in all).

| piece | s |
|---|---|
| within 2 ft, thirds | 60, 57, 56 |
| 3,000 ft, thirds | 53, 53, 51 |
| turbulence, thirds | 52, 44, 59 |
| twenty knots fast, thirds | 64, 56, 44 |
| too high, thirds | 65, 55, 45 |
| rolling under the slowest, the fastest | 92, 89 |
| departing behind a person's slowest, fastest | 119, 108 |
| the slowest behind a person's slowest staying for good, until she holds | 67, 86 |
| the slowest, the fastest behind a person's slowest flying away | 99, 72 |

The two one-flight splits are uneven: 44:56 and 58:42 of their pair locally,
so at the measured 556 and 548 s the larger is about 312 to 318 s on CI -
still well under 500.

The coverage test passed (24 s). **Seen red:** the departure pieces' slices
cut to the slowest departing alone (`{one_of_two(0)}`): it failed with
"2 cases dropped, 0 flown twice, 0 outside its space"; reverted.

## Cost tables

In all seven, each whole taken out and each piece added at its share of the
whole's figure, rounded up - on linux-debug the longer of the table's figure
and the longest recent run's (202, 294, 194, 181, 178, 175, 262 s) - with a
dated header line saying they are estimated, until a green run measures
them. The two one-flight splits are estimated at their local shares, not
halves (from the review): 56% staying until she holds and 44% for good
(312 and 245 s of 556 on linux-debug), and 58% the slowest and 42% the
fastest behind a person's slowest flying away (318 and 231 of 548).

From the review, too: the turbulence and no-plan functions take their slice
by reference, with no whole path left (only pieces call them); the flying
boat left out is named once in each no-plan piece's log, not by every call
for the landplanes; and the coverage test's comment names the fast and high
approaches among the families its one flying boat is held for.
