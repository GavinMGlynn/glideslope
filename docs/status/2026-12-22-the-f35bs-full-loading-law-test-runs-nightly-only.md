### The F-35B's both-ends law test at her full loading runs nightly only, and the s23 join's record is completed, 2026-12-22

Phase 12a, a new item: "The F-35B's STOVL law on both ends at her full
loading comes back to pull requests". The test moves out of pull requests'
runs under CLAUDE.md's rule for a test that failed on CI twice for one cause
not yet fixed. Nothing in the law or the prediction changes.

**How it was found.** Main's own CI runs since 2026-12-14 were read, every
failed job, 52 runs, 9 of them red. Each pull request had passed its own run
before it merged, so these are failures seen only after merging:

| Run | Job | Failure | Kind |
| --- | --- | --- | --- |
| 51000423753 | macOS debug build | submodule clone reset by peer | infrastructure |
| 49799149110 | Windows debug build | rc.exe could not open a temporary file | infrastructure |
| 50380039848 | Windows clang tests 4/7 | checkout exit 128 | infrastructure |
| 50380039848 | Windows debug tests 13/14 | `an_https_get_follows_redirects_to_the_file`: WinHTTP 12002 fetching github.com | infrastructure (network) |
| 50479836396 | macOS debug tests 12/13 | the F-35B full-loading test, below | real |
| 50529959687 | macOS release tests 7/8 | the F-35B full-loading test, below | real |
| 50918423515 | Windows release tests 2/8 | the plain s23 join, -7 against -6..+6 | real |
| 50282525071 | macOS debug tests 5/13 | `a_client_slower_to_prepare_than_the_servers_timeout_is_not_let_go_and_seeds_its_law_as_the_server_does`: the prediction made her law on input 2, not 1 | real, seen once |
| 49925498234 | macOS release tests 6/7 | `a_players_f22a_untouched_against_a_server_held_up_every_second_...`: 95th percentile 2.757 m against 0.1 m | real, seen once |
| 49539591769 | Rocky 9 release tests 3/6 | `the_client_with_the_window_joining_an_f35b_on_her_key_braked_...`: pitch 32.342 degrees off against 0.5 | real, seen once, before its 2026-12-15 fix landed |

The tests seen to fail once stay on pull requests; a second failure for the
same cause moves them too.

**The F-35B at her full loading**, `an_f35b_at_her_full_loading_has_a_stovl_law_on_both_ends_of_a_server_at_the_same_steps`,
stovl_law_by_step_check.cmake:

- 50479836396 (macOS debug): held alike at 1,529 of 1,530 words placed; the
  prediction's law alone at 1 word, not within her selecting input's first
  steps.
- 50529959687 (macOS release): held alike at 1,528 of 1,529; the server's
  alone at 1, not within what the server's first step on her selecting
  input 150 allows.

One cause is taken, not shown. The two were on different ends, the
prediction's law alone once and the server's once. But both were a single
word with her law on one end alone, just outside the allowance for her
selecting input, at the same loading, on macOS. So they read as the one end
or the other running ahead at her selection, not as two faults.
Her other four loadings stay on pull requests.

**The plain s23 join's record, completed.** The 2026-12-22 file that moved
it nightly (the-plain-s23-join-under-a-stall-runs-nightly-only.md) named two
failures, both late after a stall. Main's scheduled run 50918423515
(2026-12-21, after protocol 42 landed) failed it a third time and early:
-7 against -6..+6 on her own count, 35 steps against the server's 40. Its
nightly entry and plan item now name it. The PR runs 50717093774 and
50762528174 failed it too, but on #579's own branch, before protocol 42 was
on main and before the commits that gave #579 its green run, so they are
not counted against what landed.

**What changed.**
- tests/CMakeLists.txt: the full loading's test is labelled nightly.
- tests/cmake/nightly_tests.cmake: it is named with its reason and runs, and
  NIGHTLY_COUNT goes from 4 to 5; the s23 entry names its third run.
- COMPLETION_PLAN.md: the new 12a item, and the s23 item's text; and
  PROJECT_STATUS.md.

**Verification.** The shard checks (which assert that the tests labelled
nightly are exactly the ones named) pass with 5 named and 5 labelled, and
`ctest -N -L "^nightly$"` lists the full loading's test and none of the
other four.
