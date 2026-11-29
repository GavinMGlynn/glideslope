### The put-back's table assertion was a gear let down into the ground, 2026-11-29

**What was wrong.** #440's status file left a tail: put back on the
threshold on the demonstration tests' flat ground, with the AI's levers
carried in, the Learjet's take-off failed `FGTable::GetValue`'s assertion
(`Factor >= 0.0 && Factor <= 1.0`). The cause was not found.

**Reproduced.** In a debug build (assertions on), on this branch only: the
take-off test put back for her turn, the runway put-back left the AI's
controller in place, and the squat switch (da2878a0) turned off. That is the
code as it was at f9d96f77. `an_instructor_demonstrates_a_take_off_and_hands_it_over`
aborted (exit 134) in the Learjet, under gdb:
`FGTable::GetValue(double key=-nan)` from `FGAerodynamics::Run`'s
pre-functions. That is the 1-D `aero/function/kCLge`/`kCDge` ground-effect
tables, keyed on `aero/h_b-mac-ft`. A NaN key fails both end tests, the
search stops at the first row and the factor is NaN. The table is only the
first thing to look the NaN up. Nothing is wrong with it.

**The cause, from a per-step probe after the hand-over** (temporary, since
removed):

1. The controller carried in still held the AI's levers, gear up from the
   climb. Her pilot's hands ask for it down, and the controller moves it
   there at a hand's pace: the gear command went from 0 to 1 over 120 steps.
2. With no squat switch, the gear followed the command up on the runway
   (position 1.0 down to 0.83). She sat down on her nose, pitch going to -65
   degrees, her centre of gravity under the runway's surface.
3. As the command came back to 1 the gear let down again into the ground.
   JSBSim's gear counts a wheel once it is out (`FGLGear`), so the
   wheels came back at full spring force, compressed by feet. By step 200
   she had been thrown 12 ft up at 155 kt with a pitch rate of 254 rad/s.
   The rate doubled every few steps and was infinite by step 239. At that
   step the ground-effect table was looked up with a NaN height.

The two fixes #440 landed are what stop it here: her controller made afresh
on the lesson's own levers (gear down), and the squat switch, which holds a
retracting gear down while a wheel bears weight or she is under 40 kt. With
both in, no aeroplane's put-back moves the gear at all. The fix here is
coverage, so that the put-back cannot regress unseen. The search found no
report of this assertion upstream (below).

**What changed.**
- `tests/unit/test_lesson.cpp`: `Handover::put_back` puts the instructor back
  for her turn as the server does (`put_back_for_her_turn`). The take-off,
  approach and circuit demonstration tests ask for it, for every aeroplane
  taught them. Each checks:
  - She is handed over within 2 m and 0.5 kt of where the lesson began,
    before its first step.
  - On the runway: on the threshold (within 1 m; 60 m for a flying boat,
    which drifts in its half minute afloat - the S.23 52 m, at 4 kt), on
    her wheels or the water in her first second, and under 5 kt.
  - On the approach: 2 nm out (within 150 m), on the 3-degree path to her
    aim point (within 50 ft), with the flap the lesson began with.
  - Every control and her position, height and speed stay finite from the
    hand-over to the end.

  - Her gear lever on the hand-over's step is down, the lesson's own, not
    the AI's gear-up lever carried in.

  A put-back's control step at the hand-over is a start's, not a swap's, so
  it is not held to a hand's pace. To keep the swap itself checked, each of
  the three tests also hands the C172P over without a put-back. Her
  hand-over step is held to a hand's pace (0.0083 in the take-off). Watching her landing stops at the
  hand-over, which is where the demonstration's landing ends.
- The counts are asserted: 14 take-offs, 16 approaches, 14 circuits.
  `everyone_taught` names who is left out: the 747-400 and the F-22A from
  the take-off (no rotate speed) and from the circuit (no rotate speed for
  the 747-400, no climb speed for the F-22A). One check leaves one aeroplane
  out, named in the test: the S.23's approach flap. It is put back reading
  0.0004 where the lesson began at 0.99. Her flaps are wound by her model's
  electric flap motor. Her place, height and speed are checked as every
  other's are.
- `sim/instructor.hpp`: the put-back's comment names the cause, not a tail.

**Verification.**
- Reproduced, as above: exit 134, the assertion, the Learjet.
- With the code as it is: `an_instructor_demonstrates_a_take_off_and_hands_it_over`
  passed. In every aeroplane she was put back 0.0 m from the threshold,
  standing, at 0.2 kt (the S.23 52.6 m, at 4.0 kt, as she began).
  `an_instructor_demonstrates_a_circuit_and_hands_it_over`: all 14 put back
  the same way. `an_instructor_demonstrates_an_approach_and_hands_it_over`:
  every one 3,703 m out and 688 ft up, on the path. The F-22A's flap is 1.0
  as she began, her own laws lowering her trailing-edge flaps with her gear.
  The F-22A first failed against her book's flap of 0. That was the test's
  error, and it now compares her with the flap she began with. The S.23 then
  failed her flap: a real fault, left out by name (above) and made a plan
  item.
- **Seen to fail, then reverted.** Each was a temporary deliberate bug:
  - The runway put-back's `put_on_the_threshold` call removed: "737-300 was
    handed over 3268 m and 174 kt from where the lesson began".
  - The NaN check never ran in the reproduction, because JSBSim's assertion
    aborted first. It was seen red by injecting a NaN into the rudder of the
    controls `Instructor::step` returns after the hand-over: "737-300 went to
    NaN after she was put back".
  - The AI's controller carried into the runway put-back, with the squat
    switch on: "737-300 was handed over with her gear lever at 0.008333, not
    down".
  - The pilot's catch-up in `Controller::fly` skipped, so she snapped to the
    pilot's hands: "without a put-back, the c172p stepped 0.440000
    handing over".
  - Not a deliberate bug: the 787-8 failed a first version of the check
    that judged standing by her centre of gravity's height (14.5 ft). Her
    wheels' contact is what is checked now.
- The selftest hash does not move: no simulation code changed.

**Searched.** "JSBSim FGTable::GetValue assertion Factor >= 0.0 && Factor <=
1.0 NaN", and "github JSBSim-Team jsbsim issue FGTable assert failed NaN
ground reactions". No report of this assertion was found. Related reports:
JSBSim discussion #819 (NaNs from some impacts, ground reactions); issue #90
(ground reactions touchy for a model); FlightGear tickets 216 and 222 (NaNs
on reset and reposition onto the ground). Each fits the finding: the table
reports a NaN that the ground reactions made.

**Tails.**
- **The S.23 is put back on the approach with her flaps up**: 0.0004 against
  the 0.99 the lesson began with. The same put-back the server gives a
  player, so her own approach begins clean. A new plan item.
- **A retracted gear let down while her airframe rests on the ground** is the
  same mechanism by another road: a gear-up landing, stopped, and the lever
  put down. The squat switch holds a gear down. It does not stop one coming
  down into the ground. Not tried yet. A new plan item.
