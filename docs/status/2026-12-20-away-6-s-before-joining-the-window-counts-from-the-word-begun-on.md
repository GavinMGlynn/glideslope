### Away 6 s before joining, the window counts her steps owed from the word she is begun on, 2026-12-20

Phase 12a, "Away 6 s before joining, the window client is put right 23 m
while it learns the clocks' difference". **Closed.**

**What happened** (CI's macOS release, run 50525106329). The client was
given an F-15C and then away from its session 6.1 s, `--slow-start 5` plus
building her flight. She was begun on the first word read in the frame
loop, at 6.583 s, and flown on 11 steps, "her levers' round trip". Her
clocks' difference, first known, was -12 steps from that word, so she was
12 steps ahead of the server. Her first placed words were put right by
those steps at her 165 m/s: 23.5 m against the 20 m that may be hidden.
Once the difference was known, the worst was 1.4 m.

**The cause.** The window counted her levers' round trip **at joining**:
from when its asking for her levers was sent to when the answer was read.
It then stopped watching her levers, and flew that count on from a
different word, read seconds later. Anything that held up the answer at
joining went into the count: the server's wait for its next update, and a
busy machine reading late. None of it was owed by the later word. On
localhost the answer to a word read straight away owes about nothing. A
join that counted 11 therefore flew 11 too many, the -12 above.
glideslope_cli had already fixed this on 2026-12-18
(`levers_still_watched`, frontend::JoinLeversCount). The window had not;
its comment said the loaded-server item named it.

**The change** (client `Online`).
- At joining, her own levers stay watched until she is begun on the first
  word heard in the frame loop (`join_watching_`). That word then says
  which asking it answers, and where the server read that asking
  (`asked_due_on`, protocol 40).
- The steps flown on are counted from that word, by glideslope_cli's rule
  (`steps_owed_on_levers(asking sent, word read, asked_due_on)`), but at the
  server's pace (below), which glideslope_cli does not count. Its
  JoinLeversCount counts on its own wall's steps, so on a `--test-pace`
  server the two clients disagree. A new plan item names that. This
  is the round trip from the asking to now, less the server's steps from
  reading the asking to the word. What was slow at joining cancels out.
  The count at joining is used only when the word answers none of this
  join's askings, and the client says which way it counted.
- **The round trip is measured in the server's steps**, at the server's
  pace over her flight's building: the server's steps from the newest word
  read at joining to the word begun on, over this client's steps
  (frontend::join_pace). The pace is never above 1, and is 1 where the two
  words were read under a second apart. The first push counted on this
  client's clock alone. On Windows debug's
  `a_window_client_predicting_against_a_server_behind_real_time_flies_at_its_pace_and_is_off_by_centimetres`
  the server runs at 0.6 (`--test-pace`), and that count flew 400 steps
  where about none were owed: -426, 189 m (run 50627786682). The pace is
  capped at 1 because a server behind real time at joining catches up
  later, while the step an input is due at runs at the wall's pace; that is
  the model `a_joins_first_words_are_placed_within_the_bound_...` holds,
  and `asked_due_on` already counts it. **Not covered**: a server that
  falls behind during her building without letting steps slip, by up to
  the quarter-second it may owe (30 steps, about 41 m at 165 m/s), is read
  as slow. The loaded-server item now names that gap.
  `a_window_join_counted_from_the_word_begun_on_flies_the_servers_steps_at_its_pace`
  (unit) holds paces from 0.25 to 1 within a step of what is owed, the cap
  at 1, the second's floor, a pace of 0 and a word older than the one at
  joining (0, not below). It was seen red with the pace left out of
  `steps_owed_from_word` (a deliberate bug: "at 0.25, 768 steps flown on
  where 3 are owed"), and the bug was reverted.
- Once she is begun, her levers are watched no longer. A join under her
  law is unchanged: nothing is watched past joining, and `join_watching_` is
  cleared there.
- A test flag, `--test-levers-read-late MS`: at joining the session is
  polled, so the asking leaves and the words arrive, but nothing is taken
  for MS. That is a machine busy as it joins.

**The test.**
`the_client_with_the_window_held_six_seconds_before_joining_its_levers_read_late_is_never_put_right_20_m`
runs client_on_server.cmake with `-DSLOW_START=6 -DLEVERS_READ_LATE=200`
(new options; the plain test still stands 5 s). It asserts the situation
was built: away at least 6 s, the steps counted from the word begun on,
and her round trip at joining at least the 23 steps the 200 ms hold
makes. It then holds the plain test's bound: never put right 20 m or more.

**Figures** (Linux debug, under the heavy lock, no display). Each row says
the code it ran on:

| Code | Scene | Pace | Round trip at joining | Flown on | Clocks' difference, first known | Worst correction |
|---|---|---|---|---|---|---|
| main, before the change | plain, `--slow-start 6` | - | 0 | 0 | 1 | 2.8 m |
| first push, word count without the pace, deliberate bug: counted at joining | held six | - | 24 | 24 | -23 | 34.5 m, red |
| first push (3baa9c8d), word count without the pace | held six, three runs | - | 25, 24, 24 | 3, 5, 4 | -1 in the first | 4.1, 5.5, 5.5 m |
| final, with join_pace | held six, three runs | 0.999, 1.000, 1.000 | 24, 25, 24 | 3, 1, 3 | 1, 0, 0 | 5.5, 1.4, 4.1 m |
| 8a97c6d6, then final, both with join_pace | paced window test (server at 0.6), one run each | 0.595, 0.599 | 7, 6 | - | -24, -25 | 1.85, 1.85 m (C172, 63 m/s) |

**The first try at the test flag was wrong, and is recorded.** With no
poll during the hold, the asking was not sent for 200 ms either. The server
then read it late, so both counts agreed (26 flown) and the scene was red
with the fix too: -24, 35.9 m. Polling during the hold sends the asking at
once and holds back only the reading, which is what the fix is for.

**The sibling item** ("A window join's first words are placed while her
clocks' difference is learnt", 5 to 11 m) stays open. This change removes
the join's own slowness from her count. The update phase of the word she is
begun on, and the steps her first placed words still miss, are untouched.

**Searched before building:** "client-side prediction server tick offset
estimate round trip stale measurement join input buffer Overwatch netcode
clock sync". The results were Unity Netcode's time synchronization and
prediction pages, and gamedev.net's "command frames and tick
synchronization" and "tick sync / tick offset" threads. They agree that the
lead should be measured from the client's own tick on each message and
corrected by the server's view of when the message arrived, not from one
round trip taken earlier. That is the rule here.

**Verification:** the new scene red as above with the deliberate bug and
green on the final code in three runs; the new unit test red with its
deliberate bug and green on the final code; on the final code, the paced
window and command-line tests, the port check, and the three
compiles-clean-under-clang tests. On the code before join_pace (8a97c6d6's
parent) these were also green: 22 related scenes (the plain
on-server test, every window join and join-again scene, the S.23 round-trip
scenes, the F-35B law joins, the several-updates-a-frame test, and the away
past the timeout test). The port, silence-timeout and CI shard checks are
green. On 8a97c6d6 (join_pace, before this review) 34 tests were green,
among them all the window join scenes. The selftest hash does not move:
`selftest` does not connect.
