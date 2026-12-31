# What falls, seen out to where it can be (2026-12-31)

This is the ninth part of Phase 15's "Weather seen as it is", after drift,
sides, cumulonimbus, the blend between reports, lit haze, rain shafts, the
lit sky and the rounded cloud. Under overcast, and in drizzle and snow, what
fell had been drawn only within 20 m of the eye, the haze beyond.

The item stays open. Its text asks for rain out to the visibility. This
draws streaks out to where one can still be seen, 223 m in moderate rain,
and leaves the rest to the visibility's haze, which Garg and Nayar say is
all rain farther off amounts to. Whether that is the item's rain out to the
visibility is the owner's call (from the review). Also open: far off fewer
fall than the air holds, and an overcast deck has no shafts.

## What now works

- **How far a streak or flake is seen** (`gfx::falling_reach_m`):
  - Garg and Nayar (2007, *Vision and Rain*, IJCV 75, section 6.1) show
    that a drop farther than z_m = 2 f a (f the focal length in pixels, a
    its radius) projects to less than a pixel. It changes the pixel by its
    share of it, falling as 1/z (their Eq. 22). Past where that is too small
    to see, drops "only produce aggregate scattering effects similar to
    fog" (their footnote 20). Here that is the haze of the report's
    visibility, which is the visibility in what falls.
  - So each streak or flake is drawn at least a pixel each way, and its
    alpha is thinned by as much as it is drawn larger (`falling_seen`). The
    haze then takes as much of it as it takes of anything that far.
  - It is drawn out to where that leaves under half a level of an 8-bit
    frame against the greatest contrast, 1. Beyond that nothing it does
    could be seen but the haze.
  - The reach follows the frame: its height in pixels and the camera's
    field (`Renderer::height`). In the test's 320x240 frame at 60 degrees,
    with 6,000 m of visibility:

    | What falls | Reach |
    |---|---|
    | Light or moderate rain | 222.9 m |
    | Heavy rain | 263.7 m |
    | Drizzle | 131.6 m |
    | Snow | 81.6 m |

  - A flake, 3 cm across, is short both ways, so it thins as the square of
    its distance.
  - A 1080-line frame has 4.5 times the focal length and reaches farther.
- **Drawn out to it** (`Sky::draw`):
  - The 40 m box about the eye, and boxes each four times as large about
    it, each with the same number of streaks, the one inside it left out,
    until a box reaches past the reach.
  - Nothing is drawn past the reach, nor above the lowest cloud's base.
  - The first box's lattice is the one drawn before. Its streaks farther
    than a pixel's width are now thinned too, as Eq. 22 has them.
- **Said at a shot**: the client says how many were drawn, how many beyond
  20 m, the farthest, the reach and the focal length
  (`Sky::falling_drawn`).

## Verification

The test is
`what_falls_is_drawn_out_to_where_a_streak_can_still_be_seen_on_<driver>`
(frame_weather.cmake, `PART=falling`). Under overcast at 1,500 ft, from
300 m looking across the plain, it shoots light, moderate and heavy rain,
drizzle and snow, and again with nothing falling.

- **The reach** the client says is within 2 mm of the figure the test gives
  for each. Those figures were worked out apart from the program, from each
  one's look, the frame and the visibility.
- **Drawn out to it**: the farthest drawn is within the last tenth of the
  reach, and nothing is past it.

  | What falls | Drawn | Beyond 20 m | Farthest (m) |
  |---|---|---|---|
  | Light rain | 1,640 | 1,232 | 222.420 |
  | Moderate rain | 3,252 | 2,469 | 222.803 |
  | Heavy rain | 6,817 | 5,253 | 263.587 |
  | Drizzle | 3,009 | 2,223 | 130.554 |
  | Snow | 3,096 | 2,050 | 81.596 |

- **Seen in the frame**, in rain: `glideslope_sky_check streaks` counts runs
  of pixels lighter than the dry frame, column by column.
  - Those one or two pixels long must number at least 20, 40 and 80 by
    intensity. A 0.6 m streak is that short beyond 50 m, or where the ground
    or another streak cuts it.
  - They were 55, 116 and 243.
  - Drizzle's streaks and snow's flakes are that short near the eye too, so
    for them the frame is not judged this way.

Seen failing on a deliberate bug, then reverted: **only the 40 m box drawn**.
Light rain's farthest was at 32.4 m, not within the last tenth of 222.9.
The frames' short streaks were 7, 12 and 25, under each least.

## Not shown

- **Far off, fewer fall than the air holds.** Each box has as many as the
  first, so each level holds a 64th as many to the cubic metre as the one
  inside it. Each stands for many, and is drawn as one.
- **Against a grey sky most far streaks are under the half level.** The
  reach is the farthest against the greatest contrast. Against the cloud's
  base, at a quarter of that, they fade out a quarter as far.
- **The streaks' size is a drawing's, not a drop's**: 1.2 cm across, where a
  raindrop is 1 to 3 mm. So they are seen as far as quads that size would
  be, not as far as drops would be: z_m for a drop 1 mm in radius in this
  frame is 0.4 m.
- **Drizzle and snow have no shaft** under a deck's edge, and an overcast
  deck, having no edges, has none, as before.
- **Every streak is made again each frame**, up to 8 levels of up to 6,000,
  behind the eye as well as before it: none is culled to the view. How long
  that takes is not measured.
- **The frame's short-streak count is a proxy**: a run of one or two
  lighter pixels may also be a streak the ground or another streak cuts
  short. Its least is set between what the deliberate bug showed and what
  the draw shows.
- **Only a 320x240 frame is shot.**
