### Zoomed out of speed, an F-35B is held near her angle-of-attack limit, 2026-12-20

Phase 12a: "Wing-borne, an F-35B under her pitch law is not held at her
angle-of-attack limit zoomed out of speed". Closed. Pulled full back under her
law at every loading (4), at 1,700, 10,000 and 25,000 ft, from 400 KCAS down
to her wing-borne minimum (105 to 122 KCAS by loading) - 72 pulls, 23 of them
zoomed out of her speed to as little as 36 KCAS - her angle of attack is never
more than a degree past her 31.5 degree limit: 31.96 at worst, where it was
38.96 zoomed out of speed (2026-12-19). Her stall figure's test passes
unchanged.

**What is still not true first.**
- **The limit is derived from her model, not published**, as before: her
  lift's peak, 31.5 degrees. The sourced figure is the real B's: full aft
  stick "targets 33° AOA", her lift limit (USMC F-35B Model Manager, F-35B
  airshow demonstration profiles, 7 April 2020). This model's lift peaks 1.5
  degrees sooner, so her limit is hers.
- **Her CLAW limit is not modelled** (S10 held, "maximum AOA allowable"), nor
  a g limit beyond her stick's 7 g - as before.
- **Her AI and autopilots still fly her stabilator, not through the law**, so
  the limit is a person's alone.
- **Her wing-borne minimum here is her law's**: slowed at idle from 140 KCAS
  with her stick centred until her limit takes her (her law can no longer
  hold her path), 105.4 to 122.1 KCAS, her path 0.7 to 1.5 degrees down
  there. Level trim on her pitch trim (gear up) is found no slower than 120 KCAS at
  her vertical-landing loading, 130 at combat and 140 at the two heaviest
  (tried in 5 and 10 KCAS steps from 100), so 140 is the slowest trimmed start; slower ones are
  slowed to. Her measured stall (97.44 KCAS, combat, gear down, decelerating
  under power) is the other figure; she is not pulled from it.
- **The gains are estimates**, tuned on these pulls, and measured on this
  machine's x86-64-v3 (FMA) debug build alone.

**What was wrong.** The 2026-12-19 note said her stabilator, full nose
down, could not turn her nose as fast as her path fell. Traced (vertical
landing loading, 1,700 ft, 250 KCAS), it was not full: at 38.9 degrees and
43 KCAS it was at 14 of its 25 degrees nose down (0.245 rad). Her path was
falling at 0.3 rad/s and her nose with it, and both pitch-rate damping terms
- the law's (PITCH_LAW_KQ times its gain, 3 at that dynamic pressure) and
her pitch damper's (0.3 of travel) - took back the nose-down rate she
needed, while the g left to her limit, on a dynamic pressure of 6 psf, was
too small to wind the law's integrator round fast enough. So no new law
term was needed, and her stabilator's authority is not what limits her.

**The change** (tools/make_f35b.py, `pitch_law` and `flight_control`; the
generated assets/jsbsim/aircraft/f35b/f35b.xml). Stateless - no new
integrator, no new told value, no protocol change.
- **While her limit flies her, her angle of attack's rate is damped, not
  her pitch rate** (`fcs/pitch-law-limited`, `fcs/pitch-law-damped-rate`):
  her pitch rate less her path's rate, in the law's damping term and in her
  pitch damper (`fcs/pitch-damper-rate`, times her law's weight, so unarmed
  - her AI, autopilots, STOVL law - it is her pitch rate as before).
- **The g left to her limit is worked out on no less than 45 psf**
  (PITCH_LAW_QBAR_PSF / PITCH_LAW_GAIN_MAX, where her law's gain stops
  rising), so that the limit's gain in stabilator travel does not fade with
  her dynamic pressure.
- **Tuning, worst zoomed out of speed** (all from 250 KCAS): before, 38.96;
  her angle of attack's rate damped in the law, 35.08; in her damper too,
  34.44; with the floor, 31.96. The floor alone: 33.30. Over 80 KCAS the
  worst went from 31.95 to 31.61.
- The selftest flies the C172P; its hash does not move.

**Test** (tests/unit/test_figures.cpp, the same name):
`pulled_full_back_wing_borne_an_f35b_is_held_within_a_degree_past_her_angle_of_attack_limit`.
- Six starts at every loading and height: trimmed level at 400, 250, 160
  and 140 KCAS, and from 140 slowed at idle, stick centred, to 120 KCAS and
  to where her limit takes her. 72 flights, asserted; 48 from 160 KCAS and
  slower, each asserted to reach her limit (within a degree).
- `aero/alpha-deg` at most 32.5 the whole 12 s held full back, at any speed
  (the 80 KCAS floor is gone). The zoom is asserted to happen: under 80 KCAS
  in at least 20 of the 24 pulls from 250 and 400 KCAS (23 measured; the
  lightest from 400 KCAS at 1,700 ft bottomed at 80.7).
- Measured: 31.96 at worst (vertical landing, 1,700 ft, 250 KCAS); 72 of 72
  to her limit; down to 36.2 KCAS (short take-off loading, 1,700 ft, 400
  KCAS); the slowest pulled at 105.4 KCAS.
- **Seen red** on main's model (its f35b.xml put in the build's data): "combat
  at 1700 ft, 250 KCAS: 35.646564 degrees of angle of attack, past
  32.500000".

**Her stall figure** (`the_f35b_stalls_where_its_own_model_said_it_would`)
is flown with her law unarmed; it passes unchanged.

**Sources, and the searches.** Searched: "F-35 high angle of attack zero
airspeed tail slide departure resistance control law limiter"; "fly-by-wire
angle of attack limiter low airspeed vertical zoom overshoot pitch authority
nose-down margin"; "F-35 CLAW control law angle of attack limit low speed
zero airspeed vertical high AOA flight test Patuxent". Nothing F-35-specific
on low-speed limiting was found beyond the 2020 profiles above and the
Edwards (2012) and Air & Space Forces reports already cited. Boeing's patent
US 9,845,146, "Zoom climb prevention system for enhanced performance": a
rapid deceleration can carry angle of attack past a desired limit, answered
by limiting the surface on the rate of change of angle of attack - the kind
of change made here. A 2024 arXiv paper ("Loss of Control Prevention of an
Agile Aircraft: Dynamic Command Saturation Approach") lists angle-of-attack
limiters scheduled on dynamic pressure as standard.

**Run here** (linux-debug, x86-64-v3 FMA): the F-35B and pitch-law tests
(`-R "wing_borne|let_go_untrimmed|pulled_full_back|pitch_law|told|started_again|f35b_stalls|integrator_filter_and_actuator|winds_down_in_a_prediction|a_speed_capture_one_end_alone|a_prediction_told_its_aircraft_is_a_wreck|committed|hands_off|f35b"`),
98 tests, the multi-process F-35B prediction and STOVL tests among them: all passed, 2 skipped (no copilot key). The law changes only where it is armed (a person's stick), so the AI's F-35B tests are not affected; the rest are CI's. `compiles_clean_under_clang` (its three pieces): passed. `tools/make_f35b.py
--check`: passes.

**CI costs.** The test flies twice as many flights, and longer: 17.3 s here
in linux-debug against 7.8. Each cost table's estimate scaled by that,
rounded up: 45 s on linux-debug, 3 on linux-release, 3 on macOS release, 9
on macOS debug, 9 on Windows release, 23 on Windows debug, 7 on Windows
clang. Still estimated until a green run measures it.
