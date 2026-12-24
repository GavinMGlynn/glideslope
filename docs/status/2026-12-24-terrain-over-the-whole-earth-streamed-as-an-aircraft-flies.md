# Terrain over the whole Earth, streamed as an aircraft flies (2026-12-24)

Phase 15's first item, **not ticked**: the eye flown waits for its terrain,
so a flight that does not wait is not yet shown, and the tiles' bound is not
reached on the route, so letting them go is unseen (the plan names both).
Before, the client drew the open terrain over the nine
whole-degree cells around where a flight started (one cell on the terrain
screen); fly out of them and there was sky below.

## What now works

- **The open terrain covers the whole Earth.** One tile for each of the DEM's
  whole-degree cells, a quadtree in each down to the DEM's own spacing, as each
  cell was drawn before (`gfx/terrain_tiles.cpp`, `DemLoader`). Above the
  cells there are only empty tiles - the Earth and its 648 ten-degree squares -
  refined whatever the view. **Nothing coarser than a cell is built**: a
  hemisphere's tile would read some three hundred cells' overviews, 300 KB
  each (GLO-30's coarsest overview is 450 by 450), and REQUIREMENTS 4.1 has
  the DEM read, never converted or hosted. A coarse global grid made from the
  DEM and hosted was considered and not done for that reason. A cell's tile
  is coarse enough from about 400 km on a 1,080-row frame.
- **What is below the horizon is never asked for** (`HorizonExcluder`, a
  Cesium Native tile excluder): a tile is excluded when no point of it at the
  highest its bounds allow can be seen past the WGS84 ellipsoid shrunk 1,000 m,
  under any ground there is. Exact for the ellipsoid: in coordinates scaled by
  its semi-axes the shrunk ellipsoid is the unit sphere, and the nearest
  direction to the eye over the tile's rectangle is found on it, latitudes
  made reduced ones, with 2 mrad of slack for a point raised along its normal.
- **What the tiles hold is bounded**: Cesium Native's cache lets go of tiles
  out of the view past 256 MiB (`gfx::terrain_cached_bytes`).
- **Terrain streams outside a shot.** Found on the way: an update that was
  not a shot's complete wait asked for its tiles and never took up what the
  workers had finished (no `dispatchMainThreadTasks`, no accessor tick), so
  outside a shot's wait no tile ever arrived. Each update now takes them up.
  And past 20 tiles loading beneath one, Cesium Native draws that one in
  their place - here the empty Earth - so `loadingDescendantLimit` is lifted
  for the open terrain, and a cell is drawn as soon as it loads.
- **Only what is in view is loaded.** Cesium Native loads every sibling of
  a tile it draws, culled or not (`preloadSiblings`), and a cell's siblings
  are the other 99 of its ten-degree square: the draft's CI found the
  clients two to four times slower - eleven window and shot tests red on
  seven Linux debug shards, a memory test whose terrain never all loaded in
  10,000 frames - and a HUD horizon shot from 190 m over the Nullarbor built
  the 300 cells of the four squares around it, behind the eye and 950 km
  off, in 62 s. With siblings not preloaded: 62 cells, 20 s, the same 151
  tiles drawn and the frame byte for byte the same.
- **A frame does not pay for the whole Earth.** The full CI run's release
  builds found frames of 97 to 139 ms around a hand-over, the terrain's
  update nearly all of it, past the 20 fps its bound is claimed at (five
  jobs). Two causes, measured here with timers in the update (Linux
  release): Cesium Native makes a tile's children as it updates it, before
  culling it, and it updates every child of the Earth, so all 648 squares
  made their 100 cells on the first frame - 64,800 tiles, 60 ms; a square
  now makes its cells only once something on it as high as 9,000 m could
  be seen (the horizon's own test), and says try later until then. And
  Cesium Native finished every tile that arrived within the update, 2 to
  3 ms each, twenty at once making a frame of 56 ms; now 5 ms of a frame at
  most (`terrain_main_thread_ms`), the rest the next. The hand-over test's
  frames: 46 to 100 ms before, 18 ms with both, terrain 9 to 12 ms of it.
- **A tile is drawn only once it is Done.** With the main thread's loading
  limited, Cesium Native gives out to be drawn tiles whose main-thread part
  has not run, their resources still the load thread's: read as draws, a
  mesh id out of nothing (std::out_of_range in the renderer, every run).
  Both readers of a tile's draws now ask its state first.
- **A closing tileset builds nothing more**: each build queued behind the
  DEM reads its cell's blocks over the network, and the closing waited for
  them all (a quit 6.2 s after it was asked, past its test's 2 s; two
  servers never heard a goodbye). Queued builds now fail at once once the
  tileset closes, as its transfers do.
- **Empty tiles are made where they stay.** A tile with empty content holds a
  reference to itself, and one moved from let its reference go into the
  tileset's unload queue while it was a temporary on the stack
  (AddressSanitizer, stack-use-after-return): reserved whole and built in place.
- **The imagery tests' holds** were keyed on "the root tile's" imagery; the
  root is now empty, so they key on the topmost tiles with imagery, every
  cell made so far, and the wedge walk skips empty ancestors as Cesium
  Native's own does.
- **`--route LAT,LON,HEIGHT`** (`--route-step METRES`, 500) flies the terrain
  screen's eye from `--at` along the great circle (`world::GreatCircle`),
  looking at the ground 30 km ahead, moving on from each place once a tile is
  drawn where the middle of the view meets the ground, and says what it drew.
  A place with none for 600 s is given up and fails the run.

## Verification

`an_eye_flown_from_sydney_to_melbourne_sees_terrain_all_the_way_on_vulkan`
(`tests/cmake/terrain_route.cmake`): Sydney's airport to Melbourne's, 705.3 km
at 10,000 m, 320x240, imagery off. Linux debug, here:

- 1,412 of 1,412 places, terrain drawn where the eye looked at each: 1,199 at
  level 0 (a whole cell), 115 at 1, 58 at 2, 40 at 3;
- 70 of 1,482 frames waited for it, the longest 0.5 s, at the start;
- the tiles held 6.3 MB at most, of 256 MiB - 16.3 MB in another run - so
  the cache's bound is never reached on this route and its letting go is not
  exercised by it; the process held 1,019 to 1,064 MiB at most (sanitized),
  of the test's 2,048.

The waits vary: one run waited 12,076 of 13,488 frames, the longest 43.5 s at
658.5 km, the cell ahead waiting its turn behind the horizon's, which are
built one at a time (the DEM is not thread-safe). How fast terrain arrives is
said, not judged: the test holds that it is there all the way.

Also on Windows debug: the route test on Vulkan and Direct3D 12, and the
great circle's unit test.

Seen red: with the tiles cut back to the 3x3 cells around Sydney, as before,
the route is given up 106.5 km on, nothing drawn where the eye looked for
600 s. With MAX_MEMORY_MIB 500, red on the process's 1,064 MiB.

`a_great_circle_from_sydney_to_melbourne_is_walked_end_to_end` (unit): 101
places along the way each as far from its ends as flown, and 30 km past
either end on along the circle; red with the slerp's weights swapped.

## Tests changed with it

- **The horizon's geometry is walked against straight lines**
  (`world/horizon`, unit tests): 81,312 tiles - eyes from 2 m to 65,000 ft at
  seven latitudes, poles among them, and four longitudes either side of 180
  degrees; cells and ten-degree squares at 121 offsets, up to 0, 3,000 and
  9,000 m - each sampled 21 by 21: none a line reaches is hidden, and over
  three in four of those none reaches are excluded. The nearest angle to a
  rectangle is within a dense walk's step of its least, over 15,984
  directions and rectangles. Red with the point's height left out of the
  reach, with nothing ever excluded, and with a meridian edge's inside
  dropped.
- **`--mismatch` asks every place of one tileset**, not one a cell: the
  open, ion and Google measures pass as before.
- The route test's places equal to those asked is its coverage, not a
  separate check: the eye moves on only once terrain is drawn, so the one
  failure is the give-up after 600 s without it.
- The Taranaki frame tests' ray-cast (`glideslope_terrain_check`) runs over
  the whole Earth, as the client draws: both pass.
- **The memory test settles on an event.** With frames now taking their
  tiles up, the terrain streams in during its ten thousand frames and the
  memory rose until about frame 3,000, past its fixed settling at 1,000
  (123 MiB, against 64). The client says when its view's terrain has all
  loaded, and the test judges from the first sample after that and frame
  1,000: loaded at frame 4,263 here, 37 MiB from 4,500 on; at frame 722 with
  siblings not preloaded (below), judged from 1,000.
- **Cesium Native's imagery no longer wedges.** Its walk for a failed tile's
  imagery ends on the topmost tile, and that is now the empty Earth, with
  none: the failure is settled on, where under a cell that was the root it
  wedged. A first copy of the walk here skipped the empty ancestors and so
  found wedges Cesium Native no longer makes, giving the imagery up; the copy
  is Cesium Native's again. The two wedge tests now build the order that
  wedged and hold that nothing is given up, every tile on the DEM's colours
  as deep as without imagery (26 to level 7) - red with the skipping walk.
  The out-of-order one is renamed for what it holds.
- **The imagery wedge tests draw one cell** (`--test-terrain-cell`, and the
  check's `cell`): their hold is for one root's imagery, and over several
  cells each cell's coarsest imagery is a root of its own, at a level of its
  own; one held behind another's never settled, and the hold's backstop
  fired at 120 s. Over one cell they keep Cesium Native's default limit on
  tiles loading beneath one, so the cell is drawn in their place as it was:
  with the limit lifted its imagery was never asked for (the out-of-order
  test, red at 121 s with it lifted; 6.5 s on main and with it kept). The
  refusals in whatever order run over the whole Earth and pass.
- **The late refusals' test draws one cell too**, as the wedge tests do. Its
  imagery is refused by a port nothing listens on, and over the whole Earth
  its hold waited for the coarsest imagery of every cell in view to settle,
  each refusal seconds long on Windows (WinHTTP 12029): the hold's backstop
  let the held fetches go at 120 s, and it was red on CI's Windows debug and
  release. A deeper listen backlog for the HTTP stub was tried first and
  taken out: this test uses no stub, and one green run with it was chance.
- "The root tile's imagery settled", which let the wedge's held fetches go,
  is now that of every topmost tile with imagery, each settled on one of
  its imagery tiles, as the root's was.
