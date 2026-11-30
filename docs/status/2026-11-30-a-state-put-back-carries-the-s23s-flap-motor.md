### A state put back carries the S.23's flap motor, 2026-11-30

**What was wrong.** The Short S.23's flaps are wound by an electric motor, an
`<integrator>` (`fcs/flap/pos-norm`, made by `tools/make_short_s23.py`) whose
output is `fcs/flap-pos-norm`. JSBSim's FGPID keeps the integrator's sum in a
member with no getter, and writes it over its output at every step. A state
put back wrote her flaps' position and left the sum alone:

- `Aircraft::restore` into a fresh copy, never started, had her flaps where
  its own integrator was - up, at 0 - from its first step: captured at 20 s
  with her flaps at 0.355, the copy was 0.319 from her.
- The prediction's replay (`Aircraft::set_replay_state`, from a motion's
  word) put her flaps back and left the sum where the newest step had it, so
  every replay wound them on again: 0.128 of their travel ahead of flown once
  in two seconds of ten corrections a second.
  `an_engine_stopped_on_the_server_winds_down_in_a_prediction_put_right_as_it_does_flown_once_in_every_aircraft`
  left her flaps out of its check by name for it.

**What changed.** Both put the integrator where her flaps are, through the
setter JSBSim does tie, `<name>/initial-integrator-value`
(FGPID::SetInitialOutput) - the property #447's start found and sets
(`Aircraft::wind_flap_integrator_to_flaps`). In `restore` it is set at every
settling step, before each run. No protocol change: the flaps' position
already travels in the snapshot's properties and the replay's controls.

**Not kept**, by JSBSim's design and named in `ReplayState`'s comment: what
the sum holds past a stop (the step or two it winds on after the flaps' clip,
under 0.0003 of travel), and its last input, which the trapezoid's next half
step reads - no setter reaches either.

**Verification.** New:
`a_copy_of_the_short_s23_put_back_from_her_state_has_her_flaps_where_her_motor_left_them`
captures her twice with the lever out, still winding (20 s) and all the way
out (70 s), restores each into a fresh copy and flies both five seconds;
the copy must stay within 0.001 of her flaps. Red before the fix (0.319
apart), green after (linux-debug: 0.00034 apart winding, the trapezoid's
half step from a fresh copy's last input of 0; 0.000000 all the way out).
The every-aircraft replay test now checks the S.23's flaps with every other
aeroplane's surfaces, within 0.01: red before the fix (0.1285), green after
(0.0001). The 29 tests matching `short_s23`, `started_again` and those two
pass on linux-debug; the whole matrix is CI's.

**Not done, so the plan item stays open**: a late joiner's prediction is
begun from her flap *lever*, not where her flaps are. The window client
starts her at the lever the server says (`Joined::levers`), right once her
motor has stopped, but joining while it still winds she starts at the lever
and nothing puts her flaps right after (a motion's word carries none);
`glideslope_cli` begins every prediction with flaps up. Closing it needs her
flaps' position told at joining, a protocol change, and a networked check of
a client joining an S.23 with her flaps out.
