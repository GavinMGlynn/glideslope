### Every model's airframe contacts damped for the mass they move, but the C172P's tail strike, 2026-12-01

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
each STRUCTURE contact is damped critically for its own spring and the mass a
push at it moves, `c = 2 sqrt(k m_eff)`, with the mass, centre of gravity and
inertias read from the model's own `mass_balance`, empty - the lightest
loading, so the one that bounds the step. Springs are unchanged; BOGEYs (gear,
the S.23's hull and floats, and the A320's never-retracting nose, nacelle, tail
and tip contacts) keep their damping. The F-35B's per-contact damping through
`inertia=` is replaced by the same pass (her file moves by a few lb/ft/s of
rounding: her centre of gravity is now read as her model carries it, FS
345.7). Each make script's docstring records the change and her figure
before it.

**Two kept as their models had them** (`keep=`), and why:
- **The A320's two tail strikes**, at 1.05, within the limit. Damped for the
  mass they move (51,550 lb/ft/s, from 121,293), she rotated early leaves the
  ground at 118.2 kt, comes down again and leaves the runway at 145.6, past
  her book's 144.0, and
  `every_landplane_leaves_the_runway_within_ten_knots_of_its_rotation_speed_and_sooner_rotated_early`
  failed; kept, she leaves at 117.9 as before, and her model does not move.
  Her wing-tip BOGEYs (3.75) are gear of her pinned model's, named past the
  limit in `PAST_THE_STEP` and a plan item of their own.
- **The C172P's TAIL_STRIKE**, at 3.54, past the limit: named in
  `PAST_THE_STEP`, and the reason this item stays open. Damped for the mass
  it moves (391 lb/ft/s, from 1,692), she set down braked at Courchevel sat
  back on her tail at 22.6 degrees, nose wheel up, and
  `an_aircraft_set_down_on_the_dem_rests_on_its_surface_at_sea_level_a_high_airfield_and_a_slope`
  failed. Logged every step at 391 and at 1,692 lb/ft/s: in neither does
  the tail touch in her first 119 steps - she starts on her nose wheel alone,
  mains in the air, and pitches up on to them - yet the two runs differ from
  step 3 (pitch 0.005 against 0.006 degrees), and read straight after
  `initialize()`, before any step, her tail is 8.05 ft above the ground at 391
  and 3.67 ft at 1,692. So the damping changes where she starts, not how a
  touch is damped: something in her start runs her contacts. The review's
  reading - a drop on to her mains and a tail strike that bounces her forward
  or not - is not what the log shows; FGLGear damps only a touching contact,
  and none but her nose wheel touches before that. Not yet found which part
  of the start it is; the next plan item.

Worst figures now: Cub 1.44, PA-28 1.13, F-35B 1.10, C182 0.99, F-15C and
F-22 0.95, 747-400 0.87, 737-300 and Learjet 0.84, B-2 0.73, 787-8 0.69,
Mosquito 0.58, A380 0.51, S.23 0.40, the C172P's wing tips 1.41; the A320's
tip BOGEYs at 3.75 and the C172P's tail strike at 3.54 named in
`PAST_THE_STEP`. Damping only the contacts past 2, and leaving the rest, was
tried and dropped: the Mosquito's tail cone at 1.76 then kept her rocking on a
wing tip for the minute.

**Verification** (linux-release). The figure test walks 16 models and 166
contacts, counted twice (as parsed, and as `<contact` in the text); all are
under 2 but the three named, and a named one under 2 would fail it as stale. The tip test sets each of 16 aircraft down on each tip, 32
starts, gear up where it retracts, banked so the tip is level with the lowest
of the rest and half a foot up; each tip touches, none rises, and every one
settles (still under half a foot a second and a degree a second for 2 s) in
0.7 to 9.0 s. `tools/align_models.py --check` passes (the contact count is
unchanged), as do every make script's `--check` and `ground.py --check`.

**Also checked.** `glideslope_cli selftest`'s hash is 197366fd3fe6a7dc on the
new C172P and on the old: it does not move. The C172P's learnt-landing parity
fixture names the sha256 of the c172p.xml it was flown on, and her model
changed, so it was flown again with `tools/rl/export.py --parity-only
--aircraft c172p`: only its model line moved; every case and flight is as it
was. The rotation, Courchevel, wheels-up, belly and both new tests pass.
