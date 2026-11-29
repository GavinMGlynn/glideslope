### The late imagery refusals wait for the root tile's imagery before any go, 2026-11-29

**What was wrong.** `a_window_client_whose_imagery_refusals_come_late_waits_for_them_and_draws_as_deep_as_without_imagery`
failed once in 239 CI runs since 2026-11-15: Windows debug, job 141139335502
of run 46196226994. It reported "the late refusals were not built". The frame
itself was right (26 tiles to level 7, as without imagery). The moment the
test exists to build never came.

**Why.** With `--test-imagery-late` the client gathers the imagery's first
fetches until everything has stood still. It lets the shallowest go, holds the
rest, and lets those go only when the shot's wait is at 100% without them.
Locally the gather always holds the root tile's own imagery (4 fetches at
level 6, 37 held). Then only the root's imagery fails before the release, and
nothing can wedge. On that Windows run the gather ended earlier: 4 fetches at
level 7 went and 27 were held, so the root's imagery was not among them. Five
overlay tiles failed before the release. The root's failure landed above
tiles beneath it whose own failures came after, and Cesium Native wedged them
(`imagery_wedged`). The client gave the imagery up, the wait reached 100% with
nothing in flight, and the shot ended before the held fetches ever went.
Traced locally with temporary logging (since removed): Cesium Native's
progress stays at 100% with wedged tiles in it. What kept the release back
was the client's own rule that no tile be wedged, and the give-up then
followed one look later.

**What changed.**
- `gfx::TerrainTiles`: with the late hold, the gather ends only once the root
  tile's imagery has been asked for (its overlay tile loading or settled),
  and everything has stood still again since. So the first fetches to go are
  always the root's.
- The client says "the late refusals were not built" when it gives the
  imagery up while the late fetches are still held, and the test fails on
  that line by name.

That is still not proof against everything: a tile beneath the root whose
imagery needs exactly the root's fetches would fail along with it, and could
wedge. If that ever happens, the run fails saying the situation was not
built. It does not pass, and it does not fail on some other check. And if the
root's imagery is never asked for at all, the gather holds until the
existing 120 s backstop, which lets everything go and fails the test on its
own message: that backstop, the one wall clock here, is how such a run
ends.

**Verification.**
- The early gather was forced by making every look count as standing still
  (a temporary hack, reverted). The old code then let 2 fetches go at
  level 10, a tile beneath the root, which is the Windows shape. The new
  code under the same forcing still let the root's 4 go at level 6, 3 of 3
  runs.
- The forced old code did not go on to wedge locally (3 of 3 released at
  100%). The wedge itself was seen only in CI's log.
- The new check was seen red: a deliberate bug (the give-up taken at once
  while the late fetches were held, reverted) failed the test with "the late
  situation was not built".
- The test passed 20 of 20 on linux-debug, and once on Windows debug
  (`tools/windows_build.sh`). The 10 other imagery-refused and imagery tests
  pass, 10 of 10.
- The plan item stays open. Its clean week on CI restarts from the day this
  lands.
