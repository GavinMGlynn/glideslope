### glideslope_cli counts a join's round trip at the server's pace, 2026-12-21

Phase 12a, "glideslope_cli counts a join's round trip on its own wall's
steps, not the server's". **Not closed**: the count is right on a quiet machine and not yet robust loaded.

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
24717) asserts her first words are placed within -12 to +7 steps. Seen red
with the count left at pace 1 (a deliberate bug, since reverted): placed -394
steps, 409 caught up. With the fix: placed 0, 14 caught up. Linux debug,
under the heavy lock, no display. Its cost in tests/ci_costs is estimated
(40 s), not measured.

**Not covered.** A join on a `--test-pace` server with the giving held
(`--test-hold-giving`) is a different scene: the server catches up after the
hold, so its pace at joining is above 1 and capped at 1.

**Why it is not closed.** On a quiet machine: red -394 (409 caught up), green
0 (14). On CI's Ubuntu debug shard 13/15: -168 (183 caught up). Beside 8
busy loops here: -39, -21, -18. The count is the round trip in the server's
steps (pace times about 1,000 wall steps) less the 579 the word says the
server flew since reading her asking, two large numbers that nearly cancel,
so an error of 1% in the pace is 10 steps. The pace is measured from the word
her levers were first read on to the word counted, a span that is not the
asking's own. A pace measured over the span of the asking to the word, or
the server saying its own steps for the round trip, is the next step.
