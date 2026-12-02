### The heavy jets' autothrottle holds speed in rough air, clean, 2026-12-02

**What was wrong.** At 4,000 ft in moderate turbulence, gear up, the A380 held
her speed 5.2 kt slow and the 747-400 2.6 kt, their throttles barely reaching
idle or full (2026-12-02, the airborne-gear item). Measured, not guessed: the
autothrottle's integral (autopilot.cpp) wound only when the throttle was
exactly where its law asked (`next == wanted`), that is when its rate limit,
a quarter of its travel a second, did not bind at all. In that air the
throttle is always chasing the gusts, and the integral moved in 1 to 2% of
the steps (A380 99% frozen, 747-400 98%). The integral is what holds the
throttle a speed needs; frozen, the proportional term held it instead, from a
steady error. The A380's integral sat at 0.20 while she flew on a mean
throttle of 0.565: 0.36 of throttle from the proportional term, at 0.08 a
knot, is 4.6 kt slow. Gear down, the extra drag moved her trim throttle
nearer where the integral had stopped, which hid most of it (0.8 and 0.4 kt).
Not a spool lag or an asymmetry in how gusts are answered: no heavy jet has
a `throttle_lag_s`, and the A380 was as slow in the steps the integral wound
(-4.99 kt on average) as in those it did not (-5.15).

**What changed.** `src/sim/autopilot.cpp`: the integral now winds unless the
throttle is more than a second of its travel behind what is asked
(`throttle_integral_behind`, 0.25), or at a stop and asked further. A second
behind still freezes it through a change of speed asked, where the throttle
runs to its stop seconds behind and an integral wound all that time would
overshoot - the anti-windup it was for. The gains are not per aircraft and
are not changed; nothing is data.

**Tried.** Mean off the speed asked (linux-release), A380 / 747-400: wound
whenever not pushed at a stop, its error clamped to 3, 5 or 10 kt: -0.50 /
-0.41, -0.32 / -0.25, -0.30 / -0.22; wound within a tenth of travel behind:
-0.51 / -0.59; within a quarter (written): -0.30 / -0.31. The quarter keeps
the old freeze for large transients and fixes the bias as well as any.
Research: anti-windup by stopping the integral only at actuator saturation,
or by back-calculation, is the textbook pair; stopping it on a binding rate
limit was neither. Real autothrottles answer rough air by doing less
(US 4,277,041 disconnects its Mach error and rate terms in turbulence; the
SKYbrary autothrust article: many manufacturers recommend disconnecting it
in moderate or worse turbulence) - not changed here.

**Figures**, the speed-hold test
(`the_autopilot_holds_five_classes_speeds_in_moderate_turbulence_to_their_measured_spread`),
three minutes after one to settle; linux-debug, linux-release and an
x86-64-v2 release build agree to the digit for the jets:

| aircraft | spread kt | RMS kt | mean kt | reversals | idle s | full s |
|---|---|---|---|---|---|---|
| 747-400 | 24.86 (was 21.81) | 3.77 (4.33) | -0.31 (-2.63) | 208 (211) | 2.7 | 2.9 |
| A380 | 23.02 (21.30) | 3.84 (6.33) | -0.30 (-5.15) | 192 (212) | 6.9 | 8.6 |
| Learjet 35A | 26.47-26.49 (22.69-23.03) | 3.69 (3.90-3.95) | -0.25 to -0.26 (-1.90 to -2.12) | 196-198 (207) | 4.1-4.2 | 0.0 |
| Mosquito | 25.93-26.28 (22.52-22.79) | 4.56-4.59 (4.96-5.02) | -1.18 to -1.22 (-3.24 to -3.32) | 177-191 (178-180) | 0.7-0.8 | 17.7-18.7 |
| C172P | 19.10-19.17 (17.11-17.35) | 3.22-3.23 (3.09-3.11) | -0.98 (+0.37) | 213-219 (253-259) | 0.0 | 78.7-78.8 |

Spread rose 2 to 4 kt: the old proportional bias held more throttle in
hand. The C172P is at full throttle 79 s of the 180 (68 before): she has
not the power for 100 kt at 4,000 ft through those gusts, and her +0.37
before was her integral frozen high, not a better hold; her RMS rose 4%.

**The test's bounds**, set back from the worst of the three builds as before
(RMS 5% over, reversals 10%): RMS 3.77, 3.84, 3.69, 4.59, 3.23; reversals
208, 192, 198, 191, 219. New: **the mean off is held**, either way - under
1 kt for the 747-400, the A380 and the Learjet (the item's bound), and 10%
over what they measure for the Mosquito (1.22) and the C172P (0.98), named
in the test with the reason: they run out of throttle.

**Seen red** (linux-release). With autopilot.cpp put back as it was and the
new test, it failed on the mean, first: "747-400 held her speed -2.632244 kt
off the speed asked on average (at most 1.000000 either way)". The fix put
back, it passes in linux-release, linux-debug and the x86-64-v2 build.

**Other tests.** 437 unit tests whose names touch the autopilot, speed,
throttle, approaches, climbs, holds, finals and levels (every test in
test_autopilot.cpp among them) were run in linux-release before and after
the change: all pass both times (2 skipped, file-locking tests, as before).
68 printed different figures, none past its bound; a 69th differs only in a
temporary file's name (`a_throttle_lag_is_read_and_refused_unless_over_0_and_at_most_5_s`).
The rest of the suite is CI's. Each row: how many figures moved, the one
that moved most (old -> new, linux-release), and the test's bound with the
figure nearest it after the change.

*Separation* is the rule those tests hold: never inside 500 ft vertically
and 1.5 nm at once, and in order; "nearest" is the least vertical gap
while within 1.5 nm (before, in brackets). *Clear* is a landed-and-clear
time, seconds.

| test | moved | most moved | bound; nearest after |
|---|---|---|---|
| a_737_300_circuit_and_every_straight_in_as_she_joins_final_are_kept_apart_and_in_order | 8 | 737-300 clear 3.3 -> 3.1 | separation; never within 1.5 nm |
| a_747_400_circuit_and_every_straight_in_as_she_joins_final_are_kept_apart_and_in_order | 5 | 747-400 clear 3.6 -> 3.8 | separation; never within 1.5 nm |
| a_787_8_circuit_and_every_straight_in_as_she_joins_final_are_kept_apart_and_in_order | 7 | 787-8 clear 3.1 -> 3.0 | separation; never within 1.5 nm |
| a_b2_circuit_and_every_straight_in_as_she_joins_final_are_kept_apart_and_in_order | 8 | B-2A clear 2.7 -> 2.8 | separation; 684 ft (685) |
| a_c172p_circuit_and_every_straight_in_as_she_joins_final_are_kept_apart_and_in_order | 12 | C172P clear 3.1 -> 3.3 | separation; 589 ft (589) |
| a_c182_circuit_and_every_straight_in_as_she_joins_final_are_kept_apart_and_in_order | 7 | C182 clear 2.6 -> 2.8 | separation; 561 ft (561) |
| a_j3cub_circuit_and_every_straight_in_as_she_joins_final_are_kept_apart_and_in_order | 10 | Cub clear 2.9 -> 2.8 | separation; 559 ft (558) |
| a_learjet35a_circuit_and_every_straight_in_as_she_joins_final_are_kept_apart_and_in_order | 9 | Learjet clear 2.0 -> 2.1 | separation; 678 ft (678) |
| a_mosquito_fb6_circuit_and_every_straight_in_as_she_joins_final_are_kept_apart_and_in_order | 5 | Mosquito clear 2.3 -> 2.2 | separation; 2,034 ft (2,033) |
| a_pa28_circuit_and_every_straight_in_as_she_joins_final_are_kept_apart_and_in_order | 8 | PA-28 clear 3.0 -> 3.1 | separation; 606 ft (607) |
| an_a320_circuit_and_every_straight_in_as_she_joins_final_are_kept_apart_and_in_order | 4 | A320 clear 3.5 -> 3.3 | separation; never within 1.5 nm |
| an_a380_circuit_and_every_straight_in_as_she_joins_final_are_kept_apart_and_in_order | 11 | A380 clear 4.8 -> 4.4 | separation; never within 1.5 nm |
| an_f15c_circuit_and_every_straight_in_as_she_joins_final_are_kept_apart_and_in_order | 6 | F-15C clear 2.2 -> 2.1 | separation; never within 1.5 nm |
| an_f22_circuit_and_every_straight_in_as_she_joins_final_are_kept_apart_and_in_order | 11 | F-22A clear 4.2 -> 4.4 | separation; never within 1.5 nm |
| an_f35b_circuit_and_every_straight_in_as_she_joins_final_are_kept_apart_and_in_order | 6 | F-35B clear 4.0 -> 4.2 | separation; never within 1.5 nm |
| an_ai_aircraft_behind_a_person_who_flies_away_down_the_approach_comes_back_and_lands_kept_apart | 3 | a time off the runway 5.9 -> 5.7 s | separation; 686 ft (686) |
| an_ai_aircraft_whose_hold_is_out_of_her_reach_diverts_to_another_runway_kept_apart_the_slowest_and_the_fastest | 3 | clear 7.7 -> 7.0 | separation, diverted and landed; 658 ft (658) |
| on_raised_ground_an_ai_aircraft_climbing_before_her_hold_is_kept_apart_from_a_person_in_the_circuit | 3 | a distance 4.6 -> 4.4 nm | separation, at her hold before her fix; 686 ft (686) |
| the_first_five_landplanes_whose_hold_is_out_of_her_reach_divert_to_another_runway_kept_apart | 3 | clear 8.8 -> 8.1 | separation, diverted and landed; 657 ft (657) |
| the_middle_five_landplanes_whose_hold_is_out_of_her_reach_divert_to_another_runway_kept_apart | 7 | clear 11.5 -> 10.6 | separation, diverted and landed; its named short-of-fuel case as before |
| the_last_five_landplanes_whose_hold_is_out_of_her_reach_divert_to_another_runway_kept_apart | 5 | clear 8.9 -> 8.2 | separation, diverted and landed; 657 ft (657) |
| an_approach_too_high_to_touch_down_in_the_zone_goes_around_and_lands | 6 | 747-400 touched 297 -> 299 m along | goes around, lands in the 914 m zone; 236 m inside at least |
| an_approach_twenty_knots_fast_at_the_gate_goes_around_and_lands | 6 | Mosquito 236 -> 235 m inside the zone | goes around, lands in the zone; 235 m inside at least |
| an_autopilot_engaged_on_an_aeroplane_already_stalled_recovers_it | 2 | S.23 lost 278 -> 274 ft | recovers; worst peak 3.19 g, unchanged |
| an_autopilot_handed_a_fighter_climbing_past_its_pitch_envelope_brings_her_back_to_her_height | 2 | F-15C 197 -> 198 ft off 90 s on | at most 1,200 ft over and 250 ft off 90 s on; 1,040 and 198 |
| an_autopilot_handed_a_spiral_rolls_its_wings_level_before_it_raises_the_nose_in_both_its_pitch_laws | 1 | bank after 20 s 16.1 -> 15.5 deg | wings level before the nose rises; 2.67 s and 0 deg, unchanged |
| a_cherokee_near_its_ceiling_holds_its_height_through_a_turn_as_at_3000_ft | 1 | 43.2 -> 43.8 ft off at most | back within 20 ft as at 3,000 ft; 36 s, unchanged |
| a_flight_computers_flaps_meet_every_checklist_flap_line_across_the_speeds_its_phase_is_flown_at | 1 | F-22A 94.5 -> 94.1 s inside its speeds | flaps within each line's range; 0.00 deg, unchanged |
| a_take_off_levelled_low_down_and_handed_over_is_not_given_the_climb_out | 3 | F-15C climbing 36 -> 41 ft/min | given the plain autopilot, not the climb-out; all three |
| a_touch_and_go_handed_over_as_she_leaves_the_runway_again_is_climbed_away | 2 | Mosquito 598 -> 597 ft at most | climbed through 500 ft; 597 |
| every_landplane_handed_over_at_lift_off_climbs_away_through_500_ft_and_never_touches_the_runway | 4 | B-2A 758 -> 838 ft at most | at least 500 ft, never touching, the autopilot's within 3 min; no ceiling (below) |
| every_landplane_whose_gear_retracts_raises_it_on_a_positive_rate_after_any_ai_take_off_and_is_never_past_her_gear_extended_speed_with_it_out | 1 | Learjet fastest 304 -> 303 kt | gear out at most 162 kt, unchanged |
| a_turn_of_120_degrees_at_a_waypoint_at_her_climb_speed_passes_it_within_the_fly_by_cap_in_an_aircraft_of_every_class | 2 | S.23 strayed 0.037 -> 0.036 | stray at most 0.10 of her radius; 0.056 |
| a_turn_of_150_degrees_at_a_waypoint_at_her_climb_speed_passes_it_within_the_fly_by_cap_in_an_aircraft_of_every_class | 3 | S.23 passed 1,889 -> 1,888 m off | stray at most 0.15; 0.112, unchanged |
| a_turn_of_150_degrees_at_a_waypoint_at_her_cruise_speed_passes_it_within_the_fly_by_cap_in_an_aircraft_of_every_class | 1 | S.23 passed 3,207 -> 3,208 m off | stray at most 0.15; 0.121, unchanged |
| a_turn_of_45_degrees_at_a_waypoint_at_her_climb_speed_passes_it_within_the_fly_by_cap_in_an_aircraft_of_every_class | 3 | S.23 strayed 0.022 -> 0.021 | stray at most 0.10; 0.021 |
| a_turn_of_45_degrees_at_a_waypoint_at_her_cruise_speed_passes_it_within_the_fly_by_cap_in_an_aircraft_of_every_class | 2 | F-15C passed 566 -> 565 m off | the fly-by cap; 0.94 of it, unchanged |
| a_turn_of_90_degrees_at_a_waypoint_at_her_climb_speed_passes_it_within_the_fly_by_cap_in_an_aircraft_of_every_class | 1 | S.23 passed 309 -> 308 m off | stray at most 0.10; 0.023 |
| every_fighter_and_bomber_turning_90_degrees_at_a_waypoint_at_her_climb_and_cruise_speeds_strays_off_the_next_leg_less_than_a_tenth_of_her_turn_radius | 2 | F-22A strayed 49 -> 48 m | under 0.1 of her radius; 0.008 |
| every_light_aeroplane_turning_90_degrees_at_a_waypoint_at_her_climb_and_cruise_speeds_strays_off_the_next_leg_less_than_a_tenth_of_her_turn_radius | 1 | PA-28 0.063 -> 0.064 of her radius | under 0.1; 0.064 |
| every_warbird_and_seaplane_turning_90_degrees_at_a_waypoint_at_her_climb_and_cruise_speeds_strays_off_the_next_leg_less_than_a_tenth_of_her_turn_radius | 1 | Mosquito turned 1,940 -> 1,939 m short | under 0.1; 0.009 |
| every_aeroplane_left_thirty_seconds_in_a_stall_is_recovered_within_2_g_and_the_height_its_speed_and_sink_need | 5 | S.23 lost 47 -> 44 ft | within 2 g and the height estimate; 1.81 g and 0.99 of it, unchanged |
| every_aircraft_asked_for_a_steady_bank_of_15_or_25_degrees_holds_it_within_a_degree | 4 | S.23 +15 held within 0.04 -> 0.01 deg | within 1 deg; 0.22 worst |
| every_aircraft_but_the_light_aeroplanes_holds_a_heading_in_a_20_kt_crosswind_and_in_calm_air_without_yawing | 8 | S.23 calm sideslip -0.11 -> -0.22 deg | sideslip within each one's printed limit; inside it |
| every_light_aeroplane_holds_a_heading_in_a_20_kt_crosswind_and_in_calm_air_without_yawing | 3 | PA-28 calm sideslip -0.09 -> -0.15 deg | sideslip at most 0.3; 0.15 |
| the_boeing_737_300_holds_a_heading_in_a_20_kt_crosswind_in_its_landing_configuration_from_its_approach_speed | 1 | height within 39 -> 40 ft | heading settled, sideslip held; as before |
| the_c172p_holds_a_heading_in_a_20_kt_crosswind_at_every_speed_a_plan_may_fly_it | 2 | heading within 0.45 -> 0.46 deg | heading and sideslip held; as before |
| the_c182_holds_a_heading_in_a_20_kt_crosswind_in_its_landing_configuration_from_its_approach_speed | 2 | heading settled 15.4 -> 15.3 s | heading settled; 0.1 s sooner |
| the_f15c_holds_a_heading_in_a_20_kt_crosswind_in_its_landing_configuration_from_its_approach_speed | 2 | height within 160 -> 161 ft | heading settled, sideslip held; as before |
| the_f22_holds_a_heading_in_a_20_kt_crosswind_in_its_landing_configuration_from_its_approach_speed | 1 | height within 53 -> 46 ft at one speed | heading settled, sideslip held; as before |
| the_f35b_holds_a_heading_in_a_20_kt_crosswind_in_its_landing_configuration_from_its_approach_speed | 1 | height within 162 -> 163 ft | heading settled, sideslip held; as before |
| the_mosquito_fb6_holds_a_heading_in_a_20_kt_crosswind_in_its_landing_configuration_from_its_approach_speed | 4 | heading settled 13.2 -> 13.0 s | heading settled; 0.2 s sooner |
| the_pa28_holds_a_heading_in_a_20_kt_crosswind_at_every_speed_a_plan_may_fly_it | 3 | sideslip +0.00 -> +0.02 deg | heading and sideslip held; inside |
| the_short_s23_holds_a_heading_in_a_20_kt_crosswind_at_every_speed_a_plan_may_fly_it | 9 | sideslip +0.00 -> +0.01 deg | heading and sideslip held; inside |
| the_short_s23_holds_a_heading_in_a_20_kt_crosswind_in_its_landing_configuration_from_its_approach_speed | 2 | a figure 0.22 -> 0.24 | heading settled, sideslip held; inside |
| the_airbus_a380_holds_nothing_a_plan_asks_one_step_past_its_slowest_or_fastest | 2 | calm sideslip +50.42 -> +49.98 deg | not held one step past, as asserted |
| the_boeing_787_8_holds_nothing_a_plan_asks_one_step_past_its_slowest_or_fastest | 1 | orbit 103 -> 104 ft off, "NOT held" | not held one step past, as asserted |
| the_tightest_orbit_at_the_slowest_speed_a_plan_may_ask_is_flown_by_the_boeing_737_300 | 1 | joined 0% -> 1% outside | round her orbit in its band; 0.1%, unchanged |
| the_military_jets_roll_down_sydneys_16r_on_the_dem_and_those_that_can_climb_away_fly_their_plan_to_its_orbit | 1 | F-22A at her orbit 255 -> 256 s in | reaches her orbit; yes |
| slowed_from_cruise_into_a_climb_every_aeroplane_sinks_no_more_than_2_kt_under_its_climb_speed | 9 | F-22A slowest 229.6 -> 231.6 kt | at most 2 kt under; 1.6 under (C172P 73.8 against 75.4, was 1.2; S.23 98.4 against 100, was 1.1), 0.4 to spare |
| the_ai_climbs_a_cherokee_180_to_its_published_service_ceiling | 1 | 12,279.2 -> 12,279.5 ft | 11,700 to 14,300 ft |
| the_ai_climbs_a_cub_flown_solo_to_its_published_service_ceiling | 1 | 13,637.76 -> 13,637.83 ft | 12,600 to 15,400 ft |
| the_ailerons_trim_from_a_turn_in_gusts_is_gone_within_half_a_second_of_the_wings_coming_level | 15 | 747-400 trim up to 0.0644 -> 0.0626 | gone within 0.5 s; 0.13 s worst (S.23, was 0.14) |
| the_ai_pilot_notices_no_stall_cruising_or_climbing_in_moderate_turbulence | 16 | S.23 slowest on her plan floor 95.4 -> 90.5 kt | no stall noticed; her warning 71.4 kt, 19 kt below |
| the_autopilot_captures_a_new_heading_altitude_airspeed_and_climb | 4 | airspeed in turbulence, last sample -0.67 -> -2.57 kt off | each capture's band and settling time; inside |
| the_autopilot_engaged_in_a_descent_levels_off_within_half_a_g_at_a_hands_pace | 1 | 737-300 0.293 -> 0.294 g off 1 | within 0.5 g; 0.294 |
| the_autopilot_holds_five_classes_speeds_in_moderate_turbulence_to_their_measured_spread | 5 | this item: above | this item: above |
| the_trim_is_never_held_for_a_stall_on_approaches_and_climbs_in_moderate_turbulence | 13 | 737-300 approach slowest 129.5 -> 125.6 kt | trim never held, the nose within 4 deg on average; 3.80 (was 3.50), 0.20 to spare |

**Why the two big ones moved.** Traced in linux-release, the old law (the
integral wound only at `next == wanted`) against the new:

- **The B-2A handed over at lift-off, 758 -> 838 ft at most.** The climb-out
  hands her to the autopilot at 555 ft, 241 kt and 4,400 ft/min, to hold
  500 ft at 239.9 kt, with her throttle's integral seeded at 0.99. The old
  law froze it while the throttle ran back (0.990, 0.984, 0.982 a second
  apart). The new one wound it with the throttle (0.977, 0.965, 0.965), so
  her thrust came back a little sooner. The pitch laws do not read the
  integral, but the capture of a 4,400 ft/min climb 55 ft past the height
  asked is sensitive. At 28 s she was 2 ft and 0.01 of throttle from the old
  flight, with pitch asked 3.8 deg against 3.0. It then rose to 9.0 against
  4.2 at 31 s, and she climbed again at up to 1,485 ft/min to 838 ft, where
  before she levelled at 758. Both came down to 501 ft. The test's bound is
  a floor: at least 500 ft, never touching the runway, and the autopilot's
  within three minutes. 838 is 338 ft over it and ends at 501, as before.
  Nothing bounds the overshoot. It is a worse capture than before, named
  here, not a near miss of a bound.
- **The 737-300's approach in turbulence, slowest 129.5 -> 125.6 kt.** The
  test hands her to the autopilot on a throttle of 0.70. The old law froze
  the integral there (0.70 to 0.68 over the 90 s), so she flew on the
  test's 0.7 and averaged 138.4 kt against 137.4 asked: a knot fast, with
  power in hand. The new law wound it to what she needs. It went from 0.70
  to 0.19 in 10 s while she was 4 to 7 kt fast after the push-over, then
  settled round 0.5 to 0.75, and she averaged 136.9 kt. At 37 s a gust that
  had cut her throttle to 0.23 reversed. She slowed from 141 to 125.7 kt at
  40.5 s while the throttle came back to its stop at a quarter of its travel
  a second. Before, with more power set, the same gust bottomed at 129.8.
  The test bounds no speed. Its bounds are the trim never held (0 steps, as
  before) and the nose within 4 deg of the pitch asked on average. That went
  from 3.50 to 3.80, leaving 0.20 deg to spare: the nearest anything here
  comes to its bound.

**Selftest hash** (linux-release): a94a3d8df2f6923b before and after, its
whole output identical. That says nothing about this change. The selftest
flies `sim::test_pilot` over a fixed input log and never makes an autopilot
(`src/sim/selftest.cpp` includes none), so no change to the autothrottle
could move it.
