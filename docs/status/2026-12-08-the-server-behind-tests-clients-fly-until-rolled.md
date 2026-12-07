# The server-behind test's clients fly until rolled, not for a time (2026-12-08)

**The item** (Phase 12c, from #516's full run 47587208167): in
`a_server_behind_real_time_hears_every_client_and_lets_none_go_that_is_joining`
four glideslope_cli clients flew full aileron for twenty seconds of wall
time against a server made to run at about a quarter of real time. A slow
linux-debug runner left the server 3,016 steps behind, and the four
aircraft banked only 2 to 58 degrees in those twenty seconds, not past the
90 the test asks.

**What changed.** `glideslope_cli connect ... --fly --until-rolled N S`
leaves once the server's word has had N players' aircraft, its own among
them, each rolled past 90 degrees, and S more seconds have passed on the
session's clock, SECONDS only the most. server_behind.cmake's four clients
fly with `--until-rolled 4 4`, five minutes the most, and the server's
`--seconds` ceiling is 1,200; the server still runs `--until-empty`.

**Verification.**

- `a_server_behind_real_time_hears_every_client_and_lets_none_go_that_is_joining`,
  linux-debug: 2,092 steps behind, all four past 90 degrees, 27.7 s; on two
  cores loaded with two busy loops (`taskset -c 0,1`), 3 of 3: 2,220, 2,212
  and 2,202 steps behind, each past 90 degrees.
- **Seen red, the bug the test is for**: the server reading one datagram a
  pass (`most_datagrams_a_pass` 1), 2 runs of 2: clients let go after 3.1 s
  of silence and joining again, "the server flew 34 players' aircraft, not
  four". Reverted.
- **Seen red, the bank**: the first version's clients made to leave at 45
  degrees; "the player's aircraft number 0 banked only 46 degrees".
  Reverted.

**From the review of #520.** The first version had each client leave once
its own aircraft had rolled, some five seconds after joining: a client
delayed past that would have joined after another had gone and been given
its number again, and the four sent together for only some two seconds,
less than the three-second timeout. Hence every player's aircraft, and four
simulated seconds more: some sixteen of wall time at a quarter of real time.
