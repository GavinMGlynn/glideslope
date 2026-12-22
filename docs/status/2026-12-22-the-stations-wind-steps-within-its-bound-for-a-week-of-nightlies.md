### The stations' wind steps within its bound for a week of nightlies, 2026-12-22

Phase 12c: "A client under the stations' weather felt a step in the wind".
**Done.** Its last missing part was the week of nightlies. The plan's
text was cut to its five lines. The figures it gave (0.165 m/s found, the
0.05 bound, 0.0014 m/s a step at worst after the fix, against 0.485 before)
are in the 2026-12-08 status file.

The fix (2026-12-08, `docs/status/2026-12-08-ground-arriving-in-flight-comes-in-over-seconds.md`)
brings the ground's lift in over five seconds when a terrain tile arrives
mid-flight. Its made-on-purpose check,
`ground_arriving_in_flight_comes_in_over_seconds_and_steps_the_wind_no_more_than_flight_does`,
runs on every pull request.

**The week.** The nightly runs
`a_client_flies_the_stations_around_it_the_nearers_weather_with_no_step_in_the_wind`
five times, in one shard (11 of 12) of its Linux multi-process repeat job. It passed in every scheduled
nightly from 2026-12-15 to 2026-12-21, counted from each run's job logs:

| nightly | run | passed | failed |
|---|---|---|---|
| 2026-12-15 | 49546890652 | 5 | 0 |
| 2026-12-16 | 49747232832 | 5 | 0 |
| 2026-12-16 | 49929852972 | 5 | 0 |
| 2026-12-17 | 50154841055 | 5 | 0 |
| 2026-12-18 | 50386196240 | 5 | 0 |
| 2026-12-19 | 50532949221 | 5 | 0 |
| 2026-12-20 | 50675302986 | 5 | 0 |
| 2026-12-21 | 50924189499 | 5 | 0 |

That is 40 of 40. 12-16 has two scheduled runs because one started late. The
12-21 nightly was red for another cause: its macOS and held-up-unevenly
jobs did not build the leash, mended by #586. That cause did not touch this
test's shard, which builds every target. The item closes on its own check
(owner's decision, 2026-11-25).

**Hash.** `glideslope_cli selftest` untouched: docs only.
