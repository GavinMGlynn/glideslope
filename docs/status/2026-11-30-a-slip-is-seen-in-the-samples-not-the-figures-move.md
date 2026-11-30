### A slip is seen in the samples, not in the figure's move, 2026-11-30

**What was wrong.** The slipped STOVL selector test
(`a_players_stovl_selector_through_a_server_that_slips_is_held_to_measured_bounds_after_each_slip`)
failed on #450's windows-release (run 46336898804), which touched only two
gear tests: "the server let slips of up to 20 steps go, and the client's
clocks' difference moved at most 14 steps at once, under 15". Every other
bound in that run held, the worst error after a slip 13.6 m against 28 m.
It was the first failure of this check on CI: the logs of every failed run
since it landed (2026-11-25, 42 runs) were searched and none had it, so it
stays on pull requests (CLAUDE.md: twice for one cause moves a test to the
nightly).

**Why the check only sometimes tested its rule.** Its rule is that the
server's 20-step slips reached the client. It read that from how far the
clocks' difference moved at once. Replayed over a run's samples here:
each slip drops the samples by the whole slip in one word, and then they
climb a step every few words, because the client's pace steers its clock
back. The held figure (`sim::ClockDifference`, the owner's choice of
2026-11-22, unchanged) is lowered only once ten of its window are below it,
to the tenth-least. By then the pace has steered for ten words, so the
figure moves by the slip less that recovery: 17, 18 and 19 for the three
20-step slips of one run here, 14 on CI's Windows. How far it moves at once
depends on how fast the pace has steered, not on whether the slip came.

**The fix.** `frontend::AfterASlip::sampled` takes each word's sample while
the figure is settled and keeps the most the samples fell from the least of
ten words to the least of the ten after. Ten is the same number the figure
waits for. It clears when the prediction is let go of, and takes nothing
before the figure has settled. That is the slip as the client got it. The
client says it on the after-a-slip line ("moved at most N steps at once and
its samples M"). The slipped run holds M to 18 or more. That is 20 less
two, Windows' known two-step spread, and above the 14 to 16 that 15-step
slips drop. The figure's code is unchanged.

**Why 18, from the drop's definition.** A sample is the clocks' difference
plus how late its input was, and that lateness is never negative. So the
least sample of the ten words before a slip is at least the difference D.
The least of the ten after is at most D - S plus the least lateness in those
ten words. Windows' known spread keeps that lateness within two steps. A
slip of S steps therefore drops S - 2 or more: 18 for 20. A 15-step slip
drops at most 15 + 2 = 17, under the floor. The local figures fit that:
20 to 21 for 20-step slips, 14 to 16 for 15-step ones.

**And the client followed.** A drop in the samples proves the slip arrived.
It does not prove the client moved with it: the drop is 20 even when the
figure never moves. So the figure's move at once is held to 10 or more.
That is the slip less a recovery of 10 steps in ten words. On CI's Windows
the recovery was about 6 (moved 14). Both figures go into the test's
`figures.txt`, which CI prints whether the test passes or not, so every
platform's drop is on record.

**Verification.**
- `a_slip_drops_the_clocks_difference_samples_by_the_whole_slip_though_the_figure_moves_less`
  (`tests/unit/test_machine_stalls.cpp`). A 20-step slip goes through a
  real `sim::ClockDifference` at every one of the 21 places it can fall
  among the samples, with the samples after it climbing a step every two
  words. The samples fall 20 every time, and the figure moves less at once.
  It also checks that nothing is taken before settling and that a
  prediction let go of clears what was taken. Seen red with the drop taken
  to the highest sample after the slip ("fell 20, not 15"), then reverted.
- The slipped run, idle here, passed three times. The samples fell 21 in
  each, and the figure moved 19, 19 and 18 at once. One earlier run's
  replay gave drops of 21, 20 and 20 for its 20-step slips and 14 to 16
  for its 15-step ones.
  Seen red with the server's slips capped at 15 (`--test-slip 8 15`):
  "fell at most 16 steps across one, under 18". Then reverted.
- The figure floor was seen red with a planted figure that never lowers
  (`sim::ClockDifference` asking for 1,000 samples below): "the client's
  samples fell 21 steps across a slip, and its clocks' difference moved at
  most 0 at once, under 10". Then reverted, and it passed with 21 and 19.
- A drop taken to the highest sample after the slip passes the slipped run
  (19). A sliding window finds ten early words still at the bottom. That
  bug is the unit test's to catch, and it does.
