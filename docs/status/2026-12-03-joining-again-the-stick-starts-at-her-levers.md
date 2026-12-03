### Joining again, the window client's stick starts at her levers, 2026-12-03

The Phase 12c item "Joining again, the window client's stick is not set
from the new aircraft's levers", named by
`2026-12-02-after-a-take-over-the-stick-starts-at-her-levers.md`.

**What was wrong.** Three things, all in the window client.

- **The stick was not put at her levers.** Joined again, the frame loop
  took the new aircraft up (`Online::taken_over`, her levers asked and
  said) but put the stick at them (frontend::keep_held) only for a
  take-over. So the first input sent was the old aircraft's stick: given a
  Learjet on final with her gear down, where it had flown one in the air,
  it raised her gear, ran her landing flap in and set her throttle where
  the old one had it.
- **Inputs went on being sent while joining again**, from the let-go until
  the frame loop took her up: the old stick, into the new session.
- **And the old session's inputs were sent into the new one.** Each input
  packet carries the last few frames, oldest first (net::InputSender);
  the first packet after joining again carried the old session's, and the
  new server flew the oldest of them first.

**What changed.**

- `glideslope` (`main.cpp`): taken over or joined again, the stick is put
  at her levers, and it says the stick as it was and her levers told
  ("joined again, the stick was: ...", "joined again, her levers told: ...").
- `Online::fly` sends nothing from the let-go (`rejoining_`) until the
  frame loop has taken the new aircraft up, as across a take-over; and
  says the first input sent after joining again ("the first input after
  joining again: ...").
- `Online::noticed`, joining again, starts a fresh `net::InputSender`.
- `glideslope_server` says a player's aircraft's first input since she was
  given, for a retracting gear: her gear command until it and in it.
- `server_started_again.cmake` takes `ON_FINAL`: the server started again
  starts its players on final there.

Nothing on the wire changes; the protocol number does not move.

**Verification, networked: two tests**, `client_rejoin_stick.cmake`. The
window client joins in a Learjet 35A started in the air (gear up, flaps
up); its server stops under it, telling nobody, once it has flown her and
20 s of its clock have gone, and is started again with its key, starting
players on final at YSSY 16R. The client notices the let-go, joins again
and is given a Learjet on final, gear down. Events, not times
(`--stop-once-flown`, `--shot-once-joined-again`).

- `the_client_with_the_window_joining_again_in_a_learjet_on_final_gear_down_sends_her_every_lever_first_not_its_own_sticks`:
  the space is the twelve levers keep_held puts, all twelve compared and
  counted, each sent as told to a ten-thousandth. Left out, named: the
  controls levers do not say.
- `the_client_with_the_window_joining_again_in_a_learjet_on_final_gear_down_flies_its_test_pilot_on_her_gear_lever_not_its_own`:
  `--test-pilot`, her gear compared; the other eleven its own sine waves,
  named left out.

Both assert the situation built (the stick's own gear up, hers told down)
and the server's side: her gear command until her first input and in it,
both down.

**Figures, linux-debug.** The stick, from the Learjet in the air: gear 0,
flaps 0, throttle 0.4803, pitch trim -0.6181. Her levers told on final:
gear 1, flaps 1, throttle 0.4991, pitch trim 0.2103, mixture and
propeller 1, the rest 0. Stick: 12 of 12 levers sent as told, 4 of them
differing from the stick's own. Test pilot: its gear sent 1, as told. On
the server started again, her gear command 1 until her first input and 1
in it, both tests.

**Seen red**, linux-debug, each part taken out with the other two left in,
both tests each time:

- The fresh InputSender out (the first fix written lacked it): "the server
  held her gear command at 10000/10000 until her first input and was sent
  0/10000 in it, not her lever, down".
- The stick not put at her levers joining again (`!taken->again` back):
  the same.
- Inputs sent while joining again (`across_take_over` as before): the
  same.

Green again with all three restored.

**Limits, named.** Where her levers are never said joining again, given
up after a minute (`swap_levers_given_up_after_s`), the stick keeps its
own, as at a take-over. The neighbouring tests of joining again and taking
over were run green with it: 24 of the window client's and the command-line
client's tests of joining again, taking over, stalling, being dropped and
swapping, linux-debug.

**Costed for CI's shards, estimated, and not run alone**: each test at
the figure of
`the_client_with_the_window_joins_its_server_started_again_and_flies_the_aircraft_it_gives`,
the same two servers and client, in every `tests/ci_costs` table; and,
like that test, not RUN_SERIAL (first written so, from the take-over test,
whose relay times its datagrams; here there is none, and both passed run
four at a time beside it). The draft runs' windows-clang dealing for a
night (`every_windows_clang_ci_test_shard_is_dealt_...`) put 34.0 min in
each shard with them unmeasured and run alone (run 47022211429), 33.9
costed (47033811379) and 33.7 not run alone (47055240380), each over 75% of
45: main
itself was within seconds of the limit, and has since dealt windows-clang
in seven shards (70e1f8f7), which this branch is rebased onto.

**The selftest hash**: nothing in `src/sim/` changes: `5b8493497b1073e2`,
linux-debug, as on main.

**On its train**: the test read the last "first input since she was given"
of this aircraft's number, and would have read the first server's had the
second said none, blaming the wrong one. It now asks for one said by each
server, two, and the second's of this aircraft. Seen red: with the server's
line taken out, "the two servers said 0 first inputs since an aircraft was
given, not one each".
