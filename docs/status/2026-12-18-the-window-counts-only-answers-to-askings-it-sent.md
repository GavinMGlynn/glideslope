### The window counts only answers to askings it sent, 2026-12-18

Phase 12a, "The window's join falls back to the newest asking". **Closed.**

**What was wrong.** `Online::join` numbers each asking for her levers
(`WATCH`, net::Watch::asking, protocol 38) and counts her levers' round
trip from the asking their answer carries. An answer whose number it had
not sent - 0, or one of a join before, the server not yet having taken this
join's first asking - was taken all the same, counted from the newest
asking sent: read a step after an asking, a round trip of 1 step instead of
about 24.

**The change.** `frontend::join_levers_asked_s` (law_told.hpp) is the
whole of `Online::join`'s take or skip on each word: her levers are taken
only from her own watched controls answering an asking this join sent, and
counted from that asking's sending; a word with an answer numbered 0 or
with a number this join did not send is not her levers, and the window
waits for a numbered answer, asking again each second as it did (never
given up on while the server is heard). glideslope_cli's rule
(`frontend::asked_step_answered`, newest asking for an unnumbered answer)
is its own and unchanged.

**Verification.**
`the_windows_join_takes_her_levers_only_from_an_answer_to_an_asking_it_sent`
(tests/unit/test_state.cpp): askings 7 to 9 of this join, a join before's 1
to 6; every number a u16 answer can carry, 65,536, built as her controls
and as another aircraft's, and a word with none - 131,073 words, counted.
Exactly hers answering 7, 8 and 9 are taken, each from its own sending;
the other 131,070 (0 and the earlier join's among them) are not; and a
join that has sent nothing takes no word. **Seen red**: the function's body
put back as `Online::join` had it - any word of hers taken, an unknown
number counted from the newest asking sent - failed it ("no other word
taken as her levers: 65537 of 131070", her 65,533 words answering no
asking sent all taken), and was reverted.
