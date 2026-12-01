### Setting her motion moves no flight-control component, 2026-12-02

**What was wrong.** `sim::Aircraft::set_motion` - every correction, every
take-back's prediction begun from the server's word - recomputes her forces
from the new state with one run of her models, the clock suspended. JSBSim's
flight-control components do not look at that clock: each steps by its
channel's own fixed step (`FGFCS::GetChannelDeltaT`), so the run moved her
one step on. Read from `ext/jsbsim/src/models/flight_control/`, these carry
state that a run advances:

- the kinematic (`FGKinemat`): output toward its input at its transition
  rates - flaps, gear, speedbrakes, doors;
- the actuator (`FGActuator`): rate limit, lag, hysteresis's previous value;
- the filter (`FGFilter`): lag, lead-lag, washout, second order, integrator;
- the PID (`FGPID`): its integral and the derivative's previous input;
- the sensors (`FGSensor`, and `FGGyro`, `FGAccelerometer`,
  `FGMagnetometer`): lag, drift, and noise's random draw;
- the linear actuator (`FGLinearActuator`): lag, spin count, latches;
- every component with a `<delay>` (`FGFCSComponent::Delay`): its delay line;
- a channel with an `execrate`: its frame counter (`FGFCSChannel`).

The gain, summer, switch, dead band, function, distributor, angles and
waypoint components hold nothing but that delay line. 2026-12-01 held her
flaps alone across the run (`put_flaps_at`); her gear, speedbrakes, yaw
dampers and rate loops went on moving.

**Now.** The run leaves her flight-control system out: its model's rate is
set to 0 for the run, which `FGModel::Run` reports as nothing to do and
`FGFCS::Run` takes as its fast exit, and put back to 1 after (every model's
rate is 1; with a rate of 1 `FGModel::Run` never looks at its frame counter,
which the rate of 0 leaves at 1, as it was made). Her surfaces and systems
are where her last step left them, and that is what the forces of this
instant follow from. The 2026-12-01 flaps hold is gone with it: her flaps
are one of those components.

**Verification.** New unit test
`every_flight_control_component_mid_travel_stays_where_it_was_when_her_motion_is_set_in_every_aircraft`
(tests/unit/test_prediction.cpp): all 16 aircraft, flown a second clean
with her gear up, then gear down, flaps and speedbrakes out, full stick and
rudder and a change of power at once, six steps flown; every component's
output (`flight_control_outputs`) is read, her own motion set, and every one
read again: exactly equal. 896 of 896 components in 16 aircraft kept, 292 of
them moving on the step before; every aircraft has some moving (the J-3 Cub
fewest, 1). Her levers' own positions are asserted besides, each moving on
the step before and exactly kept: retracting gear (`gear/gear-pos-norm`) in
11 aircraft, flaps on a lever (`flaps_at`) in 11, speedbrakes
(`fcs/speedbrake-pos-norm`) in 9 - all moving, all kept. Left out of those:
the F-22A's and F-35B's flaps, their flight computers' with no lever to
throw, which are among every component's. Coverage is asserted: 16
aircraft, the catalogue's, every component of each, and 11, 11 and 9 of the
levers. **Seen red** with main's `set_motion` (its flaps hold kept): the
737-300 first, her gear 0.010000 to 0.011667 once her motion was set (and,
before the levers were asserted, 10 of 26 components moved, her yaw damper
-0.028511 to -0.035439 first). The test reads the components' outputs, not their
hidden state (a filter's previous input, a PID's integral); those are
unreached by a run that does not execute the components at all.
`her_flaps_put_where_told_stay_there_when_her_motion_is_set_in_every_aircraft_with_a_flap_lever`
still passes without the flaps hold.

**The selftest hash is unmoved**: `5b8493497b1073e2` on linux-debug
(`glideslope_cli selftest`), as on 2026-12-01; the selftest does not set a
motion.

**Locally**, linux-debug: the 266 tests that predict, correct, swap, take
over or back, replay or move flaps or a lift system (`ctest -R`, live and
gust-sweep labels out) pass, the multi-process F-35B take-overs and
take-backs among them.
