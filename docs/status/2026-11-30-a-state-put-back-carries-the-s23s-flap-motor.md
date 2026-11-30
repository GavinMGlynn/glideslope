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
settling step, before each run. This part, restore and replay, needs nothing
on the wire: the flaps' position already travels in the snapshot's
properties and is kept in the replay's controls. (The join, below, is a
protocol change.)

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

**And a late joiner begins her flaps where they are (protocol 25, `19`).**
A joining client's prediction was begun from her flap *lever*: the window
client at the lever the server says (`Joined::levers`), right only once her
motor had stopped - joining while it wound, nothing put her flaps right
after, a motion's word carrying none - and `glideslope_cli` at flaps up,
always. The watched controls (`WATCH`, the join-time levers) now end with
where her flaps are, an `i16` fraction after the propeller lever
(`net::Watched::flaps_at`, `frontend::levers_of` from `fcs/flap-pos-norm`),
and both clients begin her there and run her to the lever from there, as
the server does. TRANSPORT.md has the field, the version, and the full
packet at 1,121 bytes (1,151 sealed); the version's tests
(`test_protocol.cpp`, `test_runway_ground.cpp`, `server_gearstick.cmake`,
the document's client) hold `19`, and `test_state.cpp` walks the new field
with every other, "fixed" refused in it.

**Verification, networked.**
`a_client_joining_a_short_s23_with_her_flaps_out_begins_her_prediction_with_them_out_and_keeps_them_out`
(`tests/cmake/client_joins_s23_flaps_out.cmake`): the server starts an S.23
on final to Sydney's 16R, her landing flap out; `glideslope_cli` joins as
the window client does (`--predict --from-held`) through a relay holding
every datagram 100 ms, and stays twenty seconds of the session's clock
(`--until-held 20`, the server `--until-empty`). It must be told her flaps
out, begin its prediction within 0.001 of them, and never have them more
than 0.001 lower after, over at least 100 updates compared. Red with the
client beginning her flaps at 0, as before: begun at 0, told 1.0000, the
least 0 over 440 updates. Green (linux-debug): told 1.0000, begun at
1.0000, 1.0000 to 1.0000 over 451 updates. **It does not show a replay gone
wrong**: her lever and her flaps are both out, so a replay that wound her
motor on again would leave them there - replay is the two unit tests' above,
and the test is named for what it pins, not for replay.

**A prediction begun again asks again** (`glideslope_cli`): after a
take-over, a take-back or a prediction let go of, a client that asks her
levers (`--from-held`, `--stovl-at-once`) asks them again (`WATCH` of its
own) and begins her from what the server says then - her flaps where they
are then - not from what it was told at joining. No networked test flies
it: no test combines asking her levers with a swap.

**Left, as a plan item**: the window client, taking her back or taking an
AI's aircraft over, keeps the flaps its own aircraft had, and asks no
levers then; an AI's S.23 taken over, or her own taken back, may have her
motor winding. It needs that client to ask her levers again at a swap, as
`glideslope_cli` now does - existing protocol - and a networked test of a
swap with her flaps moving, for both clients.
