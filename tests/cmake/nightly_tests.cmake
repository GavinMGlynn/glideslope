# The tests labelled nightly: run every night on main, on no pull request.
# (ci.yml: a pull request's ctest says -LE nightly.) A test is here when it
# failed on CI twice for the same cause that is not yet fixed; it comes out
# when the cause is fixed. tests/cmake/ci_shards.cmake fails unless the tests
# labelled nightly are exactly the ones named here, each with its reason and
# the CI runs that put it here.
#
# Each entry: "test name|reason|runs" (no semicolon in the text: it is a list).
set(NIGHTLY_TESTS
    "a_client_predicting_against_a_server_held_up_unevenly_every_second_is_within_a_metre_for_ninety_five_updates_in_a_hundred|On Windows its 95th percentile went past its 1 m bound, cause not shown fixed: the clocks' difference held (2026-11-22) left its Windows debug figures as they were. Returns once windows-release, windows-clang and macOS run it within bound for seven nights (the Phase 12a item that adds them to the nightly)|windows-release 40743161009 (1,143 mm), 40673705998 (3.3 m worst)"
    "a_client_joining_an_f35b_mid_bank_predicts_her_from_the_servers_law_state|Her median prediction error past its 60 mm bound on Windows debug, her jet-borne law's state drifting from the server's on a busy runner (the Phase 12a item bringing the F-35B tests moved under the busy-machine item back)|windows-debug 41284303752 (64 mm), #298's 41397416052 (61 mm)"
    "the_client_with_the_window_joining_an_f35b_on_her_key_braked_with_her_selector_off_flies_the_brakes_and_selector_the_server_holds|On linux-release the server wrecks her about 17 s in after she is given in stage 1 and begins her again 12.5 km off, and her pitch compared across that is 30 to 47 degrees out (the Phase 12a item keeping her off the ground in the windowed braked scene)|ubuntu linux-release 49537069093 (47.3 degrees), main's scheduled 49539591769, ubuntu and rocky 9 linux-release 49564717231 (32.2 degrees)"
    "a_predicting_f35b_whose_client_stops_three_seconds_between_flying_and_sending_is_placed_within_four_steps_travel|On a loaded runner the server's words are placed steps off: past four steps' travel (the Phase 12a item bringing the F-35B tests moved under the busy-machine item back)|ubuntu linux-debug 40575068951 (10 steps off), windows-clang 41009739851 (6.893 m across the stall against 5.51)"
)
set(NIGHTLY_COUNT 4)
