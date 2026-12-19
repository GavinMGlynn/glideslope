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
at most, as before. **And bounded in steps by the mechanism**: each such
word may be no more steps after her law than the server's first step on
her selecting input, less the clocks' difference that word was placed by,
less her law's step - which is the steps it was sent late plus its trip
over that difference. The client says that bound for each word ("at
most"), taking the server's first step from the first word naming her
input (exact) or a later one (a bound: a later input's first step is after
hers), and says how late her input was sent. tests/cmake/stovl_law_by_step_check.cmake
reads the new line and fails a word past its bound, or one said without
one; everything else it holds is unchanged.

**Verified.**

- **The old red is CI's run 50482072587**, not re-run locally on the old
  code: with 40 ms of jitter at four seeds the old window was 3 or 4 steps
  and the words apart (one, a step after her law, in two runs) fell inside
  it.
- **Whether that run's words pass the new rule is inferred**: it did not
  print the server's newest input or the bound. It needs her input's trip
  at least 3 steps over the placing difference (4 steps against 1 sent
  late); locally through jitter it was 4 and 5 steps where sampled.
- **The new code through a relay with jitter** (`glideslope_impair
  --jitter`, the test's own script otherwise, short_takeoff, local
  linux-debug): green at seven runs. At 60 ms, seed 4, the word apart was 5
  steps after her law with a bound of 8, her input sent 0 steps late - and
  the run's own figures (sent late at most 1, 2 at worst) make the old
  window 3: the same figures as CI's failure, past the old window, within
  the new bound. Every word apart named input 148 or 149 against her 150.
- **Each rule seen red with a bug put in, then taken out**: the server's
  input condition inverted (`<` to `>=`) turned the 60 ms run red, "1 of
  them not before the server had flown her selecting input 150"; each
  word's bound put at 0 in a run's output (the rest unchanged, through
  the checker) turned it red, "2 steps after it, past the 0 the server's
  first step on her selecting input allows", and green as printed.
- ctest's five STOVL-law tests on linux-debug at the test's own 100 ms
  relay, and compiles_clean_under_clang: green. glideslope_cli builds on
  Windows (tools/windows_build.sh).

Nothing on the wire changed; the selftest hash does not move (the client
alone counts).
