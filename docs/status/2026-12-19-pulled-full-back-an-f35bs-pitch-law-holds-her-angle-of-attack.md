### Pulled full back, an F-35B's pitch law holds her angle of attack, 2026-12-19

Phase 12a: "Wing-borne, an F-35B under her pitch law has no angle-of-attack
limit". Not closed; the item stays open, renamed for what is left (she is not
held zoomed out of speed). Pulled full back under her law at every loading,
height and speed tried, her angle of attack is within a degree past her 31.5
degree limit while she is over 80 KCAS - 31.95 degrees at worst over 36 pulls
- and her stall figure's test passes unchanged. Below 80 KCAS she reaches 39,
and no pull starts slower than 160 KCAS, so the item's "every speed" is not
met.

**What is still not true first.**
- **The limit is derived from her model, not published.** It is her lift's
  peak (STALL_ALPHA, 31.5 degrees). The sourced figure is the real B's: her
  full aft stick "targets 33° AOA", her lift limit (below). This model's lift
  peaks 1.5 degrees sooner, so her limit is hers.
- **Under 80 KCAS, zoomed out of her speed, nothing holds it.** Nothing moves
  her lever, and held full back from 250 and 400 KCAS she pulls up and runs
  out of speed (to 36 KCAS). Near the top her stabilator, full nose down,
  does not turn her nose as fast as her path falls: 38.96 degrees at most
  under 80 KCAS. The test asserts the band only above 80, and that each pull
  stays above it 4 s at the least (6.3 measured).
- **Her CLAW limit is not modelled**: the same document's "CLAW limit
  (maximum AOA allowable)", reached with S10 held as well. The F-35A's 50
  degrees (Edwards, 2012) is the only figure found for such a limit.
- **Her stick's 7 g is still not a g limit**: pulled from 400 KCAS she went
  past it, to 8.0 g at 25,000 ft (measured with K at 5; the limit does not
  act there, her angle of attack under 32 degrees). No g limit beyond the
  stick's reach, as before.
- **Her AI and autopilots still fly her stabilator, not through the law**, so
  the limit is a person's alone.
- **The gains are estimates**, tuned on these pulls. Measured on this
  machine's x86-64-v3 (FMA) debug build alone.

**Sources, and the searches.** Searched: "F-35B angle of attack limit control
law high AoA flight test"; "F-35 AOA limiter / angle of attack limiter
control law"; "F-35 flight control law design dynamic inversion AIAA Walker
Wurth high angle of attack"; "F-35B high angle of attack testing completed
Patuxent River degrees AOA STOVL"; "F-35 carefree handling angle of attack
limit degrees pilot pull full aft stick".
- **USMC F-35B Model Manager, "F-35B Level I, II, III, and Night Airshow
  Demonstration Profiles", 7 April 2020** (filed with the FAA,
  faa.gov/.../F-35B_Airshow_Flight_Profile.pdf), paragraph 1.d: "CLAW Limit
  pulls are defined as stick full aft and S10 pressed and held to the CLAW
  limit (maximum AOA allowable). Lift limit pulls are defined as full aft
  stick which targets 33° AOA." The B's own figure: full aft stick targets
  her lift limit. Also: a degraded jet "restricts the aircraft to only 4Gs,
  20° AOA", and her slow pass is flown at 27-32 degrees, limited at 35.
- Edwards AFB, "F-35 pushes the envelope" (2012): the A to her "50 degree
  limit", tested past it. Air & Space Forces, "F-35A high-angle-of-attack
  testing concludes". Aviation Week, "F-35B cleared for high-angle-of-attack
  tests" (paywalled; no figure).
- Nothing found from Lockheed Martin or an AIAA paper on the F-35's control
  law gives its angle-of-attack limiting; Bosworth (NASA) and Enns
  (Honeywell): dynamic inversion "now in production for the Lockheed Martin
  F-35" (no limits given).

**The change** (tools/make_f35b.py, `pitch_law`; the generated
assets/jsbsim/aircraft/f35b/f35b.xml). Stateless - no new integrator, no new
told value, no protocol change.
- **Her angle of attack from her state** (`fcs/pitch-law-alpha-rad`): her
  body's velocity (`velocities/u-fps`, `w-fps`) less the wind's
  (`atmosphere/total-wind-*-fps`) turned into her axes by her attitude, as
  JSBSim's Auxiliary works `aero/alpha-rad` out - but that runs after her
  flight controls, so put back by a replay it would be the step before's, as
  her path's angle was (2026-12-17). It agrees with `aero/alpha-deg` to 0.01
  degree in the pulls.
- **The g left to her limit** (`fcs/pitch-law-alpha-room`): her lift's
  straight slope (at Mach 0.3) times her dynamic pressure and wing over her
  weight, times PITCH_LAW_ALPHA_K (12), times her limit less her angle of
  attack looked ahead PITCH_LAW_ALPHA_LEAD_S (0.4 s) by its rate (her pitch
  rate less her path's).
- **The law flies the lesser** of what it asked before and the g left
  (`fcs/pitch-law-shortfall`'s min), through the same integrator, so held at
  the limit its integrator settles her there.
- **Her path off is reset while the limit flies her**, so that let go she
  holds the path she has then, not one from before the limit took her.
- **Tuning.** The slope alone (K 1) and no lead: her stabilator stayed full
  nose up until the limit, and she swung to 42 degrees from 160 KCAS. K 5,
  no lead: 39.4. With the lead: K 3, 33.3; 5, 32.5; 8, 32.2; 12, 31.95; 20,
  31.8. 12 is taken: settled at the limit without a swing (traced from 160
  KCAS: 31.2 at 2 s, 31.7 at 6 s).
- The selftest flies the C172P; its hash does not move.

**Test** (tests/unit/test_figures.cpp):
`pulled_full_back_wing_borne_an_f35b_is_held_within_a_degree_past_her_angle_of_attack_limit`.
- Flown through a `Controller` and `sim::apply`, as a person's aircraft is,
  her law faded in (asserted). Begun level and trimmed over flat ground in
  calm air, flown 4 s, then her stick full back 12 s. At every loading (4),
  1,700, 10,000 and 25,000 ft, 160, 250 and 400 KCAS: 36 flights, asserted.
- `aero/alpha-deg` at most 32.5 while she is over 80 KCAS; over it 4 s at
  the least; the 12 pulls from 160 KCAS reach the limit (within a degree).
- Measured: 31.95 degrees at worst (full loading, 1,700 ft, 250 KCAS); all
  36 reached it; over 80 KCAS 6.3 s at the least; 38.96 at most under it.
- **Seen red** on today's model (#566's f35b.xml put back in the build's
  data): "combat at 1700 ft, 160 KCAS: 179.904481 degrees of angle of
  attack, past 32.500000" - she departed.

**Her stall figure** (`the_f35b_stalls_where_its_own_model_said_it_would`)
is flown with her law unarmed, as every test not flown through a
`Controller` is; it passes unchanged.

**Run here** (linux-debug, x86-64-v3 FMA): 98 tests
(`-R "wing_borne|let_go_untrimmed|pulled_full_back|pitch_law|told|started_again|f35b_stalls|integrator_filter_and_actuator|winds_down_in_a_prediction|a_speed_capture_one_end_alone|a_prediction_told_its_aircraft_is_a_wreck|committed|hands_off|f35b_climbs|f35b_takes_off|f35b_glides"`),
the multi-process F-35B prediction and STOVL tests among them: all passed,
4 skipped (no copilot key). The law changes only where it is armed (a
person's stick), so the AI's F-35B tests are not affected; the rest are
CI's. `compiles_clean_under_clang`: passed.

**CI costs.** The new test is in every cost table, estimated until a green
run measures it, at its share of
`let_go_untrimmed_at_200_kcas_an_f35b_is_back_on_her_path_within_10_s_and_holds_it_a_minute`
by the time each flies (576 s against 2,736), 1 s at the least: 20 s on
linux-debug, 1 on linux-release, 1 on macOS release, 4 on macOS debug, 4 on
Windows release, 10 on Windows debug, 3 on Windows clang. 7.8 s here in
linux-debug.
