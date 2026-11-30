### A start begins her engines afresh, 2026-11-30

**What was wrong.** #452 began her flight controls afresh at every start;
two seconds on, an untrimmed start after a flight was still up to 0.19 ft
from a fresh one (the F-22A), and every aircraft some way apart. Two causes:

- *Her engines and her other models' past state.* `RunIC` runs no
  `InitModel`, so her engines began turning, hot and burning as her last
  flight left them, and her aerodynamics (stall hysteresis), accelerations,
  auxiliary rates, forces, gear, centre-of-gravity rate and turbulence
  filters began from her last flight's values.
- *Her integrators seeded from her last flight.* `RunIC` seeds her motion's
  integrators (`FGPropagate::InitializeDerivatives`) from the accelerations
  of its own first run. That run reads the outputs of models that run after
  it - her flight controls' outputs, her mass, her aerodynamic coefficients -
  as her last run left them: after a flight, her last flight's; in a fresh
  aircraft, nought. The F-22A's seed was 14 ft/s/s apart in her normal
  acceleration. It was also seeded before her engines were started.

**What changed** (`Aircraft::initialize`).

- Every start runs `InitModel` on every JSBSim model whose `InitModel`
  clears only past state: aerodynamics, accelerations, auxiliary, aircraft,
  ground reactions, external reactions, buoyant forces, mass balance,
  winds, and propulsion (every engine's and thruster's `ResetToIC`). Left
  alone: the atmosphere (it holds the weather she is given), her motion's
  `FGPropagate` (its integrators' choice), and the simulation clock (the
  weather is sampled by it). `FGPropulsion::InitModel` also resets each
  tank to its declared contents, so the contents she was loaded with are
  kept across it, and it lets her engines draw fuel, so the start's fuel
  freeze is set again.
- At the end of every start her integrators are seeded again from the
  accelerations of the start's last run, which read only what the start
  set. Not by one run more with time stopped: tried first, it stopped the
  Mosquito's engines (a piston engine started again for her governor has
  no fuel flow worked out, and a run stops it), failing
  `a_prediction_stops_its_engine_on_the_servers_word_and_starts_it_again_on_its_word`,
  and left the 787-8 and A380 slower to reach reverse than their catalogue
  says. Both pass with the seed as it is.

**Verification.**
`every_aircraft_started_again_after_a_flight_starts_her_flight_controls_as_a_fresh_one_does`
now holds every start two seconds on, not only a trimmed one: every
flight-control component to 1e-9 relative and her height, pitch and roll to
1e-6, all 16 aircraft, four ways (64 starts). Red before the fix: 48 of 64
starts failed (F-22A untrimmed 0.189 ft, Mosquito standing 0.3 degrees of
roll). With the engine and model resets alone, the F-22A was 0.00024 ft and
the Learjet still 0.023; with the seed too, 62 of 64 are exact.

**Still open (named in the test, each asserted still apart).** The S.23
with her flaps out (her wound flaps 1.7e-7 degrees apart two seconds on,
her autopilot errors with them) and the C182 standing (0.0076 degrees of
pitch two seconds on). The components that read her engines are still left
out at the start itself; whether they now agree is not yet checked.

**Selftest hash.** `glideslope_cli selftest` moved from `27e94c795b47141c`
to `5b8493497b1073e2`, deliberately: every start's integrators are now
seeded from her start's last run rather than its first, a fresh aircraft's
too, so the selftest's first steps integrate from a different (and her
own) acceleration history.
