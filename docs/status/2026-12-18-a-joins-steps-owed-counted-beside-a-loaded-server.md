### A join's steps owed counted beside a loaded server, 2026-12-18

Phase 12a, "Beside a loaded machine, a join's first words are placed past the
bound". **Not closed**: beside 40 busy loops on 20 threads the command-line
client's S.23 join with the giving held 600 steps is now placed **25, 2, 8,
-1, 2 and 10** steps off (was -8 to 382). Three of six are past +7. Protocol
40 (`28`).

**What is still not true first.**
- **The bound is not held under load.** In the run placed 25, the server let
  nothing slip after the word she began on, and her count included the 290
  steps the server owed. What is left is the machine. Her client stalled
  700, 307 and 251 ms in the seconds after she began, and the server reads
  her asking and her inputs a pass late, by however long the pass was. These
  delays do not cancel: one is in the asking, the other in the input. The
  scene says the figure and holds no bound on it.
- **The window does not use the new field.** She stops watching once her
  levers are said and is begun again on a later word, which says nothing
  of where her asking was read. It passes 0 and counts as before. Its plan
  item is unchanged.
- **A join under her law** still counts from her initiation and flies a
  giving the server let slip. Words that carry her watched controls now say
  what was let slip since the asking, but the law path asks for no levers.
  Its plan item is unchanged.
- **Plain `--predict`** asks for no levers, so it does not get the field.
- **The giving held twice.** In 3 of 12 loaded runs the server held the
  giving twice, because her client was let go and joined again. The scene's
  once-only check refuses that, as before; it is the F-35B/S.23 loaded plan
  item's. Each of those runs still said its placement (2, 10, and a run of
  the first round).

**What was wrong.** The server flies an input from the step due when it
reads that input: the steps it has flown, plus what it owes
(net::HeldInputs). The client counted her levers' round trip on from the
step of the word she began on. A server behind real time sends each word
short of the step due by what it owes, and then catches that up at four
steps a pass. Beside 40 busy loops it owed 230 to 354 steps as it sent the
words she began on. The client could not see that, so it began hundreds of
steps behind. The server's backlog alone did not account for it, because
slips and the steps flown between the asking and the word also move it.

**The change.**
- **Protocol 40** (`28`; 39 is #560's). A state update's watched controls
  end with an `i16`, `asked_due_on`: where the server read the asking they
  answer. That is the step an input read with it was due at, less every step
  let slip since, less the update's own step. The server stamps it in the
  pass that reads the asking, where it stamps inputs. docs/TRANSPORT.md says
  it byte for byte and says what it does not claim: slips after the update,
  and the server's delay in reading. A full state update is 1,159 bytes,
  1,189 sealed (from #560's 1,157 and 1,187). The seven files of a bump changed.
- **glideslope_cli counts from it.** `frontend::steps_owed_on_levers(asked,
  read, asked_due_on, most)` is the round trip from the asking to the word
  she begins on, read now, plus that word's `asked_due_on`. An input sent
  now is read a round trip after the asking was, so it is due a round trip
  on from the asking's step, whatever the word's step is. The count is made
  again at each word read until she begins, from that word's own field.
- **She is watched until her prediction begins**
  (`levers_still_watched`). Before, she stopped watching once her levers
  were said. A client 2.5 s building her then began on a word that said no
  field and counted from an older one, and was placed -96 and -86 steps off
  (the first round of loaded runs, kept).
- **The server's arithmetic is net::AskingRead**, pinned by its own unit
  test (below). A `WATCH` read lets go of the previous asking's step, so a
  word sent between the read and its pass's stamp says 0, as
  TRANSPORT.md says, never the old step against the new number.
- **`--test-slip-at-join`'s hold moved after the asking's stamp.** It is now
  held and let slip after the pass stamps her asking and before the pass
  sends the word saying her levers. That word, and every later one, says it
  as let slip since. Before, the hold came before the stamp, so it was
  counted as owed at her asking.
- **The SLIPPING scene holds that the slip is not flown** (from the
  re-review). It checks three things. The word she began on says at least
  the slip held at her join as let slip since her asking. Her client
  counted that word's figure. Her catch-up is exactly her round trip plus
  that figure. It still needs at least her round trip less two (22).
  Before, it held the catch-up to the slip plus twelve, which only the old
  count, the slip flown, passed. Quiet: round trip 352, the word -203 on,
  410 let slip since (200 held at her join), 149 caught up, placed -161.
  **Why 149 and -161**:
  - The session's own slips, every half second, hold the server up 0.4 to
    1.7 s at a time. One fell while her asking waited to be read: at 1.50 s
    it held 150 steps, then the join's 200. Both are in her 352-step round
    trip.
  - The 150 came before the server read her asking. The asking's stamp
    cannot see that, so she is counted that much too far on.
  - The slips at 2.0 and 2.5 s came after the word she began on and before
    her inputs were read.
  - Both are the loaded-server item's unclaimed parts: a server reading
    late, and slips after the word. So the catch-up's size is not bounded.
- **Her round trip on this machine's clock, not the paced one** (found by
  the SLIPPING scene beside 40 busy loops). Before the clocks' difference
  is known, her client's pace is the session clock's fit, and beside a
  server letting slip that fit is slow. Measured paced, her round trip came
  to 234 steps of some 310, and the slips were then taken off it a second
  time from the word: -51, so none caught up. The step due at a server runs
  with the wall except for what it lets slip, which the word now says. A
  server flown slower than real time for a test (`--test-pace`) runs its
  due step slower, so a join on her levers there counts long; no scene
  builds one.
- **Each word's count is from its own asking** (frontend::JoinLeversCount,
  from the re-review). Before, the count was made again only from words
  answering the asking her levers first answered. Through a relay slower
  than a second's round trip, the words then come to answer her second
  asking, and she could begin on a later word with an older word's count.
- **Every command-line join on her levers checks the figure exactly**
  (from the re-review, in place of a loose bound on her placement). The
  server's word she began on says X, with its due step D and the S steps
  let slip since. The scene checks that X is D less S less the word's own
  step, that her client counted that X, and that she caught up exactly her
  round trip plus X. This is arithmetic on what the programs said, so it
  holds beside load as it does quiet. **Both identities are largely true by
  construction** (from the third review). The server's figure and its
  printed parts come from the same net::AskingRead, and her catch-up is
  counted from the figure she printed. So the checks catch three things
  only: a wrong formula in `said()`, a wrong `steps_owed_on_levers`, and a
  flying loop that does not fly the count. What is stamped, when, and the
  slips counted since are held by the unit tests, not by these checks. **A loose bound on her placement was
  tried and dropped.** At ±50 on the placement alone, six loaded runs were
  green (1 to 13, `bound2-*`). After the wall-clock change, the server
  sometimes let up to 306 steps slip after the word she began on:
  - placements -240, -229, 69 and -274 in 13 runs (`giving3-*`,
    `giving4-*`, `giving5-*`);
  - taking those slips back left 36, 77, 42 and 267, since a slip lands
    before or after her first inputs are read;
  - a wrong word puts her about -570 off.
  No bound held under load and was still crossed by a wrong word with a
  margin. So her placement is said, not bounded; the plan's item names
  slips after the word.
- The server says the field with each word under `--test-say-owed`. The
  client says it with each begun prediction. The S.23 scenes print it.
- The window passes 0 (above).

**Unit tests** (test_state.cpp), each built over a stated space:
- `a_joins_first_words_are_placed_within_the_bound_counted_from_her_levers_asked_and_not_from_her_stay_or_initiation`
  now also builds the word begun on sent 0, 120 or 382 steps short (owed),
  and 0 or 100 steps let slip between the asking and that word. That is
  1,327,104 combinations, built and counted. Every one is placed at the
  identity `poll - read + round_read - round_asked + round_placed`, asserted
  for each, within -3 to +3, and all 7 values are reached. The answer's
  wait, the late reads, the trips, the giving, what is owed and what is let
  slip all cancel. **Counted from the word's step alone, as before**, every
  word sent short is out of -12 to +7: 884,736 of 884,736. As before, the
  stay and the initiation counts are out.
- `a_joins_round_trip_is_counted_from_the_asking_its_answer_answers_and_not_from_the_newest_sent`
  counts by the new rule. Its identity is the same sum, over 1,152 distinct
  terms with 7 outcomes.
- The watched controls' `asked_due_on` read back signed (-382).
- `a_servers_word_says_where_it_read_her_asking_less_what_slipped_since_and_nothing_for_an_asking_not_stamped`:
  an asking stamped before or none, this one stamped or not yet, three due
  steps, two slips at the stamp and three since, three word steps, and a
  stamp called again with no asking read. That is 432 combinations and 14
  distinct outcomes, both ends of the `i16` among them, asserted.
- **Each server bug seen red, then reverted**
  (scratchpad/loaded-join/bug-*):
  - The word's step left in: the unit test fails, and the giving scene is
    placed **-568**, past -50 (-571 with the join slip built; -572 with the
    slips after her word taken back, none).
  - The slip since left out: the unit test fails. With the join slip built
    (dropped, above) the scene was placed **-98**; without it there is no
    slip to leave out.
  - The asking before's step kept at a read: the unit test fails. The scene
    passes, because no second asking is sent.
  - From the re-review, the SLIPPING scene with the slip flown, two ways.
    (1) The server stamps her asking after the join's hold and slip, as
    before: the word said 0 let slip since her asking. (2) Her client
    counts her round trip alone: 353 caught up, not 353 and -203.
  - The count made again only from words answering the first asking
    answered: `a_joins_count_on_her_levers_is_made_again_from_every_word_each_from_its_own_asking`
    fails at 18 of 36. That unit test builds askings at 0, 120 and 240;
    her levers first said by a word for asking 1 or 2; the word begun on
    for the same asking or the next; three read steps and three
    `asked_due_on`. 36 combinations, and the 18 whose word answers a newer
    asking count a round trip 120 steps shorter than the first's.
  (scratchpad/loaded-join/red-r*.log)
  - **Against the final figure checks** (scratchpad/loaded-join/red3-*):
    - the word's step left in: the giving scene goes red (554 said where
      D - S - step makes 112) and SLIPPING goes red;
    - the slip since left out: SLIPPING goes red (267 said);
    - her client counting her round trip alone: the giving scene goes red
      (43 caught up, not 43 and 112).
    Each was reverted. Quiet greens after: giving 23 caught up, SLIPPING
    149, the slow relay 145.
- **Seen red**: the rule with `asked_due_on` ignored (`steps_owed_on_levers`
  adding nothing) fails the first test at 442,368 of 1,327,104 within, only
  the words sent with nothing owed. Reverted. Building it, the model first
  let the slip after the asking fall after a word sent in the same pass,
  which no server does (a slip comes at a pass's start, before the asking's
  stamp); the test now builds it only between the two.

**Figures** (linux-debug, no display, a 100 ms relay; scratchpad/loaded-join/,
each run's ctest log, server stderr and client output kept in its own file):

| | placed (steps) | caught up |
|---|---|---|
| quiet, giving held 600 | 0 | 24 |
| 40 busy loops, before (#557's table) | -8 to 382 | 26 to 35 |
| 40 busy loops, the field read from an older word (`fix1-*`) | -96, 7, -86, -20, -16 | 361, 34, 371, 53, 435 |
| 40 busy loops, watched until begun (`fix2-*`) | 25, 2, 8, -1, 2, 10 | 321, 32, 291, 49, 0, 336 (runs 5 and 6 let go and joined again: the giving held twice) |
| 40 busy loops, the ±50 bound asserted (`bound2-*`), all six green | 4, 13, 1, 5, 1, 12 | 34, 358, 27, 258, 195, 299 |
| 40 busy loops, SLIPPING, the slip not flown asserted (`slipping2-*`), all six green | -165, -88, -92, -170, -126, -98 | 93, 32, 40, 46, 30, 43 (round trips 248, 347, 357, 204, 133, 359) |
| 40 busy loops, the final figure checks, giving (`final-giving-*`, `final-giving-b-*`), 8 runs: 7 green, 1 refused | 9, -114 (200 let slip after her word), 3, 2, 5, 3, 1 green; -225 (388 after) refused on the giving held twice (her client let go, the loaded item's) | 309, 307, 57 (343 let slip since her asking), 111, 276, 54, 51; 393 |
| 40 busy loops, the final figure checks, SLIPPING (`final-slipping-*`), all six green | -165, -144, -138, -164, -437, -337 | 110, 51, 87, 113, 299, 294 |

**Did the machine clock move her placement?** (from the third review.)
No: the server's slips after the word did. The same build was run six
times as it is and six times with the paced round trip put back, beside 40
busy loops (`ab-machine-*`, `ab-paced-*`):

| | placed (steps); slipped after her word |
|---|---|
| machine clock (b6d15fa2) | -193; 335 · -35; 93 · 9; 0 · 4; 37 · 5; 0 · 7; 107 |
| paced, put back | 0; 0 · 12; 0 · 9; 0 · -51; 145 · 8; 0 · 5; 22 |

Over all 45 loaded runs kept that said a placement, every one past ±25
came with 93 to 388 steps let slip after her word, on either clock: -274,
-240, -229, -225, -193, -114, -51, -35 and 69. The 26 runs with none let
slip were placed 0 to 25. A slip after doesn't always move her: 2 with
201 let slip, 7 with 107, depending on whether it lands before her first
inputs are read. The two clocks mix only after the catch-up: the
steps owed are counted on the machine's clock, and the passes after fly on
the paced one, from where it stands. This run's machine was busier than 40
loops alone: in 7 of the 12 the server held her giving more than once, her
client let go after 30 s of a giving's silence, which the once-only check
refuses (the loaded F-35B/S.23 item's).

**How other netcode does it** (searched): Overwatch's model, as secondary
sources describe the GDC 2017 talk, has the server tell each client how its
inputs land against the server's tick, and the client adjusts its lead.
This field is the same idea applied at the join: the server says where on
its clock it read her asking.

**Still green** (linux-debug, no display): the unit tests above, the
gearstick, protocol-version, envelope and transport-document tests, and
the S.23 join scenes, quiet. The selftest hash does not move, because
`selftest` does not connect.
