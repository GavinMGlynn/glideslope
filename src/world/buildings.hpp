#pragma once

// The world's buildings, for the default scenery: Overture Maps Foundation's
// buildings theme, read a tile at a time from its PMTiles archive on AWS's
// open data bucket, with no key (docs/ASSETS.md; REQUIREMENTS.md section 4.1).
//
// **Why Overture's archive.** It is OpenStreetMap's buildings with the
// footprints Microsoft, Google and Esri found from imagery where OpenStreetMap
// has none, under the ODbL; it is one file of the whole world, asked for a
// range at a time as the DEM's files are, from a bucket made for that; and it
// carries heights and floor counts. OpenFreeMap's tiles, the other source
// with no key, are offered under terms that refuse "automated" collection
// except for a user's offline download - a flight's fetching is neither
// clearly.
//
// **What is drawn is not what is flown.** Nothing collides with a building:
// the ground an aircraft meets is the open DEM alone (CLAUDE.md). That
// buildings are seen and not felt is the disagreement REQUIREMENTS.md section
// 4.1 accepts.
//
// This is the part that needs no GPU: tiles to footprints, footprints to
// triangles, and the archive fetched and kept. gfx/buildings.hpp draws them.

#include "world/download.hpp"
#include "world/geodesy.hpp"
#include "world/pmtiles.hpp"
#include "world/vector_tile.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace glideslope::world {

// **The zoom level buildings are read at**: the archive's finest, where its
// footprints are whole. A tile there is 2.4 km across at the equator, 2.0 km
// at Sydney's latitude.
inline constexpr unsigned buildings_zoom = 14;

// **Metres a floor**, for a building whose floors are counted and whose
// height is not: a storey of an office or a flat with its slab, the figure
// OpenStreetMap's own 3D renderers take (wiki "Simple 3D buildings").
inline constexpr double metres_a_floor = 3.0;
// **A building's height when nothing says it**: two storeys. Of a tile over
// Sydney's centre, 516 of 1,665 buildings had neither a height nor a count of
// floors (2027-01-01).
inline constexpr double unknown_height_m = 2 * metres_a_floor;
// **The tallest believed**: a height past this - Burj Khalifa is 828 m - is
// taken for a mistake in the data and drawn as unknown_height_m.
inline constexpr double tallest_believed_m = 900.0;

// A building, or a part of one, as its footprint and the heights it spans.
struct Footprint {
    // In degrees: the exterior ring, then its holes, each not closed.
    std::vector<std::vector<std::array<double, 2>>> rings; // {latitude, longitude}
    double height_m = unknown_height_m; // its top, above the ground beneath it
    double min_height_m = 0.0;          // its bottom: above the ground for a part raised off it
    bool operator==(const Footprint&) const = default;
};

// How the footprints of one tile were had.
struct TileFootprints {
    std::vector<Footprint> footprints;
    // Features of the layers read that were not drawn, by why: underground;
    // an outline whose parts are drawn instead; not a polygon.
    std::size_t underground = 0;
    std::size_t outlines_of_parts = 0;
    std::size_t not_polygons = 0;
};

// The footprints of tile (z, x, y) of the archive, from its decompressed
// vector tile: the "building" layer's and the "building_part" layer's, each
// polygon cut to the tile's own edges - a building across two tiles is had in
// halves, one from each, never twice - with its height from its `height`, or
// `num_floors` floors, or unknown_height_m; and its bottom from `min_height`
// or `min_floor`. An outline with `has_parts` is left to its parts, as
// OpenStreetMap's 3D buildings are drawn. Throws VectorTileError if the tile
// is malformed.
TileFootprints footprints_in_tile(std::span<const std::uint8_t> tile, unsigned z,
                                  std::uint32_t x, std::uint32_t y);

// The web map tile at zoom `z` holding a place: x east from 180 W, y south
// from 85.05 N.
std::array<std::uint32_t, 2> tile_holding(double latitude_deg, double longitude_deg, unsigned z);
// The latitude and longitude of a point on tile (z, x, y)'s grid, `fx` and
// `fy` from 0 to 1 across it east and south.
std::array<double, 2> tile_place(unsigned z, double x, double y);

// **A polygon cut into triangles** by ear clipping, each hole first joined
// to the exterior by a bridge to a vertex it can see. `rings` in a plane,
// the exterior first, in either winding; the triangles index the rings'
// points counted on through them, and wind anticlockwise.
struct Triangulated {
    std::vector<std::uint32_t> triangles; // three indices a triangle
    // Ears cut where no true ear could be found - a ring that crosses itself,
    // or a hole that touches its exterior: the triangles still cover the
    // polygon, but may overlap or overreach it by what the fault is.
    std::size_t forced = 0;
};
Triangulated triangulate(const std::vector<std::vector<std::array<double, 2>>>& rings);

// A ring's area in its plane: positive anticlockwise, x right and y up.
double signed_area(const std::vector<std::array<double, 2>>& ring);

// **Overture's open data bucket**, and where in it a release's buildings are.
inline constexpr std::string_view overture_bucket =
    "https://overturemaps-extras-us-west-2.s3.amazonaws.com";
std::string overture_buildings_url(std::string_view bucket, std::string_view release);
// The listing of the bucket's releases of tiles, S3's ListObjectsV2 by prefix.
std::string overture_releases_url(std::string_view bucket);
// The newest release a listing names, or nothing if it names none. Releases
// are named by their date, YYYY-MM-DD.N, so the newest sorts last.
std::optional<std::string> newest_overture_release(std::string_view listing);

// **Where the buildings may be asked instead of Overture's bucket**: a
// stand-in on the loopback, as for the DEM (dem_source_allowed), and nothing
// else. GLIDESLOPE_BUILDINGS_SOURCE names it.
std::string buildings_bucket();

// The buildings' notice, for the screen wherever any are drawn: Overture's
// archive names OpenStreetMap and itself.
inline constexpr std::string_view buildings_credit =
    "Buildings (c) OpenStreetMap contributors, Overture Maps Foundation";

// **The archive of the world's buildings, fetched a range at a time and kept.**
//
// Its release is the newest the bucket lists, asked once a day at most and
// kept in the cache with the day it was asked; Overture keeps its two newest
// releases' tiles and takes older ones away, so a release that is gone (403,
// 404) is asked for again, once. Every range read is kept in the cache under
// its release, and read from there after; each is asked with If-Match on the
// ETag the archive's first range came with, so every byte is of one file.
//
// Safe to use from several threads: the archive's directories are read under
// a lock, its tiles outside it.
class BuildingArchive {
public:
    using Clock = std::function<std::chrono::system_clock::time_point()>;
    BuildingArchive(std::filesystem::path cache, RangeFetch fetch,
                    std::string bucket = buildings_bucket(),
                    Clock now = [] { return std::chrono::system_clock::now(); });

    // Tile (buildings_zoom, x, y)'s footprints, or nothing if the archive has
    // no buildings there. Throws DemError - the download module's error -
    // when the fetch fails past its tries, and PmtilesError or
    // VectorTileError when the archive is malformed.
    std::optional<TileFootprints> tile(std::uint32_t x, std::uint32_t y);

    // The release being read, once one is.
    std::string release() const;
    // Ranges fetched over the network, rather than read from the cache.
    int ranges_fetched() const;

private:
    struct Opened;
    // The release to read, opened: under the lock. `again` when the one
    // being read has gone.
    std::shared_ptr<Opened> open(bool again);
    // Bytes of the release's archive, from the cache or else fetched into it.
    std::vector<std::uint8_t> read_range(const Opened& opened, std::uint64_t offset,
                                         std::uint64_t length);

    std::filesystem::path cache_;
    RangeFetch fetch_;
    std::string bucket_;
    Clock now_;
    mutable std::mutex mutex_;
    std::shared_ptr<Opened> opened_;
    std::atomic<int> ranges_fetched_{0};
};

} // namespace glideslope::world
