# Free buildings for the default scenery (2027-01-01)

Phase 15's "Free buildings for the default scenery". The open terrain had
no buildings. Now the world's buildings stand on it, with no key: Overture
Maps Foundation's, from OpenStreetMap and the satellite surveys, read a
range at a time from one archive of the world.

**What is drawn is not what is flown**: nothing collides with a building.
The ground an aircraft meets is still the open DEM alone (CLAUDE.md).
Buildings are drawn over the open terrain only: Google's tiles have their
own, and Cesium ion's terrain is not the DEM they stand on.

## What now works

- **Where they come from** (`docs/ASSETS.md`; REQUIREMENTS.md's open question,
  closed):
  - The source is Overture's buildings theme: one PMTiles archive of Mapbox
    Vector Tiles, 181 GB for the whole world, on AWS's open data bucket,
    under the ODbL.
  - OpenFreeMap's tiles, the other source with no key, were passed over:
    their terms forbid automated collection except a user's own offline
    downloads.
  - Overture keeps only its two newest releases. So the release read is the
    newest the bucket lists, asked at most once a day, falling back to the
    one before when the newest is not yet whole.
  - Every range read is kept in the cache under its release and the ETag
    of the archive's first range, and each is asked for with `If-Match` on
    that ETag. A range fetched under an old ETag while another thread found
    the archive changed is kept under the old one, never read as the new
    one's.
  - An archive that changed under its ETag, or has gone (403, 404, 412),
    loses what was kept of it, and the release is asked for again, once.
  - Offline, what was read before is read from the cache.
  (`world::BuildingArchive`, world/buildings.hpp.)
- **The archive is read here, with no new dependency**:
  - PMTiles version 3: the header, directories, leaves, Hilbert tile ids,
    and runs of tiles that share bytes (`world::PmtilesArchive`). A tile is
    found and fetched apart, so tiles are fetched in parallel while the
    directories are read under one lock.
  - gzip members, every header field included, with their CRC-32 and length
    checked (`world::inflate_gzip`).
  - Vector tiles' protocol buffers, read by hand (`world::read_vector_tile`).
  - All of it is read as hostile (THREATS.md).
- **A footprint and its height**:
  - Both layers are read, `building` and `building_part`, at zoom 14.
  - A building's height is its own `height`, else `num_floors` at 3 m a
    floor, else two storeys, 6 m. Over Sydney's centre 33,180 of 95,819
    buildings had a height or a count of floors.
  - A height past 900 m is taken for a mistake in the data.
  - Its bottom is `min_height`, else `min_floor`.
  - An outline with `has_parts` is left to its parts, as OpenStreetMap's 3D
    buildings are drawn, and underground buildings are left out.
  - Each polygon is cut to its tile's own edges, so a building across two
    tiles is had in halves and never twice.
- **Roofs are cut into triangles** by ear clipping (`world::triangulate`):
  - Each hole is bridged to a vertex it can see, and only to one whose
    inside faces the hole: a vertex a bridge has doubled is in the polygon
    twice, and the copy facing away crossed another bridge.
  - A hole touching its outline at a vertex is joined there, by a bridge of
    no length.
  - A vertex in line with its neighbours is cut away without a triangle.
  - A point is in line, and two points are one, within a part in a billion
    of their own scale. Tested exactly, three ears of one building
    (-33.906,151.239) were forced on CI's macOS release alone (run
    53111160791): another compiler's arithmetic put a point in line a hair
    to one side.
  - Roofs are cut in latitude and longitude, scaled to metres about each
    building's own first point. A footprint cut at a tile's edge runs along
    a parallel: straight in degrees, slightly bent in the mesh's plane,
    where its in-line points read as reflex. Cut in the mesh's plane, 31 of
    43,128 roofs had ears forced.
  - Over the 36 tiles about Sydney's centre, every one of 95,819 roofs
    covers its footprint exactly, and none has an ear forced.
- **Drawn near, standing on the DEM** (`gfx::BuildingTiles`, gfx/buildings.hpp):
  - Tiles within 4 km of the eye are had on four threads, nearest first
    (`gfx::building_tiles_in_range`):
    - The distance is measured along the ground and up to the eye's height
      above the ground of the last tile made, so from 10 km up none is had.
      Before any tile is made, the eye is taken to be on the ground, so a
      city 4 km up, El Alto, still has its first.
    - Each way about the eye's tile, as many tiles are looked through as the
      range needs there. A tile narrows with the cosine of the latitude, to
      0.5 km at Longyearbyen.
    - Tiles across 180 degrees are as near as they are.
  - Each tile is one mesh, lit by the sun. Walls rise from the lowest ground
    under a building's outline and go 2 m below it; roofs are flat.
  - Past 1.5 km a tile draws only its buildings at least 10 m tall or 30 m
    across. Over Sydney's centre that drew 21,490 of 43,128 buildings, and
    the buildings covered 15.8% of the frame, against 16.1% with every
    building drawn.
  - Tiles past 6 km are let go. A tile that failed is asked for again after
    a minute.
  - A tile whose footprints make nothing is a tile with none: the flight
    from Sydney to Melbourne found one, and the renderer refused its empty
    mesh.
  - A shot waits for them as for the terrain, and says what it drew. The
    view's "terrain all loaded" waits for them too.
  - The buildings read the DEM through the terrain's own ground, under one
    lock, so the two fetch each block once between them.
- **Their credit is on screen wherever any are drawn**: "Buildings (c)
  OpenStreetMap contributors, Overture Maps Foundation", the line Overture's
  own Explore tool shows for the ODbL.
- `--buildings on|off`, on by default, or off where `GLIDESLOPE_BUILDINGS`
  says `off`. `GLIDESLOPE_BUILDINGS_SOURCE` points the archive at a
  stand-in on the loopback alone.

## Verification

- `a_shot_of_sydneys_centre_shows_its_buildings_and_their_credit_on_vulkan`
  (tests/cmake/frame_buildings.cmake, with glideslope_buildings_check). The
  terrain screen from 320 m over the harbour looking at Sydney Tower, shot
  with the buildings and without:
  - 18 tiles drawn, 21,490 buildings, none pending, none failed, no ear
    forced.
  - Both frames' credits read back: the buildings' line on the first and not
    on the second.
  - 15.8% of the frame above the credits covered by buildings, against the
    5% held.
  - 28 s on linux-debug here.
- Unit tests (tests/unit/test_buildings.cpp):
  - gzip members from Python's own gzip inflate.
  - Every combination of the four optional header fields is read past, and
    every truncation, a wrong CRC or length, and a byte trailing are refused.
  - All 21,845 tiles of zooms 0 to 7 have their own ids, filling each
    level's range, each beside the one before, with the spec's figures.
  - A directory of 200 entries reads back as written, and is refused cut at
    every length.
  - An archive of 129 entries in 9 leaves finds all 128 tiles it holds and
    none of the 128 it does not, reading each leaf once; damaged archives
    are refused.
  - An archive whose 20 leaves hold 200 leaves of a tile each finds every
    tile, past the 64 leaves kept.
  - At the equator, Sydney, 60 degrees, Longyearbyen, 85 degrees, astride
    180 degrees over Fiji, and at El Alto with its ground known and not, the
    tiles asked for are exactly those within range of a 161 by 161 square
    walked by hand. From 10 km up over Sydney none is asked for.
  - A vector tile reads back every layer, property kind and ring.
  - The height rules are walked over all 128 combinations in both layers.
  - A building across a tile edge is had in halves making exactly its whole.
  - 15 polygons, convex, concave, with holes, touching and level holes, in
    line and repeated points, and Sydney's building whose courtyard touches
    its outline, are cut from every start in both windings,
    each covering exactly its area with no ear forced.
    Each is cut again with every vertex moved, by four nanometres at the
    most, as another platform's rounding moves it; the building macOS forced
    is one of them.
  - A building's walls face out of it, and out of its courtyard's middle
    too; its roof stands its height above its lowest ground, and its walls
    go below it.
  - The archive is read through a stand-in bucket: the newest release that
    answers, every range asked `If-Match`, offline from the cache, no
    listing within a day, a changed archive read anew, and a release gone
    while it was read giving way to a newer one.
- Live: `the_buildings_of_sydneys_centre_are_read_from_overtures_archive_and_every_roof_covers_its_footprint`.
  The 36 tiles about Sydney's centre from release 2026-12-16.0: 95,819
  buildings, 157 holes, every roof exactly covering its footprint. 47 s cold
  here.
- **Deliberate bugs**, each turning its test red, then reverted:

  | Bug | Test that failed |
  | --- | --- |
  | gzip's CRC-32 not checked | every gzip header field is read past... |
  | the Hilbert curve's rotation left out | every tile of the first eight zoom levels... |
  | a directory's offsets read one off | a PMTiles directory reads back as written... |
  | a run's end not checked | a PMTiles archive finds every tile it holds... |
  | leaves read again for every tile | a PMTiles archive finds every tile it holds... |
  | the version not checked | a PMTiles archive whose root or leaves are damaged... |
  | zigzag's sign dropped | a vector tile reads back every layer... |
  | floors taken as metres | a building's height is its own or its floors'... |
  | polygons not cut to their tile | a building across a tile edge is had in halves... |
  | a touching hole bridged elsewhere | every polygon of the set..., on Sydney's building whose courtyard touches its outline |
  | in-line vertices not cut | the live test: roofs' ears forced |
  | holes' walls wound as the outline's | a building's walls face out of it... |
  | walls not set below the ground | a building's walls face out of it... |
  | no fallback to an older release | the buildings archive reads the newest release it can... |
  | kept ranges not read back | the buildings archive reads the newest release it can... |
  | a changed archive's ranges kept | the buildings archive reads the newest release it can... |
  | leaves let go under the entry being read | the archive whose leaves hold leaves (AddressSanitizer: heap-use-after-free) |
  | a fixed three or five tiles each way | every tile within range...: Longyearbyen, 121 of 235 |
  | an unknown ground taken as sea level | every tile within range...: El Alto, 0 of 21 |
  | longitudes not taken across 180 degrees | every tile within range...: Fiji |
  | no second try when a release goes | the buildings archive reads the newest release it can... |
  | points in line and points repeated tested exactly | every polygon of the set..., its vertices moved: "points repeated" forced an ear |
  | the buildings' credit left off | a shot of Sydney's centre shows its buildings... (its credit lines) |
  | the buildings not drawn | a shot of Sydney's centre shows its buildings... (the share) |

## What was changed elsewhere, and why

- **Every test but this item's draws no buildings**: the test presets set
  `GLIDESLOPE_BUILDINGS=off` (CMakePresets.json), and the shot of Sydney's
  centre says `--buildings on`. A client test whose subject is a flight
  would otherwise wait on Overture's bucket for the buildings about Sydney
  airport, mesh them on four threads more, and draw them on every frame -
  what took the memory test from 197 s to 619 s.

- **The ten-thousand-frame memory test draws no buildings**
  (`--buildings off`). It pins the renderer's frame queue, which a building's
  mesh goes through as the terrain's does. Over Sydney's buildings:
  - The sanitized client on lavapipe took 619 s to draw the frames, against
    197 s without them, past the ten minutes a pull request's test may take.
  - Its memory climbed 76 MiB from frame 4,000 (1,056 to 1,132 MiB).
  - With AddressSanitizer's quarantine of freed memory cut to 8 MiB, the
    range was 52 MiB, within the 64 held. The climb was mostly the
    sanitizer holding what lavapipe freed each frame.
  - Without buildings the range was 35 MiB.
- The download module's range helpers are public (`content_range`,
  `range_header`, `get_range`), so the archive reads as the DEM does.

## Not shown

- **The review's race on a changed archive is fixed and not tested**: a
  range fetched under the old ETag while another thread found the archive
  changed is kept in the old ETag's directory. Building the two threads'
  order in a test was not done.
- **The other client tests run without buildings**, so nothing but the
  shot of Sydney's centre draws them with a flight's HUD and credits; the
  package checks' frames are drawn with them on.

- **The buildings' own memory over a long flight across a city is not
  measured**: tiles past 6 km are let go, and no test flies one past them.
- Roofs are flat. `roof_shape` and `roof_height` are in the archive and not
  read.
- One colour for walls and one for roofs, each building a shade its own.
  The archive's colours and materials are not read.
- A building's base is the DEM's lowest ground under it. The open terrain's
  coarse tiles can sit above or below that from afar, where the walls' 2 m
  footing hides most of it.
