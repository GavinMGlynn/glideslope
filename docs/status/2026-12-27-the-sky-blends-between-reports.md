# The sky blends between reports (2026-12-27)

This is the fourth part of Phase 15's "Weather seen as it is", after drift,
sides and cumulonimbus. The item stays open:
- Cloud is still slab-sided, not rounded.
- The haze is unlit.
- Rain falls only within 20 m of the eye.

## What now works

- **Each report's share of the air** (`world::ReportShare`):
  - `ReportedWeather::shares(t)` gives the latest report the blend's
    fraction gone, and the rest to what it blends from, by that report's
    own blend, as `at` mixes them.
  - `StationsWeather::shares` gives each station's share at the place, of
    its own reports' shares.
  - `StationSlots::shares` covers the stations now and those they blend
    from, by the change's blend.
  - The shares sum to 1.
- **A sky for each report with a share** (the client, `skies`), kept by the
  report's seed:
  - Each sky is drawn at its share (`gfx::Sky::draw`'s `opacity`, carried to
    the shader in `Draw::opacity` as the eye's w).
  - Its sides are drawn translucent while it fades.
  - A sky is made when its report gains a share, and let go when it has
    none.
  - The flight's shares come from what she flies (`Flight::sky_shares`):
    - the server's stations;
    - or the stations around her;
    - or her one report.
  - A new report therefore blends in over the flight's five minutes, and a
    station's sky blends into the next across the 20 km band, rather than
    switching at its middle.
- **The haze and the background, mixed by the shares** (`gfx::mixed_haze`,
  `mixed_background`):
  - The extinctions (1 / visibility) and the colours are summed by share.
  - The haze's top is summed as a height above sea level, since each sky's
    is above its own station. It is then given from the station with the
    largest share, whose frame the haze is drawn in.
  - This was found in review: summed above each station, the top jumped by
    the two stations' difference in elevation where their shares crossed
    0.5.
- **The skies drawn are said at the shot**: how many, at what time, and
  each one's share, the faintest first.
- **The terrain screen's `--metar-then REPORT` and `--metar-then-at S`**:
  - The screen's sky is a `world::ReportedWeather` of `--metar`, into which
    the second report blends from S seconds over the flight's five minutes,
    as a flight's next report does.
  - The terrain screen's sky goes through the same mixing as a flight's.
- **`glideslope_sky_check FRAME between FROM TO`** says how far along the
  way from one frame's colours to the other's a frame lies. It judges the
  pixels where those colours are 30 or more apart.

## Verification

- `the_sky_blends_from_one_report_into_the_next_as_the_air_does_on_<driver>`
  (frame_weather.cmake, `-DPART=blend`). It looks up from 30 m below the
  base over Hawera. A cloudless report has overcast at 1,500 ft blended in
  from 10 s:

  | Time | Skies drawn | Frame |
  |---|---|---|
  | Start | the cloudless sky alone | 100.00% blue |
  | 75 s into the blend | two, at shares 0.25 and 0.75 | 0.443 of the way to the overcast |
  | 150 s in | two, at 0.5 each | 0.684 of the way |
  | 225 s in | two, at 0.25 and 0.75 | 0.841 of the way |
  | 311 s, past the blend | the overcast alone | 100.00% grey |

  Each frame partway through must be strictly between the two skies, and
  further on the way at each.
- `each_reports_share_of_the_air_is_the_share_it_is_flown_by` (unit):
  - **One station's three reports**, the third arriving mid-blend: every
    half second for 600 s, the shares' sum of each report's own pressure is
    the pressure flown, within 1e-9 hPa, and the shares sum to 1 within
    1e-12. Exactly 60 of those moments have three reports.
  - **Two stations**, one found and one let go, at a place in their band:
    the same holds, with exactly 720 moments of two reports or more.
- Each was seen failing on a deliberate bug, then reverted:
  - **The shader ignoring the opacity**: 75 s in, the frame was 1.000 of
    the way.
  - **Only the largest share's sky drawn**: 75 s in, one sky was drawn at a
    share of 1.
  - **The latest report given the other side of its blend**: the pressure
    was off by 1,030 hPa.
  - **The station change's weights swapped**: the pressure was off by
    1,013 hPa.

## Not shown

- **The frame moves ahead of the share.** A deck's two sheets each fade by
  the share, so looking through both, about 1 - (1 - s)² of the deck shows:
  the frame was 0.684 of the way at half. Where two reports both have cloud
  in one place, the cloud is thinner partway through than either.
- **Skies are not sorted among each other.** Each sky's sheets are drawn
  farthest first among its own, and the fainter sky's before the stronger's.
- **The blend between stations**: no shot flies across a band. The unit
  test pins the shares, and the shot pins how a share is drawn. Nothing
  tests the haze's top between two stations of different elevation: the
  unit tests do not link the renderer, and the terrain screen has one
  station.
- **Two reports with one seed** (a METAR corrected in the same minute)
  share one sky, the first's.
  That was so before this change too.
- **A new sky is made on the render thread** when a report gains a share,
  as before when one replaced it. The time this takes is not measured.
