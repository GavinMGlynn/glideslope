# The window client kept while away: its server waits to hear the goodbye

**What failed.** Nightly 46900189473, linux-debug under ASan with Xvfb, shard
1 of 10, run 1 of 5:
`the_client_with_the_window_away_past_the_servers_timeout_building_its_flight_or_in_a_frame_is_not_let_go`
stopped at `client_kept_while_away.cmake` with "the server let 0 sessions go
for a goodbye, not one (build)".

**Why.** Not this test's rule. The client was admitted once, never let go, flew
its aircraft, took its shot and said goodbye - its own output says so. But
its last line before the goodbye read "the session was kept for the frame
loop 15074 times; away 285.1 s at the longest": the frame loop was inside
one call for 285 s after the tick of the shot, the shot's wait for every
terrain tile its view needs (`TerrainTiles::update`, complete), with the
session kept from `client::Online`'s own thread throughout (no let-go for
silence). The test gave its server `--seconds 300` and its relay
`--seconds 290`: a bound shorter than this machine needed. The server
stopped with the client still in it - its output ends at "admitted ... to
slot 0", with no "everybody who joined has gone" - and the goodbye, said
after, was heard by nobody. The nightly's log alone cannot tell the server
stopping at its 300 s from the relay stopping at its 290 s: either way the
server's later output is not in it. Both were short of what the machine
needed. The test took 330.6 s. On the two
nights before, the same shard ran it ten times in 280 to 441 s for both cases
together; this run's build case alone passed 300 s on a runner running four
window clients at once.

**What changed** (the test only).

- Each case's server is bounded at 600 s (`--seconds 600`), a bound on a
  hang, not on a slow machine: the server still stops on the event, its
  client gone (`--until-empty`). 600 s is twice the case that failed.
- The relay outlasts the server (610 s), so the server's bound is the one
  hit and its last words reach the test. With the relay the shorter, a relay
  stopped first would lose "everybody who joined has gone", and the new
  check would blame the server.
- The test's ctest timeout is 1500 s - two cases at their bound and the
  warm-up's 300 s - where it took the preset's 900 s before.
- The test now asks the server why it stopped. Without "everybody who joined
  has gone" in its output it fails with "the server stopped at its bound with
  its client still in it (CASE), the client away N s at the longest by its
  end", before counting goodbyes: a stop at the bound is named as that, not
  as a missing goodbye.

**Verification.**

- Reproduced locally (linux-debug, ASan, no display): with the server's
  bound at 20 s (the deliberate bug) and the new check taken out, the test
  failed as the nightly did - "the server let 0 sessions go for a goodbye,
  not one (build)", in 47 s. With the check in, the same bug fails with "the
  server stopped at its bound with its client still in it (build), the
  client away 133.4 s at the longest by its end" (a cold terrain cache: the
  shot's wait is long here too). The script was then put back, byte for
  byte.
- With the change, the test passes locally: both cases, 88 s at the 900 s
  bound first tried, and 88.6 s at 600 s with the relay at 610 s. At 600 s
  the 20 s bug was put in again and failed with the new message (the client
  away 27.2 s by its end, its cache warm now), then taken out, byte for
  byte.
- **The nightly's shard holds a hang.** On main's 12-shard repeat
  (`tools/ci_shard.cmake`, `tests/ci_costs/linux-debug.txt`, as nightly.yml
  runs it), the test is dealt to shard 3, which ci_shard sizes at about
  80.0 min of work at 4 at a time (its 29 tests' table figures sum to
  2364 s, 49 min at 4 lanes, five runs each). The job's bound is 120 min;
  nightly 46900189473's set-up and build took 3.3 min. A hang to the 900 s
  bound first tried (ctest timeout 2400 s) would add about 40 - 6.6 = 33 min
  to one lane: 80 + 33 + 3.3 = 116 min, too near 120 - and that night's
  10-shard run already took 111.5 min over its tests. At 600 s (timeout
  1500 s) it adds about 25 - 6.6 = 18 min: 80 + 18 + 3.3 = 101 min, inside
  it.
- Still to see: every run of a dispatched nightly passes it; the item is
  ticked on that.

**Seen on the nightly (2026-12-04).** Nightly 47175116817, the first with
this fix on main (d403ff5e), ran the test five times in Linux debug and
passed all five; the item is ticked on it.
