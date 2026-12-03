# The window client kept while away: its server waits to hear the goodbye

**What failed.** Nightly 46900189473, linux-debug under ASan with Xvfb, shard
1 of 10, run 1 of 5:
`the_client_with_the_window_away_past_the_servers_timeout_building_its_flight_or_in_a_frame_is_not_let_go`
stopped at `client_kept_while_away.cmake` with "the server let 0 sessions go
for a goodbye, not one (build)".

**Why.** Not the product. The client was admitted once, never let go, flew
its aircraft, took its shot and said goodbye - its own output says so. But
its last line before the goodbye read "the session was kept for the frame
loop 15074 times; away 285.1 s at the longest": the frame loop was inside
one call for 285 s after the tick of the shot, the shot's wait for every
terrain tile its view needs (`TerrainTiles::update`, complete), with the
session kept from `client::Online`'s own thread throughout (no let-go for
silence). The test gave its server `--seconds 300` and its relay
`--seconds 290`: a bound shorter than this machine needed. The server
stopped at 300 s with the client still in it - its output ends at
"admitted ... to slot 0", with no "everybody who joined has gone" - and the
goodbye, said after, was heard by nobody. The test took 330.6 s. On the two
nights before, the same shard ran it ten times in 280 to 441 s for both cases
together; this run's build case alone passed 300 s on a runner running four
window clients at once.

**What changed** (the test only).

- Each case's server is bounded at 900 s (`--seconds 900`, the relay at
  890 s), a bound on a hang, not on a slow machine: the server still stops on
  the event, its client gone (`--until-empty`). The test's ctest timeout is
  2400 s - two cases at their bound and the warm-up - where it took the
  preset's 900 s before.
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
- With the change, the test passes locally: both cases, 88 s.
- Still to see: every run of a dispatched nightly passes it; the item is
  ticked on that.
