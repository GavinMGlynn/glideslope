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
  her first words were placed 1 to 308 steps off (below). The server falls
  behind real time and catches up after the word she began on, and nothing
  counted at her join can know that. It has its own plan item.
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
- client_joins_s23_flaps_out.cmake takes `-DGIVING=N`. Without SLIPPING,
  it holds that figure within **-12 to +7 steps**, with the giving held or
  not. The bound is derived:
  - the server's answer goes out at the next twenty-fifth of a second, 0 to
    4.8 steps after it reads the asking, and it reads it up to a pass
    (≤ 1 step) after it arrives: -6 to 0;
  - this client reads each word up to a pass after it arrives (4 steps):
    the levers' word read late gives -4, the word begun on read late +4;
  - a step of rounding in each of two counts: -2 to +2;
  - the first estimate of the clocks' difference, an input applied up to
    a server pass late: 0 to +1.
  The scene also counts the server's single held giving, and refuses any
  let slip at a join.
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
  `a_client_joining_a_short_s23_whose_giving_takes_five_seconds_has_her_first_words_placed_within_twelve_steps_of_where_she_began`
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
  | none held | 0, 24; -3, 27; -1, 26 | 308, 29; 51, 34; 152, 30 (all red) |
  | held 600 | -4, 28; 0, 25; -4, 29 | 1, 34; 22, 26; 249, 27 (two red) |
  | slipping | -418, 351; -418, 352; -418, 352 (slip of 200 held, 212 needed) | -317, 133; -250, 133; -172, 134 (slip of 100 held, 112 needed; all green) |

  Quiet, every run is inside the bound. Busy, the client caught up about
  a round trip every time, so the count at her join is the same; the
  server, behind real time, then flies its backlog.

**Still green**: the three S.23 join scenes, the server's flag tests, the
port and timeout checks, `compiles_clean_under_clang`.
