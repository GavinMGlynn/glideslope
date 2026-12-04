#include "world/dem.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <exception>

namespace glideslope::world {

namespace {

constexpr std::int64_t units_per_degree = 7200; // half-arc-seconds

std::int64_t floor_div(std::int64_t a, std::int64_t b) {
    std::int64_t q = a / b;
    if ((a % b != 0) && ((a < 0) != (b < 0))) {
        --q;
    }
    return q;
}

// A step in degrees as whole half-arc-seconds, if it is one.
std::int64_t step_units(double degrees, const std::string& what) {
    const double units = degrees * static_cast<double>(units_per_degree);
    const double rounded = std::round(units);
    if (rounded < 1.0 || std::abs(units - rounded) > 1e-6) {
        throw DemError(what + ": a sample spacing of " + std::to_string(degrees) +
                       " degrees is not a whole number of half-arc-seconds");
    }
    return static_cast<std::int64_t>(rounded);
}

// The longitude spacing Copernicus uses in a cell's band of latitude, in
// multiples of the latitude spacing, from the bucket's readme - for cells with
// no tile, whose grid only needs to be one the sea could have.
std::int64_t band_multiple_x2(int cell_latitude) {
    const int nearest_equator = cell_latitude >= 0 ? cell_latitude : -cell_latitude - 1;
    if (nearest_equator < 50) {
        return 2;
    }
    if (nearest_equator < 60) {
        return 3;
    }
    if (nearest_equator < 70) {
        return 4;
    }
    if (nearest_equator < 80) {
        return 6;
    }
    if (nearest_equator < 85) {
        return 10;
    }
    return 20;
}

constexpr std::size_t max_tiles = 16;
constexpr std::size_t max_blocks = 64;

} // namespace

DemCoverage::DemCoverage(std::string_view text) : cells_(180 * 360, 0) {
    int rows = 0;
    std::size_t at = 0;
    while (at < text.size()) {
        std::size_t end = text.find('\n', at);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        std::string_view line = text.substr(at, end - at);
        at = end + 1;
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        if (line.empty() || line.front() == '#') {
            continue;
        }
        if (rows >= 180) {
            throw DemError("the DEM coverage has more than 180 rows");
        }
        const int latitude = 89 - rows;
        const int degrees = latitude >= 0 ? latitude : -latitude;
        const std::string name = (latitude >= 0 ? "N" : "S") +
                                 std::string(degrees < 10 ? "0" : "") +
                                 std::to_string(degrees);
        if (line.size() != 4 + 360 || line.substr(0, 3) != name || line[3] != ' ') {
            throw DemError("the DEM coverage's row for " + name + " is malformed");
        }
        for (std::size_t c = 0; c < 360; ++c) {
            const char v = line[4 + c];
            if (v != '0' && v != '1' && v != '2') {
                throw DemError("the DEM coverage's row for " + name + " holds '" + v +
                               "'");
            }
            cells_[static_cast<std::size_t>(rows) * 360 + c] =
                static_cast<std::uint8_t>(v - '0');
        }
        ++rows;
    }
    if (rows != 180) {
        throw DemError("the DEM coverage has " + std::to_string(rows) +
                       " rows, not 180");
    }
}

DemDataset DemCoverage::at(DemCell cell) const {
    if (cell.latitude < -90 || cell.latitude > 89 || cell.longitude < -180 ||
        cell.longitude > 179) {
        throw DemError("no cell at " + std::to_string(cell.latitude) + ", " +
                       std::to_string(cell.longitude));
    }
    const auto row = static_cast<std::size_t>(89 - cell.latitude);
    const auto column = static_cast<std::size_t>(cell.longitude + 180);
    switch (cells_[row * 360 + column]) {
    case 2: return DemDataset::glo30;
    case 1: return DemDataset::glo90;
    default: return DemDataset::none;
    }
}

int DemCoverage::count(DemDataset dataset) const {
    const std::uint8_t v = dataset == DemDataset::glo30   ? 2
                           : dataset == DemDataset::glo90 ? 1
                                                          : 0;
    return static_cast<int>(std::count(cells_.begin(), cells_.end(), v));
}

std::string dem_tile_name(DemDataset dataset, DemCell cell) {
    if (dataset == DemDataset::none) {
        throw DemError("the sea has no tile");
    }
    char name[64];
    std::snprintf(name, sizeof name, "Copernicus_DSM_COG_%s_%c%02d_00_%c%03d_00_DEM",
                  dataset == DemDataset::glo30 ? "10" : "30",
                  cell.latitude >= 0 ? 'N' : 'S', std::abs(cell.latitude),
                  cell.longitude >= 0 ? 'E' : 'W', std::abs(cell.longitude));
    return name;
}

std::string dem_tile_url(DemDataset dataset, DemCell cell) {
    const std::string name = dem_tile_name(dataset, cell);
    return std::string("https://copernicus-dem-") +
           (dataset == DemDataset::glo30 ? "30m" : "90m") + ".s3.amazonaws.com/" +
           name + "/" + name + ".tif";
}

std::string dem_water_mask_name(DemDataset dataset, DemCell cell) {
    std::string name = dem_tile_name(dataset, cell);
    name.replace(name.size() - 3, 3, "WBM");
    return name;
}

std::string dem_water_mask_url(DemDataset dataset, DemCell cell) {
    const std::string tile = dem_tile_name(dataset, cell);
    return std::string("https://copernicus-dem-") +
           (dataset == DemDataset::glo30 ? "30m" : "90m") + ".s3.amazonaws.com/" +
           tile + "/AUXFILES/" + dem_water_mask_name(dataset, cell) + ".tif";
}

DirectoryTiles::DirectoryTiles(std::filesystem::path directory)
    : directory_(std::move(directory)) {}

namespace {

std::shared_ptr<const ByteSource> open_file(const std::filesystem::path& path) {
    try {
        if (!file_is_there(path)) {
            throw DemError(path.string() + " is not there");
        }
        return std::make_shared<FileSource>(path);
    } catch (const ByteSourceError& e) {
        throw DemError(e.what());
    }
}

} // namespace

std::shared_ptr<const ByteSource> DirectoryTiles::open(DemDataset dataset,
                                                       DemCell cell) {
    return open_file(directory_ / (dem_tile_name(dataset, cell) + ".tif"));
}

std::shared_ptr<const ByteSource> DirectoryTiles::open_water_mask(DemDataset dataset,
                                                                  DemCell cell) {
    return open_file(directory_ / (dem_water_mask_name(dataset, cell) + ".tif"));
}

bool DemTiles::take_away(DemDataset, DemCell, const std::optional<FileIdentity>&) {
    return false;
}

bool DemTiles::take_away_water_mask(DemDataset, DemCell,
                                    const std::optional<FileIdentity>&) {
    return false;
}

Dem::Dem(const DemCoverage& coverage, DemTiles& tiles, const Geoid* geoid)
    : coverage_(coverage), tiles_(tiles), geoid_(geoid) {}

void Dem::open_tile(Tile& t, DemCell cell) {
    const bool heights = t.layer == Layer::heights;
    const std::string name = heights ? dem_tile_name(t.dataset, cell)
                                     : dem_water_mask_name(t.dataset, cell);
    t.opened = false;
    t.bytes = heights ? tiles_.open(t.dataset, cell)
                      : tiles_.open_water_mask(t.dataset, cell);
    // What is wrong with the file from here on is the file's own fault.
    t.opened = true;
    try {
        t.tiff = read_geotiff(*t.bytes);
    } catch (const GeoTiffError& e) {
        throw DemError(name + ": " + e.what());
    }
    // Heights are floats and a mask's values bytes: either read as the
    // other would be numbers that mean nothing.
    if (t.tiff.images[0].bits != (heights ? 32 : 8)) {
        throw DemError(name + " holds " + std::to_string(t.tiff.images[0].bits) +
                       "-bit samples, not " + (heights ? "heights" : "a mask"));
    }
    t.latitude_step = step_units(t.tiff.latitude_step_deg, name);
    t.longitude_step = step_units(t.tiff.longitude_step_deg, name);
    t.rows = t.tiff.images[0].height;
    t.columns = t.tiff.images[0].width;
    // The tile must be the cell, sample for sample: its first sample at the
    // cell's north-west corner, and exactly a degree of samples each way.
    const double north = cell.latitude + 1;
    const double west = cell.longitude;
    if (std::abs(t.tiff.origin_latitude_deg - north) > 1e-9 ||
        std::abs(t.tiff.origin_longitude_deg - west) > 1e-9 ||
        t.rows * t.latitude_step != units_per_degree ||
        t.columns * t.longitude_step != units_per_degree) {
        throw DemError(name + " does not cover its cell sample for sample");
    }
}

bool Dem::take_away(Tile& t, DemCell cell, const std::string& why) {
    // A file that could not be had is not taken away: fetching it failed, and
    // what is in the cache, if anything, was never read.
    if (!t.opened) {
        return false;
    }
    const TileKey key{cell.latitude, cell.longitude, t.layer};
    const std::optional<std::string> version =
        t.bytes ? t.bytes->version() : std::nullopt;
    if (const auto before = taken_away_.find(key);
        before != taken_away_.end() && before->second == version) {
        throw DemError(why + ", and it was had anew as it was");
    }
    // Let go first, so nothing of this Dem's holds the file as it goes.
    const std::optional<FileIdentity> read = t.bytes ? t.bytes->identity() : std::nullopt;
    t.bytes.reset();
    bool taken = false;
    try {
        taken = t.layer == Layer::heights
                    ? tiles_.take_away(t.dataset, cell, read)
                    : tiles_.take_away_water_mask(t.dataset, cell, read);
    } catch (const DemError& e) {
        throw DemError(why + "; and it cannot be taken away: " + e.what());
    }
    if (taken) {
        taken_away_[key] = version;
    }
    return taken;
}

void Dem::forget_blocks(const TileKey& key) {
    for (auto it = block_cache_.begin(); it != block_cache_.end();) {
        if (it->first.latitude == key.latitude && it->first.longitude == key.longitude &&
            it->first.layer == key.layer) {
            block_order_.erase(it->second.order);
            it = block_cache_.erase(it);
        } else {
            ++it;
        }
    }
}

std::shared_ptr<const Dem::Tile> Dem::tile(Lock& /*lock*/, DemCell cell, Layer layer) {
    const TileKey key{cell.latitude, cell.longitude, layer};
    if (const auto it = tile_cache_.find(key); it != tile_cache_.end()) {
        tile_order_.splice(tile_order_.begin(), tile_order_, it->second.order);
        return it->second.tile;
    }
    auto t = std::make_shared<Tile>();
    t->layer = layer;
    t->dataset = coverage_.at(cell);
    if (t->dataset == DemDataset::none) {
        // The sea: a grid of zeros the size the band's tiles would have.
        t->latitude_step = 2;
        t->longitude_step = band_multiple_x2(cell.latitude);
        t->rows = units_per_degree / t->latitude_step;
        t->columns = units_per_degree / t->longitude_step;
    } else {
        try {
            open_tile(*t, cell);
        } catch (const DemError& e) {
            // Cut short or damaged, perhaps: had anew, once, if it can be.
            if (!take_away(*t, cell, e.what())) {
                throw;
            }
            try {
                open_tile(*t, cell);
            } catch (const DemError& again) {
                throw DemError(std::string(again.what()) + ", and it was had anew as it was");
            }
        }
    }
    if (tile_cache_.size() >= max_tiles) {
        const TileKey oldest = tile_order_.back();
        tile_order_.pop_back();
        tile_cache_.erase(oldest);
        forget_blocks(oldest);
    }
    tile_order_.push_front(key);
    return tile_cache_.emplace(key, CachedTile{std::move(t), tile_order_.begin()})
        .first->second.tile;
}

float Dem::stored_sample(Lock& lock, const std::shared_ptr<const Tile>& held,
                         DemCell cell, std::int64_t row, std::int64_t column,
                         std::size_t level) {
    const Tile& t = *held;
    if (t.dataset == DemDataset::none) {
        return 0.0f;
    }
    const RasterImage& image = t.tiff.images[level];
    const auto across = static_cast<std::uint32_t>(column / image.block_width);
    const auto down = static_cast<std::uint32_t>(row / image.block_height);
    const TileKey tile_key{cell.latitude, cell.longitude, t.layer};
    const BlockKey key{cell.latitude, cell.longitude, t.layer, level,
                       down * image.blocks_across() + across};
    const auto still_cached = [&] {
        const auto it = tile_cache_.find(tile_key);
        return it != tile_cache_.end() && it->second.tile.get() == &t;
    };
    Block values;
    std::optional<std::string> failed;
    while (!values && !failed) {
        if (const auto it = block_cache_.find(key); it != block_cache_.end()) {
            block_order_.splice(block_order_.begin(), block_order_, it->second.order);
            values = it->second.values;
            break;
        }
        if (const auto it = inflating_.find(key); it != inflating_.end()) {
            // Another thread's: waited for, and taken if it is this tile's.
            // Of a tile since let go of, or failed with something other than
            // the file's fault, it is asked for again.
            const bool same = it->second.tile == &t;
            const std::shared_future<Block> done = it->second.done;
            lock.unlock();
            Block got;
            std::optional<std::string> why;
            try {
                got = done.get();
            } catch (const GeoTiffError& e) {
                why = e.what();
            } catch (...) {
            }
            lock.lock();
            if (same) {
                values = got;
                failed = why;
            }
            continue;
        }
        std::promise<Block> promise;
        inflating_.emplace(key, Inflating{&t, promise.get_future().share()});
        lock.unlock();
        std::vector<float> block;
        try {
            block = read_block(*t.bytes, image, across, down);
        } catch (const GeoTiffError& e) {
            lock.lock();
            inflating_.erase(key);
            promise.set_exception(std::current_exception());
            failed = e.what();
            break;
        } catch (...) {
            lock.lock();
            inflating_.erase(key);
            promise.set_exception(std::current_exception());
            throw;
        }
        lock.lock();
        inflating_.erase(key);
        values = std::make_shared<const std::vector<float>>(std::move(block));
        promise.set_value(values);
        // Kept only while its tile is: a block of a tile let go of, or had
        // anew, while it was inflated would be the old file's.
        if (still_cached()) {
            if (block_cache_.size() >= max_blocks) {
                block_cache_.erase(block_order_.back());
                block_order_.pop_back();
            }
            block_order_.push_front(key);
            block_cache_.emplace(key, CachedBlock{values, block_order_.begin()});
        }
    }
    if (failed) {
        const std::string why = (t.layer == Layer::heights
                                     ? dem_tile_name(t.dataset, cell)
                                     : dem_water_mask_name(t.dataset, cell)) +
                                ": " + *failed;
        // Damaged, perhaps: the tile had anew, once, if it can be, with every
        // block read from the old file forgotten. Taken away before, it is
        // not again (take_away throws), so this recurses once at most - but
        // for a tile another thread has had anew, or the cache has let go
        // of, meanwhile, which is read as it is now.
        if (still_cached()) {
            const CachedTile& cached = tile_cache_.at(tile_key);
            tile_order_.erase(cached.order);
            tile_cache_.erase(tile_key);
            forget_blocks(tile_key);
            // A copy to let go of: others may be reading the shared one.
            Tile gone = t;
            if (!take_away(gone, cell, why)) {
                throw DemError(why);
            }
        }
        const std::shared_ptr<const Tile> fresh = tile(lock, cell, t.layer);
        // An overview's row and column are the old file's: the new one
        // may have other overviews, or none, and then the height is
        // worked out afresh (coarse_height_above_geoid).
        if (level > 0 &&
            (level >= fresh->tiff.images.size() ||
             fresh->tiff.images[level].width != t.tiff.images[level].width ||
             fresh->tiff.images[level].height != t.tiff.images[level].height ||
             fresh->tiff.images[0].width != t.tiff.images[0].width ||
             fresh->tiff.images[0].height != t.tiff.images[0].height)) {
            throw OverviewsChanged{};
        }
        return stored_sample(lock, fresh, cell, row, column, level);
    }
    const float value = (*values)[static_cast<std::size_t>(row % image.block_height) *
                                      image.block_width +
                                  static_cast<std::size_t>(column % image.block_width)];
    if (t.tiff.nodata && value == *t.tiff.nodata) {
        return 0.0f;
    }
    return value;
}

double Dem::sample(Lock& lock, DemCell cell, std::int64_t row, std::int64_t column,
                   int depth) {
    const std::shared_ptr<const Tile> t = tile(lock, cell, Layer::heights);
    if (row < t->rows && column < t->columns) {
        return static_cast<double>(stored_sample(lock, t, cell, row, column));
    }
    // Past the south or east edge: the sample is the next tile's.
    const std::int64_t latitude =
        (cell.latitude + 1) * units_per_degree - row * t->latitude_step;
    const std::int64_t longitude =
        cell.longitude * units_per_degree + column * t->longitude_step;
    return at_units(lock, latitude, longitude, depth + 1);
}

double Dem::at_units(Lock& lock, std::int64_t latitude, std::int64_t longitude,
                     int depth) {
    if (depth > 4) {
        throw DemError("the DEM's tiles do not meet"); // a grid this reader cannot join
    }
    const std::int64_t turn = 360 * units_per_degree;
    longitude = ((longitude + 180 * units_per_degree) % turn + turn) % turn -
                180 * units_per_degree;
    latitude = std::clamp(latitude, -90 * units_per_degree, 90 * units_per_degree);
    DemCell cell;
    // A tile holds its north edge and not its south one, so a latitude exactly
    // on a whole degree is the northern row of the tile below it.
    cell.latitude = static_cast<int>(
        std::clamp<std::int64_t>(floor_div(latitude - 1, units_per_degree), -90, 89));
    cell.longitude = static_cast<int>(floor_div(longitude, units_per_degree));
    const std::shared_ptr<const Tile> t = tile(lock, cell, Layer::heights);
    const auto row =
        static_cast<double>((cell.latitude + 1) * units_per_degree - latitude) /
        static_cast<double>(t->latitude_step);
    const auto column =
        static_cast<double>(longitude - cell.longitude * units_per_degree) /
        static_cast<double>(t->longitude_step);
    return interpolate(lock, cell, row, column, depth);
}

double Dem::interpolate(Lock& lock, DemCell cell, double row, double column, int depth) {
    const std::shared_ptr<const Tile> t = tile(lock, cell, Layer::heights);
    double r0 = std::floor(row);
    const double c0 = std::floor(column);
    double dr = row - r0;
    const double dc = column - c0;
    // Below the last row of the southernmost tiles there is no tile: the South
    // Pole takes that row's heights.
    if (cell.latitude == -90 && r0 >= static_cast<double>(t->rows - 1)) {
        r0 = static_cast<double>(t->rows - 1);
        dr = 0.0;
    }
    const std::array<std::pair<double, std::array<double, 2>>, 4> corners{{
        {(1.0 - dr) * (1.0 - dc), {r0, c0}},
        {(1.0 - dr) * dc, {r0, c0 + 1.0}},
        {dr * (1.0 - dc), {r0 + 1.0, c0}},
        {dr * dc, {r0 + 1.0, c0 + 1.0}},
    }};
    double height = 0.0;
    for (const auto& [weight, at] : corners) {
        // A sample with no weight is not looked at: it may be in a tile that
        // is not needed.
        if (weight != 0.0) {
            height += weight * sample(lock, cell, static_cast<std::int64_t>(at[0]),
                                      static_cast<std::int64_t>(at[1]), depth);
        }
    }
    return height;
}

double Dem::height_above_geoid(double latitude_deg, double longitude_deg) {
    Lock lock(mutex_);
    return height(lock, latitude_deg, longitude_deg);
}

double Dem::height(Lock& lock, double latitude_deg, double longitude_deg) {
    if (!std::isfinite(latitude_deg) || !std::isfinite(longitude_deg)) {
        throw DemError("no height at a position that is not a number");
    }
    const double latitude = std::clamp(latitude_deg, -90.0, 90.0);
    double longitude = std::fmod(longitude_deg + 180.0, 360.0);
    if (longitude < 0.0) {
        longitude += 360.0;
    }
    longitude -= 180.0;
    DemCell cell;
    // As in at_units: on a whole degree, the tile below.
    cell.latitude = std::clamp(static_cast<int>(std::ceil(latitude)) - 1, -90, 89);
    cell.longitude = std::min(static_cast<int>(std::floor(longitude)), 179);
    const std::shared_ptr<const Tile> t = tile(lock, cell, Layer::heights);
    const double row = (static_cast<double>(cell.latitude + 1) - latitude) *
                       static_cast<double>(units_per_degree) /
                       static_cast<double>(t->latitude_step);
    const double column = (longitude - static_cast<double>(cell.longitude)) *
                          static_cast<double>(units_per_degree) /
                          static_cast<double>(t->longitude_step);
    return interpolate(lock, cell, row, column, 0);
}

double Dem::coarse_height_above_geoid(double latitude_deg, double longitude_deg,
                                      double spacing_deg) {
    Lock lock(mutex_);
    try {
        return coarse_height(lock, latitude_deg, longitude_deg, spacing_deg);
    } catch (const OverviewsChanged&) {
        // The tile was had anew with other overviews: worked out again on
        // the new file's - once, since a tile is had anew in one version once.
    }
    try {
        return coarse_height(lock, latitude_deg, longitude_deg, spacing_deg);
    } catch (const OverviewsChanged&) {
        throw DemError("a DEM tile's overviews changed twice in one query");
    }
}

double Dem::coarse_height(Lock& lock, double latitude_deg, double longitude_deg,
                          double spacing_deg) {
    if (!std::isfinite(latitude_deg) || !std::isfinite(longitude_deg)) {
        throw DemError("no height at a position that is not a number");
    }
    const double latitude = std::clamp(latitude_deg, -90.0, 90.0);
    double longitude = std::fmod(longitude_deg + 180.0, 360.0);
    if (longitude < 0.0) {
        longitude += 360.0;
    }
    longitude -= 180.0;
    DemCell cell;
    // As in at_units: on a whole degree, the tile below.
    cell.latitude = std::clamp(static_cast<int>(std::ceil(latitude)) - 1, -90, 89);
    cell.longitude = std::min(static_cast<int>(std::floor(longitude)), 179);
    const std::shared_ptr<const Tile> held = tile(lock, cell, Layer::heights);
    const Tile& t = *held;
    if (t.dataset == DemDataset::none) {
        return 0.0;
    }
    // The coarsest overview no coarser than asked, and exactly a whole
    // factor of the full resolution each way: the full resolution's samples
    // in squares of `factor` by `factor`.
    const double asked = spacing_deg * static_cast<double>(units_per_degree) /
                         static_cast<double>(t.latitude_step);
    const RasterImage& full = t.tiff.images[0];
    std::size_t level = 0;
    std::int64_t factor = 1;
    for (std::size_t l = 1; l < t.tiff.images.size(); ++l) {
        const RasterImage& overview = t.tiff.images[l];
        if (overview.height == 0 || full.height % overview.height != 0) {
            break;
        }
        const std::int64_t f = full.height / overview.height;
        if (static_cast<std::int64_t>(overview.width) * f != full.width ||
            static_cast<double>(f) > asked) {
            break;
        }
        level = l;
        factor = f;
    }
    if (level == 0) {
        return height(lock, latitude_deg, longitude_deg);
    }
    const RasterImage& image = t.tiff.images[level];
    const double f = static_cast<double>(factor);
    // The full resolution's row and column, and the overview's: its sample
    // (i, j) is the mean of the full resolution's rows f i to f i + f - 1,
    // at their centre.
    const double row = (static_cast<double>(cell.latitude + 1) - latitude) *
                       static_cast<double>(units_per_degree) /
                       static_cast<double>(t.latitude_step);
    const double column = (longitude - static_cast<double>(cell.longitude)) *
                          static_cast<double>(units_per_degree) /
                          static_cast<double>(t.longitude_step);
    const double last_row = static_cast<double>(image.height - 1);
    const double last_column = static_cast<double>(image.width - 1);
    const double u = std::clamp((row - (f - 1.0) / 2.0) / f, 0.0, last_row);
    const double v = std::clamp((column - (f - 1.0) / 2.0) / f, 0.0, last_column);
    const double r0 = std::min(std::floor(u), std::max(0.0, last_row - 1.0));
    const double c0 = std::min(std::floor(v), std::max(0.0, last_column - 1.0));
    const double dr = u - r0;
    const double dc = v - c0;
    const std::array<std::pair<double, std::array<double, 2>>, 4> corners{{
        {(1.0 - dr) * (1.0 - dc), {r0, c0}},
        {(1.0 - dr) * dc, {r0, c0 + 1.0}},
        {dr * (1.0 - dc), {r0 + 1.0, c0}},
        {dr * dc, {r0 + 1.0, c0 + 1.0}},
    }};
    double height = 0.0;
    for (const auto& [weight, at] : corners) {
        if (weight != 0.0) {
            // `t` may be had anew by a sample; asked for afresh each time.
            height += weight * static_cast<double>(stored_sample(
                                   lock, tile(lock, cell, Layer::heights), cell,
                                   static_cast<std::int64_t>(at[0]),
                                   static_cast<std::int64_t>(at[1]), level));
        }
    }
    return height;
}

Water Dem::water(double latitude_deg, double longitude_deg) {
    Lock lock(mutex_);
    return water(lock, latitude_deg, longitude_deg);
}

Water Dem::water(Lock& lock, double latitude_deg, double longitude_deg) {
    if (!std::isfinite(latitude_deg) || !std::isfinite(longitude_deg)) {
        throw DemError("no water at a position that is not a number");
    }
    const double latitude = std::clamp(latitude_deg, -90.0, 90.0);
    double longitude = std::fmod(longitude_deg + 180.0, 360.0);
    if (longitude < 0.0) {
        longitude += 360.0;
    }
    longitude -= 180.0;
    DemCell cell;
    // As in at_units: on a whole degree, the tile below.
    cell.latitude = std::clamp(static_cast<int>(std::ceil(latitude)) - 1, -90, 89);
    cell.longitude = std::min(static_cast<int>(std::floor(longitude)), 179);
    const std::shared_ptr<const Tile> held = tile(lock, cell, Layer::water);
    const Tile& t = *held;
    if (t.dataset == DemDataset::none) {
        return Water::ocean;
    }
    std::int64_t row = std::llround((static_cast<double>(cell.latitude + 1) - latitude) *
                                    static_cast<double>(units_per_degree) /
                                    static_cast<double>(t.latitude_step));
    const std::int64_t column =
        std::llround((longitude - static_cast<double>(cell.longitude)) *
                     static_cast<double>(units_per_degree) /
                     static_cast<double>(t.longitude_step));
    if (cell.latitude == -90) {
        row = std::min(row, t.rows - 1); // no tile below the South Pole's
    }
    if (row >= t.rows || column >= t.columns) {
        // The nearest sample is on the south or east edge: the next tile's
        // first row or column, where that tile says what it is. The sample's
        // position is a whole degree there, exactly.
        return water(lock, static_cast<double>(cell.latitude + 1) -
                         static_cast<double>(row * t.latitude_step) /
                             static_cast<double>(units_per_degree),
                     static_cast<double>(cell.longitude) +
                         static_cast<double>(column * t.longitude_step) /
                             static_cast<double>(units_per_degree));
    }
    const DemDataset dataset = t.dataset;
    const float value = stored_sample(lock, held, cell, row, column);
    if (value > 3.0f) {
        throw DemError(dem_water_mask_name(dataset, cell) + " holds " +
                       std::to_string(static_cast<int>(value)) +
                       ", which is no water body the handbook gives");
    }
    return static_cast<Water>(static_cast<std::uint8_t>(value));
}

double Dem::height_above_ellipsoid(double latitude_deg, double longitude_deg) {
    if (geoid_ == nullptr) {
        throw DemError("heights above the ellipsoid need the geoid");
    }
    return height_above_geoid(latitude_deg, longitude_deg) +
           geoid_->undulation(latitude_deg, longitude_deg);
}

} // namespace glideslope::world
