# The client fetches only the DEM's blocks it reads

**What was asked.** A cold shot fetched the DEM's whole files: 18 Copernicus
GLO-30 1-degree GeoTIFFs, 575 MB, 96 s of a 112 s wait (2026-12-03). The
flight's terrain covers 3 by 3 cells (`cells_around` with radius 1,
`client/main.cpp`), but its heights at and one tile cell past the region's
edges are interpolated from the ring of cells around it, so the files of 5
by 5 cells are opened - those with land, 18 at Sydney. Only the blocks under the view are
needed. Verification: a cold shot's DEM fetch, said by its wait, at least
halved.

**What was searched first.** "Copernicus DEM GLO-30 COG AWS s3
copernicus-dem-30m tile size 1024 DEFLATE overviews internal tiling": the
bucket's own readme (copernicus-dem-30m.s3.amazonaws.com/readme.html - the
COGs drop the shared edge row and column so overviews halve evenly), a
Sentinel Hub forum thread (3600 by 3600, DEFLATE), and a third party's
README saying 1024-sample blocks, which nothing official states. So the
layout was read from the bucket itself: a ranged GET of the first 64 KiB of
`Copernicus_DSM_COG_10_S34_00_E151_00_DEM.tif` answered 206 with
`Accept-Ranges: bytes` and the same ETag as the whole file, and its IFDs
say: 3600 by 3600 in 1024 by 1024 tiles (16 blocks, 4 KB to 2.9 MB each),
DEFLATE with the floating-point predictor, and three overviews - 1800 (4
blocks), 900 and 450 (one block each, 1.1 MB and 0.3 MB) - every IFD within
the first 1260 bytes, the coarsest overview's block next.

**What now works.**

- **The client's terrain reads the DEM in ranges** (`world::RangedTiles`,
  used by `client/terrain.cpp`'s ground). A tile whole in the cache is read
  from there as before. Otherwise its first mebibyte is fetched and kept, with
  the ETag and size they came with, in
  `copernicus-dem-30m-blocks/<tile>/header.bin`, and every read past them -
  a block, for the Dem - is fetched as exactly that range and kept beside it
  under the ETag. A bucket that answers a range with the whole file has it
  checked against its ETag and kept whole, as before; so is a file no longer
  than the first range (cells mostly sea). The first range is a mebibyte
  rather than the layout's 1.3 kB because the coarsest overview's block
  follows the layout, and it is all a coarse tile reads of a cell: one
  request per cell rather than two. Water masks are
  fetched whole, as before (the terrain does not read them).
- **Coarse terrain tiles read the DEM's overviews**
  (`Dem::coarse_height_above_geoid`, `gfx::TerrainOptions::coarse_heights`).
  Every tile's 32 cells were point samples of the full resolution, so the
  root tile over 3 by 3 degrees touched every block of every cell: ranges
  alone would have fetched nearly all of it. A tile now reads the coarsest
  overview whose spacing is no coarser than its own; an overview sample is
  taken for the mean of the square it stands for, placed at the square's
  centre, and interpolated within its cell. **That is checked against the
  bucket for one file and one overview, not assumed everywhere**: in
  `Copernicus_DSM_COG_10_S32_00_E149_00_DEM.tif`, the first overview's
  first 200 by 200 samples are the means of their 2 by 2 squares to within
  3e-5 m (7.7e-6 m on average), and 0.75 m on average from the square's
  top-left sample (a script reading the file with Python's zlib, in this
  item's scratch directory). The other overviews, and other files, follow
  GDAL's same averaging by every sign, but were not read. Tiles at the DEM's own spacing read the full
  resolution exactly as before. A coarse tile need not meet a finer
  neighbour vertex for vertex now; the skirts cover it, as they already
  cover tiles of different levels.
- **Unchanged**: the server, `glideslope_cli`, and the client's flight (its
  collision ground, and the air's lift through `TilesAhead`) still fetch
  whole files - the flight still takes its own cell whole, ~40 MB, during
  the shot, and outside the wait's DEM figure as before. **The exception is
  the client's reference ground** - `client::ground_at` and
  `flown_ground_at`, which `--mismatch` holds the drawn terrain to, and
  which places a METAR's sky (`client/main.cpp`) - which shares the
  terrain's `Ground` and so now reads ranges too, kept so: a second, whole
  reader there would fetch whole each cell it asks of, undoing the gain. Their heights are the full
  resolution's, read by the same code from the same bytes, so bit for bit
  what the whole file gives for as long as the object in the bucket is the
  one its kept header's ETag names (the first test below); once it is
  replaced, the next block read is refused and the tile had anew in the new
  version, as the server's next whole download would be.
- **A tile replaced in the bucket again is had anew again.** A Dem took a
  tile away and had it anew once a session, and failed every later query of
  it; a second replacement would have lost the cell's terrain for the
  session. It now remembers the version it took away (the ETag, for ranged
  bytes): the same version found wanting again fails as before, a new one is
  had anew. And a read of an overview whose file came back with other
  overviews, or none, is worked out again on the new file's images rather
  than read past them.

**What is pinned now.** As before, the dataset is pinned by where it is
fetched from (the bucket's GLO-30 path) and a whole file is held to its
ETag, the MD5 of the object. A tile read in ranges cannot be hashed whole.
What holds it to the same bytes the server reads: every range after the
header is asked with `If-Match` on the header's ETag, so all of a tile's
bytes come from the one object whose MD5 that ETag is - S3 answers 412 if
it has changed, and then everything kept of the tile is taken away and the
tile had anew; every answer must be 206 with that ETag, the Content-Range
asked for, the size the header gave and exactly the bytes asked. A block is
not checked against a digest of its own - S3 gives none - beyond TLS and
its decompressing to exactly its size; one that does not is taken away and
had anew once, as a damaged whole file is.

**The figures** (`glideslope --headless --gpu-driver vulkan --size 480x300
--shot .. --view cockpit --shot-at 1200`, the c172p at Sydney, linux-release,
this WSL machine; cold: a scratch `GLIDESLOPE_CACHE` with only the geoid's
zip and the runways copied in - no DEM, no Cesium cache).

| build | wait | DEM fetched (the wait's figure) | DEM kept after | tiles built |
|---|---|---|---|---|
| main (b7f096f6) | 110.3 s | 93.2 s, 18 whole files | 553 MB | 176 in 99.0 s |
| ranges, 64 KiB first range | 70.3 s | 58.7 s, 34 ranges | 8.8 MB ranged + 21 MB | 176 in 59.5 s |
| ranges, 1 MiB first range | 56.3 s | 43.1 s | 16 MB ranged + 21 MB | 178 in 44.3 s |
| the same, again | 55.0 s | 42.4 s | | |
| the same, again | 56.0 s | 43.3 s | | |

The DEM's fetch is 46% of what it was, the wait half. The "+ 21 MB" is the
aircraft's own cell, fetched whole by the flight (its collision ground),
which the terrain then reads from the cache. **What is left is requests, not
bytes**: 16 ranges of a mebibyte or less take 43 s, 2.7 s each - a new
connection to the bucket in Frankfurt for each, and TCP's slow start - where
the whole files came at about 6 MB/s. The terrain asks one at a time (its
DEM reader is behind one lock, the next item's); reusing connections, or
fetching every cell's first range at once, would take most of the rest.

**The tests.**

- `a_tile_read_in_ranges_gives_every_height_the_whole_file_gives_bit_for_bit`:
  a 72 by 72 tile in 16-sample blocks with an overview, served by a fake
  bucket that answers ranges as S3 does; every height and coarse height at
  every half-sample of the tile's interior (142 by 142, asserted) compared
  bit for bit with the same file read whole; all 25 full-resolution and 9
  overview blocks fetched once each, nothing else touching a block's bytes;
  a second Dem over the same cache asks the bucket nothing.
- `a_height_fetches_only_the_block_it_lies_in`: one height fetches the one
  block under it and no other.
- `a_tile_changed_since_its_header_was_kept_is_had_anew_and_never_mixed`:
  the bucket's file replaced after its header was kept: the If-Match is
  refused, the tile had anew, and the height is the new file's; a bucket
  answering ranges whole has the file kept whole, and refused when it does
  not match its ETag.
- `a_ranged_read_refuses_every_answer_but_the_range_asked_of_its_one_file`:
  a block answered with another ETag, another file size, a byte short, or a
  200 each fails its query; a garbled `header.bin` (an overflowing size, or
  no header at all) and a file no longer than its first range each still
  give the whole file's height. Six cases, asserted.
- `a_tile_replaced_twice_is_had_anew_each_time_and_its_overviews_read_afresh`:
  the bucket's file replaced twice under one Dem, each time the new file's
  height; then replaced by one without an overview mid-way through coarse
  reads, and the coarse height is the new full resolution's.
- `a_coarse_height_is_read_from_the_overview_at_its_squares_centres`: a
  plane, whose overview means are the plane at each square's centre; every
  quarter-sample of the overview's interior (281 by 281, asserted) at three
  spacings.

**Seen red.** With the overview's sample put at its square's corner rather
than its centre, the coarse-height test failed "at row 0.5, column 0.5,
spacing 2 samples: 18 rather than 14". With each block's range asked one
byte late (`range_header(offset + 1, last)`), all three ranged tests failed:
"answered bytes=35198-35199 with other bytes than asked for, and it was had
anew as it was". With a block's ETag no longer compared, the refusals test
failed "a block answered with another ETag is refused: none, and the
height 1804.528732". With a tile taken away refused again whatever its
version, the replaced-twice test failed "... is no longer the file its
header came from, whose ETag was 61a06fb6..., and it was had anew as it
was". With the overview check after a tile is had anew switched off, it
died reading past the new file's images (a numerical exception). Each
reverted, green (linux-release).

