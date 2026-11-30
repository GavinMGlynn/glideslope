### Every model's airframe contacts damped for the mass they move - in progress, 2026-12-01

**What was wrong.** The F-35B's fix (2026-11-30) found that an airframe
contact damped critically for the whole aeroplane is damped several times past
critical at a wing tip, where a push mostly rolls her and moves a small part of
her mass, `m_eff = 1 / (1/m + dy^2/Ixx + dx^2/Iyy)`. At JSBSim's fixed 120 Hz
step a damper whose `c dt / m_eff` passes 2 reverses the point's speed each
step instead of taking it off. Thirteen other models had contacts past 2, read
from their committed files at their empty weight, centre of gravity and
inertias: the Cub 6.25, C172P 5.99, C182 5.91, F-15C 4.76, F-22 4.73 (and her
nose 4.09), 747-400 3.97, PA-28 3.94, Learjet nose keel 3.76, A320 3.75 (her
wing tips, BOGEYs that never retract), 737-300 3.71, B-2 2.85, 787-8 tail
strike 2.48, Mosquito 2.02. Tail strikes, noses and radomes were past it too,
not only wing tips.

**Seen red first**, on the committed models:
- `every_models_contacts_are_damped_within_what_a_120_hz_step_holds` (new,
  `tools/ground.py --check --damping`) failed with 37 contacts past 2 in 13
  models.
- `every_aircraft_set_down_leaning_on_either_wing_tip_settles_without_being_thrown_off_it`
  (new, `tests/unit/test_wheels_up.cpp`) failed: the 737-300 thrown 50 ft up
  off her left tip, the 747-400 233 and 272 ft off each, the F-22 never
  settled on her left tip, nor the Mosquito on either. The C172P, C182, Cub,
  PA-28 and F-15C settled on the old models too, their figures past 2: a
  high-winged or wide-geared aeroplane leaned on a tip rolls back off it on to
  her wheels within a step or two, so the instability has no steps to grow
  in. The figure test is what holds those.

**The fix** (`tools/ground.py`, `airframe_damped()` and
`damped_for_the_mass_moved()`). Every make script's outputs pass through it:
each STRUCTURE contact, and the A320's nine never-retracting BOGEYs
(`AIRFRAME_NAMES`), is damped critically for its own spring and the mass a
push at it moves, `c = 2 sqrt(k m_eff)`, with the mass, centre of gravity and
inertias read from the model's own `mass_balance`, empty - the lightest
loading, so the one that bounds the step. Springs are unchanged. Wheels, and
the S.23's hull and float keels, keep their damping; all are under 2. The
F-35B's per-contact damping through `inertia=` is replaced by the same pass
(her file moves by a few lb/ft/s of rounding: her centre of gravity is now
read as her model carries it, FS 345.7). Each make script's docstring
records the change and her figure before it. Worst figures now: Cub 1.44,
C172P 1.41, PA-28 1.13 (her fin tip), F-35B 1.10, C182 0.99, F-15C and F-22
0.95, 747-400 0.87, 737-300, A320 and Learjet 0.84, B-2 0.73, 787-8 0.69,
Mosquito 0.58, A380 0.51, S.23 0.40.

**Verification** (linux-release). The figure test walks 16 models and 166
contacts, counted twice (as parsed, and as `<contact` in the text), and all
are under 2. The tip test sets each of 16 aircraft down on each tip, 32
starts, gear up where it retracts, banked so the tip is level with the lowest
of the rest and half a foot up; each tip touches, none rises, and every one
settles (still under half a foot a second and a degree a second for 2 s) in
0.7 to 9.0 s. `tools/align_models.py --check` passes (the contact count is
unchanged), as do every make script's `--check` and `ground.py --check`.

**Not yet: three tests the damping moves** (linux-release, the suite but
gust_sweep, 1,678 of 1,718 run before it was stopped; each passes again with
the old model of that aeroplane put back, so each is this change's):
- `every_landplane_leaves_the_runway_within_ten_knots_of_its_rotation_speed_and_sooner_rotated_early`:
  the A320 rotated early first leaves the ground at 118 kt but leaves the
  runway at 145.6, not sooner than by the book (144.0). Her tail contacts,
  now damped for the little of her a push there moves, are the suspects.
- `an_aircraft_set_down_on_the_dem_rests_on_its_surface_at_sea_level_a_high_airfield_and_a_slope`:
  the C172P at Courchevel, braked on the 18% slope, is not at rest on all
  three wheels after 20 s. Her model's own NOSE_SKID and TAIL_STRIKE and her
  tips moved from 2,000 and 1,692 lb/ft/s to 1,224, 391 and 472.
- `the_learnt_policy_touches_down_in_the_simulation_where_it_did_in_training`:
  the parity fixture names the old c172p.xml's hash; fly it again with
  `tools/rl/export.py --parity-only --aircraft c172p`.
The selftest's hash has not yet been compared with the old model's.
