# Joining, her levers said late, the client sends them or nothing (2026-12-06)

**The item** (Phase 12c, found closing the take-over's): a first join by the
window client (`client::Online::join`) asked for her levers by `WATCH` and
gave up after a minute, flying this client's own stick, as a take-over did
until #516. A Learjet 35A given on final, gear down, would have had her gear
raised by the first input (her own stick starts in the air, gear up).

**What changed.** `Online::join` asks once a second for as long as the server
is heard, and nothing is sent until it returns. A server gone quiet
(`give_up_after_s`) before saying them is a join that did not happen: it
says "the server went quiet before it said aircraft N's levers; not joined",
not one flown on this client's levers. `--test-levers-unsaid-asks N` now
drops her levers' words at joining too, and the client says "aircraft N's
levers said by a WATCH, asked K times".

**Verification.**

- `the_client_with_the_window_joining_a_learjet_on_final_whose_levers_are_said_late_sends_them_and_nothing_before`
  (client_join_levers_late.cmake, linux-debug): her levers' words dropped
  until asked 3 times; said once asked 3 times and kept; on the server, her
  gear command 1.0000 until her first input and 1.0000 in it.
- **Seen red**: with the give-up put back at 1.5 s (shorter than the three
  askings), the server held her gear down and was sent 0.0000 in her first
  input - this client's own stick; restored.
- With it, the four take-over and two joining-again stick tests: 7 of 7.

**Found on the way, its own item**: a server with no AI aircraft (`--ai 0`)
took no step and sent no state update to a player it had admitted (10 s, 0
steps; glideslope_cli "heard 0 state updates"), with players on final or
not. The test runs one AI aircraft beside her, and says why.

glideslope_cli, which takes no `GIVEN_STATE`, keeps its own minute.

**From the review.** Not tested, and named: the server going quiet before
it says her levers ("not joined"). Building it needs a server that stops
answering between giving her and saying them; no test switch does that
yet, and its outcome - no join - sends nothing either way.
