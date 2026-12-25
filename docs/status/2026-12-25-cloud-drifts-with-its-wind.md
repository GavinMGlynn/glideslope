# Cloud drifts with its wind (2026-12-25)

Phase 15, "Weather seen as it is": the first of its parts. The item stays
open: the decks are still flat sheets, cumulonimbus a deck 6 km deep, a new
report still makes the sky again without blending, the haze is unlit, and
rain falls only within 20 m of the eye.

## What now works

- **Each deck drifts with the wind at its middle height**
  (`world::deck_drift`): Open-Meteo's winds aloft there, where the flight's
  weather has them, or else the METAR's surface wind, and nothing in a
  variable wind or one not reported. What is over a place at time t was over
  the place the wind's travel in t upwind of it at time 0
  (`CloudPattern::density(east, north, drift, t)`). On a server t is the
  session's clock (`Flight::weather_time_s`: the prediction's step, or else
  this machine's estimate of the session's, as the gusts are flown on), so
  clients that joined at different times draw the deck in the same place;
  alone it is simulation time. No test flies two clients to compare their
  cloud (from the review: it was the aircraft's own clock at first, which
  starts when she is made).
- **The disc stays; the pattern moves across it.** The edge's fade is in the
  sheets' vertex alpha now, not the texture. The texture holds the pattern
  over the disc and 15 km more all round, 640 texels (234 m each, as before);
  each draw moves it under the sheets by the drift since it was made
  (`Draw::uv_transform`), and it is made again from the pattern where the
  drift has carried it each time that passes 12 km - 32 minutes at 6 m/s,
  or about 4 in a 50 m/s jet stream. Making it is 410,000 samples of the
  pattern on the render thread, once per deck: a frame that does it is
  longer by that, which is not measured here.
- The whiteout inside cloud (`Sky::cloud_at`, and so `haze` and
  `background`, which now take the time) follows the drifted pattern.
- `glideslope_cli sky REPORT LAT LON [SECONDS]` says each deck's drift and
  finds its places SECONDS on, and with SECONDS also a place the cloud has
  arrived at since 0 and one it has left.

## Verification

- New test `a_reports_cloud_drifts_downwind_as_far_as_its_wind_carries_it_on_<driver>`
  (`frame_weather.cmake`, `-DPART=drift`): Hawera's broken deck at 1,500 ft
  in 270 at 12 kt, 6.173 m/s east, at 600 s (3,704 m) and 3,000 s (18.5 km,
  past one making again), and in 360 at 12 kt, 6.173 m/s south, at 600 s (the
  texture's other axis). Where the cloud arrived it is cloud from below and
  clear sky at 0, and where it left it is clear sky then and cloud at 0: each
  place thick or clear for 250 m all round, so the deck is where the wind
  puts it within 250 m. Passed on Linux debug, Vulkan (40.9 s with the north
  case; 28.2 s before it), and on Windows release, Vulkan and Direct3D 12.
- Seen red twice: the sheets drawn without the drift failed the 600 s
  arrival, "grey, as cloud: 0.00% of the frame"; the texture made again
  without the drift passed 600 s and failed the 3,000 s arrival the same
  way; the north offset's sign turned failed the northerly's arrival (from
  the review, which found the north axis untested). All put back.
- New unit test `a_deck_drifts_with_the_wind_aloft_at_its_middle_or_else_the_metars`:
  270 at 12 kt drifts east at 6.173 m/s; 045 drifts south-west at the wind's
  speed; VRB carries none; with winds aloft, the deck's middle halfway
  between two levels drifts with the mean of their winds, not the METAR's.
- `a_reports_cloud_visibility_and_rain_are_drawn_where_it_puts_them_on_vulkan`
  and the sky's headless test pass as before: at time 0 nothing has moved.

## Also

- `hung_coverage.cmake` counts 388 calls that run one program: the drift's
  `glideslope_cli sky`, in its loop, is one.
- The flight's sky drifts with its report's winds aloft; that path is the
  unit test's, not a shot's - the shots are the terrain screen's `--metar`,
  which has no winds aloft.
