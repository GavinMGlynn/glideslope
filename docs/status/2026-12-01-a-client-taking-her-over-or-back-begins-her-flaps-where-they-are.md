### A client taking her over or back begins her flaps where they are, 2026-12-01

**What was wrong.** No motion carries an aircraft's flaps; since protocol 25
(19) her levers (`WATCH` of a client's own aircraft) end with where they
are, and a client joining her begins them there. At a swap the window
client asked nothing:

- **Taken back from the AI**, its flight - not flown while the AI had her -
  kept the flaps she was handed over with, and her prediction was begun from
  the server's motion with them. An S.23's motor winds her flaps a minute
  end to end, so while the AI flew her the server's ran on and this client's
  stood still; no word put them right after.
- **Taking an AI's aircraft over**, it kept the flaps of the aircraft left
  behind, the same aeroplane, or began a new one's at the flaps told when it
  first joined; and the prediction's flown-on-to-now (`Prediction::adopt`)
  put back the aircraft left behind's state, flaps and all, before flying the
  steps since.

`glideslope_cli` has asked its levers again after a take-over, a take-back or
a prediction let go of since #460, but nothing flew it across a swap.

**What changed.** The window client asks her levers at a take-over and a
take-back (`client::Online::ask_levers`), once a second until said and given
up on after a minute, as at joining - existing protocol, nothing on the wire
changes. While they are asked the wire rides along in her, and in whatever
the player rides along in once they are said. A take-over is not handed to
the frame loop until they are (`Online::taken_over`), and a take-back's
prediction is begun from the first update that says them; an update without
them does not replace one with them, so her flaps are begun where they were
at the word she is begun from. Her flaps are then put where the server says
(`sim::Aircraft::put_flaps_at`, the motor's integrator wound with them):
before a take-back's prediction begins (`Flight::begin_flaps_at`), into a new
aeroplane's start, and in a flown-on take-over after the old aircraft's
state is put back and before the steps since are flown
(`Prediction::adopt`'s `flaps_at`). Where the server never says them, she
keeps this client's flaps, said so.

`glideslope_cli` gains `--flap-lever-at S LEVER` (its flap lever from S
seconds in, a player's own hand), and `--heard` says which update its newest
prediction was begun from and which told her levers.

**Verification, networked: four tests, each client taking an S.23 back and
over** (`tests/cmake/cli_swaps_s23_flaps_moving.cmake` and
`client_swaps_s23_flaps_moving.cmake`, `SWAP=back|over`), each through a
relay holding every datagram 100 ms. Each must be told her flaps moving - out
of the up stop by more than 0.005 and more than 0.01 from her lever - and
begin its prediction's where told: within 0.001, but for the window client's
take-over, flown on to now from the word that gave her (`Prediction::adopt`),
within 0.01.

- **Back**: the client joins her flaps up, lowers her lever with its own
  hand a second in (window `--press-after 1 F`, a notch; cli
  `--flap-lever-at 1 1`), hands her to the AI at three seconds - the AI holds
  the lever, her motor winding on - and takes her back at eight.
- **Over**: the server's own AI flies an S.23 (a plan the test writes) with
  her lever full down from the start (`--test-ai-flap-lever 0 1`, a new
  server test hook on the server's own AI aircraft only, never a player's);
  the client, its own an S.23 too, takes her over eight seconds in (window
  `--ride-along --take-over-after 8`; cli `--take-over-at 8`). Taken over,
  she is flown on the client's lever, up, so her flaps are winding in.

linux-debug, told / begun: window back 0.1413 / 0.1414 (lever 0.3333),
window over 0.2666 / 0.2643 (lever 0); cli back 0.1267 / 0.1268 (lever 1.0),
cli over 0.2067 / 0.2068 (lever 0), each cli one begun from the update that
told her levers. **Each seen red**, the fix taken out: window back, flaps not
put where told - begun 0.0545, where she was handed over, told 0.1411;
window over, flaps not passed to the flown-on adopt - begun 0.0000, her own
S.23's, told 0.2691; cli back, `ask_levers_again` out of the take-back -
levers as told at joining (update at 4.600 s), begun from the update at
12.367 s, flaps 0.0000; cli over, out of the take-over - levers told at
3.967 s, begun from 11.725 s. The window client's shot now also waits for a
take-over to be answered and her levers said. The window client's take-over
was ridden along in, so its levers came in the update that gave her, not by
asking; the asking itself is flown by its take-back.

The test-port block is widened to 25099 (the four tests at 25011 to 25018;
the old block had no pair left clear of every test's relay offsets), and the
timeouts census counts the two scripts' servers (83 and 71).

**Kinematic flaps, checked and not kept**: new unit test
`her_flaps_put_where_a_client_is_told_they_are_stay_there_in_every_aircraft_with_a_flap_lever`
flies every aircraft with a flap lever (11), puts her flaps half out with
her lever there and flies a second. The S.23, Learjet and Mosquito keep them
(0.0000 off). **Eight do not**: the 737-300, 747-400, 787-8, A320, A380,
C172P, C182 and PA-28 - their flaps are a `<kinematic>` in degrees
(`fcs/flap-pos-deg`), `fcs/flap-pos-norm` a scale or table of it after, and
the kinematic reads back its own output in degrees, so a normalised figure
put on her is overwritten at the next step and her flaps run on from where
they were (0.4986 to 0.4999 off). The test names the eight and fails if one
starts keeping them, so a fix is seen. Putting their flaps needs the
degrees the server's are at, which the levers do not carry, or the
normaliser inverted (its component is private to JSBSim's FCS) - so the
plan item stays open for them.

CI's first draft run of the round (46508931933) found the server's usage test
not told of `--test-ai-flap-lever`, now listed, and the window client's
take-back giving up its handshake after five seconds while the server built
her S.23 on Ubuntu debug, now `--connect-wait 120`.

Windows: `tools/windows_build.sh windows-debug glideslope glideslope_cli
glideslope_server` built this branch with MSVC (under the Windows lock).

**Left**: a prediction let go of (not finite) in the window client is begun
again from the server's motion with the flaps it had; joining again after
being let go asks nothing either: a plan item of their own. And the eight
aeroplanes whose flaps are a kinematic in degrees, above: this item's
missing part.
