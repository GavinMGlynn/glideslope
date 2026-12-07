# The HUD tests' imagery comes from a file (2026-12-08)

**The item** (Phase 12c): on Windows debug, Direct3D 12 (run 47497844937),
`the_hud_shows_the_flights_state_at_the_tick_it_was_shot_on_direct3d12`
read every figure right and the first credit line as "????".

**The cause.** The HUD was right. The frame CI kept shows three lines of
credits, whole: the DEM's two and the weather's, and not the imagery's. The
client leaves the imagery's credit out when every tile drawn is on the DEM's
colours, its imagery not to be had. The check, told to expect it, looked for
the first line higher up, where the HUD's green horizon line crossed, and
read that as "????". The test's imagery came from the live service. That
the service failed on that run is inferred from the frame, not said in CI's
log; the imagery refused on purpose here (`--test-imagery-url` at a port
nothing listens on) gives the same reading.

**What changed.** frame_hud.cmake's three tests have their imagery from
glideslope_http_stub, as they had their weather: one grey tile
(tests/data/imagery/grey.jpg, 256 by 256, 672 bytes) for every tile asked
for, and the stub must have answered some. The jet's HUD test, which is of
her Mach number and flight level, flies with `--imagery off`.

**Verification.**

- The three tests and the jet's, linux-debug, Vulkan: 4 of 4.
- **Seen red**: the stub given no imagery to answer with; "credit line 1
  reads " ????"", as on CI. Reverted.
- On Direct3D 12 on the Windows machine, windows-debug: 50 of 50, none
  skipped, 728 s in all.

**Found meanwhile**: a take-over's first correction 0.88 m on main's macOS
release run 47711164639, its own Phase 12c item.
