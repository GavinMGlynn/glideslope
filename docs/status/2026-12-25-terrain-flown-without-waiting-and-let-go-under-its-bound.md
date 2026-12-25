# Terrain flown without waiting, and let go under its bound (2026-12-25)

Phase 15's first item, **ticked**: "Terrain over the whole Earth, streamed
as an aircraft flies". The 2026-12-24 file
(2026-12-24-terrain-over-the-whole-earth-streamed-as-an-aircraft-flies.md)
covered the Earth with terrain and flew an eye that waited for it; it named
two gaps, both closed here.

## What now works

- **`--route-speed M/S`** flies the terrain screen's eye along `--route` at
  that many metres a second of the clock, without waiting for anything. It
  starts once its first terrain is drawn, as a flight starts on ground
  already drawn, and says on how many frames a tile was drawn where the
  middle of its view meets the ground 30 km ahead, the kilometres flown with
  none, and the longest stretch of them.
- **`--terrain-cache-mib MIB`** sets the open terrain's bound on what its
  tiles hold (`gfx::TerrainOptions::cached_bytes`, 256 MiB unless given).
- **The tiles let go are counted** (`TerrainTiles::Counts::let_go`, each
  tile's drawn resources freed), and both route lines say it.

## Verification

`an_eye_flown_from_sydney_to_melbourne_at_2500_mps_without_waiting_sees_terrain_every_frame_and_lets_tiles_go_on_vulkan`
(`tests/cmake/terrain_route_flown.cmake`, LABELS timing): Sydney's airport
to Melbourne's, 705.3 km at 10,000 m, 320x240, imagery off, at 2,500 m/s
under a bound of 32 MiB. Linux release, here, and on Windows release on
Vulkan and Direct3D 12:

- 17,319 of 17,319 frames with terrain where the eye looked, 0.0 km of the
  way without it (993 at level 1, 5,699 at level 2, 10,627 at level 3);
- 565 tiles let go, and they held 33,515,112 bytes at most, of 33,554,432.

Seen red:
- at 100,000 m/s: terrain on 1,160 of 1,163 frames, 0.9 km without it just
  after the start;
- with the default bound of 256 MiB: no tile let go, 70.7 MB held at most;
- with a bound of 4 MiB: the tiles held 15.2 MB, past it.

**The bound is held with 0.12% to spare** (33,515,112 of 33,554,432 bytes,
the same in two runs). Cesium Native lets tiles go until what it holds is
under the bound, but never the view's own: at 4 MiB the view's came to
15.2 MB and held it past the bound, as Cesium Native means it to. So the
check holds what the client claims - under the bound - for a bound above
what the view needs, as 32 MiB is here by about half.

At 2,500 m/s with the default bound the tiles held 87 MB at most, and none
were let go. With Cesium Native's 20 tile loads at once cut to two, so that
its own priority would choose the view's middle next, the flight was just
as green - so that was taken out, as nothing shown needed it.

**On the clock**, so LABELS timing: CI runs it in its release presets
alone, as for the other tests bounded against the wall clock.

**What it does not show**: the DEM's blocks were already fetched, as CI's
downloads are. From cold they are fetched one at a time, each on a new
connection (the Phase 15 item "A cold start fetches the DEM's blocks one at
a time"); the 43.5 s wait the 2026-12-24 file names was a debug build's,
waiting at each place.

## Also

- `--route-speed` without `--route`, or with `--route-step`, is refused.
- Imagery is off on both route tests: how fast the imagery streams at
  speed is not shown.
- `hung_coverage.cmake`'s counts take in the new script, which runs one
  program.

- The waited route test (`terrain_route.cmake`) reads the tiles let go in
  the line it parses; its checks are as before.
- Seen once on #591's last full run, and staying on pull requests:
  `a_shot_of_mount_taranaki_drapes_the_open_imagery_where_it_belongs_on_vulkan`,
  Ubuntu debug (run 51670499960): tiles.maps.eox.at reset the connection
  ("Recv failure: Connection reset by peer"); the rerun passed. An EOX reset
  failed the Vulkan memory test once before (2026-11-03), a different test.
