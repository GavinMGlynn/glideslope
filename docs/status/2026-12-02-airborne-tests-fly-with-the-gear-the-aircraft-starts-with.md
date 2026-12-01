# Airborne tests fly with the gear the aircraft starts with

**What was wrong.** `sim::Controls::gear` is 1, down. A test that handed a
controller, an autopilot or the aircraft itself controls made from nothing
lowered the gear of every aircraft whose gear retracts, whatever its start
said - an airborne start with `ic.gear = 0.0` was flown gear-down from its
first step. Found on 2026-10-13 (the climb-capture item); the reviewer of #178
counted about a hundred such declarations.

**What changed.**

- `tests/unit/as_started.hpp`: `controls_as_started(aircraft)` - Controls as
  they are, and the gear lever where the aircraft's start put it
  (`gear/gear-cmd-norm`) - and `controls_with_gear(g)`, for the two places a
  controller is made before its aircraft is started.
- Every `Controls` a test makes from nothing now states its gear. 106 are made
  by `controls_as_started` (most of them airborne starts); 25
  state it up; 53 state it down, in the 39 tests and helpers that mean it
  (landings and finals, stalls in the landing configuration, ground starts, the
  C172P's fixed-gear phases); 4 take it from a figure the test has (an
  approach or not, a flight plan's first leg, a drop's start, a restarted
  aircraft's `ic.gear`); 27 never reach an aircraft
  (keyboard and device levers, holders for what a controller flew, inputs the
  prediction's guard refuses) and are named with that reason.
- `tests/tools/gear_stated.py`, run by
  `every_set_of_controls_a_test_makes_from_nothing_states_its_gear_or_is_named_as_never_flown`:
  the audit. Its space is every `Controls` made from nothing in every C++
  source under tests/ - a default declaration, a `Controls{}` temporary, or
  one of the two helpers - 215 today, each in exactly one class (as started,
  up, down, from elsewhere, not flown). A declaration with no gear stated in
  its scope fails it; so does gear down in a test not in its `MEANT_DOWN`
  list, and a name in either of its lists that no longer names anything. It
  prints the counts and the tests that mean the gear down.

**Seen red.** With three of `test_lesson.cpp`'s airborne `Controls` put back to
`glideslope::sim::Controls controls;` (on a copy of tests/), the audit failed,
naming `fly_a_turn`, `fly_a_climb_and_descent` and `turn_any` as "gear
unstated", 3 unstated of 215. A `Controls{}` handed to the navigator's
take-off test failed it the same way, and a gear-down statement whose test
was taken out of `MEANT_DOWN` failed it as "gear down, its test not in
MEANT_DOWN".

**Figures that moved.** The 170 unit tests whose code or helpers changed, and
the audit, were run in linux-debug: 170 passed, one failed. That one,
`the_autopilot_holds_five_classes_speeds_in_moderate_turbulence_to_their_measured_spread`,
was the test wrong, not now: its four aeroplanes whose gear retracts are
started gear up and were measured with it lowered by their default controls.
Re-measured clean (linux-debug), RMS off the speed asked 747-400 3.31 -> 4.33
kt, A380 3.63 -> 6.33, Learjet 3.22 -> 3.95, Mosquito 6.21 -> 5.02; throttle
reversals 212 -> 211, 204 -> 212, 206 -> 207, 150 -> 178. With less drag to
damp a gust's speed, the heavies hold it less tightly; the C172P, fixed gear,
is unchanged (3.09 kt). Its earlier figures were linux-release's; these are
linux-debug's, whose C172P agrees with them to 1.6% in reversals and exactly
in RMS. Every other test held its bounds with the gear where its start put
it.

**Selftest hash.** Not moved: nothing under `src/` changed, and
`glideslope_cli selftest` links no test code.
