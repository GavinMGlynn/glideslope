### Wing-borne, an F-35B's centred stick holds her flight path, 2026-12-17

Phase 12a: "Wing-borne, an F-35B's stick is her stabilator's, untrimmed".
**Not closed**: the law flies, and the minute holds, but a client's
prediction of her through a server parts from the server's (below).

**What is still not true first.**
- **Her prediction parts from the server's.** Run here in linux-release,
  205 of the 209 tests matching her lift system, transition, take-overs,
  selector, hover and vertical landings pass. Four multi-process tests fail:
  - `a_players_f35b_and_c172p_flown_from_their_held_trim_against_a_server_held_up_every_second_...`:
    nudged, an update 0.069 m off the path her prediction flew (bound
    0.060; 0.108 when the law read `accelerations/Nz`);
  - `a_players_stovl_selector_through_a_server_holds_a_heavy_f35b_wing_borne_and_the_client_agrees`:
    her predicted pitch 1.6 degrees off the server's (bound 0.5);
  - `a_players_stovl_selector_through_a_server_that_slips_...` and
    `a_players_f35b_at_her_vertical_landing_loading_converts_hovers_and_lands_vertically_...`:
    the same kind, 1.9 degrees in the second.
  - and in linux-debug's quick tests, which pre-push runs, so this branch
    is not pushed:
    `a_prediction_told_its_aircraft_is_a_wreck_holds_her_where_the_server_does_and_never_goes_to_a_nan`,
    0.009 m from the server in the last second (bound 0.005). Its "server"
    is a bare Aircraft flown by set_controls, which never arms the law,
    while its prediction flies through sim::apply, which does: the test's
    two ends now fly different laws, which a real server's (apply too)
    would not.
  Suspected, not shown: the law is armed from `Controller::pitch_law_armed`
  (her pilot flies her, no STOVL law does), and the two ends may not agree
  on that step for step where her STOVL law is made, or let go, at
  different moments; and JSBSim runs her flight controls before it works
  out her angles and rates, so a replay's first step reads the step
  before's.
- **Her law holds her flight path, not the path she had.** Its integrator
  takes up whatever trim her model needs. With her trim at nought, or let go
  by her STOVL law after converting back, her path settles off level by
  about as much as that took: 1.6 degrees at 200 KCAS, some 600 ft a minute
  of descent. It then holds the new path. A law that went back to the path
  held when the stick was let go would need a sample of it; that is a tail
  (COMPLETION_PLAN, Phase 12a).
- **Only a person's stick flies through the law.** Her AI, her autopilots
  and her STOVL law still fly her stabilator directly, as they were made to:
  armed for them, her glide round her tightest orbit stalled at 188 kt, and
  accelerating out of her hover at her combat weight she rose 25 ft past
  its bound. The real F-35's autopilot flies through its law.
- **Let go after converting back, the law fades in over 3 s** while the
  stick comes back to her pilot's at a hand's pace: her path dips to 2.9
  degrees before it holds.
- **Her speed is not held.** Nothing moves her lever. Trimmed at 200 KCAS
  at 1,700 ft her speed falls to about 150 KCAS in a minute while her path
  stays within 0.2 degree of level.
- **No angle-of-attack limiter, no g limiter** beyond the stick's reach
  (7 g full back, -3 g full forward). She can be pulled to the stall, as
  before.
- **The law's gains, stick shape and negative limit are estimates.** The
  real law's numbers are not public.
- **Measured on this machine's x86-64-v3 (FMA) release build alone.** CI's
  builds are not FMA; the test runs on every platform there, and its bands
  have margin over the figures below.

**What was wrong.** Wing-borne, her stick was her stabilator's, with a
pitch damper. Her model (the F-4C's derivatives) needs 0.12 of nose-up trim
at 200 KCAS. So with the stick centred and no trim she dived into the ground
from 1,700 ft in 17 s; even trimmed, her phugoid lost 750 ft in a minute
(docs/status/2026-12-16). #555 had her STOVL law hold her after converting
back, until her pilot moved a control. Once moved, she dived as before.

**What the F-35 does.** Searched: "F-35 control law up-and-away pitch rate g
command stick free 1g flight path hold", "F-35 flight control law attitude
hold flight path stick released trim dynamic inversion", "F-35 test pilot
hands off stick trimmed up and away 1 g control law fly-by-wire carefree
handling".
- Her control laws are dynamic inversion: Lockheed Martin, X-35 and F-35
  (the NASA, Honeywell and Lockheed Martin work on it; David Nixon,
  Lockheed Martin, "F-35 flight control development", MathWorks, 2004).
- A Lockheed Martin engineer in Avionics Magazine ("Tailored to trap",
  December 2012): her flight control system is "naturally a
  pitch-rate-command system". The article could not be fetched whole (it
  has moved); the quote is the search's.
- A g-command law (pitch rate slow, g fast) holds the flight path with the
  stick free as speed changes: a PPRuNe post, "Characteristics in pitch",
  on such laws in general. An informal source, not an F-35 document.
- No F-35 hands-off figure was found.

**The change** (tools/make_f35b.py, `pitch_law`; the generated
assets/jsbsim/aircraft/f35b/f35b.xml):
- Wing-borne, her stick asks a load factor above what her flight path
  needs. Full back is +6 g of it (7 g), full forward -4 (-3 g).
- Measured as her flight path's rate (a pid's derivative of her path's
  angle worked out from `velocities/v-*-fps`, her state's own, whose last
  input the replay keeps) times her
  speed over g. Read from `accelerations/Nz`, which JSBSim works out from
  the step before's forces and a replay does not put back, her prediction
  was further off (0.108 m against 0.069).
- The shortfall drives her stabilator through an integrator (0.8 of travel
  per g-second short), its gain on 135 psf over the dynamic pressure,
  between 0.15 and 3 times. A pitch-rate term (0.8, same schedule) damps it.
- **The law is its integrator alone, with no term in the load factor
  itself.** JSBSim's trim runs her flight controls with time stopped, and
  a JSBSim pid integrates by the step it was built with even then; the
  integrator is held by its trigger while `simulation/dt` is nought. A
  term in the load factor, which JSBSim works out a step late, kept her trim
  from settling: every start went untrimmed. So her trim is found on her
  pitch trim as before, and her starts are as before.
- Her pitch trim and damper are added after the law, as before.
- **Armed for a person's stick alone.** `sim::apply` puts
  `fcs/pitch-law-armed` every step from `Controller::pitch_law_armed`:
  her pilot flies her and no STOVL law does. It is the same call on the
  server, in a client's prediction and in the tools, so both ends arm it on
  the same step. The model fades the law in and out over 3 s either way.
- **Off her wheels and wing-borne only.** Her law's weight is 1 off her
  wheels (faded in over 3 s after `gear/wow` goes) and fades out as her STOVL
  doors open (`fcs/stovl-pos-norm`). On her wheels and in STOVL mode her stick
  is her stabilator's again, which her STOVL law and her take-off fly. The
  integrator is reset at weight nought, and held at its stops.
- No protocol change: the integrator is a pid in her flight controls, which
  `GIVEN_STATE` and her prediction's replay already carry (every pid's sum
  and last input, sim::ReplayState).
- The selftest flies the C172P; its hash does not move.

**#555's hands-off hold is kept.** It flies her height and her conversion
speed with her lever as well as her stick, until a control moves. The pitch
law holds her path, not her height, and nothing in it holds her speed. So the
hold still gives more than the law alone. The law is what she has after the
hold lets go.

**Test** (tests/unit/test_figures.cpp):
`wing_borne_with_her_stick_centred_trimmed_or_not_an_f35b_holds_her_flight_path_for_a_minute`.
- Flown through a `Controller` and `sim::apply`, as a person's aircraft
  is, her law armed (asserted). Begun level and trimmed over flat ground in
  calm air, stick and pedals centred, lever as trimmed, 4 s as her law fades
  in, then a minute: at every loading (4), at 1,700,
  10,000 and 25,000 ft, at 200, 300 and 400 KCAS, her pitch trim at her
  trim's and at nought. 72 flights, asserted.
- Then converted back from her hover at both loadings light enough to
  hover, trimmed and not, her lever moved a tenth so that her STOVL law lets
  her go, her stick centred: 4 flights, asserted.
- Measured, and the bands:

  | flights | most off level | band | most off her height | band |
  |---|---|---|---|---|
  | trimmed (36) | 0.62 degrees | 1.0 | 74 ft | 150 |
  | trim at nought (36) | 1.63 degrees | 2.0 | 364 ft | 450 |
  | converted back, let go (4) | 2.91 degrees | 3.5 | 840 ft | 1,000 |

**Seen red** (the law on `accelerations/Nz`, before the change to her path's
rate). With the law's integrator gain at nought in the built model, the test
failed: "combat at 1700 ft, 200 KCAS, trimmed: her flight path 2.831047
degrees off level". The model was put back. Not yet seen red again since.

**Tuning on the way.** With the integrator at 0.5 and no pitch-rate term,
at 25,000 ft and 200 KCAS with her trim at nought, she pitched in a growing
4 s oscillation and lost 3,300 ft; with 1.2 and 1.0, 2,100 ft. Measured on
the body's load factor (`accelerations/Nz` against cos(pitch)) in place of
the path's, her deceleration read as a load factor and she drifted 6 degrees
in a minute.

**Run here.** The new test, and the 209 F-35B tests above (with the law on
`accelerations/Nz`: 205 passed); the four failures again with the law on
her path's rate (still failing, figures above). Not run here: the rest of
the suite, linux-debug's tests, `compiles_clean_under_clang`. The selftest
(the C172P) flies no pitch law; its hash does not move.
