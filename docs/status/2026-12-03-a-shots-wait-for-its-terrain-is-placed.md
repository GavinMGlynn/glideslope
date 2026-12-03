# A shot's wait for its terrain, measured and placed

**What was asked.** Nightly 46900189473's window client kept while away
spent 285 s in its shot's wait for its terrain (linux-debug ASan, four tests
at once, lavapipe); here one 480x300 cockpit shot took 133 s on a cold cache.
Where does the wait go?

**What now works.** At its shot the window client says, on its standard
output, after "terrain of N tiles":

> glideslope: the shot's wait for its terrain took T s in P passes, S s after
> the terrain was made: F fetches answered in .. s summed, N of them by the
> network in .. s summed (the longest .. s), the DEM's files fetched in .. s;
> B tiles built from the DEM in .. s, waiting .. s summed for their turns; ..
> tiles meshed in .. s; .. imagery tiles to RGBA in .. s; workers busy .. s
> summed; U uploads in .. s on the main thread; the last to arrive: ..., after
> N frames drawn

Every figure is the wait's own (taken from the counters as it began).
**The DEM's figure times the terrain's own fetch only** - the `Ground`
`client/terrain.cpp` opens for the tiles. The flight opens a DEM of its own
(`client/flight.cpp`, its `http_fetch` untimed) for the ground it flies
over, and may take a file into the cache first, after which the terrain's
finds it there: the figure can understate the DEM's fetching. The same
fetch also brings the geoid's zip when it is cold, but at the terrain's
opening, before the wait begins, so outside the wait's difference (and in
these runs the zip was kept). The
fetches are timed at two places (`TimingAccessor`): above Cesium Native's
SQLite cache, every fetch; beneath it, the network's. The DEM's files are
timed in the client's fetch (`client/terrain.cpp`, given to the terrain as
`TerrainOptions::dem_fetched_s`). A tile built from the DEM is timed inside
the loader's lock - reading the DEM's files, inflating and meshing - and the
time it queued for the lock apart. The worker pool times every task it runs,
which is the only figure for Cesium Native's own JPEG decoding. Uploads are
`prepareInMainThread` and `prepareRasterInMainThread`. The last four things
to arrive are named (a fetch by its path without its query, so no key or
session is ever said).

**The figures** (`glideslope --headless --gpu-driver vulkan --size 480x300
--shot .. --view cockpit --shot-at 1200`, offline, the c172p at Sydney;
this WSL machine, lavapipe). "Cold" is no DEM files and no Cesium cache; "DEM
kept" is the DEM's files present and the imagery's cache empty - CI's case,
whose downloads cache keeps the DEM and never `cesium-*.sqlite`; "warm" is
both kept.

| build | cache | wait | DEM files fetched | tiles built (serial) | imagery by network, summed | uploads |
|---|---|---|---|---|---|---|
| release | cold | 111.9 s | 95.6 s (18 files, 575 MB) | 176 in 101.1 s | 81 in 172.3 s | 262 in 0.3 s |
| release | DEM kept | 15.6 s | 0 | 176 in 4.0 s | 80 in 168.9 s | 258 in 0.3 s |
| release | warm | 6.8 s | 0 | 183 in 4.1 s | 15 in 32.4 s | 254 in 0.3 s |
| debug (ASan) | cold | 129.8 s | 98.5 s | 176 in 121.9 s | 83 in 202.5 s | 262 in 0.3 s |
| debug (ASan) | DEM kept | 27.3 s | 0 | 176 in 19.9 s | 84 in 193.4 s | 263 in 0.3 s |
| debug (ASan) | warm | 21.6 s | 0 | 181 in 20.3 s | 11 in 21.5 s | 275 in 0.3 s |
| debug, 4 at once on 4 cores | DEM kept | 43.2 to 58.8 s | 0 | 176 in 37.0 to 52.6 s | 195 to 317 s | 0.3 s |

The tiles' builds include the DEM's fetch (it happens in the first height
asked of a cell); the rest of a build is its decoding and meshing.

**Where the time goes.**

- **Cold: fetching the DEM** - 96 s of 112 in release, 99 of 130 in debug.
  The client fetches whole Copernicus 1-degree GeoTIFFs, 5 by 5 cells
  around the aircraft (`cells_around`, radius 2), 18 files with land, 575
  MB, at about 6 MB/s here. The 133 s of the item is this.
- **DEM kept, and warm: building tiles from the DEM, one at a time.** The
  height source is called "never two calls at once", so `DemLoader` builds
  under one lock: 4 s of release's waits, 20 s of debug's (113 ms a tile
  under ASan, against 23 ms in release), and 37 to 53 s of 43 to 59 s with
  four debug clients sharing four cores - the nightly's shape. Time
  queued for the lock is of the same size.
- **Not the imagery's decoding, not the uploads, not the frames.** Uploads
  are 0.3 s in every case; taking imagery to RGBA rounds to 0.0 s; the
  imagery's network fetches overlap each other and the builds (a level at a
  time, about 2 s each from here to EOX).

**CI's 285 s is not placed yet.** These figures are this machine's at CI's
cache state (nightly.yml keeps the downloads but never `cesium-*.sqlite`:
"DEM kept"), 43 to 59 s with four at once - not 285 s. The item stays open
until the line is read from a CI runner's log (frame_terrain's Linux debug
shot) and places that time, or names why it cannot.

**Named, not fixed here.** Two causes, each its own plan item now: the DEM's
whole-file downloads (its files are Cloud-Optimised GeoTIFFs, and only the
blocks under the view need fetching), and the serial build of tiles (the DEM
reader made safe to share, or one per worker). Neither is a one-hour change;
both are measured by this line.

**The test.** `frame_terrain.cmake` (both Mount Taranaki shots) now requires
the line, and holds its built, meshed and uploaded tiles to at least the
tiles the frame drew. With imagery the uploads count its textures as well,
so only the shot without imagery guards uncounted terrain-tile uploads. Seen red: with the terrain tiles' uploads left uncounted it
failed "the shot drew 26 tiles, but said its wait built 82 and uploaded 0";
reverted, green. With its meshed tiles left uncounted it failed "the shot drew 26
tiles, but said its wait built 80, meshed 0 and uploaded" (linux-release,
2026-12-03); reverted, green.

**CI's 285 s is still not placed.** On the full run 47101778700 the two
shots took 20.7 s and 55.9 s in Linux debug, and a passing test's output is
not in CI's log, so the line has not yet been read for the client that
waited 285 s; the item stays open until a slow CI run shows it.
