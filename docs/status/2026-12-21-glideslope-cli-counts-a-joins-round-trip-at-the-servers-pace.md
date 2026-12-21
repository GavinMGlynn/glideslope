### glideslope_cli counts a join's round trip at the server's pace, 2026-12-21

Phase 12a, "glideslope_cli counts a join's round trip on its own wall's
steps, not the server's". **Closed.**

**The change.** `JoinLeversCount::word` takes the server's pace, and the
round trip (from the asking answered to the word read) is counted in the
server's steps at that pace before `steps_owed_on_levers`, as the window's
`steps_owed_from_word` does. The pace is `frontend::join_pace`, the helper
the window uses, measured in glideslope_cli from the server's step and this
machine's clock as her levers were first read to the word being counted. It
is never above 1, and 1 where the two are under a second apart. So the
count is unchanged for a join that begins on the first word with levers (a
quarter-second of words, under join_pace's one-second minimum); it differs
only where her flight is slow to build and words go on arriving, as the
window's does.

**A test flag**, `--test-begin-held S` (glideslope_cli): her prediction is
begun S seconds after her levers were first read, the words read and counted
meanwhile; the cli's analogue of the window's `--slow-start`.

**The test.**
`a_client_joining_a_short_s23_on_a_server_at_0_6_of_real_time_with_her_flight_held_eight_seconds_counts_her_round_trip_at_the_servers_pace`
(client_joins_s23_flaps_out.cmake, `-DSERVER_PACE=0.6 -DBEGIN_HELD=8`, port
25100) asserts her first words are placed within -12 to +7 steps. Seen red
with the count left at pace 1 (a deliberate bug, since reverted): placed -394
steps, 409 caught up. With the fix: placed 0, 14 caught up. Linux debug,
under the heavy lock, no display. Its cost in tests/ci_costs is estimated
(40 s), not measured.

**Not covered.** A join on a `--test-pace` server with the giving held
(`--test-hold-giving`) is a different scene: the server catches up after the
hold, so its pace at joining is above 1 and capped at 1.

**The first push measured the pace over the wrong span.** It took the
server's steps between the word her levers were first read on and the word
counted, over the wall time between them. The count is the round trip in the
server's steps (pace times about 1,000 wall steps) less the 579 the word says
the server flew after reading her asking: two large numbers that nearly
cancel, so 1% of pace error was ten steps. Placed -168 on CI's Ubuntu debug
and -18 to -39 here beside 8 busy loops.

**The change.** The pace is now `frontend::join_pace_over_asking`: the
server's steps the word says were flown (`-asked_due_on`) over the wall steps
from her asking to the word, less the first answer's round trip, which the
server did not fly between. Then the count is the round trip's own steps
(about the pace times the first answer's round trip), not an error in some
other span. At most 1; 1 where the span is under a second (a join begun on
the first word, as before) or the word says none flown.

**Figures** (Linux debug, under the heavy lock, no display): quiet, -2
(16 caught up); six runs beside 8 busy loops, -1, 0, -1, -3, -5, 0, all
within -12 to +7. Red, with the pace left at 1 again: -395 (409 caught up).
CI's Ubuntu debug is slower than this machine; its figure is in the PR.

**Tail, not fixed here.** The window (Online::hear, #576) measures its pace
over the words read, from the newest word read at joining to the word begun
on (`frontend::join_pace`), not over the asking's span, so it has the same
weakness: a pace error of 1% is ten steps of placing at an 8 s hold. It
passes its 6 s scene because that bounds only 20 m.
