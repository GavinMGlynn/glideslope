### A plain `--predict` join counts what the server owes at her word, 2026-12-21

Phase 12a: "A command-line client that never asks for her levers". **Done**:
ticked on the bound as measured, with the owner's decision of 2026-12-21
(build the field, measure, close on the bound and name the outliers).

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
  yet leaves her counted as before.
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
| quiet | none | 0 | 25 | -1 |
| quiet | held 600 | 0 | 24 | 0 |

Beside 40 busy loops, 0 to +3 in six runs of six, where the same scene
counted the old way was placed -306 to +182 (twelve runs, the morning's
note). The bound the scene holds is the item's own 6 steps.

**Outliers, named.** The morning's twelve uncounted runs, put through the
same sum with the relay's 24 steps, left three far out: -30 (76 steps let
slip between her word and the one that placed her), +22 and +37
(unexplained), and two just out, +8 and +11. None of that recurred here: the
server's own ping round trip (25 or 26 under load, 24 or 25 quiet) stands in
for the relay's 24 and takes up the steps the loaded server is late reading.
A run that let steps slip after her word would be placed that much lower:
the own motion's `slipped_into_input` says only what slipped before it. Six
runs is the sample; a slip after her word is the named way for a run to
fail this bound.

**Seen red**: with 20 steps too many counted (a deliberate bug), quiet, the
scene failed at the new assertion: placed -21, "outside -6..+6". Reverted.
With the round trip left out, it failed earlier, at the scene's catch-up
check (0 steps caught up).

**Also**: the unit test
`a_state_update_says_the_steps_owed_and_the_round_trip_after_the_input_applied`
holds the two fields' place in the head and their reading back, a round trip
and none; the protocol's tests moved to 42. A full state packet, with her motion and a watched aircraft's controls, is 1,165
bytes, 1,195 sealed and enveloped, inside 1,232.

**Searched** (the morning's note): "client-side prediction join
synchronisation server tick input buffer client ahead" and "game server tick
backlog catch up client prediction tick offset estimation". Unity Netcode's
time synchronisation, and the gamedev.net threads 696756 and 704579, where
the server reports how early or late inputs arrive.

Traces: `scratchpad/plain-predict-backlog-at-word/` (`fixed-*`, `quiet-*`,
`bug2-*`).
