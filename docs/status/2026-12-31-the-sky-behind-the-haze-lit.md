# The sky behind the haze is lit (2026-12-31)

This is the seventh part of Phase 15's "Weather seen as it is", after drift,
sides, cumulonimbus, the blend between reports, lit haze and rain shafts.
The item stays open:
- Cloud is still slab-sided, not rounded.
- Under overcast, and in drizzle and snow, what falls is drawn only within
  20 m of the eye, the haze beyond.

## What now works

- **The background is drawn per pixel** (`gfx::Background`,
  `shaders/background.vert` and `.frag`):
  - Before, it was one colour a frame, the frame cleared to it. Lit haze
    (2026-12-28) left it so: away from the sun the hazy ground at the
    skyline was darker than the sky above it.
  - A background is now a base colour, plus what it scatters times the
    haze's phase function at the angle from the sun: Henyey and
    Greenstein's, asymmetry 0.7, made to average 1, as `gfx::haze_light`
    uses.
  - With no sun, or nothing scattered, the frame is still cleared to the
    base. Otherwise one triangle covering the frame is drawn first, with no
    depth test. Each corner carries its direction from the eye, from the
    projection's field of view, and the rasteriser gives each pixel its own.
  - `gfx::background_seen` works out the same on the CPU.
- **What the sky's background is** (`gfx::background_through`):
  - The clear sky through the haze within 4 km of the eye, as before: t =
    exp(-ln 20 x 4,000 / V) of the sky's colour is left.
  - The rest is the haze's colour, lit as the haze over the ground is: f,
    which is haze_scattered times sunlit, is the sun's light, scattered by
    the phase function; the rest is the same from every side.
  - Under cloud, all of it is greyed towards the cloud's base by the cover
    of the lowest deck above, as before.
  - So the base is (1 - cover) ((1 - t) (1 - f) haze + t sky) + cover
    cloud_base, and what it scatters is (1 - cover) (1 - t) f haze.
  - Before each channel is clamped at 1, it averages over every direction
    to the colour the frame was cleared to before, since the phase function
    averages 1. That is the algebra; no test measures the average. Towards the sun the phase function is 18.9, so the sky round
    the sun is white; at right angles to it, 0.28.
- **Several skies at once** (`gfx::mixed_background`): the base and what is
  scattered are each summed by share, towards the largest share's sun.

## Verification

The test is `a_reports_cloud_visibility_and_rain_are_drawn_where_it_puts_them_on_<driver>`
(frame_weather.cmake). Its two open-air mist shots, 3,000 m in mist from
465 m above Taranaki's eastern slope, are held to the DEM by
`glideslope_terrain_check ... visibility=3000`. That check now holds the
sky above the skyline too:
- It holds each sky pixel whose eight neighbours are sky to
  `background_seen(background_through(...))` along that pixel's ray.
- The pixel must be within 8 in every channel at the 99th percentile.
- Held to the background unlit, the same frame must fail, so the shot
  tests the light.
- At least 1% of the frame must be such sky.

| Shot | Sky in the frame | p99 from the lit sky | p99 if held unlit |
|---|---|---|---|
| Down the slope, south-east, away from the sun | 13.1% | 0 | 43 |
| Up the slope, north-west, towards it | 28.5% | 0 | 73 |

Each was seen failing on a deliberate bug, then reverted:
- **The background shader ignoring the sun** (the phase function taken as
  1): 43 away from the sun, 73 towards it (at most 8).
- **Each pixel's direction mirrored through the eye**: 66 and 113.
- **Up the frame flipped alone**: 105 towards the sun. Away from it the
  shot is nearly symmetric about the sun's plane and the flip is 2, so only
  the sunward shot tells the frame's up from its down. That sign is the one
  the GPU backends differ in. The bugs were seen on Vulkan; the test passed
  on Windows on Direct3D 12 as well as Vulkan, and Metal is CI's.

**Four judges of clear sky looking up now judge the frame's middle tenth**
(`sky centre`): the gap's, the drift's two, and the blend's clear report
at 0 s. Looking straight up with the sun 45 degrees up, the frame's corner
nearest the sun reaches to within a few degrees of it. The sky there is the
sun's scattered light, white, and so not "blue 60 above red". Each shot
claims only that straight up is clear, which is the middle of its frame.

The weather and sky tests on Vulkan passed; the three with the judges
changed passed again after the change, and on Windows passed 7 of 7 on
Direct3D 12 and Vulkan.

## Not shown

- **The sky's colour beyond the haze is one colour.** Only the haze within
  4 km of the eye is lit. The clear sky itself is not darker overhead nor
  lighter at the horizon, and there is no sun's disc.
- **There is no time of day.** The sun is still the terrain's, fixed
  north-west and 45 degrees up.
- **The cloud's sheets and sides are not lit**, as before. Under a broken
  deck the sky beyond the decks' disc is lit by what of the sun the cover
  lets through, everywhere alike.
- **Under cloud the sky is not compared.** Under overcast what is seen
  above the skyline is the deck's base, drawn, not the background; the
  shot under overcast holds only its ground.
- **A channel is clamped at 1**, so round the sun the sky is white, as a
  camera would show it, not brighter.
- **`mixed_background`'s sums** are not shown between two skies. The shots
  each have one sky, though they go through the same mixing.

## CI, 2026-12-30

- Main's push run for the rain shafts (run 52763010978) failed only on the
  HTTPS redirect test on macOS debug. That test is nightly only, it was
  github.com's 429 again, and it is noted in its plan item.
- The 12-29 nightly was green. The 12-30 nightly was still running when
  this was written.
