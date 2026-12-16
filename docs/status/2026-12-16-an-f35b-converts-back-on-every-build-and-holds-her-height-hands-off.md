### An F-35B converts back on every build and holds her height hands-off, 2026-12-16

Phase 12a, two items: "Asked back to wing-borne flight, an F-35B at her
vertical-landing loading reaches her conversion speed on some builds and
not others" and "Converted back to wing-borne with the stick centred, an
F-35B dives into the ground". Both closed.

**What is still not true first.**
- **Wing-borne, her model still has no fly-by-wire pitch law.** Her
  stick is still the stabilator's, with dampers. What changed is that her
  STOVL law keeps flying her after the conversion back until her pilot
  moves something. Once the pilot moves the stick, the pedals, the trim or
  the lever, the stick is the stabilator's again, untrimmed. A pilot who nudges the
  stick and lets go at 200 KCAS with no trim gets the same dive as before.
- **Measured at 1,700 ft only**, over flat ground in calm air, at her two
  loadings light enough to hover (combat and vertical landing). The other
  two are heavier than she hovers and never fly jet-borne.
- **"On every platform" rests on CI.** These figures are this machine's
  x86-64-v3 (FMA) builds alone, release and debug. It was not measured in
  an x86-64-v2 build here: that needs a whole build of its own, and CI's
  builds are not FMA. The test runs on every platform's CI, and the
  verification is its green on the full run of this pull request. With
  the old law she hung at 196 KCAS, 4 kt short. With the new law nothing
  is left on that edge: she accelerates through 200 KCAS on a lowered
  attitude.
- **A trim moved in STOVL mode ends the hold at once.** Converted back,
  her pilot's trim is compared with her law's, and no law moves its trim
  (it is the trim she had when STOVL mode was selected, or she was taken
  back in it). So a pilot who trimmed in the hover is let go as soon as
  she is converted back.

**What was wrong.**
- **Her conversion speed.** Gathering speed jet-borne, her law puts the
  speed on the thrust's angle, the height on the throttle and her attitude
  toward her gathering attitude (4 degrees). Once the thrust's angle is all
  aft, nothing else gathers speed, so she settles where drag meets the
  thrust her height needs. Selected to STOVL at 200 KCAS and put back 3 s
  after she was jet-borne, at her combat or vertical-landing loading with
  her pilot's trim at 200 KCAS's, she hung at 196.08 KCAS. That is 4 kt
  under the 200 she converts back at, and she stayed there as long as she
  was flown. Small differences in the seed (the pilot's trim at nought, or
  the build's floating point) move that resting speed from one side of 200
  to the other. That is the edge the windowed scene met.
- **The dive.** Converted back, her law let go at once to the pilot's
  stick, at a hand's pace. Her model at 200 KCAS needs 0.12 of nose-up
  pitch trim. With the stick centred and no trim, from 1,700 ft she was in
  the ground within 17 s (8,600 ft/min at 240 s in the probe). With her
  200 KCAS trim held she still lost 750 ft in a minute, to the hand-over's
  step and her lightly damped phugoid. So the dive comes from her untrimmed
  model, made fatal by the law handing a centred stick a control the model
  cannot fly hands-off. It is not a bug in the law's arithmetic. Searched:
  "F-35B control law hands-off auto trim conventional mode flight path
  hold", "F-35B conversion to CTOL mode airspeed". The unified law her
  STOVL law descends from (the VAAC Harrier's) holds her height when the
  stick is released in level flight. The FAA airshow profile converts out
  of STOVL at 200 to 240 KCAS.

**The change.**
- src/sim/transition.cpp: gathering speed with the thrust's angle wanting
  to go past all aft (`angle_wanted_deg` < 0), her attitude is lowered
  toward level, by `attitude_per_angle_deg` (0.1) for each degree it would
  want. The throttle that holds her height then gives her more thrust aft,
  because her wing carries less. Nothing changes until her thrust is all
  aft.
- src/sim/controller.cpp: the lever is latched at the selector's falling
  edge as well as its rising one. Converted back and wing-borne with the
  selector off, the law (its wing-borne autopilot, at her height asked and
  her conversion speed) keeps flying her while her pilot's hands are off:
  - stick and pedals within `stick_release` (0.05);
  - the pitch, roll and yaw trim within `stick_release` of her law's;
  - the lever within `lever_release` of its latch.
  When any of these moves, the controls are the pilot's at a hand's pace,
  as before. An AI's F-35B is handed to its autopilot as before.
- No protocol change: the latch is the lever latch `LAW_STATE` already
  carries.
- `Controller::take_law` sets the selector's last state from her law's
  last ask (a hover: on), instead of always on (from the review of #555).
  Set on, a client joining her converting back on a selector off saw a
  falling edge on its first step and latched the lever afresh. The server
  had let her go once the lever moved, and the client held her. Asked
  wing-borne flight, she is selected on the server only when heavier than
  she hovers. There nothing flies the lever, and it is latched again on
  both sides as the selector goes off.
- The selftest (the C172P) flies no lift system, so its hash does not
  move.

**Tests** (tests/unit/test_figures.cpp):
- `asked_back_to_wing_borne_flight_from_every_jet_borne_state_an_f35b_converts_back_within_120_s`:
  - flown at both loadings, each with the selector put back every 3 s
    from her being jet-borne to 30 s on, and from her hover;
  - each with the pilot's trim at 200 KCAS's and at nought;
  - 48 flights in all, coverage asserted.
  - Measured: 8.0 to 86.1 s, the longest from her vertical-landing hover;
    with the old law it was 95.2 s.
- `converted_back_with_her_pilots_hands_off_an_f35b_holds_her_height_for_a_minute_until_a_control_moves`:
  - in the same 48 flights, held a minute: at most 13.4 ft off 1,700 (the
    bound is 20), and within 5 kt of 200 KCAS at the end;
  - then, from her hover at both loadings, trimmed and not, the stick fore
    and aft, the stick sideways, the pedals, the pitch trim and the lever,
    each moved a tenth, hand her to her pilot within 5 s (5 controls at 4
    starts, 20, asserted).
- `a_client_joining_an_f35b_converting_back_on_a_selector_off_holds_her_or_lets_her_go_as_the_server_does`
  (tests/unit/test_prediction.cpp):
  - a server's Controller and a client's sim::Prediction, told her law as
    a join tells it;
  - joined jet-borne 4 s after the selector went back, and converting back;
  - her lever moved, or left: 4 joins, asserted.
  - Measured: let go on the server's step 3031, and at 3030 and 3031 here;
    held on both sides with the lever left.
  - This is a unit test rather than a server_stovl_take_over scene. It
    flies the same take_law a client's prediction runs, and the scene
    would cost some 200 s of serial run time for it.

**Seen red.**
- With the attitude cut disabled, the first test failed: "combat,
  trimmed, selector back 3 s after jet-borne: not converted back 120 s on,
  at 196.078821 KCAS".
- With `hands_off` forced false, the second failed: "her controls were let
  go with her pilot's hands off".
- With the trim's check left out, the second failed: "combat, trimmed,
  selector back from her hover, the pitch trim moved: her controls not her
  pilot's 5 s on".
- With `take_law`'s selector put back to on, the join test failed: "lever
  moved, joined jet-borne: the server's law let her go at step 3031, the
  client's held her".
- Each bug was reverted.

**Tests changed.** Two tests waited, with their pilot's hands off, for the
law to let go after a conversion back. Both now check the hold first and
then move the lever:
- `a_pilots_stovl_selector_and_stick_fly_the_f35b_to_a_hover_onto_the_ground_up_and_back_to_wing_borne`
  checks she is still held 5 s after converting back. Then its lever
  moves a tenth, and she is the pilot's within 5 s.
- `a_client_taking_back_its_f35b_converting_back_with_her_selector_off_is_let_go_converted_and_predicts_it`:
  - glideslope_cli's `--selector-off-once-handed-over` pilot now moves
    the lever from 0.7 to 0.8 once her prediction's law is wing-borne;
  - before that, she was held. The client waited 754 s for a let-go that
    never came, while the AI's F-35B ran out of hover fuel and was
    wrecked.

Run here in linux-release: the 186 tests matching the F-35B's lift
system, the transition law, taking over and back, and her selector. Those
two failed before the change above and pass after it.

After the review's fixes, 194 tests were run in linux-release and all
passed:
- the same set;
- every `an_f35b`/`the_f35b` test but the circuits' and traffic's, which
  fly no transition;
- among them the copilot's two recorded F-35B plans,
  `an_f35b_planned_..._land_vertically_...`.

**No recorded F-35B figure or nightly name moved** with the transition
law's change. Her published figures are checked by `the_f35b_*` tests,
all green. Neither F-35B name in tests/cmake/nightly_tests.cmake was
touched, and both pass here:
- `a_client_joining_an_f35b_mid_bank_...`;
- `a_predicting_f35b_whose_client_stops_...`.
