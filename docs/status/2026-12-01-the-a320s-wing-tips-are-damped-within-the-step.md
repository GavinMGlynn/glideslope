### The A320's wing-tip contacts damped within the step, 2026-12-01

**What was wrong.** Her two wing tips, WING_TIP_1 and WING_TIP_2, are written
in her pinned JSBSim model as gear that never retracts (BOGEYs), so the pass
that damps every airframe contact for the mass a push there moves
(`tools/ground.py`, `damped_for_the_mass_moved()`, 2026-12-01) left them
alone: 121,293 lb/ft/s, critical for her whole maximum weight, and at her
empty weight a push at a tip 55.6 ft out mostly rolls her. `c dt / m_eff`
was 3.75, past the 2 a 120 Hz step holds; they were named past the limit in
`PAST_THE_STEP`.

**The fix.** `damped_for_the_mass_moved()` and `airframe_damped()` take
`bogeys=`, BOGEYs that are airframe all the same, each of which must be found
and be a BOGEY; `tools/make_a320.py` names her two tips. They stay BOGEYs,
with the scraping friction and spring they had; only their damping moves, to
27,229 lb/ft/s: `c dt / m_eff` 0.84. Her nacelles, nose and tail BOGEYs
(worst TAIL_TIP at 1.99) and her kept tail strikes (1.05) are unchanged. Both
tips are off `PAST_THE_STEP`; the C172P's tail strike is the one left.

**Seen red first.** With the old a320.xml and the tips off `PAST_THE_STEP`,
`tools/ground.py --damping` (ctest's
`every_models_contacts_are_damped_within_what_a_120_hz_step_holds`) failed:
"a320's WING_TIP_1 (BOGEY) is at c dt / m_eff 3.75, past the 2.0 a 120 Hz
step holds", and WING_TIP_2 the same. With the new file it passes, 166
contacts of 16 models walked.

**Verification** (linux-release). Her early rotation still leaves the runway
sooner: `every_landplane_leaves_the_runway_within_ten_knots_of_its_rotation_speed_and_sooner_rotated_early`
has her off at 144.2 kt rotated by the book (144.0) and at 117.9 rotated
early, as before. Set down on either tip,
`every_aircraft_set_down_leaning_on_either_wing_tip_settles_without_being_thrown_off_it`
has each touch, rise 0.00 ft and settle in 1.2 s. 277 tests touching her,
rotation, tips, damping, wheels-up, belly, tail strikes, every make script's
`--check` and the selftest pass (`ctest -R`, all green).

**Also checked.** `glideslope_cli selftest` flies the C172P and does not move:
a94a3d8df2f6923b on this build with her old a320.xml and with the new.

**From the review.** The plan item was retitled "damped within what the step
holds", since its old title said the opposite of what is now true.
