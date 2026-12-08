# Ground arriving in flight comes in over seconds, not in a step (2026-12-08)

**The item** (Phase 12c, from the nightly 47713452929): a client under the
stations' weather felt the wind change by 0.165 m/s in one step, over the 0.05
bound. **Not finished**: the item also asks for a week of nightlies.

**The cause.** The lift the ground makes is made from terrain tiles. One not
on disk is fetched while she flies; until it came the ground lifted nothing,
and when it came it lifted fully, in one step. CI's client fetched two tiles
in that flight; with one of them missing from the cache here the worst step
was 0.171 m/s, and with it cached 0.006.

**What changed.** `world::GroundLift` takes the session's time. Each place of
its lattice remembers when its ground was last found missing, and its share of
the lift grows from nought to all of it over the five seconds after
(`ground_arrives_over_s`). A step flown again from before the tile came meets
what it met. The four places about her are blended by their shares, so one
missing corner no longer takes away all the lift as she crosses into its cell.
The height the thermals stand on comes in the same way from the station's
elevation.

**The air moves a little everywhere**: the ground beneath is now blended from
the lattice's places, as the rest of the lift is, not looked up at the point -
so that it steps nowhere. The lattice is still within its 3% of the exact lift
(0.037 m/s at worst, the strongest 3.065). A client and a server of different
builds meet that difference.

**Verification** (linux-debug).

- `ground_arriving_in_flight_comes_in_over_seconds_and_steps_the_wind_no_more_than_flight_does`:
  six flights of 7,200 steps - a tile within the wind's reach, one she is
  over, one with the wind along its edge, two that never come, and none
  missing. The lift stepped at most 0.0053 m/s, 0.0004 with all the ground had
  from the first. Once in, the same to the last bit; 30 of 30 steps flown
  again met the same. **Seen red** with no fade (1.353 m/s in a step), and
  with one missing corner taking all the lift (0.652 m/s).
- `a_client_joining_over_hills_with_no_tiles_cached_...` (the real client and
  server, 50 kt over the Hawkesbury's hills): its ground is now held until it
  has flown 600 steps (`glideslope_cli connect --test-ground-held-steps`), so
  the tile arrives in flight. The wind changed by at most 0.00139 m/s in one
  step, twice of two; the median error off the path 0.016 m, against 0.105 m
  over no ground. **Seen red** with no fade: 0.485 m/s in one step.
- The stations, hills and weather tests before the hold was added: 23 of 23,
  the stations' worst step 0.0085 m/s.

**What still steps.** The fade is on the session's clock. A client joining
across a 500 ms round trip has its estimate of that clock moved by 0.50 s at
the server's first word on an input of its own; a tile arriving just before
comes in a tenth of the way at once: 0.053 and 0.036 m/s in two runs over
these hills in 50 kt. Once, at the join.

**From the review of #522.** The client test's hold ended on its step count
alone, so a tile landing later than step 600 could be flown on for a step
before it was counted, and the step missed: the hold now ends only once the
steps are flown and the tile is counted as fetched. All four places about her
are looked for where one missing used to end the looking; with every place
missing and thermals that is 72 us a step here (sanitized), and
`world::TilesAhead` no longer looks on the disk for a tile it is fetching, or
that failed within the minute. `--test-ground-held-steps` without `--predict`
is refused.
