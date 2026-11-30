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

**Verification, networked, a test per client.** Each joins an S.23 with her
flaps up through a relay holding every datagram 100 ms, lowers her flap
lever with its own hand a second in, hands her to the AI at three seconds
(the AI holds the lever, and her motor winds on) and takes her back at
eight; each must be told her flaps moving - out of the up stop by more than
0.005 and short of the lever by more than 0.01 - and begin its prediction's
within 0.001 of them.

- `the_client_with_the_window_taking_back_a_short_s23_whose_flaps_are_moving_begins_her_prediction_with_them_where_the_servers_are`
  (`tests/cmake/client_takes_back_s23_flaps_moving.cmake`, `--press-after 1 F`,
  a notch): linux-debug told 0.1410 with the lever at 0.3333, begun at
  0.1411. Red with her flaps not put where told: begun at 0.0545, where she
  was handed over, told 0.1411.
- `glideslope_cli_taking_back_a_short_s23_whose_flaps_are_moving_begins_her_prediction_with_them_where_the_servers_are`
  (`tests/cmake/cli_takes_back_s23_flaps_moving.cmake`, `--from-held
  --flap-lever-at 1 1`): it must also have begun its newest prediction from
  the update that told her levers. linux-debug told 0.1283 with the lever at
  1.0000 by the update at 12.567 s, begun at 0.1284 from the same update.
  Red with #460's `ask_levers_again` taken out of the take-back: her levers
  as told at joining (the update at 4.600 s, flaps 0.0000), her prediction
  begun from the update at 12.367 s with her flaps up.

Both wait on events: the server `--until-empty`, the window client's shot
until the server has said the pilot has her and flown an input sent since,
`glideslope_cli` until it has heard her twenty simulated seconds. The
take-over path (a new aeroplane's start, and the flown-on adopt) is built
the same way but no networked test takes over a moving S.23: an AI's S.23
with her motor winding at a take-over needs a plan that moves her lever,
which no test has. The timeouts census counts the two servers (83 and 71).


**Left**: a prediction let go of (not finite) in the window client is begun
again from the server's motion with the flaps it had; joining again after
being let go asks nothing either: a plan item of their own. Where a model's
flap component does not output `fcs/flap-pos-norm` (the B-2, F-15C, F-35B,
J-3 Cub, Learjet and Mosquito), putting it there does not move her flaps,
and she keeps this client's.
