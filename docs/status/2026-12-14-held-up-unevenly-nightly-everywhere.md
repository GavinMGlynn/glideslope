# The held-up-unevenly test, nightly on windows-release, windows-clang and macOS

2026-12-14. The first half of a Phase 12a item; it is not ticked. The item
needs seven nights within bound, and the count starts the night this lands.

## What now runs

`nightly.yml`'s `held-up-unevenly` job: one matrix over windows-release,
windows-clang and macos-release, `fail-fast: false`, every night. Each builds
only `glideslope_server`, `glideslope_cli` and `glideslope_impair` (the
targets the test's command line names), with the same vcpkg, ccache and
downloads caches as the CI builds, then runs the test by its full name five
times - a loop of five `ctest` runs, not `--repeat until-fail:5`, so that a
failed run does not hide the figures of those after it. Passed, failed and
skipped are counted as `macos-network` counts them; a skip is not a pass, and
the job fails unless all five passed. Each run's line (updates compared, worst
error, 95th and 99th percentiles, median) is printed, so the nights are read
off the log. A failed run's work folder is uploaded.

Time: 30 s a run on each of the three (tests/ci_costs), 2.5 minutes for five;
the three programs from ccache about a minute on macOS and some ten with the
configure on Windows; about 15 minutes a preset, timeout 45 (three times).

By hand: `gh workflow run nightly.yml --ref BRANCH -f macos_network_repeats=0
-f held_up_unevenly=true` runs this job alone - the Linux shards need
`linux_repeats`, plan-speeds only the schedule.

## Still owed

Seven nights from 2026-12-14 within bound on all three, then the test loses
its `nightly` label and its row in `tests/cmake/nightly_tests.cmake`.

## Verification

Dispatched by hand on the branch (run 49284858204, `macos_network_repeats=0`,
`held_up_unevenly=true`): the three jobs green, 5 passed of 5 on each, the
other jobs skipped. 95th percentiles in mm over the five runs: macos-release
7 to 12, windows-clang 7 to 10, windows-release 8 to 15 (bound 1,000); worst
errors 1.0 to 2.7 m (not bounded at 3 m on this test); 99th percentiles up to
788 mm on windows-release.
