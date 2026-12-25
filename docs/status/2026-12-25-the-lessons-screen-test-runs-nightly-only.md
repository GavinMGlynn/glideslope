# The lessons-screen test runs nightly only (2026-12-25)

`every_state_of_the_lessons_screen_is_drawn_and_reads_back_off_its_frame`
failed on CI three times for one cause, all on 2026-12-25 (UTC), so it is labelled nightly and named
in `tests/cmake/nightly_tests.cmake` (seven tests there now). Pull requests
no longer run it; main's runs and the nightly do.

## The failures

Each time, the debrief of her own flying, by the scripted pilot flying well
(`--test-lesson-pilot well`), said `HOLD THE BANK STEADY THROUGH THE TURN`
where the test wants `FLOWN TO THE BOOK: NOTHING TO DO DIFFERENTLY`. Every
other state of the screen read back as it should.

| Run | Job | PR |
|---|---|---|
| 51747370810 | windows-debug tests | #593 (first full run) |
| 51786050733 | ubuntu linux-debug tests 5/15 | #594 (draft) |
| 51786050733 | windows-debug tests 4/14 | #594 (draft) |

Neither PR touched the lessons, the scripted pilot or her flight: #593
moved a test's label, and #594 draws cloud drifting.

## What is known

On the development machine (Linux debug) it passed three runs in a row,
91 s each, on #594's head. The cause is not named. The likeliest is a
loaded runner holding the client between frames, so the scripted hands
come late and her bank wanders past what the debrief allows, but that is
not shown.

## Coming back

The Phase 12a item **The lessons-screen test comes back to pull requests**:
once it passes seven nights in a row, or its cause is named and fixed.
