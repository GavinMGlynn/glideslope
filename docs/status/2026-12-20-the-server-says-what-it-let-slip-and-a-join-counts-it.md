# The server says what it let slip, and a join counts it (protocol 41)

Phase 12a, "A join under her law overshoots when her giving slips". **Done.**
"A command-line client that never asks for her levers" (plain `--predict`)
**is not touched and stays open**: it does not join under her law, and the
count changed here is not its count (below).

## What was wrong

Joining an F-35B under her law, both clients count the steps the server has
held her since it heard her initiation by their own clock since they sent it
(frontend::steps_owed_on_law), less the steps the server says it flew her
(`steps_into_input`). A server that lets steps slip - due on its clock, never
flown, behind real time past the 420 it catches up - flies none of them, and
an input sent now is due where its clock is, the wall's less what it let
slip. The clients counted those as owed and flew them: with a giving held
600 steps, 180 let slip, -180 (glideslope_cli) and -179 (the window) as
measured here (the plan's text, from 2026-12-17, had them -179 and -180). The
client cannot tell a slip from a step flown on its own; the round-trip count
tried on 2026-12-17 had the opposite error beside load (docs/status/
2026-12-17-the-windows-join-on-her-levers-counts-her-levers-round-trip.md).

## The change

- **Protocol 41 (`29`)**: every own motion - the state update's, and so
  `LAW_STATE`'s and `GIVEN_STATE`'s - carries a `u16` after the steps into
  her newest input: the steps the server let slip while it flew those
  (net::OwnMotion::slipped_into_input), counted from the same input, or the
  same input let go, saturating at `FFFF`. docs/TRANSPORT.md says it byte
  for byte and what it does not claim (slips after the motion was taken).
  The own motion is 111 bytes after its flag, `LAW_STATE` 407, 463 and 657,
  a full state update 1,191 sealed. The seven files a bump moves, and
  test_state.cpp's sizes.
- **The server** counts each pass's slips (the machine's, `--test-slip`'s,
  and `--test-slip-at-join`'s) onto every connection, beside its steps, and
  resets them where the steps are reset.
- **Both clients** take it off the join count under her law
  (steps_owed_on_law's new `slipped_into`), and say what they were told
  (`joined under her law, the server said N steps let slip while it held
  her`). A count that is not a join's - glideslope_cli's take-back on a law
  told, the window's adopt_to_now - passes 0: it starts from an input the
  client sent on a clock paced by the server's words, which is not this
  count's clock, and nothing has measured it there. Both count from a known
  input, so a slip after it is flown too: a Phase 12a tail item names them
  (review of #574).
- **`--test-hold-giving` also holds a join on a key that already has an
  aircraft** (as #558's dropped attempt had it), so that a join under her
  law, which is on A's key, can be held.

## Tests

- `a_join_under_her_law_flies_none_of_the_steps_the_server_let_slip` (unit):
  kept minimal, the scenes below being the evidence: five cases with their
  figures written out on a stated clock (quiet; the giving held, 180 let
  slip; more let slip than passed unflown; one short of saturated;
  saturated), counted against the five stated; reworked after review of
  #574 (a walk whose count could not fail). **Seen red** with the slip term
  taken out of steps_owed_on_law: `the giving held, 180 let slip: owed 204`.
- `a_client_joining_an_f35b_mid_bank_whose_giving_is_held_five_seconds_flies_none_of_the_steps_the_server_let_slip`
  and `the_client_with_the_window_joining_an_f35b_mid_bank_whose_giving_is_held_five_seconds_flies_none_of_the_steps_the_server_let_slip`
  (server_stovl_join.cmake and client_stovl_join.cmake, the lost scene with
  `GIVING=600`): both givings held counted; B told at least 180 let slip,
  else the scene says it does not test the rule; her clocks' difference,
  first known, within 12 steps of her law's.

## Figures (Linux debug, no display)

Her clocks' difference, first known, against her law's step, with B's giving
held 600 steps:

| Client | Slip not taken off (red) | Taken off (green) |
|---|---|---|
| glideslope_cli | -180 (told 180 let slip) | 0, 1 |
| the window | -179 (told 180) | 1 (told 181), 0 (told 180) |

Red was seen with the slip term taken out of steps_owed_on_law, which also
turned the unit test red (`let slip 1, flown 0, a round trip of 0: owed 1`),
and reverted. Quiet runs only: beside load the server's slips after the word
she began on are not in it (what it does not claim), and no loaded figure is
claimed here.

**Plain `--predict` is not fixed by this**: that join counts her inputs
since her stay, not from her initiation under her law, and its trouble is
slips after the word, which this field, said at the word, does not carry.
Not run beside load for this item.

**Verification** (Linux debug, no display): the two scenes red and green as
above, the unit test red and green, the state, law-state and protocol unit
tests, the document client, the gearstick refusal, the port and
silence-timeout checks, the cost-table and shard checks, the S.23 giving
scenes, and the compiles-clean-under-clang tests; Windows debug built with
tools/windows_build.sh.

The selftest hash does not move: `selftest` does not connect.
