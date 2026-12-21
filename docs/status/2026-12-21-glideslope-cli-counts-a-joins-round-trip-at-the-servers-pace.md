### glideslope_cli counts a join's round trip at the server's pace, 2026-12-21

Phase 12a, "glideslope_cli counts a join's round trip on its own wall's
steps, not the server's". **Closed.**

**The change.** `JoinLeversCount::word` takes the server's pace, and the
round trip (from the asking answered to the word read) is counted in the
server's steps at that pace before `steps_owed_on_levers`, as the window's
`steps_owed_from_word` does.

**The pace** is `frontend::join_pace_over_asking` (by
`join_pace_answered`, which finds the asking a word answers): the server
steps the word says were flown from reading her asking to the word
(`-asked_due_on`), over the wall steps from her asking to the word, less the
first answer's round trip, which the server did not fly between. The count
is the round trip in the server's steps less those steps, so it is the round
trip's own steps (about the pace times the first answer's round trip) whatever
the hold: its two large numbers, about 1,000 and 579 at an 8 s hold, are
over one span and cancel. It is at most 1, and 1 where the span is under a
second (a join begun on the first word, as before), where the word says none
flown, or where nothing was asked.

**A test flag**, `--test-begin-held S` (glideslope_cli, with `--predict
--from-held`; refused otherwise, and refused negative or not a number): her
prediction is begun S seconds after her levers were first read, the words
read and counted meanwhile; the cli's analogue of the window's `--slow-start`.

**The tests.**
- `a_client_joining_a_short_s23_on_a_server_at_0_6_of_real_time_with_her_flight_held_eight_seconds_counts_her_round_trip_at_the_servers_pace`
  (client_joins_s23_flaps_out.cmake, `-DSERVER_PACE=0.6 -DBEGIN_HELD=8`, port
  25100; the block of test ports widened to 25199, it being full) asserts her
  first words are placed within -12 to +7 steps. Quiet: -2 (16 steps caught
  up). Six runs beside 8 busy loops: -1, 0, -1, -3, -5, 0. **Red** with the
  pace left at 1: -395 (409 caught up). On CI it took 42 s on Ubuntu debug
  and 40.5 s on Windows debug (run 50704610716).
- `a_clis_join_pace_is_the_steps_the_word_says_flown_over_her_askings_own_span`
  (unit): the pace and the count it gives (18 steps, where counted at 1 it is
  424), a span under a second, a negative span, `asked_due_on` of 0 or more,
  the clamp at 1 and near 0, and an asking not sent or none asked. Seen red
  with the first answer's round trip left out of the span (a deliberate bug,
  "576 flown over 970 steps: 0.576"), and the bug reverted.

**Not covered.** A join on a `--test-pace` server with the giving held
(`--test-hold-giving`) is a different scene: the server catches up after the
hold, so its pace at joining is above 1 and is counted at 1.

**A tail, now a plan item.** The window (Online::hear, #576) measures its
pace over the words read, from the newest word read at joining to the word
begun on (`frontend::join_pace`), not over the asking's span: the same
weakness, 1% of pace being ten steps of placing at an 8 s hold. It passes its
6 s scene because that bounds only 20 m.
