# The held-up-unevenly test comes back to pull requests (2026-12-25)

`a_client_predicting_against_a_server_held_up_unevenly_every_second_is_within_a_metre_for_ninety_five_updates_in_a_hundred`
went nightly on 2026-11-21 for windows-release's 95th percentile past its
1 m bound (1,143 mm in run 40743161009, 3.3 m worst in 40673705998). Since
2026-12-14 a nightly job ran it five times on each of windows-release,
windows-clang and macos-release, to return it once seven nights in a row were
within bound on all three.

## What now works

- The test runs on pull requests again: its `nightly` label is gone and it is
  out of `tests/cmake/nightly_tests.cmake`, which names six tests now.
- The nightly's held-up-unevenly job and its `held_up_unevenly` dispatch
  input are removed: every full pull-request run now runs the test on those
  three presets (runs on main always did, as their `-LE` never left out
  `nightly`), and the nightly's Linux shards still repeat it five times a
  night.
- `partial_builds_build_the_leash.cmake` expects at least two partial builds
  in nightly.yml, not three: that job's build was the third.

## Verification

The nightly job, every run of 13 nightly runs from 2026-12-14 to 12-24, five
runs each on each preset, 65 runs a preset. Ten of the 13 are the scheduled
runs on main; three are dispatches (49284858204 and 50949774040 on branches,
49522563588 on main). The scheduled runs on main passed on all three seven
nights in a row, 2026-12-15 to 12-20 (49546890652, 49747232832, 49929852972,
50154841055, 50386196240, 50532949221, 50675302986), and so did 12-22, 12-23
and 12-24:

| preset | runs | 95th percentile, median | 95th, highest | worst error, highest |
|---|---|---|---|---|
| macos-release | 65 | 9 mm | 17 mm | 3,955 mm |
| windows-release | 65 | 10 mm | 15 mm | 2,701 mm |
| windows-clang | 65 | 10 mm | 13 mm | 2,415 mm |

The bound is the 95th percentile within 1,000 mm; the worst error is not
bounded by the test. Nightly 50924189499 (2026-12-21) failed the job on all
three, each run in 0.01 s, because the leash was not built
(2026-12-22-the-nightlys-partial-builds-build-the-leash.md); the test did not
run, so that night counts neither way.

Here, Linux debug: the test passed (30.3 s), and so did
`every_preset_ci_deals_has_a_shard_test_of_its_own_and_every_test_job_deals_its_own_row`
(the nightly label's count, 6 named and 6 labelled) and
`every_partial_build_a_workflow_makes_for_ctest_builds_the_leash_too`.

## Also: seen once on this pull request's first full run

Run 51747370810, which changed no code, was red in two tests, each seen failing
for the first time; both stay on pull requests, and a second failure for the
same cause moves them:

- `an_f35b_at_her_vertical_landing_loading_has_a_stovl_law_on_both_ends_of_a_server_at_the_same_steps`,
  windows-clang: held alike at 1,524 of 1,525 words, the server's law alone at
  1, not within what the server's first step on her selecting input 150
  allows. The same signature as the full-loading test that runs nightly only
  (2026-12-22-the-f35bs-full-loading-law-test-runs-nightly-only.md), at
  another loading and on another platform.
- `every_state_of_the_lessons_screen_is_drawn_and_reads_back_off_its_frame`,
  Windows debug: the debriefed screen read back without its line "FLOWN TO THE
  BOOK: NOTHING TO DO DIFFERENTLY", the rest of it as drawn. Like the lesson
  line read back missing on macOS on #591's run (seen once), in another test.

The next full run (51759781200) passed both of those, and was red in a third,
seen failing for the first time, which stays on pull requests too:

- `quitting_the_flight_while_its_weather_refresh_is_answered_429_ends_it_within_2_s_of_a_quit_without_one_on_vulkan`,
  Ubuntu debug: the quit during the refused refresh ended 3,005 ms after it
  quit, the control without one 774 ms; 2,231 ms apart against 2,000. The stub
  had answered the refresh 429, as it should.

Main's own run of #592 (51737185968) failed only
`an_https_get_follows_redirects_to_the_file` on macOS debug, its 429: it runs
nightly only, and runs on main run the nightly tests too. The Metal memory
test passed there.
