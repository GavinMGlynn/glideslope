### Zoomed out of speed, an F-35B is held near her angle-of-attack limit, 2026-12-20

Phase 12a: "Wing-borne, an F-35B under her pitch law is not held at her
angle-of-attack limit zoomed out of speed". Closed. Pulled full back under her
law at every loading (4), at 1,700, 10,000 and 25,000 ft, gear up and down,
from 400 KCAS down to the slowest she is flown level under her law (105 to 122
KCAS by loading) - 108 pulls, 20 of them zoomed out of her speed to as little
as 42 KCAS - her angle of attack is never more than a degree past her 31.5
degree limit: 31.87 at worst, where it was 38.96 zoomed out of speed
(2026-12-19). Her limit comes in smoothly: her stabilator moves 2.16 degrees
in a step at most where it takes her or lets her go, and it does so once a
flight at most. Her stall figure's test passes unchanged.

**What is still not true first.**
- **The limit is derived from her model, not published**, as before: her
  lift's peak, 31.5 degrees. The sourced figure is the real B's: full aft
  stick "targets 33° AOA", her lift limit (USMC F-35B Model Manager, F-35B
  airshow demonstration profiles, 7 April 2020). This model's lift peaks 1.5
  degrees sooner, so her limit is hers.
- **She is not pulled from her 97 KCAS stall.** That figure (97.44 KCAS,
  combat, gear down) is flown with her law off, decelerating at a knot a
  second under power, her engine holding up a third of her weight. Under her
  law she is held at her limit before it: slowed at idle with her stick
  centred, her limit takes her at 105.3 to 121.8 KCAS (her path 0.3 to 1.5
  degrees down there), and that is the slowest start. Held at her limit with
  power instead (her lever at her 140 KCAS trim's, 20 s), she dived 20 to 25
  degrees and gathered speed, so it is no slower start; those pulls (within
  the band, 31.87 at worst) were left out. Her pulls themselves fly her
  down to 83 KCAS from there, and her zooms to 42, all within the band.
- **Level trim on her pitch trim** (gear up) is found no slower than 120
  KCAS at her vertical-landing loading, 130 at combat and 140 at the two
  heaviest (tried in 5 and 10 KCAS steps from 100), so 140 is the slowest
  trimmed start gear up, and 160 gear down; slower ones are slowed to.
- **Her CLAW limit is not modelled** (S10 held, "maximum AOA allowable"), nor
  a g limit beyond her stick's 7 g - as before.
- **Her AI and autopilots still fly her stabilator, not through the law**, so
  the limit is a person's alone.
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

**Her gear, in the test, was not where it was said.** `trimmed_controls`
reads her gear's command, which a start in the air leaves down, so every
"gear up" pull of 2026-12-19 lowered her gear in its first seconds. The
test now puts her lever where her gear is, and asserts it has not moved at
the end. Truly gear up, the worst zoom went from 31.96 to 32.36 on the first
floor tried below, which is why the floor is the higher one.

**The change** (tools/make_f35b.py, `pitch_law` and `flight_control`; the
generated assets/jsbsim/aircraft/f35b/f35b.xml). Stateless - no new
integrator or filter, no new told value, no protocol change.
- **Near her limit her angle of attack's rate is damped, not her pitch
  rate**: her pitch rate less her path's rate times `fcs/pitch-law-limit-blend`,
  in the law's damping term (`fcs/pitch-law-damped-rate`) and in her pitch
  damper (`fcs/pitch-damper-rate`, times her law's weight, so unarmed - her
  AI, autopilots, STOVL law - it is her pitch rate as before). The blend is
  0 with her angle of attack, looked ahead PITCH_LAW_ALPHA_LEAD_S as the g
  left looks, more than PITCH_LAW_ALPHA_BLEND (3 degrees, an estimate) short
  of her limit, 1 at it and past it, and straight between: a function of her
  state, so nothing more to tell. **First made as a switch** on her limit
  taking her (`fcs/pitch-law-limited`, which her path's reset still reads):
  the stabilator stepped 5.92 degrees in a step as it switched, mid-pull
  from 400 KCAS (the elevator has no actuator or rate limit).
- **The g left to her limit is worked out on no less than 135 psf**
  (PITCH_LAW_QBAR_PSF, the dynamic pressure her law's gains are scheduled
  from), so that the limit's gain in stabilator travel does not fade with
  her dynamic pressure. **It acts on all her armed flight under 135 psf**
  (about 200 KCAS at sea level), not only in a zoom: there the g left to her
  limit for each degree short of it is more than her dynamic pressure gives,
  so her limit takes her closer to it. Far from her limit the g left is more
  than her stick asks either way, and the law flies what her stick asks. Of
  the armed F-35B tests flown under 135 psf, the let-go tests at 200 KCAS
  (25,000 ft is about 135) and her converted-back let-go fly her far from
  her limit; they pass (below).
- **Tuning, worst zoomed out of speed** (all from 250 KCAS): before, 38.96;
  her angle of attack's rate damped in the law, 35.08; in her damper too,
  34.44; with the g left on no less than 45 psf, 31.96 (the floor alone:
  33.30). Gear truly up and the damping blended: 32.36 on 45 psf, 32.10 on
  67.5, 31.87 on 135, which is taken.
- The selftest flies the C172P; its hash does not move.

**Test** (tests/unit/test_figures.cpp, the same name):
`pulled_full_back_wing_borne_an_f35b_is_held_within_a_degree_past_her_angle_of_attack_limit`.
- Nine starts at every loading and height. Gear up: trimmed level at 400,
  250, 160 and 140 KCAS, and from 140 slowed at idle, stick centred, to 120
  KCAS and to where her limit takes her. Gear down: trimmed at 200 and 160,
  and from 160 slowed to her limit. 108 flights, 36 gear down, asserted; 72
  from 160 KCAS and slower, each asserted to reach her limit (within a
  degree).
- `aero/alpha-deg` at most 32.5 the whole 12 s held full back, at any
  speed. The zoom is asserted to happen: under 80 KCAS in at least 18 of the
  24 pulls gear up from 250 and 400 KCAS (20 measured).
- **Her limit's switch**: from her law in to the pull's end, at every step
  `fcs/pitch-law-limited` changes - but the step her stick comes back, whose
  step is her stick's own - her stabilator moves at most 3 degrees in that
  step (2.16 measured), and it changes at most twice a flight (once
  measured).
- Measured: 31.87 at worst (vertical landing, 1,700 ft, gear up, 250 KCAS);
  108 of 108 to her limit; down to 41.6 KCAS; the slowest pulled at 105.3
  KCAS.
- **Seen red** on main's model: "combat at 1700 ft, 250 KCAS: 35.646564
  degrees of angle of attack, past 32.500000". **And on the switched
  damping** (this branch's first push, its f35b.xml in the build's data):
  "combat at 1700 ft, gear up, 400 KCAS: her stabilator moved 4.447153
  degrees in a step as her limit took her or let her go".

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
limiters scheduled on dynamic pressure as standard. Flight envelope
protection (an NTSB report quoted on Wikipedia's article): at low airspeed
alpha protection can keep an airplane from the greatest angle of attack it
could reach - as her limit keeps her from her stall here.

**Run here** (linux-debug, x86-64-v3 FMA): the F-35B and pitch-law tests
(`-R "wing_borne|let_go_untrimmed|pulled_full_back|pitch_law|told|started_again|f35b_stalls|integrator_filter_and_actuator|winds_down_in_a_prediction|a_speed_capture_one_end_alone|a_prediction_told_its_aircraft_is_a_wreck|committed|hands_off|f35b_climbs|f35b_takes_off|f35b_glides|converted_back"`),
99 tests, the let-go tests at 200 KCAS, the multi-process F-35B prediction and
STOVL tests among them: all passed, 2 skipped (no copilot key). The law
changes only where it is armed (a person's stick), so the AI's F-35B tests
are not affected; the rest are CI's. `compiles_clean_under_clang` (its three
pieces): passed. `tools/make_f35b.py --check`: passes.

**CI costs.** The test flies three times as many flights, and longer: 27.5 s
here in linux-debug against 7.8 before this item. Each cost table's figure
from before scaled by that, rounded up: 71 s on linux-debug, 4 on
linux-release, 4 on macOS release, 15 on macOS debug, 15 on Windows release,
36 on Windows debug, 11 on Windows clang. Still estimated until a green run
measures it.
