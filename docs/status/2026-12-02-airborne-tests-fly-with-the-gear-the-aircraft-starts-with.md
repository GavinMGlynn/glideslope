# Airborne tests fly with the gear the aircraft starts with

**Not the whole item.** The unit tests are done; the multi-process tests'
pilot, `frontend::test_pilot()` (src/frontend/test_pilot.hpp, flown by
`--test-pilot` in both clients), still sends the gear down from its
default-constructed controls. Bringing it in means changing both clients, a
gear before the prediction exists to read it from, and re-running the
multi-process suites, so it stays the item's named missing part and the item
stays open.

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
- Every `Controls` a unit test makes from nothing now states its gear. 106 are
  made by `controls_as_started` (most of them airborne starts); 25 state it
  up; 53 state it down, in the 39 tests and helpers that mean it (landings and
  finals, stalls in the landing configuration, ground starts, the C172P's
  fixed-gear phases); 4 take it from a figure the test has (an approach or
  not, a flight plan's first leg, a drop's start, a restarted aircraft's
  `ic.gear`); 27 never reach an aircraft (keyboard and device levers, holders
  for what a controller flew, inputs the prediction's guard refuses) and are
  named with that reason.
- `tests/tools/gear_stated.py`, run by
  `every_set_of_controls_a_test_makes_from_nothing_states_its_gear_or_is_named_as_never_flown`:
  the audit. Its space is every `Controls` made from nothing in every C++
  source under tests/ - a default declaration, a `Controls{}` temporary, or
  one of the two helpers - 215 today, each in exactly one class (as started,
  up, down, from elsewhere, not flown). Gear down is allowed only in a (file,
  function) its `MEANT_DOWN` names; a never-flown one only where its
  `NOT_FLOWN` names the file, the function and the name it is made as. A
  gear stated counts only in the block the controls are declared in (or, for
  a member, its constructor's initialiser list), not in a nested block that
  may not run. The forms it cannot read - `Controls a, b;`, a braced or
  designated initialiser, `make_shared`/`make_unique<Controls>`,
  `vector<Controls>(n)`, a `= {}` default argument - fail it; its docstring
  names what it does not see (`optional<Controls>::emplace()`, a macro, a
  function outside tests/). An entry in either list that no longer matches
  anything fails it too.

**Seen red**, each on a copy of tests/:
- three of `test_lesson.cpp`'s airborne `Controls` put back to a bare
  declaration: "gear unstated" for `fly_a_turn`, `fly_a_climb_and_descent` and
  `turn_any`, 3 unstated of 215; a `Controls{}` handed to the navigator's
  take-off test, the same;
- the keying: a gear-down declaration in a new function named `phases` in
  test_flight.cpp - a name `MEANT_DOWN` has, for test_restore.cpp - failed as
  "gear down, its file and test not in MEANT_DOWN"; a second declaration added
  to test_levers.cpp's never-flown `after` failed as "gear unstated";
- the block: `controls.gear = 1.0` in test_input.cpp moved inside an
  `if (true) { }` failed as "gear unstated" (and its `MEANT_DOWN` entry as
  naming nothing);
- the forms: `Controls a, b;`, `make_shared<Controls>()` and
  `Controls d{.throttle = 1.0}` each failed as "a form this check cannot read".

**Figures that moved.** The 170 unit tests whose code or helpers changed, and
the audit, were run in linux-debug: one failed,
`the_autopilot_holds_five_classes_speeds_in_moderate_turbulence_to_their_measured_spread`.
Its four aeroplanes whose gear retracts are started gear up, and were
measured with it lowered by their default controls. The test now prints each
one's mean off the speed asked and its seconds at idle and at full throttle.
Measured in linux-debug, linux-release and an x86-64-v2 release build (no
FMA, as CI builds), at 4,000 ft in moderate turbulence, three minutes:

| aircraft | gear | spread kt | RMS kt | mean kt | reversals | travel | idle s | full s |
|---|---|---|---|---|---|---|---|---|
| 747-400 | down | 21.67 | 3.31 | -0.37 | 210 | 44.09 | 0.0 | 2.5 |
| 747-400 | up | 21.81 | 4.33 | -2.63 | 211 | 44.33 | 0.0 | 1.3 |
| A380 | down | 23.31 | 3.62 | -0.77 | 204 | 42.89 | 0.0 | 7.5 |
| A380 | up | 21.30 | 6.33 | -5.15 | 212 | 44.12 | 0.9 | 1.5 |
| Learjet 35A | down | 21.25 | 3.21 | -0.94 | 204 | 44.34 | 0.3 | 1.2 |
| Learjet 35A | up | 22.69-23.03 | 3.90-3.95 | -1.90 to -2.12 | 207 | 44.30-44.33 | 1.6 | 0.0 |
| Mosquito | down | 22.44 | 6.27 | -5.01 | 152 | 28.73 | 0.0 | 64.8 |
| Mosquito | up | 22.52-22.79 | 4.96-5.02 | -3.24 to -3.32 | 178-180 | 41.37-41.38 | 0.2 | 13.3 |
| C172P | fixed | 17.11-17.35 | 3.09-3.11 | +0.37 | 253-259 | 27.60-27.61 | 0.0 | 67.9-68.1 |

(Gear-down rows: linux-release. Ranges: the three builds; debug and x86-64-v2
agree to the digit, release differs for the Learjet, Mosquito and C172P.)

**What it says.** The jets' rise in RMS is not the gusts, and not their
throttles running out: their spread is what it was, and their throttles are
at a stop at most 1.6 s of the 180. Clean, they settle slow - a bias the
autothrottle does not take out, 5.2 kt in the A380. That is a fault of the
autothrottle, opened as its own Phase 12c item ("The heavy jets' autothrottle
sits slow in rough air, clean") with these figures. The Mosquito improved
because gear down she was at full throttle 65 s of the 180, and clean 13.
The test's bound is set from the worst of the three builds, 5% over in RMS
and 10% in reversals, as before, and says so; it is to be set back when the
new item is done. Every other test held its bounds with the gear where its
start put it.

**Selftest hash.** Not moved: nothing under `src/` changed, and
`glideslope_cli selftest` links no test code.

**From the review, on the train:** the autothrottle item moved into Phase
12c, where this file and the test place it ("barely" reaching idle or full,
not "without"), and both plan items trimmed to the plan's length; the
figures stay here.
