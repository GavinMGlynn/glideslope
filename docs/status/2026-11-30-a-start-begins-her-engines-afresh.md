### A start begins her engines afresh, 2026-11-30 (closed 2026-12-01)

**What was wrong.** #452 began her flight controls afresh at every start;
two seconds on, an untrimmed start after a flight was still up to 0.19 ft
from a fresh one (the F-22A), and almost every aircraft some way apart. Four
causes, each found by holding every number in her property tree against a
fresh aircraft's through the start:

- *Her engines and her other models' past state.* `RunIC` runs no
  `InitModel`, so her engines began turning, hot and burning as her last
  flight left them, and her aerodynamics (stall hysteresis), accelerations,
  auxiliary rates, forces, gear, centre-of-gravity rate and turbulence
  filters began from her last flight's values.
- *Her engines reset to the air she last flew in.* `FGPiston::ResetToIC`
  sets her manifold pressure, oil, cylinder heads and exhaust from the
  pressure and temperature her engines last read (a turbine its exhaust and
  oil from the total temperature): in a fresh model JSBSim's standard sea
  level, after a flight the air at her last height. The C182 standing, her
  cylinder heads 5 degrees cooler, made 29 hp less as her start settled her
  engine, and was 0.0076 degrees of pitch apart two seconds on.
- *Her components' outputs.* `FGFCS::InitModel` resets a component's past
  state but not the property it writes until it runs again, so a component
  read before it runs kept her last flight's value through the start's first
  run: the S.23's battery charge, read by her bus voltage ahead of the
  integrator that keeps it, turned her flap motor 2e-7 degrees from a fresh
  one's.
- *Her integrators seeded from her last flight.* `RunIC` seeds her motion's
  integrators (`FGPropagate::InitializeDerivatives`) from the accelerations
  of its first run, which read the later models' outputs as her last run
  left them. The F-22A's seed was 14 ft/s/s apart in her normal
  acceleration.

**What changed** (`Aircraft::initialize`, and one member to hold the
loaded outputs).

- Every start runs `InitModel` on every JSBSim model whose `InitModel`
  clears only past state: aerodynamics, accelerations, auxiliary, aircraft,
  ground reactions, external reactions, buoyant forces, mass balance,
  winds, and propulsion (every engine's and thruster's `ResetToIC`), with
  her engines' inputs set to the standard sea-level air a freshly loaded
  model's have. Left alone: the atmosphere (it holds the weather she is
  given), `FGPropagate` (its integrators' choice), and the simulation clock
  (the weather is sampled by it). Each tank's loaded contents are kept
  across `FGPropulsion::InitModel`, and the start's fuel freeze set again.
- Each flight-control component's output is taken in the constructor,
  before anything has run, and given back at every start after
  `FGFCS::InitModel`. (Taken at her first start, as it was before the
  review of #459, it was never taken by an aircraft first put back from
  another's state - `restore` starts JSBSim itself and marks her started.)
- At the end of every start her integrators are seeded again from the
  accelerations of the start's last run. Not by one run more with time
  stopped: tried first, it stopped the Mosquito's engines (failing
  `a_prediction_stops_its_engine_on_the_servers_word_and_starts_it_again_on_its_word`)
  and left the 787-8 and A380 slower to reach reverse than their catalogue
  says.

The S.23's wound flaps are still started through her integrator's
`initial-integrator-value`, as before; #460 does the same for a state put
back, and this branch touches no restore or replay.

**Verification.**
`every_aircraft_started_again_after_a_flight_starts_her_flight_controls_as_a_fresh_one_does`
now holds every start two seconds on, not only a trimmed one. Of the 15
names it left out before, 12 (the Mosquito's mixture and charge, the
S.23's boost loops, fuel sums, electrics, engine-driven pumps and feed
line, the F-22A's thrust) are now held too. Three stay left out, each
asserted to leave something out: the S.23's wave, which reads the
simulation's clock, and the F-22A's g load (`fcs/g-load-corrected`,
`fcs/g-load-norm`). That reads her pilot's acceleration as JSBSim reports
it at a start, from the run before the last (`FGAuxiliary` runs ahead of
`FGAccelerations`): standing, 164 g, and 3e-6 of it apart. Her motion and
every other component agree. Every flight-control component is held to
1e-9 relative at the start and two seconds on, and her height, pitch and
roll to 1e-6, for all 16 aircraft started five ways (80 starts): in the
air untrimmed, trimmed and with flaps out, standing, and restored - put
back from another aircraft's state before she was ever started, flown, and
started with flaps out. Her motion is exact in every one.
Red before the fix: 48 of 64 failed (F-22A untrimmed 0.189 ft, Mosquito
standing 0.3 degrees of roll). With the model and engine resets alone, 62
of 64 were exact. The standard-air inputs closed the C182 standing, and the
loaded outputs closed the S.23 with flaps out. With the outputs taken at
her first start instead of in the constructor, the restored way fails on
the S.23 alone (75 components apart, her ammeter by 0.017 A); taken in the
constructor, it passes.

**Selftest hash.** `glideslope_cli selftest` moved from `27e94c795b47141c`
to `5b8493497b1073e2`, deliberately: every start's integrators are now seeded
from her start's last run rather than its first, a fresh aircraft's too.
