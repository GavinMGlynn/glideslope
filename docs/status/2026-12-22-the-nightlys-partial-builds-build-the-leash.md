### The nightly's partial builds build the leash, 2026-12-22

**What failed.** Nightly 50924189499 (2026-12-21) was red in seven jobs: the
four macOS network-check runners and the held-up-unevenly test on
macos-release, windows-release and windows-clang. Every test they ran failed
in about 0.01 s with "glideslope_execute_process needs GLIDESLOPE_LEASH, the
path of glideslope_leash" (leash.cmake:44). Since #583 (2026-12-21) every
program a test script runs goes under `glideslope_leash`. Those jobs build
only the programs their tests name (`cmake --build --target glideslope_server
glideslope_cli glideslope_impair ...`), so the leash was never built. Pull
requests build everything, so their CI could not see it. The Linux
multi-process repeat shards build everything as well and passed.

**What changed.**
- `.github/workflows/nightly.yml`: both partial builds also name
  `glideslope_leash`.
- New test `every_partial_build_a_workflow_makes_for_ctest_builds_the_leash_too`
  (`tests/cmake/partial_builds_build_the_leash.cmake`). It reads every
  `--target` build in `.github/workflows/*.yml`. One that builds
  `glideslope_server` must name the leash as well. One without a server (the
  plan-speeds job's `glideslope_cli`, which runs no ctest) is counted, not
  held. It fails if it reads fewer than two with a server.

**Verification.**
- Against main's workflows, the new test failed and named both lines
  (watched). With the fix it passes: "2 partial builds with a server, each
  with the leash; 1 without a server, running no ctest".
- The nightly was dispatched on this branch with the held-up-unevenly and
  macOS network checks on. Its result is in the pull request.

**Also from that nightly.** The 12c stations-wind item's test
(`a_client_flies_the_stations_around_it_the_nearers_weather_with_no_step_in_the_wind`)
passed 5 of 5 in its Linux shard. That makes seven nights since 12-15, so it
is ticked on its own check in its own change.

**Hash.** `glideslope_cli selftest` untouched: no simulation code changed.
