### The window's join on her levers counts her levers' round trip, 2026-12-17

Phase 12a, "The window's join on her levers places her first words 449
steps off with a giving held 600 steps". **Not closed**: quiet, she is now
placed -2 to 3 steps from the word she began on, but beside 40 busy
loops two runs with the giving held were 11 and 12 off, and one was -7, so the scenes say the figure and hold no bound. "A
join under her law overshoots when her giving slips" is **not closed**: the
rule tried for it is below, with why it was dropped. "A join's giving is
counted before her client's clock begins" stays open for the window's half.

**What is still not true first.**
- **Beside a loaded machine** neither the window's S.23 join nor a join
  under her law is placed within a bound: a server behind real time that
  catches up after the word she began on moves the placement, and no count
  at her join can see it (the loaded-server item).
- **A join under her law still counts from her initiation**, and so flies
  the steps a server let slip giving her: -179 (glideslope_cli) and -180
  (the window) with a giving held 600 steps and 180 let slip.

**Why the window's figure did not move (the item's question).** Its clocks'
difference counts from **the first word heard in its frame loop, not the
word it joined on**: `Online::heard` takes the first word since joining as
where she is (`own_word_`), and `Online::hear` begins her prediction again
on it (`Flight::adopt_to_now`, a new sim::Prediction, its steps from
nought). So every step flown before the loop was thrown away - #557's
attempt flew 554 and was placed 601 off. That word is read once her flight
is built, so it is read *now*, as glideslope_cli's is, and nothing was flown
on from it: her first words were a round trip and her flight's building
behind - **515 steps with no giving held, 601 with 600 held** (Linux debug,
the S.23 on final through a 100 ms relay).

**The change.**
- At joining, `Online::join` numbers each asking for her levers (`WATCH`,
  net::Watch::asking, protocol 38, #559) and keeps when each was sent; the
  round trip is from the asking her levers answer to when that word was
  read (frontend::steps_owed_on_levers, glideslope_cli's rule, whose bound
  #557's and #559's unit tests hold). It is flown on her held levers from
  the word she is begun again on in `hear`.
- The window says where her first words were placed against the word
  begun on (`Flight::PlacedAtJoin`), as glideslope_cli says it.
- **A join under her law told nothing of what the server holds her on**
  (`GIVEN_STATE` unsaid) flew no steps before its loop without a word; it
  now says so, and
  `the_client_with_the_window_joining_an_f35b_mid_bank_told_nothing_of_what_the_server_holds_her_on_says_it_flew_no_steps_owed`
  (client_stovl_join.cmake, `SCENE=unsaid`) holds it.
- New scenes, client_joins_s23_flaps_out.cmake with `WINDOW`:
  `the_client_with_the_window_joining_a_short_s23_says_where_her_first_words_were_placed`
  and `..._whose_giving_is_held_five_seconds_...`. Each client has its own
  command (test_ports.cmake reads addresses there), so one more test
  server's `--timeout 30`, counted: 94 and 82.

**Tried for a join under her law, and dropped.** Both clients counted the
steps owed from the levers' round trip, the steps since the word saying
them was read, and how far that word was past her law's step (the server's
`--test-hold-giving` holding a join on a key too). It was exact on a stated
clock: a unit test of 288 deciding cases, with every combination of the
terms that cancel built, placed them within -8 to +3, and went red with the
rule a step long. Quiet, the F-35B giving scenes read -1 and -5 where the
initiation count read -179 and -180. **But beside 40 busy loops** it read
342 (glideslope_cli) and 920 (the window) with the giving held, and 846 in
the window's existing lost scene, which asserts 12. The server, behind real
time, catches up after the word saying her levers, which the round trip
cannot see; the initiation count, on the wall's clock, can. Each count has
the error the other has not: the initiation's is what the server let slip,
the round trip's what it caught up after the word. Neither can be told
apart at the client unless the server says what it let slip, a protocol
change. So the law path's rule, its unit test and its scenes were taken
out, and the item says so. A counting fault found on the way
(glideslope_cli's stay clock left at the pass before, its steps flown
twice, 10 too many) went with them: it belonged to that rule.

**Figures** (Linux debug, no display; her clocks' difference, first known,
against the word she began on):

| Scene | Before | Quiet | Beside 40 busy loops |
|---|---|---|---|
| window, S.23, no giving held | 515 | 0, 3, -1, 0 | -3, -3, -1, -1, 4, -5, 5 (7 runs) |
| window, S.23, giving held 600 | 601 | 1, -1, 0, 3, -2 | -7, 0, 12, 0, 1, 11, and one run red for a cause its log, overwritten by the next run, did not keep (7 runs) |

**Verification** (Linux debug, under the heavy lock): the two S.23 window scenes as above,
quiet and beside 40 busy loops; then 13 neighbouring scenes quiet - every
S.23 join of both clients (#559's slow relay and plain joins among them),
the F-35B lost, rejoin, plain window and unsaid joins - and the unit
tests, their registration, the port and silence-timeout checks, the
held-giving refusal and the three compiles-clean-under-clang tests, all
green. Red, before: 515 and 601. The selftest hash does not move:
`selftest` does not connect.
