### The plain s23 join placed late under a stall runs nightly only, 2026-12-22

Phase 12a, a new item: "The plain s23 join placed late under a stall comes
back to pull requests". The test moves out of pull requests' runs under
CLAUDE.md's rule for a test that failed on CI twice for one cause not yet
fixed. Nothing in the join changes.

**The two failures**, both of
`a_client_asking_no_levers_joining_a_short_s23_counts_the_steps_owed_as_a_round_trip`,
both on Ubuntu linux-debug, both on pull requests that change test
infrastructure only:

| Run | PR | Longest pass before she was placed | Placed | Bound then |
| --- | --- | --- | --- | --- |
| 50910969335 (job 157158456619) | #584 | 517 ms | +12 | -6..+6 |
| 51000904047 (job 157456442853) | #586 | 997 ms, said a stall (from 250 ms) | +22 | -6..+12 under a stall |

In the second the count in her word was right: the server's, owing 376
steps, her round trip 25; her clocks' difference first known 22 steps from
the word she began on, 401 steps caught up. The first is read in
2026-12-22-a-plain-join-says-the-longest-pass-before-she-is-placed.md.

**One cause, taken as such.** The two failures broke different bounds
because #585 widened the bound between them. They are taken as one cause, not
shown to be: both placed her late, both after the longest pass of her join
(517 ms, 997 ms), and both with the count in her word right. That is what
#585 named as the sign of the machine stopping, and no other late join has
been seen.

**What it refutes.** That file held the late side to +12 because every join
placed past +6 had come out at exactly +12, whatever the pass's length. The
+22 is the first past it, so the error is not a fixed +12, and its cause is
still not named. Under the owner's decision of 2026-12-21 (no more
join-placement tails built under artificial load), the item is not worked
under load; it comes back when the nightly shows seven clean nights, or a
real failure there names the cause.

**What changed.**
- tests/CMakeLists.txt: the test is labelled nightly.
- tests/cmake/nightly_tests.cmake: it is named with its reason and the two
  runs; NIGHTLY_COUNT 3 to 4.
- COMPLETION_PLAN.md: the new 12a item; PROJECT_STATUS.md says so.

**Verification.** `ctest -R ci_shards` (whose check asserts that the tests
labelled nightly are exactly the ones named) passes, with 4 named and 4
labelled. `ctest -N -L "^nightly$"` lists the test, and a pull request's
`-LE "...nightly..."` leaves it out.
