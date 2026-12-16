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
- The asking counted from is the newest sent before the levers came. One
  sent again (once a second) just before the answer to an older one arrives
  would make the count short by up to the time between them. Not built.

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
A client can only place a server word if it has a one-way message the
server answers. The initiation is answered only after the giving. Her
`WATCH`, the request for her levers, comes after the giving, and the server
answers it with the word she begins on. So she counts from the `WATCH`: the
steps of her stay since she sent it, plus how far the word begun on is
behind the word that said the levers. That is capped at
sim::most_owed_at_a_join and flown on what the server holds her on, as the
law path flies (Predicting::start, `from_levers`). No protocol change.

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
  it holds that figure within 6 steps (the 5 between the server's words,
  and one for rounding), with the giving held or not. It counts the
  server's single held giving, and refuses any let slip at a join.
- A new test,
  `a_client_joining_a_short_s23_whose_giving_takes_five_seconds_has_her_first_words_placed_within_six_steps_of_where_she_began`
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
- Green: -1 step with the giving held 600 steps (582 let slip, 25 caught
  up), and -1 step without (25 caught up).

**Still green**: the three S.23 join scenes, the server's flag tests, the
port and timeout checks, `compiles_clean_under_clang`.
