### The HTTPS redirect test runs nightly only, 2026-12-25

Phase 12a, a new item: "The HTTPS redirect test comes back to pull
requests". The test moves out of pull requests' runs under CLAUDE.md's rule
for a test that failed on CI twice for one cause not yet fixed. Nothing in
the HTTP client changes.

**The failures.** `an_https_get_follows_redirects_to_the_file`
(tests/unit/test_http.cpp) fetches the licence through github.com's
redirect to its raw host. On PR #591's full run 51636671805, macOS release
tests 4/8, it failed with "status 200 after the redirect, not 429", and
again, the same, when that job was run again. github.com answered Too Many
Requests: the runner's address throttled, not a fault in following the
redirect. Every other job of the run passed.

Its one failure before (run 50380039848, Windows debug, WinHTTP 12002, a
timeout fetching github.com) was a different cause and is not counted.

**What changed.**
- tests/CMakeLists.txt: the test is labelled nightly.
- tests/cmake/nightly_tests.cmake: it is named with its reason and runs,
  and NIGHTLY_COUNT goes from 5 to 6.
- COMPLETION_PLAN.md: the new 12a item.

**Verification.** `ctest -L nightly -N` lists the six named tests.
`every_preset_ci_deals_has_a_shard_test_of_its_own_and_every_test_job_deals_its_own_row`,
which holds that the tests labelled nightly are exactly those named, passes;
red with the new entry taken out ("6 nightly tests expected; 5 named, 6
labelled"), and green again with it back.
