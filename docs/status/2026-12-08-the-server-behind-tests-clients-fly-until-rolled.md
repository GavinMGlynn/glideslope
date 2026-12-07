# The server-behind test's clients fly until rolled, not for a time (2026-12-08)

**The item** (Phase 12c, from #516's full run 47587208167): in
`a_server_behind_real_time_hears_every_client_and_lets_none_go_that_is_joining`
four glideslope_cli clients flew full aileron for twenty seconds of wall
time against a server made to run at about a quarter of real time. A slow
linux-debug runner left the server 3,016 steps behind, and the four
aircraft banked only 2 to 58 degrees in those twenty seconds, not past the
90 the test asks.

**What changed.** `glideslope_cli connect ... --fly --until-rolled` leaves
once the server's word on its own aircraft has her rolled past 90 degrees,
SECONDS only the most (the stop `--stall-once-rolled` already used when
joining again, now for any stay). server_behind.cmake's clients fly with it,
five minutes the most, and the server's `--seconds` ceiling is 1,200; the
server still runs `--until-empty`.

**Verification.**

- `a_server_behind_real_time_hears_every_client_and_lets_none_go_that_is_joining`,
  linux-debug: 743 steps behind, all four past 90 degrees, 12.2 s; on two
  cores loaded with two busy loops (`taskset -c 0,1`), 3 of 3: 755, 752 and
  766 steps behind, each past 90 degrees.
- **Seen red**: the clients made to leave at 45 degrees; the test failed,
  "the player's aircraft number 0 banked only 46 degrees". Reverted.
