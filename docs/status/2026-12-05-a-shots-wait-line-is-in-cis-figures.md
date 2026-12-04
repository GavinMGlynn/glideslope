# A shot's wait line is in CI's figures

**What was asked.** The shot's wait line (2026-12-03 status file) is said on
a passing test's standard output, which CI's log does not keep, so it had
never been read on a runner and the nightly's 285 s was unplaced.

**What now works.** `glideslope_shot_wait_figure` (`tests/cmake/client.cmake`)
appends the line to the test's `figures.txt` under the test's name, which CI's
"The figures said" step prints on every platform. It fails the test when the
shot did not say the line. Taken by `frame_terrain.cmake` (the DEM, imagery
and imagery-refused shots) and `client_kept_while_away.cmake` (the nightly's
window-client shots, both cases).

**Left out, named.** The other 45 scripts that pass `--shot` and use the
downloads cache (`grep -l -- --shot tests/cmake/*.cmake | xargs grep -l CACHE`,
less the two taken: client_hands_over, client_views, client_on_server,
frame_hud, frame_horizon, window_stations and the rest) do not append the
line. The client says it only when its shot waits on streamed terrain
(`src/frontend/client/main.cpp`, `if (terrain)`), so a mandatory check in each
would have to be told which case it is; a helper that appends the line only
when present would have avoided that, and was not chosen here. The two taken are the DEM's own
shots and the nightly's 285 s test; the others are a tail if these do not
place the 285 s.

**Verification.** Red: with the helper's pattern made one the line cannot
match (the line as if suppressed), `a_shot_of_mount_taranaki_matches_the_dem_
ray_cast_from_the_same_eye_on_vulkan` failed, "the shot did not say where its
wait for its terrain went"; reverted. Green: both tests pass here (linux-debug
ASan) and `figures.txt` holds the line, read here: Taranaki 45.3 s (DEM files
40.9 s, 81 tiles built 45.3 s, meshing and uploads ~0); kept-while-away "build"
136.4 s (DEM files 94.9 s, 150 tiles built 127.7 s), "pass" 24.8 s (DEM warm).
Again the wait is the DEM fetch then tile building.

## CI's figures

Read from draft run 47365922462 of #504 (linux-debug and windows-debug,
Vulkan on llvmpipe, the DEM's files in CI's cache - the imagery not all:
kept-while-away's "build" case fetched 79 tiles of it from the network).

| test | runner | wait | where it went |
|---|---|---|---|
| terrain shot (taranaki) | Ubuntu debug | 6.5 s | 81 tiles built from the DEM, 6.5 s; no fetch, mesh or upload time |
| terrain shot (taranaki) | Windows debug | 3.4 s | 81 tiles built, 3.4 s |
| kept while away, build | Ubuntu debug | 103.4 s | 143 tiles built 99.9 s; 79 imagery fetches 440 s summed in parallel (longest 24.5 s) |
| kept while away, pass | Ubuntu debug | 75.6 s | 149 tiles built 75.5 s; fetches 1.1 s (kept); mesh 0.1 s, uploads 0.3 s |
| kept while away, build | Windows debug | 50.3 s | 143 tiles built 48.4 s; fetches 222.7 s summed (longest 13.1 s) |
| kept while away, pass | Windows debug | 47.6 s | 150 tiles built 47.6 s; fetches 1.7 s |

**Placed, for these runs:** with the DEM's files cached (0.0 s on every
runner) the wait is the tiles built from the DEM, one at a time - 99.9 of
103.4 s and 75.5 of 75.6 s on Ubuntu, "waiting 221 s summed for their
turns". Imagery fetches overlap it and are not the long pole; meshing and
uploads are 0.1 s to 0.6 s. This is the "Terrain tiles are built from the DEM
one at a time" item's cost. Not every shot fits it: the same run's
imagery-refused D3D12 shots waited 28 to 37 s with 2.7 to 5.5 s of building -
fetches held back by design. **The 285 s was not seen**: CI's linux-debug is
ASan too, so ASan does not explain 103 s against 285 s; the nightly's load
(four multi-process tests at once, repeated) may. The nightly now prints its
figures as ci.yml does (a "The figures said" step, a line per repeat), so its
next run says it.

**The draft's gate.** Windows debug shard 3/14 failed on
`the_client_with_the_window_joins_the_server_server_txt_names`: "Installed
Vulkan doesn't implement the VK_EXT_headless_surface extension" (llvmpipe Mesa
26.2.0 on the runner), with GLIDESLOPE_REQUIRE_WINDOW set - a runner-image
matter, not this change's, which touches no window code. It is not fixed
here. The next draft run, 47389093860, passed that shard and went green;
the PR was marked ready from it.

**Still open.** The 285 s is not placed until a CI or nightly run's line is
read and its time put in fetch, build, mesh or upload.
