### A plain `--predict` join counts what the server owes at her word, 2026-12-21

Phase 12a: "A command-line client that never asks for her levers". **Done,
closed on its figures** by the owner's decision of 2026-12-21 (build the
field, measure, close on the bound as measured with the outliers named):
within 6 steps on every quiet run, which the scene asserts; beside 40 busy
loops 21 of 24 joins within 6, and the three past it, +12, -258 and +8,
named (below, and the closing paragraph).

**What changed** (protocol 42, `2A` on the wire; gearstick's answer
`474c44532a0401`):
- Every state update's head says, after the input applied, the steps the
  server owed as it sent it (`u16`, saturating) and the client's round trip
  as its pings last measured it (`u16` steps, `FFFF` none measured yet).
  TRANSPORT.md says both, and what they do not claim.
- `glideslope_cli`, joining for the first time without asking for her
  levers, flies `owed + round trip` steps from the word she begins on - the
  steps the server flies after that word before an input sent now is
  flown - in place of every input since her stay began. Quiet the two
  counts agree (owed 0, the round trip 24 or 25). A prediction begun again
  (a take-back) counts as before; a server that has measured no round trip
  yet leaves her counted as before. The count is held to
  `sim::most_owed_at_a_join` at most, as the levers' and the law's are (from
  the review of #579): past it the steps are not kept to fly.
- The scene (`client_joins_s23_flaps_out.cmake`, PLAIN) now asserts, on
  every run, that the client counted so and that her first words are
  placed within 6 steps of the word she began on.

**Measured** (linux-debug, x86-64-v3, both S.23 plain joins):

| run | giving | owed at her word | round trip | placed |
|---|---|---|---|---|
| loaded 1 | none | 216 | 26 | 0 |
| loaded 1 | held 600 | 0 | 24 | +2 |
| loaded 2 | none | 270 | 25 | +1 |
| loaded 2 | held 600 | 167 | 25 | +3 |
| loaded 3 | none | 231 | 25 | +1 |
| loaded 3 | held 600 | 267 | 25 | +1 |
| loaded 4 | none | 0 | 25 | **+12** |
| loaded 4 | held 600 | 270 | 26 | +1 |
| loaded 5 | none | 205 | 25 | +3 |
| loaded 5 | held 600 | 289 | 26 | +1 |
| loaded 6 | none | 346 | 26 | +1 |
| loaded 6 | held 600 | 298 | 27 | +1 |
| quiet | none | 0 | 25 | -1 |
| quiet | held 600 | 0 | 24 | 0 |

Beside 40 busy loops, six scene runs of both joins - twelve joins: 0 to +3
in eleven, and +12 in one (run 4, no giving), where the same scene counted
the old way was placed -306 to +182 (the morning's note). The bound the
scene holds is the item's own 6 steps, so run 4 was red. (Corrected from
the review of #579: first written "six runs of six" for three scene runs.)

**The +12, named.** Begun at 2.018 s on a word owing nothing, 25 steps
caught up - the count was right for that word, and the server let nothing
slip all run. Its own machine stalled 292 ms at 3.5 s, between the word she
began on and the word that first placed her (4.883 s): her inputs went out
late by the stall, the server flew them later, and her clocks' difference,
first known, came 12 steps behind. Neither figure in the word can see a
stall of the client's own after it; that is the missing part. Not fixed
here.

**Outliers, named.** The morning's twelve uncounted runs, put through the
same sum with the relay's 24 steps, left three far out: -30 (76 steps let
slip between her word and the one that placed her), +22 and +37
(unexplained), and two just out, +8 and +11. None of that recurred here: the
server's own ping round trip (25 or 26 under load, 24 or 25 quiet) stands in
for the relay's 24 and takes up the steps the loaded server is late reading.
A run that let steps slip after her word would be placed that much lower:
the own motion's `slipped_into_input` says only what slipped before it; and
a stall of the client's own machine before she is first placed puts her
later, as run 4's did.

**Measured again after the first draft CI** (Windows debug, a 200 ms
relay, owed 0: the server's ping said 33 steps, her inputs' trip about 26,
placed -7, and an F-35B's plain join flew her law 7 steps early -
`an_f35b_at_her_combat_loading_has_a_stovl_law_on_both_ends_of_a_server_at_the_same_steps`
red). **Her own count is flown where the server owed nothing at her word and
it agrees with the server's figures within 12 steps**: begun on her first
word it is her round trip exactly, and the server's ping is one sample a
second with each end's loop in it. Six more loaded scene runs on Linux
(twelve joins), and quiet:

| runs | joins | count flown | placed |
|---|---|---|---|
| quiet, twice | 4 | the server's, then her own (owed 0, within 12) | 0, 0, 0, 0 |
| loaded 7-9 (the server's count) | 6 | the server's | 0, +2, +2, +1, **-258**, -1 |
| loaded 10-12 | 6 | the server's in 2, her own in 4 | +2, +5, **+8**, -1, -1, -1 |

**The -258, named**: begun on a word owing 355 steps, she flew 381; the
server then let 332 of those slip (owed 355 at 3.400 s, 26 at 3.467 s, its
slips 1,548 to 1,880 in all) and never flew them. The figure says what is
owed at the word, not what will be flown: a slip after her word is past any
count made at it. **The +8** was her own count (246) flown within 12 of the
server's (252) under load, owing 311. The rule was then narrowed to owing
nothing, so the server's count, which would have placed her +2, is flown
there now. Not re-run after the narrowing, beyond quiet.

**Seen red**: with 20 steps too many counted (a deliberate bug), quiet, the
scene failed at the new assertion: placed -21, "outside -6..+6". Reverted.
With the round trip left out, it failed earlier, at the scene's catch-up
check (0 steps caught up).

**Also**: the unit test
`a_state_update_says_the_steps_owed_and_the_round_trip_after_the_input_applied`
holds the two fields' place in the head and their reading back, a round trip
and none; `the_servers_steps_owed_and_round_trip_are_said_within_their_edges`
(net::steps_owed_said, net::round_trip_said, factored out of the server for
it, the round trip in the simulation's steps a second as the server passes
them) holds them at their edges - owed below nought said 0 and 65,535 from
there up; the round trip rounded, capped at `FFFE`, `FFFF` before any ping
and for a time not a number - and was seen red with the cap moved to
`FFFF` ("a ping of 546.125000 s is said 65535, not 65534"), then reverted; the protocol's tests moved to 42. A full state packet, with her motion and a watched aircraft's controls, is 1,165
bytes, 1,195 sealed and enveloped, inside 1,232.

**The choice of count, tested** (from the review of #579):
`frontend::plain_join_counts_the_servers` decides, and
`a_plain_join_flies_her_own_count_only_owing_nothing_and_within_twelve_steps`
holds it - owing nothing, hers 12 over and 12 under flown, 13 over and 13
under not; owing anything, the server's, however near hers is; begun late,
hundreds apart, the server's. Seen red with `>=` for `>` on one side ("owing
nothing, hers 12 over: hers should be flown"), then reverted. Her own count
and the steps flown where nothing else is counted are one count in the
client now.

**Begun before her round trip is measured** (from #579's full run: linux-
and macOS release red). A release build has her model at once and begins
on her first word, 0.25 to 0.35 s in, before the server's first ping (once
a second): the word said `FFFF`, and she was counted by neither rule nor
said by either - placed 0, and the scene stopped at "the client did not say
how it counted her join". Reproduced in a local linux-release build. Her own
count is flown there now and said ("her round trip not yet measured"): +1
and 0 in linux-release, -1 and -1 in linux-debug. The unit test holds it
(owing nothing and owing 250, no round trip: hers), seen red with the rule
taken out ("her round trip not yet measured: hers should be flown").

**Searched** (the morning's note): "client-side prediction join
synchronisation server tick input buffer client ahead" and "game server tick
backlog catch up client prediction tick offset estimation". Unity Netcode's
time synchronisation, and the gamedev.net threads 696756 and 704579, where
the server reports how early or late inputs arrive.

Traces: `scratchpad/plain-predict-backlog-at-word/` (`fixed-*` runs 1-3,
`more-*` runs 4-6, `quiet-*`, `bug2-*`).

**Closed on its figures** (owner, 2026-12-21: build the field, then close on
the bound as measured with the outliers named). Within 6 steps on every quiet
run, which the scene asserts; beside 40 busy loops 21 of 24 joins (12 scene
runs) within 6. The three past it: +12, her own machine stalled 292 ms before
she was placed; -258, the server let 332 of the 355 steps it owed slip after
her word; +8, her own count flown under load, before that rule was narrowed
and not run again under load since.
