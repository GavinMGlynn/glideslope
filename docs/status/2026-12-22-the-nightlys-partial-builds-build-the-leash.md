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
  `cmake --build` in `.github/workflows/*.yml`, joining a line continued with
  a trailing `\` to the next. Any build that names targets (`--target X`,
  `--target=X` or `-t X`) must name the leash too. The one exemption is
  named with its reason: the plan-speeds job builds `glideslope_cli` alone
  and runs no ctest. The test fails if the exemption matches other than one
  build, or if it reads fewer than 10 builds or 3 partial ones. (From the
  review of #586: it first keyed on `glideslope_server` and read single lines
  only.)
- `tools/windows_build.sh` adds `glideslope_leash` whenever it is given
  targets, since `WINDOWS_TEST` runs ctest after them.

**Verification.**
- Against main's workflows, the new test failed and named both lines
  (watched). Planted builds were also caught: a `\`-continued list, a
  `-t glideslope_impair`, and a `--target=glideslope_cli glideslope_impair`.
  With the fix it passes: "11 builds read, 3 of them partial: each with the
  leash but 1 exempt".
- The nightly was dispatched on this branch (run 50949774040), with the
  held-up-unevenly test and the macOS network checks on, four repeats. It
  passed in every job that had been red: the held-up-unevenly test 5 of 5 on
  windows-release, windows-clang and macos-release, and the network checks 2
  of 2 on each of the four macOS runners. Run on the first commit; the second
  changes only the check and windows_build.sh.

**Also from that nightly.** The 12c stations-wind item's test
(`a_client_flies_the_stations_around_it_the_nearers_weather_with_no_step_in_the_wind`)
passed 5 of 5 in its Linux shard. That makes seven nights since 12-15, so it
is ticked on its own check in its own change.

**Hash.** `glideslope_cli selftest` untouched: no simulation code changed.
