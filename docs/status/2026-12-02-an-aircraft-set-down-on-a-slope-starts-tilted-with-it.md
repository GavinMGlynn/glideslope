### An aircraft set down on a slope starts tilted with it, and the C172P's tail strike is damped for its mass, 2026-12-02

**What was wrong.** The C172P's TAIL_STRIKE was the last airframe contact
past the 120 Hz step's limit (c dt / m_eff 3.54), kept at 1,692 lb/ft/s
because, damped for the mass it moves (391), she set down braked at
Courchevel sat back on her tail at 22.6 degrees. The 2026-12-01 status file
read her start as depending on the damping: her tail 8.05 ft above the
ground straight after `initialize()` at 391, and 3.67 at 1,692. **It does
not.** Logged again, at Courchevel her tail is 8.05 ft up at both dampings,
and every figure of her first 119 steps agrees to the last digit printed;
3.67 ft is her tail at *Boston*, set down in the same test (a log filtered
on heading > 200 caught 33L's 330 too). Read through JSBSim for a way a
damper could reach the start: FGLGear damps only with WOW and a compression
speed, and sets that speed to nought in trim or with no time step
(`FGLGear::GetBodyForces`: `if (fdmex->GetTrimStatus() || in.TotalDeltaT
== 0.0) compressSpeed = 0.0`); every run in `Aircraft::initialize` is a
RunIC or a run with integration suspended (dt 0), and FGPropulsion's steady
state runs engines alone. No damper is read before her first step.

**What was so instead.** Her start set her level on the slope, 11 degrees
up her heading: her nose wheel touching, her mains 1.5 ft above the ground.
She fell on to them pitching up at 0.58 rad/s, went on over them, and her
tail struck at 22.8 degrees, step 120. There the two runs part: at 1,692
lb/ft/s the strike threw her back (q -0.39 rad/s) to her nose wheel; at 391
it took her pitch rate off and she stayed on her tail. A start that drops an
aeroplane 1.5 ft and rotates her over her mains leaves where she rests to
whatever damps the end of that rotation. Not hers alone: set down level on
an 18% slope, ten of the sixteen models rested 2 to 22 degrees apart at a
quarter and four times their contacts' damping - the C182 on her nose at
one and three wheels at another, the F-22 on her tail, the B-2 13 ft away.

**The fix** (`src/sim/aircraft.cpp`, `Aircraft::ground_tilt` and the
standing-attitude block of `initialize`). A start at rest with no attitude
asked now tilts her with the ground under her: the plane through the
terrain's height under every contact she has, by least squares, gives her
pitch along her heading and her roll across it (a tail-wheel aeroplane's
standing pitch added to it), and JSBSim runs her initial conditions again
there before she is raised until her deepest wheel touches. Level terrain,
and no terrain at all, fit exactly level (heights are taken from the first
point's, so a constant terrain gives noughts, not rounding), so every start
on level ground is the same to the bit as before.

With that, `tools/make_c172p.py` no longer keeps her tail strike: it is damped
for the mass it moves, 391 lb/ft/s (c dt / m_eff 0.82), and `PAST_THE_STEP`
in `tools/ground.py` is empty.

**The test** (`tests/unit/test_ground.cpp`,
`an_aircraft_set_down_on_a_slope_starts_and_rests_in_the_same_place_whatever_its_contacts_damping`).
Every flight model, copied with every contact's damping scaled - each
`damping_coeff` and `damping_coeff_rebound`, and the Cub's strut-force terms
on compression speed - set down braked on ground rising 18% to the
north-east, facing up it, across it and down it, at its committed damping,
a quarter and four times it: 16 models x 3 headings x 2 scalings, 96
set-downs, counted and asserted, and each model's scaled contacts counted
against `<contact` in its file. Straight after `initialize` each must be at
exactly the same place and attitude (1e-6 ft and degrees), and ten seconds
on rest within 2 degrees of the same attitude. Two are left out of the rest,
named in the test with why, and checked to be met: the 737-300 facing up
the slope at four times her damping (empty, her centre of gravity all but
over her mains: she sits on her tail at x1 and x0.25, on three wheels at
x4), and the Mosquito facing down it, braked, at a quarter (she noses over).
Position at rest is not held: braked tyres slip on 18% while she settles,
up to 3 ft, by an amount the damping changes.

**Seen red first**, on the old start (the tilt replaced by none, the rest
as committed): 18 of the 96, in ten of the sixteen models, rested more
than 2 degrees from their committed damping's rest - attitudes apart by up
to 21.9 degrees (the C182 across the slope) and places by up
to 191 ft (the A320 facing up at x4, thrown); the starts agreed exactly, as
above. With the fix, every rest but the two named is within 1.5 degrees.

**Verification** (linux-release, then linux-debug). The Courchevel test,
`an_aircraft_set_down_on_the_dem_rests_on_its_surface_at_sea_level_a_high_airfield_and_a_slope`,
passes at 391 lb/ft/s, and failed at it before the fix (Courchevel: not at
rest on three wheels). `tools/ground.py --check --damping`: 16 models, 166
contacts, all under 2, none named (her tail strike 0.82); `make_c172p.py
--check` passes. In linux-release, the 171 tests `ctest -R
"ground|set_down|slope|rotat|tip|tail|courchevel|damp|figure|belly|wheels|stand|selftest|make_|start"`
selects pass - the ground, set-down, slope, rotation, wing-tip, tail, belly,
figures, make-script and start tests among them - and the 90 of
`-R "learnt|parity"`; in linux-debug, the 215 of the first with
`learnt|parity` added (and `start` left out), pass.

**Selftest.** `glideslope_cli selftest`'s hash is a94a3d8df2f6923b, as on
`main` before this change, and the same with her tail strike put back to
1,692 lb/ft/s (`--data` with that one value changed): it does not move. Its
flight starts on JSBSim's own level ground, which tilts nobody, and never
touches her tail.

**Also.** Her learnt-landing parity fixture names the sha256 of the
c172p.xml it was flown on, and her model changed, so it was flown again
(`tools/rl/export.py --parity-only --aircraft c172p`): only its model line
moved.
