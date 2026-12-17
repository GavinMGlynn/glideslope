### Wing-borne, an F-35B's centred stick holds her flight path, 2026-12-17

Phase 12a: "Wing-borne, an F-35B's stick is her stabilator's, untrimmed".
**Not closed**: the law flies, and the minute holds, but tests are red
(below).

**What is still not true first.**
- **Her AI's glide round her tightest orbit does not go round at 188 kt**
  (`the_f35b_glides_round_its_tightest_orbit_from_188_to_204_kt_without_stalling`):
  no longer stalled (her angle of attack held at 22.5 degrees, was 83), but
  she slows to 132 kt and reaches 1,000 ft 0.83 of the way round. On main
  (a build of 2026-12-09) the same glide held 174 to 195 kt at 13.7
  degrees. Her autopilot flies her stick as a stabilator: an elevator trim
  integral (sim/autopilot.cpp, `elevator_per_degree` 0.05) in series with
  the law's own integrator. At 193 kt and up she goes round, but at 16.4
  degrees where main's flew 12.3. Not a limiter matter: the autopilot's
  stick through the law (plan item).
- **Her angle-of-attack limiter swings**
  (`wing_borne_with_her_stick_full_back_an_f35bs_angle_of_attack_is_held_at_her_laws_limit`,
  red): pulled full back at 1,700 ft and 200 KCAS she reaches 23.5 degrees
  against her 20 degree limit and 3 degree band. Her law's integrator swings
  from stop to stop round the limit, a period of about 3.5 s, its gain
  growing as the dynamic pressure falls. Tried, each with a lead on her
  pitch rate of 0.1 to 0.3 s: the limit taken off as a load factor of 3, 6
  and 12 g a degree (23.5, 23.2 degrees); a proportional stabilator term
  (0.05 to 0.15 a degree, 23.3); and the limit as a cap on the g error
  (1 and 3 g a degree, 23.5 and 29.8).
- **Her stall figure no longer holds**
  (`the_f35b_stalls_where_its_own_model_said_it_would`): decelerated as the
  published stall speeds are measured, her limiter holds her at 20 degrees
  and she "stalls" at 121 KCAS against her model's 97.4. It needs to be
  either measured with her law off or re-measured as the limiter's.
- **Run here, release, with the limiter**: 160 F-35B tests (`-R f35b`),
  four multi-process prediction tests among them: 156 passed, 1 skipped (no
  key), 3 failed: the three above. Not run: linux-debug's quick tests,
  `compiles_clean_under_clang`.
- **Fixed here: her law's state is put right by the server's words.** Every
  state update's own motion now carries what of her flight controls her
  catalogue tells (`told` in assets/aircraft/f35b.aircraft, sim::Aircraft::told):
  her pitch law's integrator sum and output, her path's angle a step before
  (its rate's last input) and the law's weight. Her prediction puts them on
  after what it keeps of the step, before it flies the steps since again
  (sim::Prediction::reconcile_placed). Protocol 38 (`26`): docs/TRANSPORT.md,
  "State updates". Figures:
  - `a_speed_capture_one_end_alone…`: told, her pitch 0.008 and 0.011
    degrees off (bound 0.05; was 0.163);
  - `a_prediction_told_its_aircraft_is_a_wreck…` (release): 0.000343 m in
    the last second (bound 0.005; was 0.022 in debug);
  - `an_f35bs_pitch_law_told_by_the_servers_word_is_put_on_her_prediction_which_then_flies_the_servers`:
    her integral 0.333 off before the word, the server's to a float after;
    over 5 s her pitch 0.00000 degrees off told, 0.053 not.
  Seen red: with `put_told` taken out of the reconcile, all three failed
  (0.333 against 0.0014; 0.0223 m; 0.163 degrees). Then put back.
  `a_state_packets_told_values_ride_with_a_count_and_are_read_exactly_or_refused`:
  7 kept, 296 refused, asserted; seen red with the reader's check of the
  slots past the count taken out. `every_value_an_aircrafts_catalogue_tells_is_one_her_replay_keeps`:
  16 aircraft, the F-35B alone telling.
- **The limiter's angle of attack is worked out from her state**
  (velocity, attitude and wind), not `aero/alpha-deg`, which JSBSim works out
  after her flight controls, so a replay reads the step's own. **Sources**:
  the F-35A's high angle-of-attack tests took her to her "50 degree limit"
  in 2012 (Edwards AFB, "F-35 pushes the envelope"); the B's own limit is
  not published. Her model's lift (the F-4C's) peaks at 31.5 degrees, so
  her limit is 20, an estimate. Searched: "F-35B angle of attack limit
  degrees up-and-away flight control law", "F-35 high angle of attack
  testing 50 degrees F-35B limited AOA flight sciences", "DOT&E F-35B high
  angle of attack testing completed limit degrees".
- **Her law holds her flight path, not the path she had.** Its integrator
  takes up whatever trim her model needs. With her trim at nought, or let go
  by her STOVL law after converting back, her path settles off level by
  about as much as that took: 1.6 degrees at 200 KCAS, some 600 ft a minute
  of descent. It then holds the new path. A law that went back to the path
  held when the stick was let go would need a sample of it; that is a tail
  (COMPLETION_PLAN, Phase 12a).
- **Her speed is not held.** Nothing moves her lever. Trimmed at 200 KCAS
  at 1,700 ft her speed falls to about 150 KCAS in a minute while her path
  stays within 0.2 degree of level.
- **No g limiter** beyond the stick's reach (7 g full back, -3 g full
  forward).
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
- **Armed on her own state alone**: off her wheels, her STOVL selector off
  (`fcs/stovl-cmd-norm`) and her doors shut (`fcs/stovl-pos-norm`), faded in
  and out over 3 s. Whoever flies her stick flies it through the law. Armed
  on who flies her (a person, no STOVL law), the server and the prediction
  disagreed (above); armed as soon as her doors began to close, her STOVL
  law, converting back, rose 25 ft past its bound and closed her doors at
  96 ft.
- On her wheels and in STOVL mode her stick is her stabilator's, which her
  STOVL law and her take-off fly. The integrator is reset at weight nought,
  and held at its stops.
- A protocol change (38): `GIVEN_STATE` and her prediction's replay
  already carried the integrator (every pid's sum and last input,
  sim::ReplayState), but a state update did not, so a prediction flew on
  from its own (above).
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
