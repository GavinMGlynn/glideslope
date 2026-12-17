### The window's join on her levers counts her levers' round trip, 2026-12-17

Phase 12a, "The window's join on her levers places her first words 449
steps off with a giving held 600 steps". **Not closed**: quiet, she is now
placed -2 to 3 steps from the word her prediction began on, but beside 40
busy loops runs with the giving held were 11, 12 and -7, past the 6 its
verification asks. The scenes hold the round trip flown, which tells the
fix from the start it replaced, and say where she was placed. "A join under her law overshoots when her giving
slips" is **not closed**: the rule tried for it is below, with why it was
dropped. "A join's giving is counted before her client's clock begins"
stays open for the window's half.

**What is still not true first.**
- **Beside a loaded machine** neither the window's S.23 join nor a join
  under her law is placed within the plan's bound: a server behind real
  time that catches up after the word she began on moves the placement, and
  no count at her join can see it (the loaded-server item).
- **A join under her law still counts from her initiation**, and so flies
  the steps a server let slip giving her: -179 (glideslope_cli) and -180
  (the window) with a giving held 600 steps and 180 let slip.
- **Begun again on her first word in the loop, she keeps the engines and
  flight controls of the word she joined on** (`GIVEN_STATE`, put on at
  that word's step in main): `adopt_to_now` is given none, so she flies on
  from them, a flight's building later (some 380 steps here). The S.23
  joins here are given none. A plan item is added for it.

**What the 449 was (the item's question).** Her clocks' difference counts
from **the first word heard in the window's frame loop, not the word she
joined on**: `Online::heard` takes the first word since joining as where
she is (`own_word_`), and `Online::hear` begins her prediction again on it
(`Flight::adopt_to_now`, a new sim::Prediction, its steps from nought).
Every step flown before the loop was thrown away, which is why #557's
attempt at flying them moved nothing. And the 449 (515 and 601 here) was
measured against the word she joined on, which that word is some 380 steps
after - her flight's building. **Against the word that began her again**,
which is now where the window measures from (`place_join_from`, called as
she is begun again, whatever is flown on), she was placed **a round trip
behind: 25 and 28 steps** - nothing was flown on from it, and it is read
now, so an input sent now arrives a round trip after it left.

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
- `place_join_from` is called as she is begun again whatever is flown on
  from the word, so the first figure is always about her prediction's own
  step nought.
- The print of her levers' gear and speedbrake under her law reads them
  from her given state, not `joined->levers`, which a join told nothing of
  her levers would not have.
- New scenes, client_joins_s23_flaps_out.cmake with `WINDOW`:
  `the_client_with_the_window_joining_a_short_s23_flies_her_levers_round_trip_on_from_the_word_she_began_on`
  and `..._whose_giving_is_held_five_seconds_...`. **What they hold**:
  the steps flown on from the word that began her again are her levers'
  round trip through the relay - at least 24 steps (100 ms each way) less
  a step of rounding at each end, so 22 or more, on any machine: 26 to 37
  in 18 runs beside 40 busy loops. Seen red with the round trip not flown:
  0 flown, placed 29 and 26 off, both scenes.
  **Where she was placed is said and held to no bound**: a bound loose
  enough for a loaded machine cannot tell the two starts apart, which
  differ by the round trip alone - beside 40 busy loops, one giving run was
  placed -25, the server letting 2,358 steps slip after the word, and one
  21. A 60 was asked for in review; derived, nothing between the fix's
  loaded spread and the old start's 25 holds on both. Each client
  has its own command (test_ports.cmake reads addresses there), so one more
  test server's `--timeout 30`, counted: 94 and 82.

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
against the word her prediction began on):

| Scene | Begun again, flown no further (red) | Quiet | Beside 40 busy loops |
|---|---|---|---|
| window, S.23, no giving held | 25 | 0, 3, -1, 0, 2 | -3, -3, -1, -1, 4, -5, 5; then -1, 3, -2, -6, 2, 0 |
| window, S.23, giving held 600 | 28 | 1, -1, 0, 3, -2, -1 | -7, 0, 12, 0, 1, 11, one red unexplained; then -1, 1, -1, -25, 0, 3, 1, -7, -2, 21, -8, -2 |

**The unexplained red, looked for again** (scratchpad/window-join-law-slip/,
each run's log kept): the giving-held scene run 12 times beside
40 busy loops. One went red, at -25 with the bound of 18 then held: the
server let 2,358 steps slip, a few each pass after the word she began on
(`let 7 steps slip at 25.09 s`), the machine so loaded that her flight took
2,723 steps to build. That is the loaded-server item's cause, not this
count's. **The earlier red, which said no figure, was not seen again** in
those 12 runs: every run said where she was placed.

**Verification** (Linux debug, under the heavy lock): the two S.23 window scenes red as above
and green quiet, and beside 40 busy loops 6 runs with no giving held and 12
with it held; the unsaid scene, the unit tests, their registration, the
port and silence-timeout checks, and the three compiles-clean-under-clang
tests, green. The selftest hash does not move: `selftest` does not connect.
