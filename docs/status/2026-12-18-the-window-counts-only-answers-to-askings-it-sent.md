### The window counts only answers to askings it sent, 2026-12-18

Phase 12a, "The window's join falls back to the newest asking". **Closed.**

**What was wrong.** `Online::join` numbers each asking for her levers
(`WATCH`, net::Watch::asking, protocol 38) and counts her levers' round
trip from the asking their answer carries. An answer whose number it had
not sent - 0, or one of a join before, the server not yet having taken this
join's first asking - was taken all the same, counted from the newest
asking sent: read a step after an asking, a round trip of 1 step instead of
about 24.

**The change.** `frontend::asking_sent_answered` (law_told.hpp) gives when
the asking an answer answers was sent, and nothing for 0 or a number this
join did not send. The window takes a `WATCH`'s levers only when it gives
one; otherwise the word is not her levers, and the window waits for a
numbered answer, asking again each second as it did (never given up on
while the server is heard). glideslope_cli's rule
(`frontend::asked_step_answered`, newest asking for an unnumbered answer)
is its own and unchanged.

**Verification.**
`the_windows_join_counts_her_round_trip_only_from_an_answer_to_an_asking_it_sent`
(tests/unit/test_state.cpp): askings 7 to 9 of this join, a join before's 1
to 6; every number a u16 answer can carry, 65,536, asked and counted - the
three sent each from its own sending, the other 65,533 (0 and the earlier
join's among them) nothing; the item's case, an answer numbered 6 read a
step after asking 9, built by name. **Seen red**: the helper falling back
to the newest asking sent, as the window did, failed it ("no number not
sent taken as a round trip: 0 of 65533"), and was reverted.
