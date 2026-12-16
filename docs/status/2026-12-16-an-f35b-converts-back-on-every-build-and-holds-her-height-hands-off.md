### An F-35B converts back on every build and holds her height hands-off, 2026-12-16

Phase 12a, two items: "Asked back to wing-borne flight, an F-35B at her
vertical-landing loading reaches her conversion speed on some builds and
not others" and "Converted back to wing-borne with the stick centred, an
F-35B dives into the ground". Both closed.

**What is still not true first.**
- **Wing-borne, her model still has no fly-by-wire pitch law.** Her
  stick is still the stabilator's, with dampers. What changed is that her
  STOVL law keeps flying her after the conversion back until her pilot
  moves something. Once the pilot moves the stick, the pedals or the lever,
  the stick is the stabilator's again, untrimmed. A pilot who nudges the
  stick and lets go at 200 KCAS with no trim gets the same dive as before.
- **Measured at 1,700 ft only**, over flat ground in calm air, at her two
  loadings light enough to hover (combat and vertical landing). The other
  two are heavier than she hovers and never fly jet-borne.
- **The margin is measured on this machine's x86-64-v3 build alone.** With
  the old law she hung at 196 KCAS, 4 kt short. With the new law nothing
  is left on that edge: she accelerates through 200 KCAS on a lowered
  attitude. CI's builds run the same tests.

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
  - the lever within `lever_release` of its latch.
  When any of these moves, the controls are the pilot's at a hand's pace,
  as before. An AI's F-35B is handed to its autopilot as before.
- No protocol change: the latch is the lever latch `LAW_STATE` already
  carries.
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
  - then the stick fore and aft, the stick sideways, the pedals and the
    lever, each moved a tenth, hand her to her pilot within 5 s (4 of 4,
    asserted).

**Seen red.**
- With the attitude cut disabled, the first test failed: "combat,
  trimmed, selector back 3 s after jet-borne: not converted back 120 s on,
  at 196.078821 KCAS".
- With `hands_off` forced false, the second failed: "her controls were let
  go with her pilot's hands off".
- Both bugs were reverted.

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
