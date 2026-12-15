### The windowed client joining an F-35B mid-flight on her key, measured, 2026-12-14

Phase 12a, "The windowed client joining an F-35B mid-flight on her key is
measured". Closed. The windowed client's lost-datagram join scene is now
under test. Run beside 14 busy loops, it flies the server's held levers
lever by lever, and her pitch stays within 0.029 to 0.035 degrees of the
server's.

**What is still not true first.**
- **Her first input's brakes and selector are still the client's own.**
  Her brakes are the person's, and her selector is worked out from
  `LAW_STATE`. Her held brakes and selector are told (protocol 36, #546),
  and the steps owed are flown on them (see "On #546" below). The plan
  item "The windowed client joining an F-35B on her key flies the brakes
  and selector it is told" stays open for her first input.
- **The steps owed are counted from when the session was made**, on this
  client's clock. The server counts from when it gave her, so a little
  is still short: the clocks' difference, first known, was 71 to 90
  steps from the law's under load, where it was 707 to 1,032. A tail is
  added to the plan for it.

**The test.**
`the_client_with_the_window_joining_an_f35b_mid_bank_with_the_first_datagrams_lost_flies_her_on_the_servers_held_levers_and_pitch`
uses client_stovl_join.cmake with `-DSCENE=lost`.
- Impair drops the first six sealed datagrams to B. B flies to its tick
  3,600.
- B's first input after joining must equal, lever by lever, the twelve
  levers the server says it held her on, with her selector at 1.
- B must have flown more than zero steps on them before that input.
- Her pitch must stay within half a degree over at least 600 updates
  compared since B began on her law. There were 712 to 716.

**Three causes, found in turn.**
1. **The window took her levers from a `WATCH`, not from `GIVEN_STATE`.**
   The `WATCH` gives her model's levers, which her law writes. With main's
   client, B's first input flew elevator 0.40 to 0.42 and throttle 0.18 to
   0.48. The server held her on 0 and 0.70, with the selector off. Now,
   under her law, B takes `GIVEN_STATE`'s levers, and her selector from
   `LAW_STATE` (`frontend::selector_told`).
2. **The window never flew the steps between her law's step and its own
   start.** Under load those were 707 to 1,032 steps, the time it took to
   build her flight. Now, just before its loop's clock starts, the window
   flies them on the held levers (`Flight::fly_held_on_law`). The count is
   the time since its session was made, less the `steps_into_input` her
   law was told at (`frontend::steps_owed_on_law`, shared with the
   command-line client).
3. **Her law was thrown away.** The window put the held levers on her
   (`held_by_server`) after the law was put on her. Her prediction's
   controller, made then from those levers, replaced the controller that
   held the law. Now, under a law, the held levers go on first, as the
   command-line client does it. Joins without a law keep main's order.

The held controls, the levers with her selector rounded as the wire rounds
them, are now one function both clients use (`frontend::held_on_law`).

**Her pitch is measured from every start on a law.** `Flight::adopt` now
begins it whenever a law is put on her, not only in `adopt_to_now`. So it
also begins on the joined-again path, where no steps are owed and none
are flown.

**Figures.** Linux debug, no display, 14 busy loops on 20 threads, five
runs each:

| Variant | Levers | Pitch, degrees | Median |
|---|---|---|---|
| main's client | 5 of 5 red | 0.491, 0.449, 0.214, 0.494, 0.253 | 83 to 92 mm |
| cause 1 fixed | equal | 1.349, 1.505, 1.249, 1.546, 1.194 | 190 to 223 mm |
| causes 1 and 2 fixed | equal | 2.003, 1.932, 1.983, 1.915, 1.959 | 205 to 228 mm |
| all three fixed | equal | 0.026, 0.032, 0.029, 0.030, 0.026 (5 of 5 green) | 23 to 34 mm |
| all three, cause 2's flying reverted | equal | 1.093, 1.012, 1.532, 1.203, 1.018 (5 of 5 red) | 178 to 185 mm |

**Seen red.** Main's client is red on the levers in 5 runs of 5. With
the steps' flying reverted (none flown, the count still worked out),
the scene was red in 5 runs of 5 on pitch, and the clocks' difference,
first known, was 707 to 946 steps from the law's. The
revert was then undone, and the scene was green again (above).

**From the review of #547.**
- **The steps owed are capped at four times the steps a client keeps**,
  1,920 (16 s), not at a minute. The review asked for the command-line
  client's cap, 480, but that cap is red: under load 707 to 1,032 steps
  are owed, and capped at 480 her pitch was 0.501, 2.002, 0.023, 1.801
  and 0.244 degrees, so 3 runs of 5 were red. With 1,920: 0.032, 0.031,
  0.037, 0.024 and 0.026, 5 of 5 green. Flying 704 to 1,035 steps took
  417 to 810 ms, which the window now says.
- **The test holds the levers flown on the steps owed**, as the window
  says it flew them, lever by lever and selector, beside its first input.
  - **Seen red**, with those steps flown on the levers without her law's
    selector (`held_as_told`): "B flew the 677 steps owed on ... selector
    0 where the server held her on ..., selector 1". Her pitch, 0.450
    degrees, would have passed alone.
  - The revert was then undone.

**On #546** (protocol 36, `GIVEN_STATE` says her brakes and selector).
- The steps owed are flown on her held brakes and selector as
  `GIVEN_STATE` tells them. The shared `frontend::held_on_law` takes them
  now, and the command-line client flies #546's brakes and selector
  through it.
- The window says them, and the test holds them, with her levers, to the
  server's whole line.
- After the rebase, 46 tests are green: every command-line join scene, #546's
  braked and heavy-selector ones among them, the window's join and
  take-over tests, Clang, and the shard checks. The scene, five runs
  under load: pitch within 0.029, 0.035, 0.030, 0.034 and 0.035 degrees,
  786 to 957 steps owed flown in 424 to 765 ms.
- Her first input's brakes are still the person's, and its selector is
  still worked out from `LAW_STATE`. That is the plan's item "The windowed
  client joining an F-35B on her key flies the brakes and selector it is
  told", still open.

**Verification** (Linux debug, no display, under the heavy lock):
- The scene, five runs under load: all green (above).
- 43 neighbouring tests, all green, with the fix restored after the revert:
  - every windowed join and take-over test, the C172P flaps take-over among them;
  - both command-line join scenes, and the window's idle join scene;
  - the three compiles-clean-under-clang tests, every shard check, and the
    test-ports check.

**Cost.** Estimated, not measured: the command-line lost scene's figure
and a fifth more on every table (146 s on Linux debug). Locally it took
133 to 138 s loaded, and 190 s idle.
