#include "harness.hpp"
#include "tiff_writer.hpp"

#include "world/dem.hpp"
#include "world/geoid.hpp"
#include "world/terrain_mesh.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

using glideslope::test::check;
using glideslope::test::fail;
using glideslope::world::Dem;
using glideslope::world::DemCell;
using glideslope::world::DemCoverage;
using glideslope::world::DemDataset;
using glideslope::world::DemError;
using glideslope::world::DemTiles;
using glideslope::world::MemorySource;

namespace {

std::string read_text(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    check(static_cast<bool>(in), "can read " + path.string());
    return std::string(std::istreambuf_iterator<char>(in), {});
}

// Coverage text with the given cells marked, the rest sea.
std::string coverage_text(const std::map<std::pair<int, int>, char>& cells) {
    std::string text = "# a test coverage\n";
    for (int lat = 89; lat >= -90; --lat) {
        const int degrees = std::abs(lat);
        text += lat >= 0 ? 'N' : 'S';
        text += (degrees < 10 ? "0" : "") + std::to_string(degrees) + " ";
        for (int lon = -180; lon < 180; ++lon) {
            const auto it = cells.find({lat, lon});
            text += it == cells.end() ? '0' : it->second;
        }
        text += '\n';
    }
    return text;
}

// A small tile for a cell: `rows` by `columns` samples, spaced to fill the
// degree, each the height `height` gives at its latitude and longitude.
std::vector<std::uint8_t>
make_tile(DemCell cell, std::uint32_t rows, std::uint32_t columns,
          const std::function<double(double, double)>& height) {
    glideslope::test::tiff::Spec spec;
    spec.width = columns;
    spec.height = rows;
    spec.block = 3; // several blocks, so edges between them are crossed
    spec.deflate = true;
    spec.float_predictor = true;
    spec.overview = false;
    spec.latitude_step = 1.0 / rows;
    spec.longitude_step = 1.0 / columns;
    spec.origin_latitude = cell.latitude + 1;
    spec.origin_longitude = cell.longitude;
    std::vector<float> values;
    for (std::uint32_t r = 0; r < rows; ++r) {
        for (std::uint32_t c = 0; c < columns; ++c) {
            values.push_back(static_cast<float>(
                height(spec.origin_latitude - r * spec.latitude_step,
                       spec.origin_longitude + c * spec.longitude_step)));
        }
    }
    return glideslope::test::tiff::write_tiff(spec, values, {});
}

// A small water body mask for a cell, as make_tile's grid: each sample's value
// `value` gives from its row and column.
std::vector<std::uint8_t>
make_mask(DemCell cell, std::uint32_t rows, std::uint32_t columns,
          const std::function<int(std::uint32_t, std::uint32_t)>& value) {
    glideslope::test::tiff::Spec spec;
    spec.bits = 8;
    spec.width = columns;
    spec.height = rows;
    spec.block = 3;
    spec.deflate = true;
    spec.differencing = true;
    spec.overview = false;
    spec.latitude_step = 1.0 / rows;
    spec.longitude_step = 1.0 / columns;
    spec.origin_latitude = cell.latitude + 1;
    spec.origin_longitude = cell.longitude;
    std::vector<float> values;
    for (std::uint32_t r = 0; r < rows; ++r) {
        for (std::uint32_t c = 0; c < columns; ++c) {
            values.push_back(static_cast<float>(value(r, c)));
        }
    }
    return glideslope::test::tiff::write_tiff(spec, values, {});
}

class MemoryTiles : public DemTiles {
public:
    std::map<std::pair<int, int>, std::vector<std::uint8_t>> tiles;
    std::map<std::pair<int, int>, std::vector<std::uint8_t>> masks;
    std::set<std::pair<int, int>> opened;

    std::shared_ptr<const glideslope::world::ByteSource> open(DemDataset,
                                                              DemCell cell) override {
        const auto it = tiles.find({cell.latitude, cell.longitude});
        if (it == tiles.end()) {
            throw DemError("no test tile for " + std::to_string(cell.latitude) + ", " +
                           std::to_string(cell.longitude));
        }
        opened.insert({cell.latitude, cell.longitude});
        return std::make_shared<MemorySource>(it->second);
    }

    std::shared_ptr<const glideslope::world::ByteSource>
    open_water_mask(DemDataset, DemCell cell) override {
        const auto it = masks.find({cell.latitude, cell.longitude});
        if (it == masks.end()) {
            throw DemError("no test mask for " + std::to_string(cell.latitude) + ", " +
                           std::to_string(cell.longitude));
        }
        return std::make_shared<MemorySource>(it->second);
    }
};

bool near(double a, double b, double tolerance = 1e-6) {
    return std::abs(a - b) <= tolerance;
}

} // namespace

GLIDESLOPE_TEST(the_dem_coverage_file_marks_every_cell_the_tile_lists_have) {
    const DemCoverage coverage(
        read_text(std::filesystem::path(GLIDESLOPE_TEST_SOURCE_DIR) /
                  "../assets/dem/coverage.txt"));
    check(coverage.count(DemDataset::glo30) == 26450, "26450 cells at 30 m");
    check(coverage.count(DemDataset::glo90) == 25, "25 cells at 90 m only");
    check(coverage.count(DemDataset::none) == 64800 - 26475, "the rest are sea");
    check(coverage.at({-34, 151}) == DemDataset::glo30, "Sydney's tile is there");
    check(coverage.at({-34, 152}) == DemDataset::none,
          "the Tasman Sea east of it is not");
    check(coverage.at({39, 45}) == DemDataset::glo90, "Armenia has only a 90 m tile");
    check(coverage.at({0, 6}) == DemDataset::glo30, "the first tile in the list");

    bool refused = false;
    try {
        DemCoverage broken("N89 0\n");
    } catch (const DemError&) {
        refused = true;
    }
    check(refused, "a malformed coverage is refused");
}

GLIDESLOPE_TEST(dem_tiles_are_named_and_found_as_the_buckets_name_them) {
    using glideslope::world::dem_tile_name;
    using glideslope::world::dem_tile_url;
    check(dem_tile_name(DemDataset::glo30, {-34, 151}) ==
              "Copernicus_DSM_COG_10_S34_00_E151_00_DEM",
          "south and east");
    check(dem_tile_name(DemDataset::glo30, {0, -1}) ==
              "Copernicus_DSM_COG_10_N00_00_W001_00_DEM",
          "the equator and just west of Greenwich");
    check(dem_tile_name(DemDataset::glo90, {-90, -180}) ==
              "Copernicus_DSM_COG_30_S90_00_W180_00_DEM",
          "the south-west corner of the world, at 90 m");
    check(dem_tile_name(DemDataset::glo30, {89, 179}) ==
              "Copernicus_DSM_COG_10_N89_00_E179_00_DEM",
          "the north-east corner");
    check(dem_tile_url(DemDataset::glo30, {-34, 151}) ==
              "https://copernicus-dem-30m.s3.amazonaws.com/"
              "Copernicus_DSM_COG_10_S34_00_E151_00_DEM/"
              "Copernicus_DSM_COG_10_S34_00_E151_00_DEM.tif",
          "the URL is the bucket's");
    check(dem_tile_url(DemDataset::glo90, {39, 45})
              .starts_with("https://copernicus-dem-90m."),
          "90 m tiles come from the 90 m bucket");
    check(glideslope::world::dem_water_mask_name(DemDataset::glo90, {-90, -180}) ==
              "Copernicus_DSM_COG_30_S90_00_W180_00_WBM",
          "a mask is named for its tile");
    check(glideslope::world::dem_water_mask_url(DemDataset::glo30, {-34, 151}) ==
              "https://copernicus-dem-30m.s3.amazonaws.com/"
              "Copernicus_DSM_COG_10_S34_00_E151_00_DEM/AUXFILES/"
              "Copernicus_DSM_COG_10_S34_00_E151_00_WBM.tif",
          "a mask's URL is beside its tile's, in AUXFILES");
}

GLIDESLOPE_TEST(the_dem_surface_is_continuous_across_tiles_resolutions_and_bands) {
    // A plane: bilinear interpolation of a linear height is exact, so every
    // height asked for is known, wherever its four samples come from.
    const auto plane = [](double lat, double lon) {
        return 100.0 + 20.0 * lat + 7.0 * lon;
    };
    std::map<std::pair<int, int>, char> cells;
    MemoryTiles tiles;
    for (int lat = 48; lat <= 52; ++lat) {
        for (int lon = 9; lon <= 13; ++lon) {
            cells[{lat, lon}] = '2';
            // North of 50, samples further apart in longitude, as Copernicus
            // spaces them; one cell coarser still, as a 90 m tile among 30 m.
            const std::uint32_t columns = lat >= 50 ? 3 : 4;
            const std::uint32_t rows = (lat == 50 && lon == 11) ? 2 : 4;
            tiles.tiles[{lat, lon}] = make_tile(
                {lat, lon}, rows, lat == 50 && lon == 11 ? 2 : columns, plane);
        }
    }
    const DemCoverage coverage(coverage_text(cells));
    Dem dem(coverage, tiles, nullptr);

    int checked = 0;
    for (double lat = 49.0; lat < 51.0; lat += 0.0625 + 1.0 / 7919.0) {
        for (double lon = 10.0; lon < 12.0; lon += 0.0625 + 1.0 / 7907.0) {
            const double got = dem.height_above_geoid(lat, lon);
            if (!near(got, plane(lat, lon), 1e-3)) {
                fail("at " + std::to_string(lat) + ", " + std::to_string(lon) + ": " +
                     std::to_string(got) + " rather than " +
                     std::to_string(plane(lat, lon)));
            }
            ++checked;
        }
    }
    // Exactly on the edges and corners where tiles meet.
    for (const double lat : {49.0, 50.0, 51.0}) {
        for (const double lon : {10.0, 11.0, 12.0}) {
            check(near(dem.height_above_geoid(lat, lon), plane(lat, lon), 1e-3),
                  "exactly on a tile corner");
            ++checked;
        }
    }
    check(checked > 1000, "over a thousand heights were checked");
}

GLIDESLOPE_TEST(
    the_dem_surface_is_continuous_across_the_antimeridian_and_to_the_poles) {
    const auto by_latitude = [](double lat, double) { return 50.0 + 10.0 * lat; };
    // Land from 2 S to 1 N either side of the antimeridian, so every sample
    // around the latitudes asked for is land.
    std::map<std::pair<int, int>, char> cells{
        {{0, 179}, '2'},  {{0, -180}, '2'},  {{-1, 179}, '2'}, {{-1, -180}, '2'},
        {{-2, 179}, '2'}, {{-2, -180}, '2'}, {{89, 0}, '2'},   {{89, 1}, '2'},
        {{-90, 0}, '2'},  {{-90, 1}, '2'}};
    MemoryTiles tiles;
    for (const auto& [cell, kind] : cells) {
        const bool pole = cell.first == 89 || cell.first == -90;
        tiles.tiles[cell] =
            make_tile({cell.first, cell.second}, 4, 4,
                      pole ? [](double lat, double) { return lat > 0 ? 5.0 : 7.0; }
                           : std::function<double(double, double)>(by_latitude));
    }
    const DemCoverage coverage(coverage_text(cells));
    Dem dem(coverage, tiles, nullptr);

    for (const double lon :
         {179.5, 179.9, 179.999999, 180.0, -180.0, -179.9, 540.0, -540.0}) {
        for (const double lat : {-0.9, -0.5, 0.0, 0.3, 0.99}) {
            check(near(dem.height_above_geoid(lat, lon), by_latitude(lat, lon), 1e-3),
                  "at " + std::to_string(lat) + ", " + std::to_string(lon));
        }
    }
    check(near(dem.height_above_geoid(90.0, 0.5), 5.0), "the North Pole");
    check(near(dem.height_above_geoid(89.9, 1.5), 5.0), "near the North Pole");
    check(near(dem.height_above_geoid(-90.0, 0.5), 7.0), "the South Pole");
    check(near(dem.height_above_geoid(-89.99, 1.2), 7.0), "near the South Pole");
    check(near(dem.height_above_geoid(-95.0, 0.5), 7.0),
          "past the South Pole is clamped to it");
}

GLIDESLOPE_TEST(the_dem_says_each_place_is_the_water_of_its_nearest_mask_sample) {
    using glideslope::world::Water;
    // Each sample's value from its row and column, so which sample was read
    // is known from what it says.
    const auto by_sample = [](std::uint32_t r, std::uint32_t c) {
        return static_cast<int>((r + 2 * c) % 4);
    };
    std::map<std::pair<int, int>, char> cells{
        {{10, 20}, '2'}, {{9, 20}, '2'}, {{10, 21}, '1'}};
    MemoryTiles tiles;
    tiles.masks[{10, 20}] = make_mask({10, 20}, 4, 4, by_sample);
    tiles.masks[{9, 20}] = make_mask({9, 20}, 4, 4, [](auto, auto c) {
        return c == 2 ? 3 : 0;
    });
    // A 90 m tile, coarser.
    tiles.masks[{10, 21}] = make_mask({10, 21}, 2, 2, [](auto r, auto) {
        return r == 0 ? 2 : 1;
    });
    const DemCoverage coverage(coverage_text(cells));
    Dem dem(coverage, tiles, nullptr);

    const auto expect = [](std::uint32_t r, std::uint32_t c) {
        return static_cast<Water>((r + 2 * c) % 4);
    };
    int checked = 0;
    for (std::uint32_t r = 0; r < 4; ++r) {
        for (std::uint32_t c = 0; c < 4; ++c) {
            const double lat = 11.0 - r * 0.25;
            const double lon = 20.0 + c * 0.25;
            // On the sample, and anywhere nearer it than any other.
            for (const double dlat : {0.0, 0.12, -0.12}) {
                for (const double dlon : {0.0, 0.12, -0.12}) {
                    if ((r == 0 && dlat > 0) || (c == 0 && dlon < 0)) {
                        continue; // nearer another tile's sample
                    }
                    check(dem.water(lat + dlat, lon + dlon) == expect(r, c),
                          "at " + std::to_string(lat + dlat) + ", " +
                              std::to_string(lon + dlon) + ", the sample in row " +
                              std::to_string(r) + " and column " + std::to_string(c));
                    ++checked;
                }
            }
        }
    }
    check(checked == 16 * 9 - 4 * 3 - 4 * 3 + 1, "every sample was asked about");
    // Nearer the south or east edge than the last sample: the next tile's.
    check(dem.water(10.1, 20.5) == Water::river,
          "south of the last row, the tile below's first row");
    check(dem.water(10.1, 20.25) == Water::none, "and another column of it");
    check(dem.water(10.9, 20.9) == Water::lake,
          "east of the last column, the next tile's first column, at 90 m");
    check(dem.water(10.4, 20.9) == Water::ocean, "and its other row");
    check(dem.water(10.5, 25.0) == Water::ocean, "out at sea, where there is no tile");
    check(dem.water(10.5, 20.5 + 360.0) == expect(2, 2), "a turn of the world east");

    // A mask with a value the handbook does not give, or heights in its place,
    // is refused rather than read as some water.
    const auto refusal = [](const std::vector<std::uint8_t>& mask) {
        std::map<std::pair<int, int>, char> one{{{0, 0}, '2'}};
        MemoryTiles wrong;
        wrong.masks[{0, 0}] = mask;
        const DemCoverage one_coverage(coverage_text(one));
        Dem bad(one_coverage, wrong, nullptr);
        try {
            bad.water(0.5, 0.5);
        } catch (const DemError& e) {
            return std::string(e.what());
        }
        return std::string();
    };
    check(refusal(make_mask({0, 0}, 4, 4, [](auto, auto) { return 7; }))
                  .find("holds 7, which is no water body") != std::string::npos,
          "a value past river is refused");
    check(refusal(make_tile({0, 0}, 4, 4, [](double, double) { return 1.0; }))
                  .find("32-bit samples, not a mask") != std::string::npos,
          "heights are refused as a mask");
}

GLIDESLOPE_TEST(the_dem_meets_the_sea_at_zero_between_the_last_sample_and_the_coast) {
    const auto flat = [](double, double) { return 40.0; };
    std::map<std::pair<int, int>, char> cells{{{10, 20}, '2'}};
    MemoryTiles tiles;
    tiles.tiles[{10, 20}] = make_tile({10, 20}, 4, 4, flat);
    const DemCoverage coverage(coverage_text(cells));
    Dem dem(coverage, tiles, nullptr);

    check(near(dem.height_above_geoid(10.5, 20.5), 40.0), "inland");
    check(near(dem.height_above_geoid(10.5, 20.875), 20.0),
          "halfway from the last column to the sea to the east");
    check(near(dem.height_above_geoid(10.5, 21.0), 0.0), "at the coast, the sea");
    check(near(dem.height_above_geoid(10.5, 25.0), 0.0), "out at sea");
    check(near(dem.height_above_geoid(10.125, 20.5), 20.0),
          "halfway from the last row to the sea to the south");
    check(tiles.opened == std::set<std::pair<int, int>>{{10, 20}},
          "only the land tile was opened");

    // A tile that does not fill its cell is refused rather than misplaced.
    std::map<std::pair<int, int>, char> bad{{{0, 0}, '2'}};
    MemoryTiles wrong;
    wrong.tiles[{0, 0}] = make_tile({1, 0}, 4, 4, flat);
    const DemCoverage bad_coverage(coverage_text(bad));
    Dem bad_dem(bad_coverage, wrong, nullptr);
    bool refused = false;
    try {
        bad_dem.height_above_geoid(0.5, 0.5);
    } catch (const DemError& e) {
        refused =
            std::string(e.what()).find("does not cover its cell") != std::string::npos;
    }
    check(refused, "a tile for the wrong cell is refused");
}

GLIDESLOPE_TEST(
    the_dem_gives_the_sydney_tiles_heights_at_its_samples_and_between_them) {
    const std::filesystem::path downloads(GLIDESLOPE_TEST_DOWNLOADS_DIR);
    const std::filesystem::path tile =
        downloads / "Copernicus_DSM_COG_10_S34_00_E151_00_DEM.tif";
    const std::filesystem::path geoid_zip = downloads / "egm2008-5.zip";
    if (!std::filesystem::exists(tile) || !std::filesystem::exists(geoid_zip)) {
        glideslope::test::skip("the Sydney tile or the geoid was not fetched");
    }
    const DemCoverage coverage(
        read_text(std::filesystem::path(GLIDESLOPE_TEST_SOURCE_DIR) /
                  "../assets/dem/coverage.txt"));
    glideslope::world::DirectoryTiles tiles(downloads);
    const glideslope::world::Geoid geoid =
        glideslope::world::load_geoid_zip(glideslope::world::FileSource(geoid_zip));
    Dem dem(coverage, tiles, &geoid);

    const auto at = [](double column, double row) {
        return std::pair{-33.0 - row / 3600.0, 151.0 + column / 3600.0};
    };
    // The independent decoder's values (test_geotiff.cpp) at their samples.
    const std::vector<std::tuple<double, double, double>> samples{
        {0, 0, 274.5896911621094},       {1023, 0, 199.3792266845703},
        {1024, 0, 195.0670623779297},    {100, 1500, 1.8994510173797607},
        {1500, 500, 27.805686950683594}, {900, 2400, 119.47073364257812},
        {1024, 1024, 76.25465393066406}};
    for (const auto& [column, row, height] : samples) {
        const auto [lat, lon] = at(column, row);
        check(near(dem.height_above_geoid(lat, lon), height, 1e-3),
              "sample (" + std::to_string(column) + ", " + std::to_string(row) + ")");
    }
    const auto [lat, lon] = at(1023.5, 0);
    check(near(dem.height_above_geoid(lat, lon),
               (199.3792266845703 + 195.0670623779297) / 2, 1e-3),
          "halfway between two samples in different internal tiles");
    check(near(dem.height_above_ellipsoid(lat, lon),
               dem.height_above_geoid(lat, lon) + geoid.undulation(lat, lon), 1e-9),
          "above the ellipsoid is above the geoid plus the undulation");
    check(near(dem.height_above_geoid(-33.5, 152.5), 0.0),
          "the Tasman Sea, where there is no tile");
}

// A coarse terrain tile reads the tile's overview: its sample the mean of the
// square of full-resolution samples it stands for, at that square's centre.
// On a plane every such mean is the plane's height at the centre, so a
// coarse height read from the overview, interpolated between its samples, is
// the plane's own wherever the overview's samples surround it - and wrong by
// a slope's worth if the centres are put anywhere else. Asked finer than the
// overview, the full resolution's height, exactly. Every quarter-sample of
// the overview's interior, three spacings: finer than the overview, it, and
// coarser than any image the tile has.
GLIDESLOPE_TEST(a_coarse_height_is_read_from_the_overview_at_its_squares_centres) {
    const DemCell cell{-34, 151};
    constexpr std::uint32_t n = 72;
    const auto plane = [](double row, double column) {
        return 10.0 + 3.0 * row + 5.0 * column;
    };
    glideslope::test::tiff::Spec spec;
    spec.width = n;
    spec.height = n;
    spec.block = 16;
    spec.deflate = true;
    spec.float_predictor = true;
    spec.overview = true;
    spec.latitude_step = 1.0 / n;
    spec.longitude_step = 1.0 / n;
    spec.origin_latitude = cell.latitude + 1;
    spec.origin_longitude = cell.longitude;
    std::vector<float> full;
    for (std::uint32_t r = 0; r < n; ++r) {
        for (std::uint32_t c = 0; c < n; ++c) {
            full.push_back(static_cast<float>(plane(r, c)));
        }
    }
    std::vector<float> overview;
    for (std::uint32_t i = 0; i < n / 2; ++i) {
        for (std::uint32_t j = 0; j < n / 2; ++j) {
            overview.push_back(static_cast<float>(plane(2.0 * i + 0.5, 2.0 * j + 0.5)));
        }
    }
    MemoryTiles tiles;
    tiles.tiles[{cell.latitude, cell.longitude}] =
        glideslope::test::tiff::write_tiff(spec, full, overview);
    const DemCoverage coverage(coverage_text({{{cell.latitude, cell.longitude}, '2'}}));
    Dem dem(coverage, tiles, nullptr);

    // The overview's samples are at full-resolution rows 0.5 to 70.5.
    int checked = 0;
    int expected = 0;
    for (int qr = 2; qr <= 282; ++qr) {
        for (int qc = 2; qc <= 282; ++qc) {
            ++expected;
            const double row = qr / 4.0;
            const double column = qc / 4.0;
            const double latitude = cell.latitude + 1 - row / n;
            const double longitude = cell.longitude + column / n;
            const double fine = dem.height_above_geoid(latitude, longitude);
            const double finer =
                dem.coarse_height_above_geoid(latitude, longitude, 1.9 / n);
            if (finer != fine) {
                fail("asked finer than the overview at row " + std::to_string(row) +
                     ", column " + std::to_string(column) + ": " +
                     std::to_string(finer) + " rather than the full resolution's " +
                     std::to_string(fine));
            }
            for (const double spacing : {2.0 / n, 9.0 / n}) {
                const double got =
                    dem.coarse_height_above_geoid(latitude, longitude, spacing);
                if (!near(got, plane(row, column), 1e-3)) {
                    fail("at row " + std::to_string(row) + ", column " +
                         std::to_string(column) + ", spacing " +
                         std::to_string(spacing * n) +
                         " samples: " + std::to_string(got) + " rather than " +
                         std::to_string(plane(row, column)));
                }
            }
            ++checked;
        }
    }
    check(checked == expected && expected == 281 * 281,
          "every quarter-sample of the overview's interior: " +
              std::to_string(checked) + " of " + std::to_string(expected));
}

namespace {

// **Reads counted as they overlap**, and the next `held` of them each held
// until two reads have been under way side by side - or a minute has
// passed, when they were not.
struct Overlap {
    std::mutex mutex;
    std::condition_variable changed;
    int reading = 0;
    int most = 0;
    int held = 0;
    int met = 0;
};

class OverlapSource : public glideslope::world::ByteSource {
public:
    OverlapSource(std::vector<std::uint8_t> bytes, std::shared_ptr<Overlap> overlap)
        : bytes_(std::move(bytes)), overlap_(std::move(overlap)) {}
    std::uint64_t size() const override {
        return bytes_.size();
    }
    void read(std::uint64_t offset, std::span<std::uint8_t> out) const override {
        {
            std::unique_lock lock(overlap_->mutex);
            ++overlap_->reading;
            overlap_->most = std::max(overlap_->most, overlap_->reading);
            overlap_->changed.notify_all();
            if (overlap_->held > 0) {
                --overlap_->held;
                if (overlap_->changed.wait_for(lock, std::chrono::minutes(1),
                                               [&] { return overlap_->most >= 2; })) {
                    ++overlap_->met;
                }
            }
        }
        bytes_.read(offset, out);
        const std::lock_guard lock(overlap_->mutex);
        --overlap_->reading;
    }

private:
    MemorySource bytes_;
    std::shared_ptr<Overlap> overlap_;
};

class OverlapTiles : public DemTiles {
public:
    std::map<std::pair<int, int>, std::vector<std::uint8_t>> tiles;
    std::shared_ptr<Overlap> overlap = std::make_shared<Overlap>();

    std::shared_ptr<const glideslope::world::ByteSource> open(DemDataset,
                                                              DemCell cell) override {
        return std::make_shared<OverlapSource>(tiles.at({cell.latitude, cell.longitude}),
                                               overlap);
    }
    std::shared_ptr<const glideslope::world::ByteSource>
    open_water_mask(DemDataset, DemCell) override {
        throw DemError("no masks here");
    }
};

// Four cells' tiles with an overview, of 80 by 80 samples in blocks of 8: 400
// blocks of the full resolution, four times what a Dem keeps, so blocks are
// let go of while others are inflated.
constexpr std::uint32_t parallel_samples = 80;

OverlapTiles parallel_test_tiles() {
    OverlapTiles tiles;
    const auto height = [](double lat, double lon) {
        return 300.0 + 120.0 * std::sin(lat * 7.3) * std::cos(lon * 5.1) + 40.0 * lon;
    };
    for (const int lat : {-35, -34}) {
        for (const int lon : {150, 151}) {
            glideslope::test::tiff::Spec spec;
            spec.width = parallel_samples;
            spec.height = parallel_samples;
            spec.block = 8;
            spec.deflate = true;
            spec.float_predictor = true;
            spec.overview = true;
            spec.latitude_step = 1.0 / parallel_samples;
            spec.longitude_step = 1.0 / parallel_samples;
            spec.origin_latitude = lat + 1;
            spec.origin_longitude = lon;
            std::vector<float> full;
            for (std::uint32_t r = 0; r < parallel_samples; ++r) {
                for (std::uint32_t c = 0; c < parallel_samples; ++c) {
                    full.push_back(static_cast<float>(
                        height(spec.origin_latitude - r * spec.latitude_step,
                               spec.origin_longitude + c * spec.longitude_step)));
                }
            }
            std::vector<float> overview;
            for (std::uint32_t i = 0; i < parallel_samples / 2; ++i) {
                for (std::uint32_t j = 0; j < parallel_samples / 2; ++j) {
                    overview.push_back(static_cast<float>(
                        height(spec.origin_latitude - (2.0 * i + 0.5) * spec.latitude_step,
                               spec.origin_longitude +
                                   (2.0 * j + 0.5) * spec.longitude_step)));
                }
            }
            tiles.tiles[{lat, lon}] = glideslope::test::tiff::write_tiff(spec, full, overview);
        }
    }
    return tiles;
}

const std::map<std::pair<int, int>, char> parallel_test_cells{
    {{-35, 150}, '2'}, {{-35, 151}, '2'}, {{-34, 150}, '2'}, {{-34, 151}, '2'}};

} // namespace

GLIDESLOPE_TEST(two_threads_asking_one_dem_for_heights_in_two_blocks_inflate_them_side_by_side) {
    OverlapTiles tiles = parallel_test_tiles();
    const DemCoverage coverage(coverage_text(parallel_test_cells));
    Dem dem(coverage, tiles, nullptr);
    // Both cells' files opened, and a block of each inflated, one at a time.
    (void)dem.height_above_geoid(-34.99, 150.01);
    (void)dem.height_above_geoid(-33.01, 151.99);
    {
        const std::lock_guard lock(tiles.overlap->mutex);
        check(tiles.overlap->most == 1, "nothing was read side by side before");
        tiles.overlap->most = 0;
        tiles.overlap->held = 2;
    }
    // Then a block of each not yet inflated, from two threads at once: the
    // first to read waits for the other to be reading too.
    std::vector<double> heights(2);
    std::string failed;
    std::thread other([&] {
        try {
            heights[1] = dem.height_above_geoid(-33.5, 151.5);
        } catch (const std::exception& e) {
            failed = e.what();
        }
    });
    heights[0] = dem.height_above_geoid(-34.5, 150.5);
    other.join();
    check(failed.empty(), "the other thread's height: " + failed);
    const std::lock_guard lock(tiles.overlap->mutex);
    check(tiles.overlap->met == 2 && tiles.overlap->most >= 2,
          "the two blocks were read side by side: " + std::to_string(tiles.overlap->met) +
              " of the 2 reads held met another");
}

GLIDESLOPE_TEST(terrain_tiles_built_from_one_dem_on_many_threads_are_those_built_one_at_a_time) {
    using glideslope::world::GeoRectangle;
    using glideslope::world::GroundHeight;
    using glideslope::world::TerrainMesh;
    const DemCoverage coverage(coverage_text(parallel_test_cells));
    // A quadtree over the four cells, as the client's terrain is, four levels
    // deep: the coarse ones read the overview, the finest the full
    // resolution.
    constexpr int cells = 16;
    std::vector<GeoRectangle> rectangles;
    for (int level = 0; level < 4; ++level) {
        const int n = 1 << level;
        for (int y = 0; y < n; ++y) {
            for (int x = 0; x < n; ++x) {
                const double size = 2.0 / n;
                rectangles.push_back({-35.0 + y * size, 150.0 + x * size,
                                      -35.0 + (y + 1) * size, 150.0 + (x + 1) * size});
            }
        }
    }
    check(rectangles.size() == 85, "1 + 4 + 16 + 64 tiles");
    const auto build = [&](Dem& dem, const GeoRectangle& r) {
        const double spacing = (r.north_deg - r.south_deg) / cells;
        return glideslope::world::make_terrain_mesh(
            r, cells, 50.0, [&dem, spacing](double latitude, double longitude) {
                return GroundHeight{
                    dem.coarse_height_above_geoid(latitude, longitude, spacing), 0.0};
            });
    };

    OverlapTiles serial_tiles = parallel_test_tiles();
    Dem serial_dem(coverage, serial_tiles, nullptr);
    std::vector<TerrainMesh> serial;
    for (const GeoRectangle& r : rectangles) {
        serial.push_back(build(serial_dem, r));
    }

    OverlapTiles parallel_tiles = parallel_test_tiles();
    Dem parallel_dem(coverage, parallel_tiles, nullptr);
    std::vector<TerrainMesh> parallel(rectangles.size());
    std::vector<std::string> failures(rectangles.size());
    std::atomic<std::size_t> next{0};
    const unsigned threads = std::clamp(std::thread::hardware_concurrency(), 4u, 8u);
    std::vector<std::thread> workers;
    for (unsigned i = 0; i < threads; ++i) {
        workers.emplace_back([&] {
            for (std::size_t k = next++; k < rectangles.size(); k = next++) {
                try {
                    parallel[k] = build(parallel_dem, rectangles[k]);
                } catch (const std::exception& e) {
                    failures[k] = e.what();
                }
            }
        });
    }
    for (std::thread& t : workers) {
        t.join();
    }
    // That the reads overlap is not asserted here - memory answers too fast
    // to make it more than likely - but in
    // two_threads_asking_one_dem_for_heights_in_two_blocks_inflate_them_side_by_side.

    std::size_t same = 0;
    for (std::size_t k = 0; k < rectangles.size(); ++k) {
        const std::string tile = "tile " + std::to_string(k);
        check(failures[k].empty(), tile + " failed: " + failures[k]);
        const TerrainMesh& a = serial[k];
        const TerrainMesh& b = parallel[k];
        check(!a.positions.empty(), tile + " has vertices");
        check(a.origin.x == b.origin.x && a.origin.y == b.origin.y &&
                  a.origin.z == b.origin.z,
              tile + "'s origin");
        check(a.positions == b.positions, tile + "'s positions, bit for bit");
        check(a.normals == b.normals, tile + "'s normals, bit for bit");
        check(a.heights_above_sea_level == b.heights_above_sea_level,
              tile + "'s heights, bit for bit");
        check(a.indices == b.indices, tile + "'s triangles");
        check(a.minimum_height_m == b.minimum_height_m &&
                  a.maximum_height_m == b.maximum_height_m,
              tile + "'s bounds");
        ++same;
    }
    check(same == rectangles.size() && same == 85,
          "every tile compared: " + std::to_string(same) + " of 85");
}
