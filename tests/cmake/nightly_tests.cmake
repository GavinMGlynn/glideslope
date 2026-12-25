# The tests labelled nightly: run every night on main, on no pull request.
# (ci.yml: a pull request's ctest says -LE nightly.) A test is here when it
# failed on CI twice for the same cause that is not yet fixed; it comes out
# when the cause is fixed. tests/cmake/ci_shards.cmake fails unless the tests
# labelled nightly are exactly the ones named here, each with its reason and
# the CI runs that put it here.
#
# Each entry: "test name|reason|runs" (no semicolon in the text: it is a list).
set(NIGHTLY_TESTS
    "a_client_joining_an_f35b_mid_bank_predicts_her_from_the_servers_law_state|Her median prediction error past its 60 mm bound on Windows debug, her jet-borne law's state drifting from the server's on a busy runner (the Phase 12a item bringing the F-35B tests moved under the busy-machine item back)|windows-debug 41284303752 (64 mm), #298's 41397416052 (61 mm)"
    "a_predicting_f35b_whose_client_stops_three_seconds_between_flying_and_sending_is_placed_within_four_steps_travel|On a loaded runner the server's words are placed steps off: past four steps' travel (the Phase 12a item bringing the F-35B tests moved under the busy-machine item back)|ubuntu linux-debug 40575068951 (10 steps off), windows-clang 41009739851 (6.893 m across the stall against 5.51)"
    "a_client_asking_no_levers_joining_a_short_s23_counts_the_steps_owed_as_a_round_trip|Under a stall on a runner her first words were placed late past the scene's bound: +12 against -6..+6 and then +22 against the +12 a stall was given (2026-12-22). Cause not named: the count in her word was right both times. Returns once it passes seven nights in a row or its cause is named and fixed (the Phase 12a item)|ubuntu linux-debug 50910969335 (+12 after a 517 ms pass), 51000904047 (+22 after a 997 ms pass), and early once: windows-release 50918423515 (-7 on her own count)"
    "an_f35b_at_her_full_loading_has_a_stovl_law_on_both_ends_of_a_server_at_the_same_steps|On CI's macOS one word in about 1530 had her STOVL law on one end alone, outside what her selecting input allows: the prediction's once, the server's once (2026-12-19 and 12-20). Cause not named. Returns once it passes seven nights in a row or its cause is named and fixed (the Phase 12a item)|macos-debug 50479836396 (the prediction's alone 1), macos-release 50529959687 (the server's alone 1)"
    "an_https_get_follows_redirects_to_the_file|github.com answered its fetch of a raw file with 429 Too Many Requests on CI's macOS twice (2026-12-25): the runner's address throttled, not the client's redirect. Returns once it passes seven nights in a row or fetches its redirect from a host that does not throttle CI's runners (the Phase 12a item)|macos-release 51636671805 (429) and its rerun (429)"
    "a_client_asking_no_levers_joining_a_short_s23_whose_giving_is_held_five_seconds_counts_the_steps_owed_as_a_round_trip|Her first words placed past the scene's bound on CI twice (2026-12-24 and 12-25): -10 against -6..+6 and then +21 against the -6..+12 a stall of 562 ms was given. The plain join's failure with its giving held: cause not named. Returns once it passes seven nights in a row or its cause is named and fixed (the Phase 12a item)|windows-debug 51593746509 (-10), ubuntu linux-debug 51658676614 (+21 after a 562 ms pass)"
)
set(NIGHTLY_COUNT 6)
