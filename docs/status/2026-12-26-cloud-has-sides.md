# Cloud has sides from its base to its top (2026-12-26)

Phase 15, "Weather seen as it is": its second part, after drift. The item
stays open. The sides are upright slabs, not rounded, and one shade from
base to top with nothing lighting them. Cumulonimbus is still a deck 6 km
deep. A new report still makes the sky again without blending. The haze is
unlit, and rain falls only within 20 m of the eye.

## What now works

- **Each deck has sides** (`gfx::Sky::make_sides`). They stand upright from
  the base to the top wherever its pattern crosses a half, which is the middle
  of the cloud's edge, where the sheets' alpha is a half too. They are traced
  by marching squares (`world::outline`) on the same 640-texel grid the
  sheets' texture is made from (234 m a texel), and made again with it each
  time the drift passes 12 km. Between those, they are carried by the drift
  as the texture is, by moving the mesh's placement. They are opaque and
  drawn before the sheets: what is behind a side is hidden, and a sheet
  nearer the eye blends over it. The bottom is the base's colour (a
  cumulonimbus base's darker grey for one) and the top is the top's.
- **How far out they stand**: 62 km from the station. That is the 50 km at
  which the sheets begin to fade plus the 12 km the pattern drifts before it
  is made again, so wherever it has drifted they reach the fade. At 50 km, in
  the clearest visibility drawn (40 km), a side keeps 2% of its contrast, so
  their opaque end is not seen.
- **Their size**: the broken deck over Hawera has 11,322 segments in reach,
  which is 45,288 vertices: one mesh per deck, made on the render thread with
  the texture.
- **`world::outline`**: a cell with two opposite corners inside is joined
  across its centre, if their mean is inside, and otherwise cut at each
  corner.
- **`glideslope_cli sky` names a gap beside a cloud**: the nearest clear
  place from which, in one of 16 directions, thick cloud begins 400 to 900 m
  off. The air before it must be clear (0.2 at most) to 100 m short of it.
  The cloud must be thick (0.9 at least) for 300 m from 150 m past it, and
  80 m either side 200 m past it. Over Hawera the gap is at -39.5458135,
  174.2040859, with cloud from 640 m.
- **`glideslope_sky_check ... cloud|sky centre`** judges the middle tenth of
  the frame alone.

- **Where they stand, said at each shot**: the client prints the cloud's
  density at the middle of each side's foot within 20 km. Each place is
  taken from where the side is drawn, its placement as carried, back to the
  metres the sheets are drawn in (`Sky::side_densities`). It flushes that
  line, since the shot's other lines are lost when the terrain screen
  ends.

## Verification

- `a_cloud_seen_level_from_a_gap_beside_it_shows_its_side_up_to_its_top_on_<driver>`
  (frame_weather.cmake, `-DPART=side`). At the start, and again 3,000 s on
  (18.5 km downwind, past a remaking), from the gap `glideslope_cli sky`
  names at that time, at the deck's middle height (base + 150 m):
  - **Level into the cloud**: the middle of the frame is 100.00% grey.
  - **Up to the top's height halfway to it**: past where its top is, the
    middle is 100.00% blue sky.
  - **The sides within 20 km**: 1,270 at the start and 852 at 3,000 s. The
    density at their middles runs 0.403 to 0.589 and then 0.388 to 0.622
    (5th to 95th percentile), with medians 0.498 and 0.495. The bounds are
    0.3 to 0.7, a median of 0.45 to 0.55, and at least 100 sides.
- Each was seen failing on a deliberate bug, then reverted:
  - **No sides drawn**: the level shot was 84.38% grey, from the far sheets
    and the haze converging on the horizon, and failed against 95%. That is
    the level shot's margin. The report, its seed and so the place are fixed,
    so the figure is the same on every run. The level shot says that sides
    are there, not where they are: with the next two bugs it was still
    100% grey, as the slab is full of sides whichever way it looks.
  - **The sides carried the wrong way**: 3,000 s on, the density at them ran
    0.000 to 1.000 with a median of 1.000.
  - **The sides not made again with the texture**: the same.
  - **Sides 500 m too tall**: the shot past the top was 0.00% sky.
- `a_decks_outline_runs_where_its_density_crosses_the_level_and_nowhere_else`
  (unit):
  - A cone's outline at a half is on its 20-cell circle within 0.01, and as
    long as its circumference within 0.5.
  - A grid all cloud or all clear has none.
  - A saddle is joined by its centre, either way.
  - It failed with the saddle's rule inverted, and with every crossing put
    at the edge's midpoint.

## Not shown

- **The render thread's time to make the sides**: not measured, as with the
  texture.
- **The sides from the base or the top**: no shot looks at them from there.
  The sheets are drawn over them where they are cloud, and the sheet's soft
  edge shows the side through it.
- **The sides' opaque end, 62 km out**: 12 km past where the sheets end.
  That it cannot be seen rests on the haze's 2% contrast at 50 km; no shot
  looks at it.
