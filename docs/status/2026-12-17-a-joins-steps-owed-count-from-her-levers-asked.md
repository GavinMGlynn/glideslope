### A join's steps owed count from her levers asked, 2026-12-17

Phase 12a, "A join's giving is counted before her client's clock begins".
**Not closed**: glideslope_cli's join on her levers is done; the window's is
not (a new item below it in the plan).

**What is still not true first.**
- **The window client** asks for her levers at every join and places her
  first words 449 steps off with the giving held 600 steps. Flying the steps
  since its asking before its loop did not move that figure: 478 with
  them flown. Its clocks' difference counts from something this did not
  find. It has its own plan item.
- **A join under her law** (both clients) still counts from her initiation,
  as #556 made it. A giving the server lets slip is flown anyway: counted
  that way, the S.23 here began 526 steps too far on. The CLI's law client
  (`--stovl-level`) asks for no levers, so the anchor here does not reach it.
  It has its own plan item.
- **A command-line client that never asks for her levers** (plain
  `--predict`) still counts from its stay. It has its own plan item.
- **Beside twice as many busy loops as cores the bound does not hold**:
  her first words were placed -8 to 382 steps off (below). The server is
  behind real time and catches up after the word she began on, and nothing
  counted at her join can see that. Subtracting the server's backlog, or
  what its clock gained, did not account for it. So the multi-process
  scenes say the figure and hold no bound, and the rule's bound is held in
  a unit test. It has its own plan item.
- The round trip counted is from the newest asking sent before the levers
  came. If an older asking is answered more than a second late, after one
  has been sent again, the count is short by up to 120 steps. Not built;
  it has its own plan item.

**What was wrong.** The server counts the steps it holds a joining aircraft
on (`steps_into_input`) from hearing her initiation. Before it answers, it
gives her the aircraft, and that takes seconds in a debug build. What it
owes for that time it either catches up and counts, or lets slip
(net::CatchingUp), depending on how fast it has been flying. glideslope_cli
counted from its stay, which begins after the answer: her prediction began
on the word and caught up none, a round trip behind (24 steps through a
100 ms relay), whether the giving was held or not. Counting from the
initiation instead overshoots by whatever the server let slip: -526 with a
giving held 600 steps, 527 of them let slip.

**Which side changed, and why: the client's.** The server's count is right
for what it is: steps flown since it heard her. It cannot know which of the
steps owed for a giving it will be able to catch up until it has tried.
A client can only place a server word if it knows how far that word has
come and how far an input sent now will go: a round trip. The initiation's
round trip includes the giving. Her `WATCH`, the request for her levers,
comes after the giving, and the server answers it with a word at once, so
it measures the round trip cleanly. She flies that many steps on from the
word she begins on, read now (Predicting::start, `from_levers`), capped at
sim::most_owed_at_a_join and flown on what the server holds her on, as the
law path flies. That is now caught up to the clock as it is when she
begins, not to the pass before, and `stepped_` is moved there. No protocol
change. **Tried first, and dropped**: counting from the asking itself,
plus how far the word begun on is behind the levers' word. Beside 40 busy
loops, the server, catching up, flew 2.6 s of steps between the two words
in less time than that, and her first words were placed 285 to 369 steps
off with nothing caught up.

**The change.**
- The server gains `--test-hold-giving STEPS`. As it gives a joining
  player her aircraft, it runs nothing for that many steps' time more, on
  every build, and says so. server_flags.cmake lists it.
- `--test-slip-at-join` no longer lets the giving's steps slip, a count no
  real server makes. Its scene catches up 351 steps now, past the twelve.
- glideslope_cli says its clocks' difference, first known, against the word
  it began on (`prediction begun: its clocks' difference, first known, N
  steps from the word it began on`).
- **The rule is held to its bound in a unit test, on a stated clock**:
  `a_joins_first_words_are_placed_within_the_bound_counted_from_her_levers_asked_and_not_from_her_stay_or_initiation`
  (test_state.cpp), which counts with `frontend::steps_owed_on_levers`, the
  CLI's own function. Every part of the bound is built at both its ends.
  It also builds the giving (0, 312 or 600 steps, caught up or let slip),
  unequal trips each way (12 or 60 out and back), a catch-up of 120 steps
  during the round trip, her stay begun 0 or 480 after the answer, and a
  word begun on 0 or 120 steps after the levers' word. That is 442,368
  combinations, built and counted. Every one is placed within **-12 to
  +7**, and all 20 placements from -12 to +7 are reached. Counted from her
  stay, every one is out of the bound. Counted from her initiation, every
  one whose giving was let slip is out (147,456). The clamp is reached: a
  round trip past sim::most_owed_at_a_join is flown only to it. **Not built,
  and so not claimed by the bound** (named in the test):
  - a server catching up or letting slip after the word she begins on (the
    loaded-server item);
  - a way out that changes between her asking and her input (the network's);
  - an asking answered after it was sent again (its own item).

  The bound's parts:
  - the server's answer goes out at the next twenty-fifth of a second, 0 to
    5 steps after it reads the asking, and it reads it up to a pass (≤ 1
    step) after it arrives: -6 to 0;
  - the levers' word read up to 4 steps late counts the trip long: -4;
  - the word begun on read up to 4 steps late leaves them uncounted: +4;
  - a step of rounding at each end of the trip, and in her clocks'
    difference: -2 to +2;
  - an input applied up to a server pass late: 0 to +1.
  Seen red with `steps_owed_on_levers` counting 30 steps short (0 of
  442,368 within) and one step long (441,984 within); each was reverted,
  and the test is green.
- **The scenes say the placement and hold no bound on it.**
  client_joins_s23_flaps_out.cmake takes `-DGIVING=N`. It says her clocks'
  difference, first known, against the word she began on, and the word
  that made it known. It also says what the server's clock gained on the
  wall's between those two words (`--test-say-owed`, new: each state
  update sent says the steps owed, those let slip, and its clock's lead on
  the wall's). Quiet, the placement was -4 to 0 in every run. Beside 40
  busy loops on 20 threads, it was off by up to 382 steps. Less the
  server's backlog at her word, it was -2 to 7 in 7 of 12 runs, and 44,
  119, -26 and -326 in the rest. Less what the server's clock gained by the
  word that made it known: -1, 2, 3, 14, 17, 46, 53, 98, 101, 119 and 169,
  in 11 runs (6 out); quiet, -4, -4 and -4. Neither model explains it, so no scene asserts the bound. The
  loaded-server plan item owns it. The scene still counts the server's
  single held giving and refuses any let slip at a join.
- The SLIPPING scene now asserts that her catch-up is at least the slip
  the server said it held at her join, plus twelve. Before, it asserted
  twelve or more, which the round trip alone now passes. Seen red with the
  server saying it held the join's slip but not holding it: 150 caught up
  where 212 were needed. A slip on the session's clock that falls between
  her asking and its answer would pass this alone; that was not seen.
- `--test-hold-giving` is refused when it is as long as `--timeout` or
  longer (`the_server_refuses_a_held_giving_as_long_as_its_timeout`):
  nothing is read while it holds, so every other client would be let go.
  At most 6,000 steps (50 s).
- Her asking is put on the paced clock `stepped_` counts by
  (`pacing_.would_be_at`), not the machine's.
- A new test,
  `a_client_joining_a_short_s23_whose_giving_is_held_five_seconds_begins_her_flaps_out_and_says_where_her_first_words_were_placed`
  (GIVING=600, port 25094). Its cost is estimated in the six tables at the
  unslipped scene's figure plus 5 s; macOS debug takes it as awaiting
  measurement. The timeout check's totals are unchanged: the same script,
  no new `--timeout`.

**Seen red, then green** (linux-debug, no display, the S.23 on final through
a 100 ms relay):
- Red, counted as before (from her stay): +24 steps, 0 caught up, with the
  giving held 600 steps and without.
- The initiation tried instead: -526 steps, 527 caught up, the server
  having let 527 steps of the held giving slip.
- Green, the first run: -1 step with the giving held 600 steps (582 let
  slip, 25 caught up), and -1 step without (25 caught up). Two more such
  runs read -5 and -2.
- **Every figure since, the round trip counted** (linux-debug):

  | Scene | Quiet: placed, caught up | 40 busy loops on 20 threads: placed, caught up |
  |---|---|---|
  | none held | 0, 24; -3, 27; -1, 26; -2, 27 | 308, 29; 51, 34; 152, 30; 0, 29; 2, 28; 342, 31; 224, 30; 41, 31; 258, 29; 112, 32; 256, 32; 382, 30; 247, 28; 279, 27; 8, 27; 100, 26; 373, 29; 191, 28; 74, 28; 122, 30; 32, 28 |
  | held 600 | -4, 28; 0, 25; -4, 29; -1, 25 | 1, 34; 22, 26; 249, 27; 2, 34; -8, 31; 244, 27; 212, 27; 8, 27; 299, 27; 368, 34; 203, 26; 24, 35; 340, 28 |
  | slipping | -418, 351; -418, 352; -418, 352 (slip of 200 held, 212 needed) | -317, 133; -250, 133; -172, 134 (slip of 100 held, 112 needed; all green) |

  Busy, the client caught up about a round trip every time, so its count
  is the same as when quiet. The rest is the server, behind real time.

**Still green**: the three S.23 join scenes, the server's flag tests, the
port and timeout checks, `compiles_clean_under_clang`.
