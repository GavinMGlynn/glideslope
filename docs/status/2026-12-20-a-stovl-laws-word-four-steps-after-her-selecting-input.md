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

**The change: allowed by the mechanism, not a window.** glideslope_cli now
keeps, for each word where her prediction alone held a law, the newest
input the server's word says it applied, and a word is allowed only when it
is after her prediction made its law and before the server had flown her
selecting input - the server's newest input older than it. Two such words
at most, as before. It also says her selecting input's own sample, from the
first word that sampled it: how late it was sent, and its trip's steps over
the difference that word was placed by. tests/cmake/stovl_law_by_step_check.cmake
reads the new line; everything else it holds is unchanged.

**Verified.**

- A relay adding up to 60 or 100 ms of jitter each way
  (`glideslope_impair --jitter`, the test's own script otherwise, at her
  short_takeoff loading, local linux-debug): green at four seeds. Her
  selecting input's trip was 5 steps over the difference its word was
  placed by at 100 ms (seed 2) and 4 at 60 ms (seed 4), against the paced
  clock's 3 at worst in both - the mechanism above, the trip larger than
  the window counted. The word apart in each run (3, 2 and 2 steps after
  her law) was before the server had flown her selecting input, its word
  naming input 149 or 148 against her 150.
- Not reproduced red on the old code: with 40 ms of jitter at four seeds
  the old window was 3 or 4 steps, and the words apart (one, a step after
  her law, in two of the runs) fell inside it; a word must fall in the
  step or two the window misses, which at 25 words a second is chance.
  The red is CI's run 50482072587.
- Deliberate bug: the condition inverted (`<` turned to `>=`, a word allowed
  only once the server had flown her selecting input) turns the jitter run
  (60 ms, seed 4) red - "1 of them not before the server had flown her
  selecting input 150"; reverted.
- ctest's five STOVL-law tests on linux-debug at the test's own 100 ms
  relay: green.

Nothing on the wire changed; the selftest hash does not move (the client
alone counts).
