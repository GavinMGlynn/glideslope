### A joiner is not let go for the server's own giving, 2026-12-20

Phase 12a, "The F-35B rejoin scene's worst prediction error beside load".
Closed. Both scenes are green in six runs each beside 40 busy loops on 20
threads (Linux debug). The S.23's giving is held once in every run. The
F-35B's worst error goes past 5.6 m only after a slip the server says it
made, and the bound there is stated.

**What is still not true first.**
- **The words after a slip are still off.** The client places them by a
  held clocks' difference (the owner's choice, 2026-11-22). Their error is
  the steps of the slip times her speed, and is now bounded, not removed:
  6.15 m at worst here, after a slip of 9 steps.
- **Other clients beside a long giving.** The server still reads nothing
  while it gives an aircraft. With more than one player, a hold as long as
  `--timeout` is still refused: the 512-datagram cap on a pass can
  leave another client unread.

**The S.23: cause and fix.** The server counted a joining client's silence
from the pass that read her initiation. Her giving (her terrain loaded) took
27 s in a debug build beside 40 busy loops, and the giving test holds it 5 s
more. The timeout check in that same pass then found 30.6 to 31.5 s of
"silence" against `--timeout 30` and let her go
(`let go ... after 30.9 s of silence`, the old loaded logs). Her client
joined again and was given her a second time, so the giving was held twice.
She can say nothing until she is answered, so her silence now counts from
the answer: `last_heard_s` is the reading's time plus how long `take()` took
to reach the answer.

- **The test.** The S.23 giving scene now runs with `-DSHORT_TIMEOUT=ON` (4 s) and
  `--players 1`: its 5 s hold is past the timeout on every build. It fails
  on any client let go for silence, and on the giving held more than once.
  `--test-hold-giving` at or past `--timeout` is now taken with one player
  (`the_server_takes_a_held_giving_past_its_timeout_with_one_player`) and
  refused as before with more than one.
- **Seen red** with the line reverted, quiet: 55 let-gos (`after 7.8 s of
  silence`), her client never flew. Ended by hand at 730 s.
- **Beside 40 busy loops, six of six green.** Given once, nobody let go.
  Placed 7, 2, 3, 9, 5 and 25 steps off, unbounded in this scene as before
  (the plain-predict and loaded-placement items).

**The F-35B rejoin: cause and bound.** In the 20.1 m run of 2026-12-18 her
client counted every word over 0.064 m as after a slip (frontend::AfterASlip:
placed up to 32 steps off, its clocks' difference moved 28 at once). Off
her path, the worst error was 0.047 m: the error lay along the path, from
when each word was placed, not from how she was flown. The server now says
its slips in this scene (`--test-say-slipped`). Where it says one after the
law B began on, the words her client counts as after a slip are held to
5.6 m plus 0.6 m (one step at 140 kt) for each step of the largest slip, and
every other word to 5.6 m. With no slip said, every word is held to 5.6 m,
as before. The join, lost and rejoin scenes share it, and each writes its
slips and both worsts to figures.txt.

| Beside 40 busy loops, rejoin | slips said after her law (largest) | after a slip: words, worst | the rest: worst | worst | first known |
|---|---|---|---|---|---|
| 1 | 11 (9 steps) | 71, 6.152 m | 0.665 m | 6.152 m | 0 |
| 2 | 13 (12 steps) | 169, 3.000 m | 0.058 m | 3.000 m | 0 |
| 3 | 0 | 68, 2.524 m | 0.019 m | 2.524 m | 3 |
| 4 | 0 | 0 | 0.632 m | 0.632 m | 0 |
| 5 | 0 | 0 | 0.007 m | 0.007 m | 1 |
| 6 | 0 | 0 | 0.016 m | 0.016 m | 0 |

Run 1 fails the old 5.6 m and passes the stated 11.0 m.

**Again on top of #574** (protocol 41, rebased onto main 79d2441e).
Quiet: all 13 tests of both scripts and of the window's F-35B joins are
green, #574's held-giving F-35B scene among them (no slip said, 4 mm).
Beside 40 busy loops, six of six of each are green. The rejoin's worst was
1.257, 0.012, 3.273, 0.632, 4.292 and 1.323 m. One slip was said after her
law (2 steps, run 3), and the rest's worst was 0.799 m. The S.23 was given
once in every run with nobody let go, and was placed 6, 1, 4, 26, 3 and -16
steps off. Quiet: join and
rejoin each said no slip, the worst 6 and 4 mm.

**Not needed: web searches.** The cause was found in the server's own logs
and fixed, so nothing was declared blocked.
