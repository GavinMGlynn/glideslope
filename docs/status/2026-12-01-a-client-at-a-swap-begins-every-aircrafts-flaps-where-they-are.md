### A client at a swap begins every aircraft's flaps where they are, 2026-12-01

**What was wrong.** Since #464 both clients ask her levers at a take-over and
a take-back and put her flaps where the server says
(`sim::Aircraft::put_flaps_at`) - but what the server said, and what was
put, was `fcs/flap-pos-norm`. In every aeroplane with a flap lever but the
S.23 her lever drives a `<kinematic>` whose output is in degrees
(`fcs/flap-pos-deg`), and JSBSim's kinematic reads its own output back at
every step (`FGKinemat::Run`); `fcs/flap-pos-norm` is a normaliser after
it, or nothing at all. So a figure put there was written over at the next
step and her flaps ran on from the client's own:

- **eight** - the 737-300, 747-400, 787-8, A320, A380, C172P, C182 and PA-28 -
  normalise their degrees after the kinematic (`aerosurface_scale`, and the
  737's a table that bends them: 20 of her 40 degrees are 0.6875);
- **and two more, not seen before**: the Learjet 35A and the Mosquito FB.VI
  have nothing that writes `fcs/flap-pos-norm` at all. The server told them
  0 whatever their flaps were, and #464's unit test counted them as keeping
  their flaps because the dead property it put them at stayed where it was
  put while their degrees - what their aerodynamics read - ran on.

**What changed.** Where her flaps are is now said over their travel
(`sim::Aircraft::flaps_at`): where her flap lever drives a kinematic, its
output from its first setting to its last; otherwise `fcs/flap-pos-norm`
(the S.23's motor, the F-22A's own flaps). The kinematic and its output are
read from her model as its notches already were (`flap_kinematic_of`), and a
model whose kinematic moves a property she has not got is refused at load.
`put_flaps_at` puts the kinematic's output there, which it reads back and
runs on from to her lever; the S.23 is as before. The server tells
`flaps_at` (`held_levers.hpp`), and both clients read their own flaps by it.
Over their travel is also what a start's flap lever asks
(`InitialConditions::flaps`, run to in trim), so a new aeroplane begun at
the flaps told begins where the server's are in the 737 too.

**Protocol 26 (`1A`)**: the same bytes, the last `i16` of `WATCH`'s watched
controls now over their travel - a peer on 25 would put a 737's flaps
elsewhere, so it is refused at the envelope. `docs/TRANSPORT.md` says so
byte for byte; `test_protocol`, `test_runway_ground`, `doc_client` and
`server_gearstick.cmake` move with it.

**Verification.**

- **Unit**, `her_flaps_put_where_a_client_is_told_they_are_stay_there_in_every_aircraft_with_a_flap_lever`
  walks every aircraft with a flap lever (11, asserted) and names none as
  left out: flown a second, her flaps put half over their travel with her
  lever there, flown a second more, they must stay within 0.01 by
  `flaps_at` - and what her aerodynamics read (`fcs/flap-pos-deg` over her
  span, and `fcs/flap-pos-norm`) within 0.01 of the same aeroplane started
  with her lever there. linux-debug: 0.0000 in all eleven, 0.0001 the S.23's
  normalised flaps against a start. **Seen red** with `put_flaps_at` putting
  `fcs/flap-pos-norm` as before: the 737-300's flaps 0.5000 from where put,
  her aerodynamics 0.6873 from a start there.
- **Unit**, `a_starts_flap_lever_puts_her_flaps_there_over_their_travel_in_every_aircraft_with_a_flap_lever`:
  every aircraft with a flap lever (11, asserted, and named - the eleven the
  networked walk flies), started at each of her lever's notches (49
  settings; the S.23's at 0, 0.5 and 1), has her flaps there by `flaps_at`:
  0.000000 off in the ten kinematics, 0.000132 the S.23's. This is what a
  cli begins a swapped aeroplane on (`InitialConditions::flaps`). A start's
  lever asks a kinematic for its last setting times itself, which is her
  travel only from nought - every model's first setting is, and a model
  whose is not is now refused at load. **Seen red** with `flaps_at` as
  `fcs/flap-pos-norm`: the 737-300's 0.25 off (her table).
- **Networked, glideslope_cli in every aircraft with flaps, over and back**
  (`cli_swaps_every_aircrafts_flaps.cmake`): eleven sessions each way, one
  after another, walked and counted (11 of 11, else red). Back: her lever
  full down a second in, handed to the AI at three, taken back at eight.
  Over: the server's AI flies her (a plan at a speed within her
  `<plan_speeds>`) with her lever half down from the start, taken over at
  eight. Each must begin her prediction from the update that told her
  levers, with her flaps out of the up stop - every word before the swap
  said up - and begun within 0.001 of where told. linux-debug, told and
  begun (back / over): 737-300 0.0389 / 0.0475, 747-400 1.0000 / 0.4646,
  787-8 0.2417 / 0.2878, A320 0.0455 / 0.0654, A380 0.2266 / 0.2693, C172P
  1.0000 / 0.4083, C182 1.0000 / 0.4342, Learjet 0.5201 / 0.4806, Mosquito
  0.7208 / 0.4750, PA-28 1.0000 / 0.4000, all begun at the same to 0.0001;
  the S.23 0.1281 begun 0.1283, and 0.1999 begun 0.2000. Not required: that
  they are still moving - stopped at the lever (the light aeroplanes, back),
  a client begun at the lever is right. **Seen red** with her flaps said and
  put as protocol 25 did: the 737-300 back told 0.1953, begun 0.4453; over
  told 0.2378, begun 0.4878 - her start runs the lever told, which her
  normaliser's table reads as more. The S.23's reds of #464 (not asking her
  levers again) stand for the same script.
- **Networked, the window client in an S.23 and a C172P, over and back**
  (`client_swaps_flaps_moving.cmake`), each must say where her flaps had
  been before she was put where told, which must differ from where told by
  more than 0.01 - the aircraft left behind's, or where she was handed over
  - so that a client that kept them is told otherwise. Back: begun from the
  word that told them, within 0.001. Over: flown on from the word that gave
  her (`Prediction::adopt`) on the client's lever, up, so begun where told
  less her rate times the steps flown on, which the client now says - a
  sixth of their travel a second for the C172P's kinematic between 0 and 10
  degrees, at most a sixtieth for the S.23's motor - within 0.01.
  The C172P back has her lever put full down a second in and is handed over
  half a second later, her flaps not a third out: with one notch and the
  hand-over at two seconds they had stopped at it first (had 0.3333, told
  0.3333), and the test said it tested nothing. linux-debug, told / had /
  begun: S.23 back 0.1411 / 0.0544 / 0.1413; S.23 over 0.2665 / 0 / 0.2642,
  24 steps flown on, 0.2632 expected; C172P back 1.0000 / 0.2806 / 1.0000;
  C172P over 0.3277 / 0 / 0.2944, 24 steps flown on, 0.2944 expected.
  **Seen red** with `put_flaps_at` putting `fcs/flap-pos-norm`, as before:
  the C172P over begun 0.0000, her own C172P's, told 0.3305; back begun
  0.2819, where she was handed over, told 1.0000.

**Setting her motion no longer moves her flaps.** Train #472's full run
(46629844061, Ubuntu linux-debug) failed the window client's C172P take-back:
told 1.0000, begun 0.9972, no steps flown on. Her flaps are put where told
and her prediction is then begun from the word's motion
(`sim::Aircraft::set_motion`), which runs her flight-control system once
with her clock suspended - and JSBSim's kinematic moves by its own fixed
step whatever the clock does (`FGKinemat::Run`), so they ran one step toward
the lever this client had on her, up on that run by its HUD (0.0028 is one
step of the C172P's 20 to 30 degrees); locally it passed, begun 1.0000.
`set_motion` now keeps her flaps where they were across that run
(`flaps_at`, put back with `put_flaps_at`; the S.23's motor's integrator
wound on a step too, 0.000047). New unit test
`her_flaps_put_where_told_stay_there_when_her_motion_is_set_in_every_aircraft_with_a_flap_lever`:
11 aircraft, flaps put fully down with the lever up, motion set, exactly
where put. **Seen red** before the fix: the 737-300 0.001042 off (and, with
the kinematics kept, the S.23 0.000047). Every correction sets her motion
too, so a correction with nothing to fly again no longer nudges her flaps.
A kinematic's other outputs - gear, speedbrakes - are nudged the same way
by `set_motion`, not changed here.

**The selftest hash is unmoved**: `5b8493497b1073e2` on linux-debug, with
this branch's simulation and with main's sources for it put back
(`glideslope_cli selftest`). The selftest flies a C172P with nothing that
reads or puts her flaps' travel; what changed at load is only which
kinematic is noted.

Windows: `tools/windows_build.sh windows-debug glideslope glideslope_cli glideslope_server glideslope_tests` built this branch with MSVC (under the Windows lock).
