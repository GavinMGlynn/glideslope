# Cumulonimbus towers into an anvil (2026-12-26)

This is the third part of Phase 15's "Weather seen as it is", after drift and
sides. The item stays open:
- The towers are the same upright slabs as other cloud's sides, not rounded.
- The anvil is not drawn streaming downwind of its tower.
- Nothing flashes or rains beneath it.
- A new report still makes the sky again without blending.
- The haze is unlit, and rain falls only within 20 m of the eye.

## What now works

- **A cumulonimbus reaches the tropopause** (`world::cloud_decks`). The top
  is the standard atmosphere's 11,000 m above sea level, or 6,000 m above
  its base if that is higher.
- **Its anvil**: the cloud spreads into an anvil 2,700 m deep at the top.
  That is the mean anvil depth in a CloudSat study
  (repository.library.noaa.gov/view/noaa/64880).
  - Below the anvil, the tower runs from the report's base up to the anvil's
    base. For FEW030CB over Hawera, that is 1,020 m to 8,300 m.
- **The anvil is a deck of its own**, above the tower:
  - It uses the tower's noise at a lower level. Its cover is 1 - (1 - c)²
    for the tower's c: FEW's 0.188 becomes 0.340.
  - Since density only rises with the noise, the anvil is over every place
    its tower is, and spreads past it.
  - It drifts with the wind at its tower's middle height, as one storm.
  - It is drawn as any deck is, with sheets and sides. Its base is the
    ordinary cloud base's grey; the tower's base keeps the darker grey of a
    cumulonimbus.
- **The towers are cells of the same pattern as other decks**. At a few
  eighths they are 8.6 km across, weighted by area, over a tower 7.3 km
  deep. Stull's simplest thunderstorm has a stem about as wide as it is deep
  (Practical Meteorology, ch. 14).
  - At first I doubled the pattern's wavelengths for a cumulonimbus. That
    measured 23 km across, three times the tower's depth, so I took it out.
- **Each deck's pattern is named by its noise** (`CloudDeck::noise`), the
  deck's place from the ground up before the anvils are added. Every deck
  a report had before keeps the pattern it had.
- **A deck drifts with the wind at `CloudDeck::drift_m`**: its middle
  height, or its tower's for an anvil.
- **`glideslope_cli sky` names places under the storm**. For a report with
  a cumulonimbus it says which decks are the tower and the anvil, then
  gives two places, searched on a 100 m grid within 30 km:
  - the nearest where the tower is clear for 500 m all round and the anvil
    is thick;
  - the nearest where both are clear.

## Verification

- `a_cumulonimbus_spreads_into_an_anvil_overhead_where_its_tower_is_not_on_<driver>`
  (frame_weather.cmake, `-DPART=cumulonimbus`). It uses FEW030CB over
  Hawera:
  - The tower must cover 0.188 of the sky and reach 8,300 m.
  - The anvil must cover 0.340 of the sky, from 8,300 m to 11,000 m.
  - Looking up from 6,800 m (1,500 m under the anvil), the middle tenth of
    the frame is 100.00% grey at the place under the anvil and clear of the
    tower: the anvil overhangs where there is no tower.
  - At the place clear of both, it is 100.00% blue sky.
- `a_cumulonimbus_spreads_into_an_anvil_over_all_of_its_tower_and_past_it`
  (unit) checks a 250 m grid over the 120 km square the pattern's level is
  found on:
  - Of 230,400 places, none has the anvil thinner than its tower.
  - Each covers its cover's share of the sky within 0.03.
  - There are at least 20 towers, and they are 0.75 to 1.5 times as wide as
    they are deep: 122 towers, 8.6 km across, over a tower 7.3 km deep.
  - A base at 20,000 ft gives a cumulonimbus 6,000 m deep.
  - Under winds aloft of 10 m/s at 3,000 m and 40 m/s at 9,500 m, the anvil
    drifts with its tower.
- `a_reports_cloud_is_drawn_as_decks_at_its_heights_and_cover` now expects
  Albuquerque's scattered cumulonimbus to have an anvil from 8,300 m to
  11,000 m. Its other decks keep their own patterns.
- Each was seen failing on a deliberate bug, then reverted:
  - **The anvil's sheets not drawn**: the shot under it was 0.00% grey.
  - **The anvil of noise of its own**: in the unit test, 36,958 of the
    230,400 places had the anvil thinner than its tower. The shot test
    found no anvil of the tower's.
  - **The anvil no wider than its tower**: in the unit test, both covered
    0.187 of the sky. The CLI found no place under the anvil within 30 km.
  - **The anvil drifting with the wind at its own middle height**: the unit
    test's drift check failed.

## Not shown

- **The storm from afar**: no shot looks at a tower and its anvil from
  outside them. Only the overhang is shot, from under it.
- **A tower's top**: it is flat, at the anvil's base, and hidden inside the
  anvil, which is over all of it.
- **An anvil spreading downwind, and an overshooting top**: neither is
  drawn.
- **Two cumulonimbus layers**: each has its own anvil, both at the same
  heights, so between them they are over both towers. The sheets are
  translucent and write no depth, so where both anvils are cloud they blend
  rather than fight; the opaque sides could meet only where the two outlines
  cross. The unit test pins the decks; no shot shows it, and
  `glideslope_cli sky` names places for the first only.
- **A cumulonimbus in a broken or overcast report**: an anvil of 0.94 of
  the sky or more is close to a deck. Only FEW is shot.
