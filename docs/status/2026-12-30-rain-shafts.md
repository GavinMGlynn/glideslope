# Rain is seen from afar, as shafts under the cloud (2026-12-30)

This is the sixth part of Phase 15's "Weather seen as it is", after drift,
sides, cumulonimbus, the blend between reports and lit haze. The item stays
open:
- Cloud is still slab-sided, not rounded.
- The sky behind the haze is unlit.

## What now works

- **Rain shafts** (`gfx::Sky`, `shafts_`; `gfx::rain_extinction_per_m`,
  `shaft_alpha`):
  - Where it rains, an upright wall hangs below each edge of the lowest
    deck, on the same outline its sides stand on.
  - Each wall runs from the deck's base down to 50 m below sea level, or
    below the station if that is lower. The terrain hides the part below
    the ground it stands over.
  - It is the colour of the base it falls from: the cumulonimbus's darker
    base under a cumulonimbus.
  - It drifts with the deck's sides and is made again with them.
  - It is drawn translucent, faded with its sky as a report blends: after
    the sheets from below the lowest base, where they are nearer; before them
    from above it, where every sheet between is nearer (found in review).
- **How thick a shaft is**: its alpha is 1 - exp(-s d), with d = 1,000 m and
  s the rain's extinction.
  - s = 0.3 R^0.63 per km, with R the rain's rate in mm/h. This is within
    the range Montero-Martinez and Garcia-Garcia (2025), *The influence of
    rainfall on the extinction coefficient and the meteorological optical
    range*, Atmosfera 39, doi:10.20937/ATM.53491, give from Atlas (1953) and
    Miers (1983) for rain from mixed-phase (Bergeron) cloud: the coefficient
    0.25 to 0.32 for widespread rain, the exponent 0.55 to 0.70.
  - R is one rate per intensity, a choice within the American
    Meteorological Society's bands (light under 2.5 mm/h, moderate to 7.6,
    heavy over): 1 mm/h for -RA, 5 for RA and 15 for +RA.
  - So rain's visibility, where 5% is left, is 10 km light, 3.6 km moderate
    and 1.8 km heavy. A shaft's alpha is 0.259 light, 0.563 moderate and
    0.808 heavy.
  - The 1,000 m depth is a choice: it stands for the rain between a shaft's
    near wall and its far one.
- **`glideslope_sky_check FRAME shaft DRY ALPHA`** judges the middle tenth
  of the frame:
  - It takes each pixel whose colour in DRY is 30 or more from the cloud
    base's.
  - It measures how far FRAME's colour lies along the line from DRY's colour
    to the cloud base's.
  - The median must be within 0.05 of ALPHA. A translucent wall of the base's
    colour over what is behind lies its alpha along that line, less what the
    haze between moves the wall's own colour off the base's: here, with 640 m
    of 10 km air, 0.003 at most.

## Verification

The test is `rain_below_a_cloud_is_seen_from_afar_as_a_shaft_as_thick_as_its_rate_makes_it_on_<driver>`
(frame_weather.cmake, `PART=shaft`).
- **The view**: from the side test's gap beside a broken deck at 1,500 ft
  over Hawera, 100 m below its base, looking down at the ground 250 m past
  the cloud's edge, which is 640 m off.
- **The frames**: the same report in each of five things falling, each held
  to the same view with nothing falling:

| Falling | Alpha expected | Measured, at the start | 3,000 s on |
|---|---|---|---|
| -RA | 0.259 | 0.259 | |
| RA | 0.563 | 0.564 | |
| +RA | 0.808 | 0.811 | 0.810 |
| DZ | 0 (no shaft) | 0.000 | |
| SN | 0 (no shaft) | 0.000 | |

- 3,000 s on, the deck has been carried 18.5 km east and made again on the
  way. The heavy rain's shafts are carried with it.

Each was seen failing on a deliberate bug, then reverted:
- **The shafts not carried by the deck's wind**: 3,000 s on, 0.000 (0.758
  to 0.858).
- **Moderate rain at heavy rain's rate**: moderate 0.811 (0.513 to 0.613).

The weather and sky tests on Vulkan passed 50 of 50, the existing rain
streaks' judge among them.

## Not shown

- **Shafts stand only at the lowest deck's edges.** A deck with no edge
  within reach, such as overcast, has none. Under overcast the rain beyond
  20 m of the eye is the report's haze alone: its visibility is the
  report's, which the rain is part of.
- **A shaft is two walls, not a volume.** Its near and far walls are each
  1,000 m of rain. Seen from under the cloud, the wall is seen looking out,
  as if through the rain's edge. Its edges are hard, and its foot is where
  the ground cuts it, not a fading.
- **Drizzle and snow have no shafts.** Rain in the vicinity (VCSH) is not
  drawn at all: the report's present weather in the vicinity is skipped, as
  it was.
- **A shaft is as thick at its top as at its foot**, and as thick under every
  part of a deck. Real rain is heavier under a shower's core than at its
  edge.
- **The rain's rate is one per intensity**, not measured. A report says only
  light, moderate or heavy.
- **The order from above is not pinned.** From high over a cloud looking
  down past its edge (1,560 m above the ground, 1,880 m of thick cloud), a
  shaft drawn after the sheets and one drawn before gave the same frame, so
  no shot tells the orders apart; why the shaft is not seen through the
  sheets there was not found. The order follows from translucent draws
  hiding nothing and blending in the order given.
- **Only a heavy rain's shafts are shown 3,000 s on.** The other intensities
  go through the same mesh and draw.
- **Shown on the terrain screen, over the Taranaki plain**, from one view.

## CI, 2026-12-28 and 12-29

Main's scheduled `ci.yml` runs and the nightlies, checked this session:
- **The HTTPS redirect test** (nightly only) failed on main's macOS release on
  2026-12-28 and 12-29, and macOS debug on 12-28. Each was github.com's
  429, as before, noted in its plan item.
- **The lessons-screen test** (nightly only) failed on Windows debug on
  12-29 (run 52622792296), debriefed HOLD THE BANK STEADY THROUGH THE TURN,
  as before, noted in its plan item.
- **Seen once, recorded here**:
  - `a_persons_f35b_joined_wing_borne_through_a_server_has_her_pitch_law_armed_on_both_ends`
    failed on main's Linux debug on 12-29 (run 52622792296). Her client
    heard 495 words, 5 under the 500 it asks for, all of them armed: the
    runner was at 1.29 times its tests' measured cost.
  - `every_twenty_first_lesson_from_12_is_demonstrated_in_the_window_client_then_flown_by_her_and_debriefed_on_her_own_flying`
    failed in the 12-28 nightly (run 52419985628, shard 11). The server told
    the S.23's client of seaplane-climb-and-descent's stages, but the
    client never said it was told the instructor flies stage 1 of 3. It
    passed the next night.
  - A second failure from either cause moves that test to
    `nightly_tests.cmake` with a 12a item.
