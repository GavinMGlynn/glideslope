# Cloud is rounded: a flat base, a domed top (2026-12-31)

This is the eighth part of Phase 15's "Weather seen as it is", after drift,
sides, cumulonimbus, the blend between reports, lit haze, rain shafts and
the lit sky. The item stays open: under overcast, and in drizzle and snow,
what falls is drawn only within 20 m of the eye, the haze beyond.

## What now works

- **The shape** (`world::rounding_inset_m`, `world::rounded_from`):
  - A deck's cloud is upright from its flat base to 40% of its depth.
  - Above that its edge draws in on a quarter circle as deep as the rest of
    the deck: at height h it is where the pattern is cloudy for the inset
    all round. That is the deck's cloudy area shrunk by the inset.
  - The inset is R (1 - sqrt(1 - u^2)), with R = 0.6 times the depth and u
    how far up the dome. It is upright at the dome's foot and flat at the
    top, so a 300 m broken deck's top is 180 m smaller than its base all
    round. A cloud narrower than that comes to a ridge below the top.
  - The shape is a choice: cumulus is flat-based and dome-topped, and a
    quarter circle is the simplest dome.
  - A cumulonimbus's tower and its anvil are not rounded.
- **How it is defined, sampled** (`world::in_rounded_cloud`): a place is in
  the cloud if it is within the deck's heights, and cloudy both there and
  at 32 places round it at the inset. `glideslope_cli sky` uses this.
- **How it is drawn** (`gfx::Sky`):
  - Each time a deck's texture is made, so is a distance field: how far each
    texel is inside the cloud from its base's edge.
    - The edge is the outline the sides already stand on, marching squares
      at a half on the texture's 234 m grid.
    - The distances are found exactly round each line, and carried across
      the grid by dead reckoning: Grevera (2004), *The "dead reckoning"
      signed distance transform*, Computer Vision and Image Understanding 95.
  - The sides are rings from the base to the top: one at the base, one at
    40%, and six more 15 degrees apart round the quarter circle.
    - Each ring's ends start from the base's outline and move along the
      field's rise, to where the field reaches the dome's inset at that
      height.
    - Where the cloud is narrower than that, the field peaks first, at a
      ridge. The ring's end then goes to the ridge, at the lower height
      where the dome's inset is only as far in as the ridge
      (`world::rounding_height_m`). So the rings above meet there and the
      sides close over the ridge. Found in review: they had stood on up to
      the top, a fin along the ridge.
    - The rings are spaced round the circle, not evenly up it, because near
      the top the dome is nearly flat. Rings evenly up it cut its corner by
      about 30 m, and the silhouette sat 0.6 degrees low. Spaced round the
      circle, a chord is at most 1.5 m inside it.
  - A rounded deck's top sheet has its own texture: the cloud shrunk by the
    inset at the top, coming in across the texel inside that edge.
    - It was first centred on the edge, which stood the top sheet 117 m
      past the dome. The silhouette then sat at 11.8 degrees, above the 10.6
      the shape gives.
  - Being inside the cloud (`Sky::cloud_at`, the haze's whiteout) follows
    the dome as well. It comes on over 10 m inside it, as it does inside
    the base and the top.
  - The sides are shaded from the base's colour to the top's, as before.

## Verification

The test is `a_cloud_seen_level_from_a_gap_beside_it_shows_its_side_up_to_its_top_on_<driver>`
(frame_weather.cmake, `PART=side`).
- `glideslope_cli sky` now says, for its place beside a cloud, the
  silhouette from there at the deck's middle height, looking level towards
  the cloud. It is the highest line of sight, to a hundredth of a degree,
  that meets the cloud within 3 km. It is given both for the rounded cloud
  and as it would be with upright sides, and the two must be at least 2
  degrees apart.
- The view is shot with the cloud and again with none.
- `glideslope_sky_check FRAME silhouette CLEAR DEGREES` takes the highest
  pixel of each column of the frame's middle tenth that differs from the
  cloudless frame by more than 30. The median of those must be within 1
  degree, four pixels, of the rounded figure.

| Shot | Rounded, said | Upright, said | Drawn |
|---|---|---|---|
| At the start | 10.58 | 13.19 | 9.96 |
| 3,000 s on, made again on the way | 14.15 | 18.90 | 13.66 |

- The drawn silhouette is 0.5 to 0.6 degrees below the shape's, about 50 m
  farther in at the top.
  - With the top sheet hidden it is the same, 9.96, so the sides set it.
  - The sides are made from the texture's 234 m grid, where the CLI samples
    the pattern itself. The same grid already puts the base's sides at
    density 0.40 to 0.59 rather than a half.
  - So the tolerance is 1 degree, not the 0.75 first tried.
- The existing judges of the test still pass:
  - the side, cloud, level at the middle height;
  - over the side, sky;
  - where the sides' feet stand, median density 0.498 and 0.495.

Each was seen failing on a deliberate bug, then reverted:
- **The sides upright, and the top sheet the base's texture**: the
  silhouette at 14.18 degrees (9.58 to 11.58).
- **The distance field kept from the first bake when the deck is made
  again**: 3,000 s on, over the side, 0% of the frame's middle sky, where
  95% must be.

The weather and sky tests on Vulkan passed 58 of 58, and on Windows the
weather tests passed 10 of 10 on Direct3D 12 and Vulkan.

## Not shown

- **A bake now takes about 112 ms in a release build.** That is the
  texture, the distance field, the top's texture and the sides, with 11,322
  sides within reach. About 60 ms of it is new: the distance field and the
  top's texture 26 ms, and the rounded sides about 50 ms in all. It happens
  at the start and each time the drift since the last bake passes 12 km:
  every 33 minutes in a 12 kt wind. The frame it falls in is held up that
  long.
- **The dome is the same everywhere.** Every cloud of a deck draws in by
  the same profile, as deep as the deck. Real cumulus tops are lumpy, and
  taller in the middle of a cloud than at its edge; here the top is flat
  and the deck's top height everywhere.
- **The base's edge is still hard and the base flat**, as cumulus bases
  are. The base sheet keeps its soft alpha, the pattern's.
- **Only the lowest deck's silhouette is shot**, from one place at each of
  two times, over the Taranaki plain. Higher decks and towering cumulus
  (2,000 m deep, a 1,200 m dome) go through the same code.
- **The cumulonimbus's towers stay upright slabs**, its anvil flat.
- **The inset and the field are the base's outline's**, on the 234 m grid,
  so a cloud's dome is as coarse as its outline.
- **The sides are lit by nothing**, shaded only from the base's colour to
  the top's, as before.
- **The ridge is not shot.** The one cloud shot is wide enough for its
  dome; a cloud narrower than about 360 m goes through the same code.
- **The whiteout following the dome is not shot.** The shot inside the
  cloud is 30 m above the base, below the dome.
- **Neighbouring sides meet within a fraction of a millimetre, not
  exactly.** The outline works out a shared crossing from each of its two
  cells, and the two can differ in their last bits.
- **`glideslope_cli sky` takes about 1.1 s** in a debug build with the
  silhouette, which scans down from 45 degrees by hundredths.

## CI, 2026-12-30

- The 12-30 nightly (run 52854016778) failed one test, which is nightly only:
  `a_client_asking_no_levers_joining_a_short_s23_counts_the_steps_owed_as_a_round_trip`,
  shard 10. Her first words were placed -193 steps from the server's count
  on a word owing 287 steps, her round trip 25. This is noted in its plan
  item, and its seven nights begin again on 2026-12-31.
- Main's scheduled run of 12-30 (52846551141) failed only on the HTTPS
  redirect test (nightly only, 429), as on its push run that day.
- This PR's first draft run (52896174302) had Linux debug shard 8 of 15
  cut off at 60 minutes, 133 of its 136 tests done. Its tests ran at 1.42
  times their measured cost, as #599's shard 15 had at 1.40. That is a
  second time for one cause, so it is a Phase 14a item: the Linux debug
  table measured again. None of this PR's tests were in that shard.
