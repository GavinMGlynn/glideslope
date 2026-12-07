# A take-over's first correction of one step's flight is the clocks' (2026-12-08)

**The item** (Phase 12c, main's macOS release run 47711164639): the window
client taking over an AI's Learjet was put right by 0.880703 m at the first
word after, where the test's bound is 0.5 mm. Every lever was told and sent
right.

**The cause, as far as it is known.** The client places the server's words
by its estimate of the clocks' difference, in whole steps
(sim::ClockDifference). A take-over begins her by the estimate then, and the
first word after is placed by the estimate as it is when heard. Moved by one
step between the two, the correction is one step's flight. Built on purpose
(the estimate shifted after `Prediction::adopt`, linux-debug): one step up
0.893926 m, one down 0.893896 m, none 0.000024 m. **Inferred for the CI run,
not shown**: its log did not say the clocks' difference. Ten runs here
beside 40 busy loops on 20 cores did not move it (0.028 to 0.047 mm).

**What changed.** Nothing in how she is flown: an estimate that moves a step
is followed, and the correction hidden, as any other. The client now says
how many steps the clocks' difference moved from a take-over, or joining
again, to the first correction after it (sim::Prediction::placed_under).
client_take_over_stick.cmake's four tests fly again where it moved, three
flights the most, and fail, saying so, where it moved in all three; the
flight judged must have said it unmoved. The bounds are as they were, and
the size of the correction is never a reason to fly again.

**Verification.**

- The four take-over tests, linux-debug, the clocks unmoved in the first
  flight of each: first corrections 0.024 mm (`stick`), 0.024 mm
  (`unsaid`), 0.33 mm (test pilot), 25 mm (`asked`), each in its bound.
- **Built on purpose, not kept in the tree**: the estimate shifted a step
  after the take-over in the first flight alone, the test flew again and
  passed (0.024 mm); in every flight, it failed, "the clocks' difference
  moved across the take-over in each of 3 flights".
- **Seen red before the change**: shifted a step, 0.894 m against 0.5 mm.
