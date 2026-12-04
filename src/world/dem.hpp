#pragma once

// Heights anywhere on Earth, from the Copernicus DEM.
//
// **Where the ground is.** The DEM is a grid of heights above the EGM2008 geoid
// at points one arc-second apart in latitude (GLO-30; three in GLO-90) and
// further apart in longitude towards the poles, in 1-degree tiles. A height
// between points is interpolated bilinearly from the four around it, which
// near a tile's south or east edge come from the next tile - whose spacing in
// longitude can differ (at 50 degrees, and wherever a 90 m tile meets a 30 m
// one), and then that tile's own row or column is interpolated to the point
// needed. So the surface is continuous everywhere: across tiles, across the
// antimeridian, and onto the sea, which the DEM has no tiles for and whose
// height above the geoid is zero.
//
// Positions on the grid are kept in whole half-arc-seconds, in which every
// spacing either dataset uses is a whole number, so the edge of one tile meets
// the next exactly rather than to within a rounding error.
//
// **Which tiles exist** is `assets/dem/coverage.txt`: 30 m where there is a
// tile, 90 m where only that exists (25 cells around Armenia and Azerbaijan),
// or neither. Where the tiles come from - a directory, a download - is a
// DemTiles.
//
// **Where there is water.** Each tile is published with a water body mask on
// the same grid, which says of each sample whether it is ocean, lake or river
// or none (the Copernicus DEM Product Handbook, v5.0, table 8). A place is
// what its nearest sample says; the sea, which has no tiles, is ocean.

#include "world/byte_source.hpp"
#include "world/geoid.hpp"
#include "world/geotiff.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <list>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace glideslope::world {

struct DemError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

enum class DemDataset { none, glo30, glo90 };

// What the water body mask says of a place, by the values it stores.
enum class Water : std::uint8_t { none = 0, ocean = 1, lake = 2, river = 3 };

// A 1-degree cell, named by its south-west corner as the tiles are: latitude
// -90 to 89, longitude -180 to 179.
struct DemCell {
    int latitude = 0;
    int longitude = 0;
};

class DemCoverage {
public:
    // Parses assets/dem/coverage.txt. Throws DemError if it is malformed.
    explicit DemCoverage(std::string_view text);

    DemDataset at(DemCell cell) const;

    // Cells of each kind, for knowing the file was read whole.
    int count(DemDataset dataset) const;

private:
    std::vector<std::uint8_t> cells_; // 180 rows, north first; 360 columns from 180 W
};

// The notice the Copernicus DEM's licence asks for wherever its data, adapted
// as terrain or heights are, are shown - its Article 6(b); see docs/ASSETS.md.
inline constexpr const char* copernicus_dem_notice =
    "Produced using Copernicus WorldDEM-30 \xc2\xa9 DLR e.V. 2010-2014 and \xc2\xa9 "
    "Airbus "
    "Defence and Space GmbH 2014-2018 provided under COPERNICUS by the European Union "
    "and "
    "ESA; all rights reserved";

// "Copernicus_DSM_COG_10_S34_00_E151_00_DEM", for GLO-30.
std::string dem_tile_name(DemDataset dataset, DemCell cell);

// Where the public bucket keeps a tile.
std::string dem_tile_url(DemDataset dataset, DemCell cell);

// "Copernicus_DSM_COG_10_S34_00_E151_00_WBM": the tile's water body mask.
std::string dem_water_mask_name(DemDataset dataset, DemCell cell);

// Where the public bucket keeps a tile's water body mask: beside the tile, in
// AUXFILES.
std::string dem_water_mask_url(DemDataset dataset, DemCell cell);

// Where tiles come from.
class DemTiles {
public:
    virtual ~DemTiles() = default;
    // The tile's bytes. Throws DemError if it cannot be had.
    virtual std::shared_ptr<const ByteSource> open(DemDataset dataset,
                                                   DemCell cell) = 0;
    // The bytes of the tile's water body mask. Throws DemError if it cannot be
    // had.
    virtual std::shared_ptr<const ByteSource> open_water_mask(DemDataset dataset,
                                                              DemCell cell) = 0;
    // **A tile that could not be read whole** - cut short, or damaged so it
    // does not decode - taken away, so that the next open has it anew: true if
    // the next open will, and the Dem opens it once more; false, the default,
    // if these tiles have nowhere to have it anew from, and the Dem's query
    // fails. Tiles fetched into a cache must not leave such a file there to
    // fail every query for good. `read` is the identity of the file found
    // wanting, if it was a file: one another has put in its place since is
    // left there. Throws DemError if the file cannot be taken away.
    virtual bool take_away(DemDataset dataset, DemCell cell,
                           const std::optional<FileIdentity>& read);
    virtual bool take_away_water_mask(DemDataset dataset, DemCell cell,
                                      const std::optional<FileIdentity>& read);
};

// Tiles already in a directory, named <tile name>.tif, and their masks,
// <mask name>.tif.
class DirectoryTiles : public DemTiles {
public:
    explicit DirectoryTiles(std::filesystem::path directory);
    std::shared_ptr<const ByteSource> open(DemDataset dataset, DemCell cell) override;
    std::shared_ptr<const ByteSource> open_water_mask(DemDataset dataset,
                                                      DemCell cell) override;

private:
    std::filesystem::path directory_;
};

// **Asked from several threads at once**, as the client's terrain builds its
// tiles (gfx::TerrainTiles): its caches are kept under a lock, and a block is
// inflated outside it, so blocks are inflated in parallel - one block once,
// whoever else wants it waiting for that - while a tile's file is opened,
// or taken away, under it. Its `tiles` are asked under that lock only, never
// two calls at once. What any query answers is what it answers asked alone.
class Dem {
public:
    // `geoid` may be null, and then only heights above the geoid are given.
    Dem(const DemCoverage& coverage, DemTiles& tiles, const Geoid* geoid);
    Dem(const Dem&) = delete;
    Dem& operator=(const Dem&) = delete;

    // The DEM's height above the geoid - above sea level - in metres.
    double height_above_geoid(double latitude_deg, double longitude_deg);

    // The same place's height above the WGS84 ellipsoid: what a position is
    // kept in. Throws DemError without a geoid.
    double height_above_ellipsoid(double latitude_deg, double longitude_deg);

    // **A height for drawing far away**, where the ground is wanted no finer
    // than `spacing_deg` of latitude between samples: from the coarsest of the
    // tile's overviews whose samples are no further apart than that, so a
    // coarse terrain tile reads one small block of a cell rather than every
    // block of it (the client fetches only the blocks it reads; see
    // RangedTiles). An overview's sample is the mean of the square of samples
    // it stands for, at that square's centre; between them it is
    // interpolated bilinearly within the cell, and held level past the
    // cell's outermost overview samples - so it need not meet the next
    // cell's exactly, which a terrain tile's skirt covers. Finer than the
    // first overview, or a tile with none, it is height_above_geoid exactly.
    // Never the collision ground: what flies reads height_above_geoid.
    double coarse_height_above_geoid(double latitude_deg, double longitude_deg,
                                     double spacing_deg);

    // What the water body mask says of the place: its nearest sample's value.
    // Throws DemError if the mask cannot be had, or holds a value the
    // handbook does not give.
    Water water(double latitude_deg, double longitude_deg);

    // The geoid it was given, or null.
    const Geoid* geoid() const {
        return geoid_;
    }

private:
    enum class Layer { heights, water };

    struct Tile {
        Layer layer = Layer::heights;
        DemDataset dataset = DemDataset::none;
        std::shared_ptr<const ByteSource> bytes;
        GeoTiff tiff;
        // The grid, in half-arc-seconds between samples.
        std::int64_t latitude_step = 0;
        std::int64_t longitude_step = 0;
        std::int64_t rows = 0;
        std::int64_t columns = 0;
        // Whether the file was had: what fails after that is the file's own.
        bool opened = false;
    };

    // Everything below is asked holding `lock` on mutex_; stored_sample
    // lets it go while it inflates a block, and has it again before it
    // returns. Tiles are shared, so one let go of by the cache - pushed out,
    // or taken away - stays whole for a query still reading it.
    using Lock = std::unique_lock<std::mutex>;
    std::shared_ptr<const Tile> tile(Lock& lock, DemCell cell, Layer layer);
    // The tile's file opened and its layout read into `t`; throws DemError.
    void open_tile(Tile& t, DemCell cell);
    // The tile's file, found wanting as `why` says, taken away to be opened
    // anew: never one that was not opened, and never one this Dem has taken
    // away before - that throws DemError at once, saying it was had anew as
    // it was. False if the tiles cannot have it anew. Lets go of `t`'s bytes.
    bool take_away(Tile& t, DemCell cell, const std::string& why);
    double height(Lock& lock, double latitude_deg, double longitude_deg);
    double coarse_height(Lock& lock, double latitude_deg, double longitude_deg,
                         double spacing_deg);
    Water water(Lock& lock, double latitude_deg, double longitude_deg);
    // Thrown by stored_sample when a tile had anew in the middle of a read
    // of an overview has not that overview as it was.
    struct OverviewsChanged {};
    // `level` is the image: 0 the full resolution, then the overviews.
    float stored_sample(Lock& lock, const std::shared_ptr<const Tile>& tile,
                        DemCell cell, std::int64_t row, std::int64_t column,
                        std::size_t level = 0);
    double sample(Lock& lock, DemCell cell, std::int64_t row, std::int64_t column,
                  int depth);
    double at_units(Lock& lock, std::int64_t latitude, std::int64_t longitude,
                    int depth);
    double interpolate(Lock& lock, DemCell cell, double row, double column, int depth);

    const DemCoverage& coverage_;
    DemTiles& tiles_;
    const Geoid* geoid_;

    struct TileKey {
        int latitude;
        int longitude;
        Layer layer;
        auto operator<=>(const TileKey&) const = default;
    };
    // **Most recently used first, and moved there without a search**: each
    // cached tile and block keeps its place in its order, and a use splices it
    // to the front - nothing allocated, nothing freed. A query asks for its
    // tile and its blocks a dozen times, and a list searched and reallocated
    // for each was a measurable part of every step (docs/PROJECT_STATUS.md).
    struct CachedTile {
        std::shared_ptr<const Tile> tile;
        std::list<TileKey>::iterator order;
    };
    std::map<TileKey, CachedTile> tile_cache_;
    std::list<TileKey> tile_order_;
    // **Tiles this Dem has taken away and had anew**, for as long as it lives,
    // with the version of the bytes taken away (ByteSource::version): one
    // found wanting again in the same version - bad where it is fetched from
    // - fails every query of it at once, rather than being fetched again for
    // each. One whose version has changed since - a tile read in ranges
    // whose object was replaced in the bucket, again - is had anew again, so
    // a cell's terrain is not lost for the session to a second replacement.
    std::map<TileKey, std::optional<std::string>> taken_away_;

    struct BlockKey {
        int latitude;
        int longitude;
        Layer layer;
        std::size_t level;
        std::uint32_t index;
        auto operator<=>(const BlockKey&) const = default;
    };
    using Block = std::shared_ptr<const std::vector<float>>;
    struct CachedBlock {
        Block values;
        std::list<BlockKey>::iterator order;
    };
    std::map<BlockKey, CachedBlock> block_cache_;
    // **Blocks being inflated**, outside the lock, and of which tile: one
    // asked for again meanwhile is waited for rather than inflated twice.
    struct Inflating {
        const Tile* tile;
        std::shared_future<Block> done;
    };
    std::map<BlockKey, Inflating> inflating_;
    std::mutex mutex_;
    // Every block of the tile's forgotten.
    void forget_blocks(const TileKey& key);
    std::list<BlockKey> block_order_;
};

} // namespace glideslope::world
