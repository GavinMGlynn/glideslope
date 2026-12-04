# Terrain tiles built from the DEM in parallel - not yet faster

**What was asked.** The open terrain's tiles were built from the DEM one at
a time (`DemLoader` under one lock, its height source "never two calls at
once"). Verification: the wait's build time, four debug clients at once, at
least halved. **Not met: the item stays open.**

**What now works.**

- **One `world::Dem` is safe to ask from several threads at once.** Its
  tile and block caches are kept under a lock; a block is inflated outside
  it, one block once, whoever else wants it waiting on that inflation
  (a shared future); tiles and blocks are shared pointers, so one let go of
  by the cache, or taken away and had anew, stays whole for a query still
  reading it, and a block inflated from a tile let go of meanwhile is not
  kept. A tile's file is opened, and taken away, under the lock, so its
  `DemTiles` are never asked twice at once. Single-threaded, every query
  answers what it did: the selftest hash is unchanged (linux-debug
  5b8493497b1073e2).
- **Tiles are built on threads of their own** (`TerrainTiles`' `builders`,
  as many as Cesium Native's workers), not on Cesium Native's workers, whose
  fetches hold a thread while the network answers: tiles queued behind them
  waited 150 s summed in a 15 s wait when first moved onto those workers.
- **The wait line says the builds' own clock**: "B tiles built from the DEM
  in S s summed, W s while any was building, waiting Q s summed for a
  worker". Serial builds' sum was that clock; parallel ones' is not.

**The figures** (this WSL machine, 20 threads, linux-debug ASan, the c172p
at Sydney, `--headless --gpu-driver vulkan --size 480x300 --view cockpit
--shot-at 1200`; the DEM's files kept, the imagery's cache empty, each
client its own cache):

| case | before: building | after: while any was building | wait, before / after |
|---|---|---|---|
| one client | 2.1, 2.3 s | 2.6, 2.7 s | 13.4-14.3 s / 13.9-14.0 s |
| four at once | 3.6 to 3.9 s | 4.4 to 4.9 s | 13.7-14.4 s / 13.8-14.4 s |
| four at once, on 4 cores | 5.3 to 6.1 s | 3.6 to 4.9 s | 14.6-16.4 s / 13.5-15.8 s |

The 37 to 53 s of the item were measured before #503: coarse tiles now
read the DEM's overviews, and building is 2 to 6 s of a 14 s wait here,
which is the imagery's fetching.

**Why it is not faster.** About 40 to 60 blocks are inflated a shot, 3.1
to 3.4 s of inflating summed (measured with a counter, since removed) - most
of a serial build's 3.7 s. Cesium Native asks for a tile's children only
once the tile has loaded, so the root, then its four children, are built
first, each needing blocks no other tile has inflated yet: the inflations
lie on one path, and threads beside it wait on them (summed build time rises
to 11 to 23 s, nearly all of it waiting). More threads add contention, not
throughput. **What would halve it**, not done here: inflating a tile's
blocks in parallel before it is meshed (the blocks it needs are known from
its rectangle and spacing), or a faster inflate in debug builds.

**Tests.** `two_threads_asking_one_dem_for_heights_in_two_blocks_inflate_
them_side_by_side` holds each of two threads' block reads until the other
is reading too. Seen red: with every inflation behind one static mutex it
failed after its minute, "0 of the 2 reads held met another"; reverted.
`terrain_tiles_built_from_one_dem_on_many_threads_are_those_built_one_at_a_
time` builds 85 tiles (a four-level quadtree over four cells, both the
overview and the full resolution, 400 blocks against a cache of 64) on one
Dem from 4 to 8 threads and compares each, bit for bit, with the same built
serially, and asserts all 85 compared. Seen red against main's Dem: it
aborted ("_List_node_base::_M_transfer: Assertion '__first != __last'
failed"). Both pass 20 runs of 20 here, and under ThreadSanitizer (clang,
a standalone build of the DEM's tests: no reports in five runs each; the
same build of main's Dem reports data races).
