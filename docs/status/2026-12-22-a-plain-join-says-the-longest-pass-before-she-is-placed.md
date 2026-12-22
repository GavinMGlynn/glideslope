### A plain join says the longest pass before she is placed, and a stall there is held to +12, 2026-12-22

Phase 12a: "A command-line client that never asks for her levers" (closed
2026-12-21 on its figures). A real CI failure, not under artificial load,
narrows how its bound is held; the join itself is not changed.

**The failure.** Job 157158456619 (Ubuntu linux-debug, tests 5/15, PR #584,
which changes test infrastructure only):
`a_client_asking_no_levers_joining_a_short_s23_counts_the_steps_owed_as_a_round_trip`
placed her first words +12 steps from the word she began on, outside the
scene's -6..+6. The count was right for her word: the server's, owing 19
steps, her round trip 26, 45 caught up. The machine's stalls said none, but
the client's longest frame was 517 ms, 516 of it counted its own CPU time,
about 2.1 s after her prediction began and before the word that first placed her
(66 words read before her clocks' difference could place them; 6 on a quiet
run). On a virtual machine a thread's CPU time counts the machine not running
it, so a stopped runner reads as the client's own.

**CI history since protocol 42** (#579 merged 2026-12-21 11:53): 18 runs, all
attempts, every failed test job read. This is the scene's only failure; the
other red test jobs were four infrastructure tests of #584's branch. The
2026-12-21 nightly (run 50924189499), still running when this was written,
has not failed this scene; it is red for others - the macOS network checks'
`prediction_interpolation_and_the_player_limit_hold_at_100_ms_...` and
`..._200_ms_...`, and the held-up-unevenly test on macOS and Windows - which
are not this item's.

**The cause, narrowed.** A stall of the client's alone does not move her:
built (a sleep in its loop between her word and her placement, not
committed), 300 ms and 500 ms, she was placed -1 both times - her inputs are
sampled from the step each was flown from, and the newest after the stall is
on time. So the +12s come with the machine stopped - server and relay with
her, which neither figure in her word can see - and the client's long pass is
its sign of it - likely, not shown: a whole-machine stop was not built
(stopping all three programs by hand was not run).

**What changed.**
- `glideslope_cli` says, with her clocks' difference first known, the longest
  pass between the word she began on and the word that first placed her,
  the machine's or its own ("the longest pass between them N ms").
- The client also says whether that pass was a stall, against the threshold
  it uses (`frontend::MachineStalls::from_s`, from `net::most_steps_held`:
  250 ms), and the threshold itself; the scene reads that rather than its
  own figure, so the two cannot part.
- The scene holds the late side to +12 where the client said a stall, and
  says why when it fails; otherwise -6..+6 as before. The early side is
  unchanged.

**The bound is the measured figure, and why it is 12 is not known.** Every
join placed past +6 so far came out at exactly +12, after passes of 292 ms
(2026-12-21's machine stall), 517 ms (CI) and 1,010 ms (below); a longer
pass, 1,463 ms, placed her +2, and the other stalled joins +4 or less. So
the size of the pass does not set the error, and +12 is held as measured,
as the owner decided for this item (2026-12-21).

**The blind spot.** Beside load, 16 of 20 joins had a pass of 250 ms or more,
so under load the scene mostly holds +12: a real late error of +7 to +12
under a stall would pass. Only a coarse error (the +20 bug, below) is shown
red at both bounds.

**Measured** (linux-debug, x86-64-v3, beside 20 busy loops, both plain
scenes ten times, 20 joins, all green): placed -1 to +4 in 19, **+12 in one**
(no giving, a 1,010 ms pass). A pass of 250 ms or more came before she was
placed in 16 of the 20 (285 to 1,463 ms); the four without one were placed
0 to +1. Quiet: 0 and -1, passes 16 and 32 ms.

**Seen red.** With her flying 20 steps late after her word (a deliberate bug:
the first 20 due steps skipped), quiet: placed +20, "outside -6..+6". With the
same bug under a built 500 ms stall: placed +20, "outside -6..+12, a stall".
Reverted. A first try that widened the late side by the stall's own steps
(+66 at 500 ms) passed that bug at +19, and was dropped for the measured +12.

**The stall path, run on purpose** after the client came to say the stall
itself (from the review of #585), quiet, with the same temporary 500 ms sleep
in the client's loop between her word and her placement: alone, the client
said "the longest pass between them 501 ms, a stall (a stall from 250 ms)",
and the scene held her to -6..+12, placed 0, green. With the sleep and the
20-step bug: the same "a stall", placed +19, red - "outside -6..+12, a stall:
her client's longest pass before she was placed 501 ms". Both reverted.

Traces: `scratchpad/plain-join-stall/` (`ci.log`, `busy/run*.log`).
