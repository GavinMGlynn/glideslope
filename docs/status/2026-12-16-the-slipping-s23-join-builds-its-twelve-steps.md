### The slipping S.23 join builds its twelve steps caught up, 2026-12-16

Phase 12a, "The slipping S.23 join does not build its twelve steps".
Closed.

**What is still not true first.**
- **The scene tests the catch-up rule on a count no real server makes.**
  `--test-slip-at-join` discards the steps owed while she is given her
  aircraft. A real server counts them (next point), so until the plan item
  "A join's giving is counted before her client's clock begins" lands, the
  scene's twelve-step catch-up is a property of the test server's count, not
  of what a real join does.
- **Only a join that asks for her levers is slipped at.** The slip at a join
  is held as the client first asks for her own aircraft's levers (`WATCH`),
  as every client beginning on them does (`--from-held`, `--stovl-at-once`,
  the window). A client that never asks gets the giving's steps let slip and
  no slip of its own. A turn on final given later, while she waited, gets
  neither.
- **A real server still counts the time giving her took.** Her terrain is
  loaded as she is given her place on final, and the steps owed for that
  time are caught up and counted into her first input's steps
  (`steps_into_input`) before her client's clock has begun: 281 steps more
  than the client had flown, here, in a debug build. Her client then catches
  up nothing, and begins about a one-way trip behind until the next word
  puts her right, on every join to every server. Only the test option lets
  those steps slip. It is the plan item named above, not fixed here.

**What was wrong.** The catch-up at her beginning is her client's steps
since its session began, less the steps the server says it has flown her
since she was given her aircraft. Two things set it, and the scene built
neither:
- the slips on the session's clock (`--test-slip 0.5 200`) fell wherever
  they fell. A client quick to build her began on the first word, before
  any slip since joining: 9 caught up on macOS release (run 49664532664),
  137 here where the build was slower;
- the time giving her the aircraft took counts against it. Holding a slip
  of 50 steps at her `WATCH` alone (the first attempt) still caught up 0,
  because the giving's 2.6 s (326 steps owed) outweighed it.

**The change.**
- The server gains `--test-slip-at-join`. With `--test-slip`, it lets the
  steps owed for the time giving a joining player her aircraft took slip.
  When she first asks for her own aircraft's levers, it holds one of
  `--test-slip`'s slips in the same pass, before any word with them is
  sent. Both are said on the error stream. Without `--test-slip` it is
  refused, as `--lose-goodbyes` is without its drop
  (the_server_refuses_a_slip_at_each_join_without_slips). server_flags.cmake
  lists it.
- client_joins_s23_flaps_out.cmake's SLIPPING scene uses it, and counts the
  server's "held up to slip N steps at a player's join" lines: exactly one,
  for her one join. It also requires the "let N steps owed for giving a
  player her aircraft slip" line exactly once, with N above nought (from the
  review of #554). It still requires twelve or more caught up. A new
  `-DAFTER=` sets the client's wait before joining (default 1 s), for runs
  by hand.

**Seen red, then green** (linux-debug, no display, figures from the
client's "prediction begun" line). To make the early begin happen on
purpose, the scene was run with the clock's slips 5 s apart
(`--test-slip 5 200`), so none falls between her join and her beginning:
- **Red, the slip left to the clock**: 0 caught up joining 1 s after the
  server started, and 0 joining 6 s after. The first clock slip came at
  5.00 s, after she had begun. With the committed 0.5 s clock and no join
  option, one run caught up 33, green only because a clock slip happened to
  fall in between. That is the hoping the item is about.
- **Green, the same 5 s clock with `--test-slip-at-join`**: 49 caught up
  joining at 1 s (324 giving steps let slip, a slip of 50 held at 1.21 s),
  and 99 joining at 6 s (322 let slip, a slip of 100 at 5.81 s). Beside 14
  busy loops on 20 threads it caught up 47 (420 let slip).
- **The committed scene** (0.5 s clock and the join option): 99 caught up
  joining at 1 s, 149 at 6 s, and 249 beside 14 busy loops, each with
  exactly one slip held at her join. Her flaps were begun and kept within
  the thousandth every time.

**Still green** (linux-debug, one run each): both S.23 join scenes, the four
window S.23 flap swaps and rejoin, the five held-up and slipping server
tests, the new refusal, and the server's three flag tests
(16 of 16). The CI shard tests and `compiles_clean_under_clang` too.
