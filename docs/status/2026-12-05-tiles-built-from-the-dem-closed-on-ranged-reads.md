# Tiles built from the DEM: their time halved by reading only its blocks

**What was asked.** A debug shot's wait spent 37 to 53 s building terrain
tiles from the DEM, with four clients at once, the tiles built one at a time.
The item's verification: the wait's build time, four debug clients at once,
at least halved.

**What now works.** The time is cut by far more than half, by #503 (the
client reads only the DEM's blocks it needs, by byte range, and its coarse
tiles from the overviews; 2026-12-05-the-client-fetches-only-the-dems-blocks.md),
not by building in parallel. Most of a build had been decompressing the DEM;
with only the blocks under a tile read, there is little left to build. Tiles
are still built one at a time.

**Verification.** Read from the shot's wait line (2026-12-05 status file, a
shot's wait line in CI's figures):

| case | before #503 | after |
|---|---|---|
| four debug clients at once, here (linux-debug) | 37-53 s | 3.6-3.9 s |
| kept while away, "build", CI Ubuntu debug | 99.9 s | 9.8 s |
| kept while away, "pass" (DEM warm), CI Ubuntu debug | 75.5 s | 9.5 s |
| kept while away, "build", CI Windows debug | 48.4 s | 3.5 s |
| kept while away, "pass", CI Windows debug | 47.6 s | 3.3 s |
| Taranaki terrain shot (Vulkan), CI Ubuntu debug | 6.5 s | 3.3 s |
| Taranaki terrain shot (Vulkan), CI Windows debug | 3.4 s | 2.1 s |

Before: the 37-53 s from 2026-12-03-a-shots-wait-for-its-terrain-is-placed.md
(linux-debug ASan, the DEM's files kept); CI's from draft run 47365922462 of
#504. After, here: main after #503, measured as #505's baseline - this WSL
machine (20 threads), linux-debug ASan, the c172p at Sydney, `--headless
--gpu-driver vulkan --size 480x300 --view cockpit --shot-at 1200`, the DEM's
files kept, the imagery's cache empty, each client its own cache; one
client's build 2.1 and 2.3 s, and four on 4 cores 5.3 to 6.1 s. CI's from
run 47450496572 (#489's full run, on main with #503).

**Parallel building, tried and not taken.** #505 made one `world::Dem` safe
to ask from many threads and built tiles on a pool of their own. Measured
against main after #503 it was no faster - four at once 4.4-4.9 s against
3.6-3.9 s, one client 2.6-2.7 s against 2.1-2.3 s - because Cesium asks for
a tile's children only once the tile has loaded, so the builds mostly follow
one another and the pool waits. It was closed unmerged, its branch kept. If
the build time grows again, decompressing a tile's blocks in parallel before
it is meshed is the next step it named.

**Still open, elsewhere.** The nightly's 285 s wait is the "A shot's wait for
its terrain is long" item's, not placed until the nightly's figures are read.
