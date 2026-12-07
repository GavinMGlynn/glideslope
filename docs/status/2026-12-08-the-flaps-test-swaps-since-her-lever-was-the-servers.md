# The flaps test swaps her since her lever was the server's (2026-12-08)

**The item** (Phase 12c, Windows debug, #519's full run 47619804907):
`glideslope_cli_taking_back_every_aircraft_with_flaps_while_they_are_out_begins_her_prediction_with_them_where_the_servers_are`
found the S.23's flaps told at 39/10000 at the take-back: not out, so it
tested nothing.

**The cause.** The client put her flap lever down at 1 s, handed her over at
3 and took her back at 8, all on its own clock from its joining, and sent
its first input once it had prepared her. Slow to do that, its first input
was past all three times: the lever, the hand-over and the take-back went
together. Built on purpose (the client held 9 s before its first input,
linux-debug, the S.23 alone): 49/10000, and the test's own "so the test
tests nothing".

**What changed.** `glideslope_cli connect --swaps-since-lever`, with
`--flap-lever-at`: `--hand-over-at` and `--take-back-at` count on the
session's clock from the server's first word that it had applied an input
with that lever. The test hands her over at 2 s and takes her back at 7 so
counted, so that her flaps have had seven simulated seconds to move. Its
take-over half (`SWAP=over`) is as it was: there the server's AI has the
lever from the start.

**Verification.**

- Held 9 s before its first input, as above, the S.23's flaps are told at
  1329/10000 with the new options, 49/10000 with the old (seen red).
- The whole test, eleven aircraft, linux-debug, on two cores loaded with
  two busy loops (`taskset -c 0,1`): 3 runs of 3, the
  S.23's flaps told at 1326, 1326 and 1318/10000. The take-over half ran
  beside it, 3 of 3.
