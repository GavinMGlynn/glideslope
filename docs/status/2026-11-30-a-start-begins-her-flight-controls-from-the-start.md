### A start begins her flight controls from the start, 2026-11-30

**What was wrong.** `Aircraft::initialize` called `FGFCS::InitModel` only
where a trim had failed. JSBSim's `RunIC` sets her motion and leaves every
flight-control and system component - filters, actuators, integrators, pids -
where her last flight left it, so an aircraft started again began with her
loops wound up: the F-22A started untrimmed after twenty seconds of stick held
over was 28 ft and 4.9 degrees of pitch from a fresh F-22A two seconds later,
and trimmed 2.5 ft and 1.9 degrees of roll; the S.23 kept her boost loops' and
her Sperry autopilot's state. Kinematic flaps were the same for a start with
no flap asked (run outside trim): the Learjet started flaps-up after flying
with them out had 40 degrees of flap.

**What changed.** Every start now calls `FGFCS::InitModel` first, which resets
every component's past state (`FGFCSChannel::Reset`) and every property a
system declares to its declared value, as a fresh model has them. It also
zeroes the pilot's commands, which are her controls as the caller set them,
not her flight's state, so those (each `set_controls`/`set_lift_system`
command the model has) are kept across it; a flying boat's water level is set
again when she has no terrain. JSBSim's actuator reset leaves the actuator
marked as run (`FGActuator::ResetPastStates` leaves `initialized`), so its lag
then ran from nought (the F-35B's fan vanes at 41.75 degrees where a fresh one
began at 90). Only a run in trim puts an actuator at its input, so every
start's `RunIC` is now run in trim, as a start with flaps already was. That
also puts a kinematic's flaps where asked, and the start sets the flap lever to
the start's flap every time. The S.23's flap integrator start (#447) is still
set after the reset. Generic: nothing is chosen by aircraft name.

**Verification.**
`every_aircraft_started_again_after_a_flight_starts_her_flight_controls_as_a_fresh_one_does`
walks all 16 aircraft started four ways: in the air untrimmed, trimmed and
with full flap, and standing on the runway (the S.23 on the water, over a
terrain that is water under her). That is 64 starts, asserted. Each one is
flown 20 s in the air with stick, rudder, full throttle and flaps held over,
loaded again, given the same controls as a fresh aircraft, and started again
that way. Every
flight-control component is held against a fresh aircraft's same start (to
1e-9 relative), and for a trimmed start again after 2 s flown, with her height,
pitch and roll (to 1e-6).
Left out by name, each name asserted to leave something out so a stale or
over-broad one fails: the S.23's wave, which reads the simulation clock, and
the components that read her engines (F-22A thrust and g load, Mosquito
mixture and charge, S.23 boost loops, fuel sums and electrics, and, standing
on the water, her engine-driven pumps, generators, boost errors and feed
line). Every start but a trimmed one has its 2 s on printed, not held. With the fix reverted it failed on 19 of
the first 32 air starts (learjet35a untrimmed: fcs/flaps 39.9 apart; f22 trimmed: 100
components apart). The S.23 flaps test from #447, the selftest and the targeted start, trim,
lever and put-back tests pass locally. The full suite was not run here; CI's
full run is its check.
`glideslope_cli selftest` prints `27e94c795b47141c` before and after: the hash
did not move.

**Still open (new plan item).** A start leaves her engines' state from her
last flight: their spin, heat and fuel flow. An untrimmed start after the
flight is 0.0004 to 0.19 ft from a fresh one two seconds on, and the
components above that read the engines differ, the Mosquito's impeller heating
by 162.

**From train #454 (run 46356873878).** Two failures came from this change.

- *Windows: the S.23 started again had a sideslip of -7e-9 rad where a fresh
  one had 2.5e-16.* Her hydrodynamics' beta then wrapped by 2π and her Sperry
  heading read 360. This was a real difference, not rounding, so the
  comparison was left as it was. JSBSim's `FGInitialCondition` keeps what the
  last start left in it (velocity, angles, an angle of attack asked before),
  and each setter works from that. Every start now begins it afresh with
  `InitializeIC`, as a fresh aircraft's constructor does. On windows-release,
  with that line left out, the test fails (`hydro/tmp/beta-rad -6.28318531`
  where a fresh one has `2.54596081e-16`); with it, the test passes.
- *`every_checklist_band_is_one_its_aeroplanes_controls_can_reach`: the
  F-22A's "trailing-edge flaps in" (flap-pos-deg ≤ 0.5) was unreachable.*
  Her flaps follow no lever: her flight computer sets them by airspeed, down
  below 180 knots. The probe stands her still, and it had read 0 only because
  her start left the kinematic at nought and it ran out to 30 over 3 s. Now
  that a start puts every kinematic at its command, she stands with them down
  throughout. Flap positions of an aircraft with no flap lever
  (`Aircraft::flap_lever`) now count as states of the flight. The test fails
  on Linux debug before this change and passes after.

The selftest hash is still `27e94c795b47141c`.
