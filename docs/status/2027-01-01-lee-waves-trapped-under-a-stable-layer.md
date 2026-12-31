# Lee waves trapped under a stable layer (2027-01-01)

The second half of Phase 15's "Thermals from the ground beneath them, and
lee waves trapped under a stable layer", after thermals rising only from
land (the same day). With it the item is complete.

The terrain's lift had been linear theory in one layer of air, of the
buoyancy frequency between 1 and 4 km above the station. In one layer a
wave either carries its energy up or dies away with height, so nothing is
trapped: no lee wave train.

## What now works

- **Scorer's two layers** (`world::Scorer`, world/lift.hpp; Scorer 1949,
  Q. J. R. Meteorol. Soc. 75, 41):
  - The Scorer parameter l = N/U is l1 below a top and l2 above it.
  - Each wavenumber's displacement, below the top, is F(H - z) / F(H), with
    F(u) = cos(m1 u) + q sin(m1 u) / m1, m1^2 = l1^2 - k^2 and H the top
    above the waves' base. Above the top it is e^(-q (z - H)) / F(H), with
    q = sqrt(k^2 - l2^2), or -i sqrt(l2^2 - k^2) where the wave carries its
    energy up. That matches the displacement and its slope at the top.
  - Where the lower layer is evanescent, F's growth is taken out as an
    exponent, so no figure grows past what a double holds.
- **The trapped waves** (`world::trapped_wavenumbers`):
  - These are the roots of F(H) = 0, that is tan(m1 H) = -m1/q, between l2
    and l1. There is one in each ((n - 1/2) pi, n pi) / H of m1 that lies
    below sqrt(l1^2 - l2^2), found by bisection.
- **Worked out exactly** (`updraught_of`, lift.cpp):
  - Each trapped wave's resonance is taken out of the transform's sum: its
    residue times 1/(k - k*) - 1/(k + k*), the residue from F's slope there.
    What is left is smooth, and the transform's 255 wavenumbers take it as
    they took one layer.
  - The resonance is put back as the integral over every wavenumber makes it
    of the terrain: a wave -2 k* U residue cos(k* x) for each metre of
    height x upwind, half of it for the ground beneath, and none for the
    terrain downwind. Taking the indentation below the resonance is
    Scorer's radiation condition, and it is what puts the train downwind.
  - The terrain upwind is kept with each place's transform (its 129 samples,
    `TerrainSpectrum::upwind`, now 5 kB each), and blended between the four
    places about a point as the transforms are.
- **One layer is unchanged, to the last bit**: the same l above and below,
  or a top at or below the waves' base, takes the old sum.
- **The layers from the forecast** (`world::lift_of`, `Lift::scorer`):
  - l^2 is taken in each 250 m from 1 to 7 km above the station: N^2 from
    the lapse across it, U the wind there along the wind 1 km up, at least
    1 m/s.
  - The two layers nearest it are found by least squares, of tops from 2 to
    6 km every 250 m, each layer's l^2 being the mean of its own.
  - They are the waves' layers if they trap a wave, (l1^2 - l2^2) H^2 >
    pi^2/4. Otherwise it is one layer, the same as before. Without a
    forecast it is always one layer.
  - The air (`with_air_motion`, `GroundLift`) flies the report's layers.

## Verification

**`two_layers_trap_lee_waves_at_scorers_wavelength_downwind_of_a_ridge_and_none_upwind`**
(test_lift.cpp). l1 = 0.02/15, l2 = 0.005/15 and H = 3 km, in a 15 m/s wind,
over a 300 m ridge 6 km wide on level ground:

- **Scorer's wavelength**: the test solves tan(m1 H) = -m1/q itself, by
  bisection on the tangent, which gives 5,968.9 m. The program's trapped
  wavenumber is the same within 1e-9.
- **Flown at it**: the vertical wind 2,500 m up, at every 50 m from 6 to
  21 km downwind (301 places), crosses nought upward at 5,975.3 m spacing.
  That is within 1% of Scorer's wavelength, over 3 crossings. The waves
  reach 2.448 m/s.
- **The whole of it, against an integral worked out apart from the
  program**: (1/pi) Re of the integral of i k U h(k) E(k) e^(ikx), with E
  taken at k - i 2e-8 and found by 16-point Gauss–Legendre over 2,000
  panels, graded about the resonance. It uses no residue and no transform.
  - At 14 places from 18 km upwind to 21 km downwind, by 3 heights (1, 2.5
    and 4 km), the program is within 0.0094 m/s of it everywhere; the bound
    is 0.02.
  - From 8 km upwind and beyond, the program's air moves at most
    0.059 m/s; the bound is 0.1.
- **A resonance on one of the transform's own wavenumbers**: the top set at
  4,222.9 m, where the 24th is trapped (m1 H = pi - atan(m1/q)), so the sum
  meets it head on and takes its limit from either side. At 6, 12 and 18
  km downwind, 1 km up, the program is within 0.0023 m/s of the integral,
  its panels graded about both resonances.
- A lower layer only 5% the stabler traps nothing. The same l above and
  below is the one-layer lift, to the last bit.
- **Cost**, in a release build here, from a place's transform: 1.34 us a
  lift in one layer and 7.62 us in two. That is under 0.1% of a core for an
  aircraft at 120 Hz.

**`a_forecast_inversion_under_neutral_air_is_fitted_as_two_layers_whose_waves_the_air_flies`**
(test_lift.cpp). The forecast is isothermal to 1,500 m, then 4 C warmer by
3,000 m, then dry adiabatic above, with a 10 m/s westerly that doubles
above the inversion:

- The two layers meet at 3,000 m, the inversion's top.
- l1 is 0.00198148, the root mean square of the 250 m figures the test works
  out from the profile itself, within 1e-9. l2 is 0.
- They trap two waves, of 3,551 and 6,600 m.
- Over a ridge 9 km upwind, 2,000 m up, at 13 places: the report's air
  (`with_air_motion`) moves as the two layers make it, within 1e-9. Two
  layers and one are up to 1.709 m/s apart.
- With the wind above 4,200 m turned to blow from the east, it is one
  layer: near a critical level, where the wind along it falls under half
  the wind 1 km up, linear theory does not hold and l^2 grows without
  bound, so the fit is not used.
- Without the forecast the report is one layer, as before.

`a_warm_afternoons_report_lifts_the_air_in_thermals_and_over_its_ridges`
had checked the air over its ridge against one layer. Its forecast, neutral
to 3 km under stable air with the wind strengthening aloft, now fits two
layers that trap a wave, so it checks against those. Its ridge's lift and
sink near the slopes still pass their 0.25 m/s bounds.

**Seen failing on deliberate bugs, each then reverted:**

| Bug | Failure |
|---|---|
| The trapped train's sign turned | 4.87 m/s from the integral |
| No resonance taken out or put back: the transform's sum alone | 1.23 m/s from the integral; 1.22 m/s upwind, the transform's period carrying it there |
| Half the trapped train | 1.22 m/s from the integral |
| The upper layer's radiating q of the wrong sign | 0.250 m/s from the integral, and 0.100 m/s upwind |
| The train 2% off its resonance's wavenumber | flown at 5,858.9 m, not within 1% of 5,968.9 |
| The fit taking the deepest top, not the nearest | its top not at 3,000 m |
| The report's air flying one layer | not as its two layers make it, at the first place |
| No limit taken on a resonance that is one of the wavenumbers | the lift there not a number |
| Two layers fitted where the wind turns against itself aloft | not one layer |

A tenth change tried, starting the root's bisection in m1's first quarter,
was not a bug: that interval holds the same single root, and the test passed.
It is not in the table.

The selftest's hash cannot move: the simulation links no world code.

## Not shown

- **Only the terrain within 32 km upwind makes the train.** The samples
  reach 32 km each way. A train from a ridge farther upwind is not flown,
  though in the air it would run on.
- **The lowest kilometre's stability is not in the fit**, as it was not in
  one layer. A surface inversion traps nothing here.
- **The wind's curvature is left out of l^2** (Scorer's -U''/U), and the
  vertical wind is made with the wind 1 km up at every height.
- **Linear**: no rotor under the crests, no wave breaking. A train's
  amplitude grows with the ridge's height without bound.
- **Along the wind only**, as before: nothing across it.
- **Two layers, not more**: a profile with two inversions is fitted with
  one top.
- **Nearing a critical level the waves are one layer's**, which is no
  better there: the wind stopping or turning aloft is beyond linear theory
  either way.
- **No real forecast is shown trapping a wave here.** Both tests' profiles
  were written for them.

## CI's shard costs

This item's two tests and #604's two were in no `tests/ci_costs/` table, so
each counted as 60 s. With all four, the nightly's gust-sweep dealing of
Linux release reached 45.0 min per shard, at the 75% of 60 that
`every_linux_release_ci_test_shard_is_dealt_and_between_them_they_run_every_test_once`
refuses (#606's draft run 53037518546). Each table now has all four:
- measured where CI ran them (#604's runs 53007027825 and 53037027435,
  #606's draft 53037518546);
- elsewhere, estimated at the longest the test took on any preset, rounded
  up, with a dated line saying so.

The shard tests pass locally, 10 of 10.
