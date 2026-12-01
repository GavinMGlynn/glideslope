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
- **Networked**, the take-over tests of #464 (`--test-ai-flap-lever`) take
  an `AIRCRAFT` and run with a kinematic aeroplane on each client, through
  the same relay holding every datagram 100 ms:
  - **glideslope_cli, a 737-300**: her AI takes her lever to 10 of her 40
    degrees from the start, 14 s on her kinematic, and the client takes her
    over at eight seconds, her flaps between 1 and 2 degrees - where her
    normaliser's table says an eighth and more. Told 0.0441, begun 0.0441,
    from the update that told them. **Seen red** with her flaps said and put
    as before (`flaps_at` as `fcs/flap-pos-norm`): told 0.2237, begun
    0.4737 - the client's start runs her lever's 0.2237 of her 40 degrees,
    which her table reads as more.
  - **The window client, a C172P**: her AI takes her lever a notch down four
    seconds in, the client takes her over at eight and flies her on its own
    lever, up, so her flaps run in from 10 degrees at a sixth of their
    travel a second. Flown on to now from the word that gave her
    (`Prediction::adopt`), they are begun within 0.1 (0.0333 on
    linux-debug: told 0.3291, begun 0.2958) and must be told out by more
    than 0.2. **Seen red** with `put_flaps_at` putting `fcs/flap-pos-norm`:
    begun 0.0000, her own C172P's, told 0.3305.
  - The cli's C172P was tried first and passed with the fix taken out: it
    begins a taken-over aeroplane afresh (`InitialConditions::flaps`, run
    to in trim), which a C172P's linear normaliser already agreed with. So
    the cli flies the 737, whose table it did not.

The S.23's four swap tests, the late joiner's and the unit test pass
unchanged on linux-debug; `ctest` 8 of 8 for the flaps.

Windows: `tools/windows_build.sh windows-debug glideslope glideslope_cli glideslope_server glideslope_tests` built this branch with MSVC (under the Windows lock).
