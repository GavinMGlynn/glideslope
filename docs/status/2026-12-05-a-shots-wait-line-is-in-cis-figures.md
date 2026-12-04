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

**Left out, named.** The other 46 scripts that pass `--shot` with the
downloads cache (client_hands_over, client_views, client_on_server,
frame_hud, frame_horizon, window_stations, and the rest of
`grep -l -- --shot tests/cmake/*.cmake`) do not append the line: each keeps
the client's output in its own variable, and not every one's shot waits on
streamed terrain, so a mandatory check in each would have to be told which
case it is, which was not worked out here. The two taken are the DEM's own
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

(to be filled from the full run)

**Still open.** The 285 s is not placed until a CI or nightly run's line is
read and its time put in fetch, build, mesh or upload.
