### A STOVL law's word four steps after her selecting input, 2026-12-20

Phase 12a tail, from CI run 50482072587 (windows-clang tests 1/7 and
windows-debug tests 1/14): at her short_takeoff and vertical_landing
loadings, one word each had her prediction's STOVL law alone four steps
after it made the law, where the window allowed three - an input sent at
most one step late plus the paced clock's two steps at worst.

**The cause: her selecting input's trip.** The server makes her law on the
step it first flies her selecting input, and it flies an input when it has
it. Where her prediction made its law at step L, the input left at
L + (steps sent late), and reached the server its sample's difference
later; a word is placed by the clocks' difference, the least of the
window's samples. So the server's law, placed on her client's steps, is at
L + sent late + (her selecting input's sample less the difference the word
was placed by) - its trip over the quickest of the window. The window
counted the first and, in place of the second, how far the estimate had
moved (`Pacing::worst_off`), which is not the same thing: a single input's
trip slower than the window's quickest by more than the estimate ever
moved - Windows' timer and scheduling - puts the server's law further out.
The other two possibilities named were ruled out: both ends make her law
on the same input (the server's "STOVL law made at step" and the client's
"law made with input", 2026-12-19's status), and `worst_off` only grows
while a prediction lasts, so the figure said at the end is no smaller than
it was at the word.

**The change: allowed by the mechanism's bound, not a window.** A word
where her prediction alone held a law is allowed only if it is after her
prediction made its law and no more steps after it than the server's first
step on her selecting input allows: that step, less the clocks' difference
the word was placed by, less her law's step - which is the steps it was
sent late plus its trip over that difference. Two such words at most, as
before. The client says that bound for each word ("at most") and the
server's newest input, taking the server's first step from the first word
naming her input (exact) or a later one (a bound: a later input's first
step is after hers), and says how late her input was sent.
tests/cmake/stovl_law_by_step_check.cmake reads the new line, holds every
word after her law to its bound itself, and fails one past it, one said
without one, or a count other than the client's; everything else it holds
is unchanged.

**Not by the input a word names as applied** (as #570 first had it): once
a pass of steps is done, the server applies the input due by its next step
(`apply_due` after the loop, frontend/server/main.cpp) - its
`last_input_applied`, with `steps_into_input` nought - and only then sends
its words. A word at that step names her selecting input though none of it
has been flown and her law is not yet made. That is the word's meaning, not
a fault: the client places it from that input's first step, which is the
word's own. #570's full run (50507268490) failed eight tests on Windows and
macOS that way, every word naming input 150 sitting at exactly its bound.

**Verified.**

- **Run 50507268490's words** (jobs 155845284033, 155845283876,
  155845284018, 155845283911, 155845283825, 155845283875, 155844582292,
  155844582205): all nine words apart in the eight failed tests are within
  their bound - eight naming input 150 at exactly it (1, 2, 2, 2, 3, 3, 5
  and 5 steps), one naming 149 at 1 of 5.
- **Run 50482072587's words** (the first failure, 4 steps after her law):
  inferred to be within it, not shown - that run did not print the bound;
  it needs her input's trip at least 3 steps over the placing difference
  (4 against 1 sent late). The old code was not re-run red locally: with 40
  ms of jitter at four seeds its window of 3 or 4 steps held the one word
  apart there was.
- **The new code through a relay with jitter** (`glideslope_impair
  --jitter`, the test's own script otherwise, short_takeoff, local
  linux-debug): green. At 60 ms, seed 4, a word 5 steps after her law had a
  bound of 8, the run's own figures (sent late at most 1, 2 at worst)
  making the old window 3 - CI's figures - and at 100 ms, seed 3, a word 5
  steps after it a bound of 9.
- **Red with the bound broken**: each word's bound put at 0 in that run's
  output, the rest unchanged, through the checker - red, "5 steps after
  it, past the 0 the server's first step on her selecting input allows";
  as printed, green; with its word made input 150 at exactly its bound,
  as CI's were, green.
- ctest's five STOVL-law tests on linux-debug at the test's own 100 ms
  relay, and compiles_clean_under_clang: green. glideslope_cli builds on
  Windows (tools/windows_build.sh).

Nothing on the wire changed; the selftest hash does not move (the client
alone counts).
