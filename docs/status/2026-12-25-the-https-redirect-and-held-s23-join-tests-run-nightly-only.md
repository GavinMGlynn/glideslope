### The HTTPS redirect test and the held S.23 join run nightly only, 2026-12-25

Phase 12a, two new items: "The HTTPS redirect test comes back to pull
requests" and "The S.23 join with her giving held five seconds comes back
to pull requests". Both move out of pull requests' runs under CLAUDE.md's
rule for a test that failed on CI twice for one cause not yet fixed. Found
on PR #591's full runs; nothing they test changes.

**The HTTPS redirect**, `an_https_get_follows_redirects_to_the_file`
(tests/unit/test_http.cpp), fetches the licence through github.com's
redirect to its raw host. On run 51636671805, macOS release tests 4/8, it
failed with "status 200 after the redirect, not 429", and the same when
that job was run again: github.com answered Too Many Requests, the runner's
address throttled. Its one failure before (run 50380039848, Windows debug,
WinHTTP 12002, a timeout) was another cause and is not counted.

**The held S.23 join**,
`a_client_asking_no_levers_joining_a_short_s23_whose_giving_is_held_five_seconds_counts_the_steps_owed_as_a_round_trip`
(client_joins_s23_flaps_out.cmake, PLAIN and GIVING=600): her first words
were placed -10 steps from the word she began on, outside -6..+6 (run
51593746509, Windows debug), and then +21, outside the -6..+12 a stall of
562 ms was given (run 51658676614, Ubuntu linux-debug). The plain join
without the held giving moved nightly for the same on 2026-12-22. It is a
command-line client's test, with no window and no terrain drawn: not
#591's terrain.

**Seen once, staying on pull requests:**
`every_twenty_first_lesson_from_14_is_demonstrated_in_the_window_client_then_flown_by_her_and_debriefed_on_her_own_flying`,
macOS release tests 5/8 of run 51658676614: the business-jet circuit's
handed-over frame read no lesson line at all where the client said it drew
"THE CIRCUIT IN A BUSINESS JET". The frame was not kept by the run. Linux
release here: three runs of it, all green.

**What changed.**
- tests/CMakeLists.txt: both tests labelled nightly.
- tests/cmake/nightly_tests.cmake: both named with their reasons and runs,
  and NIGHTLY_COUNT goes from 5 to 7.
- COMPLETION_PLAN.md: the two 12a items.

**Verification.** `ctest -L nightly -N` lists the seven named tests.
`every_preset_ci_deals_has_a_shard_test_of_its_own_and_every_test_job_deals_its_own_row`,
which holds that the tests labelled nightly are exactly those named, passes;
red with the redirect's entry taken out ("6 nightly tests expected; 5
named, 6 labelled"), and green again with it back.
