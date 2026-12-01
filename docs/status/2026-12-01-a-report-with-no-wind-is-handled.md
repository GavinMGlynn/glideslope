# A report with no wind is handled (2026-12-01)

Sydney's 0030Z METAR on 2026-12-01 was
`METAR YSSY 010030Z /////KT 9999 SCT042 BKN045 22/10 Q1024`: its anemometer
out. aviationweather.gov's JSON for it carries no `wdir` and no `wspd` at all
(not null - absent), as the recording shows; the METAR parser already read
the group as no wind, but the live test demanded one and failed, and the
simulation silently flew such a station as calm air.

**What the simulation does now.** A station whose METAR has no wind -
`/////KT`, or no wind group - takes the forecast's wind 10 m above the ground
over the station (Open-Meteo's `wind_speed_10m`, which every station's
report already carries): the anemometer's height, so the profile above it
and the logarithmic fall below it are the same as for a reported wind. With
no forecast, or none at 10 m, it is calm, as before. A variable wind is
still calm. The forecast travels to clients with the report, so the server
and every client fly the same wind. `world::surface_conditions(WeatherReport)`
does it, and the surface wind of the air's patterns and the lift reads it
too.

**What is said.** `world::surface_wind_said` names what stands in. The
server's weather line (`frontend::weather_logged`) says it under the METAR
whenever the weather flown changes - the first fetch of `--weather STATION`,
each re-fetch of it, and a `--metar` - as `weather at 1800.000 s: no wind
reported; the forecast's at 10 m, from 243 at 13 kt` (or `... no forecast
wind near the ground: calm`); with `--weather around`, each station found
says it beside its METAR as `station YSSY: ...`. `glideslope_cli weather`
prints it as the wind and marks the forecast's 10 m wind as used.

**Verification.**
`a_report_with_no_wind_flies_the_forecasts_wind_at_10_m_and_says_so` reads
the recorded report (`tests/data/weather/aviationweather-no-wind-yssy-2026-12-01T0030Z.json`,
fetched from aviationweather.gov on the day): no wind, its temperature,
QNH, visibility and cloud read; calm and said so without a forecast; with
the recorded Sydney forecast, the forecast's 10 m wind at the station, at
10 m and logarithmically below, given to JSBSim, and said in the words
expected; a report with a wind keeps its own and says nothing. Seen red:
with `surface_conditions(WeatherReport)` returning the METAR's alone, it
failed at "at the station, the forecast's 10 m wind".
`the_servers_log_says_a_weather_fetched_again_that_has_lost_its_wind` checks
the server's weather line for a report with a wind, the same station fetched
again with `/////KT` (the stand-in said), with no forecast (calm said) and
for still air. Seen red: with the stand-in left out of the line, it failed
at "fetched again with no wind". It checks the line the server prints, not
a running server's re-fetch, which is due on the wall clock.

The live test,
`the_weather_now_at_an_airfield_is_fetched_from_aviationweather_and_open_meteo`,
accepts a report with no wind when the forecast's 10 m wind stands in and
the raw METAR has `/////` for its wind group or no wind group at all, and
prints it - a wind group the parser did not read still fails it (seen: the
recording with `27015P99KT` put in failed it); it still demands a station, place, day, temperature and pressure.
By 0130Z Sydney reported a wind again, so it was run against
`glideslope_http_stub` (`GLIDESLOPE_WEATHER_SERVICE`) answering the recorded
`/////KT` report and Open-Meteo's live forecast for Sydney: it passed, printing
`... reports no wind: no wind reported; the forecast's at 10 m, from 049 at
6 kt`; and it passed live on 0130Z's report. `glideslope_cli weather yssy`
against the same stub printed that as the wind, and the forecast's 10 m wind
as used.
