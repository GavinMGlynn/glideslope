#include "terrain.hpp"

#include "platform/paths.hpp"

#include "world/dem.hpp"
#include "world/download.hpp"
#include "world/geoid.hpp"
#include "world/runway_ground.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>

namespace glideslope::client {

world::GeoRectangle cells_around(double latitude_deg, double longitude_deg,
                                 int radius) {
    // A whole-degree latitude belongs to the cell below it, as in the DEM.
    const double south = std::ceil(latitude_deg) - 1.0;
    const double west = std::floor(longitude_deg);
    return {std::max(-90.0, south - radius), west - radius,
            std::min(90.0, south + 1.0 + radius), west + 1.0 + radius};
}

namespace {

// A DEM and geoid of its own, and the time its files took to fetch over the
// network, for a shot's wait to say (gfx::TerrainOptions::dem_fetched_s).
//
// **Only the blocks read are fetched** (world::RangedTiles): the terrain
// reads few of each cell's - the overviews' for its coarse tiles, the full
// resolution's only under the finest - where whole files were 575 MB around
// Sydney.
struct Ground {
    std::shared_ptr<std::atomic<long long>> fetched_ns;
    world::DemCoverage coverage;
    world::RangedTiles tiles;
    world::Geoid geoid;
    world::Dem dem;
    Ground(std::string coverage_text, const std::filesystem::path& cache,
           const world::RangeFetch& fetch,
           std::shared_ptr<std::atomic<long long>> fetched)
        : fetched_ns(std::move(fetched)), coverage(coverage_text), tiles(cache, fetch),
          geoid(world::egm2008_geoid(
              cache, [fetch](const std::string& url) { return fetch(url, {}); })),
          dem(coverage, tiles, &geoid) {}
};

std::shared_ptr<Ground> open_ground(const std::filesystem::path& data,
                                    const std::filesystem::path& cache) {
    const std::filesystem::path coverage_path = data / "dem" / "coverage.txt";
    std::ifstream coverage_file(coverage_path, std::ios::binary);
    if (!coverage_file) {
        throw std::runtime_error("cannot read " + coverage_path.string());
    }
    auto fetched = std::make_shared<std::atomic<long long>>(0);
    world::RangeFetch timed = [fetch = world::http_range_fetch(),
                               fetched](const std::string& url,
                                        const world::Headers& headers) {
        const auto began = std::chrono::steady_clock::now();
        platform::HttpResponse answer = fetch(url, headers);
        *fetched += std::chrono::duration_cast<std::chrono::nanoseconds>(
                        std::chrono::steady_clock::now() - began)
                        .count();
        return answer;
    };
    return std::make_shared<Ground>(
        std::string(std::istreambuf_iterator<char>(coverage_file), {}), cache, timed,
        fetched);
}

} // namespace

world::GroundHeight ground_at(const std::filesystem::path& data,
                              const std::filesystem::path& cache, double latitude_deg,
                              double longitude_deg) {
    const std::shared_ptr<Ground> ground = open_ground(data, cache);
    return {ground->dem.height_above_geoid(latitude_deg, longitude_deg),
            ground->geoid.undulation(latitude_deg, longitude_deg)};
}

world::GroundHeight flown_ground_at(const std::filesystem::path& data,
                                    const std::filesystem::path& cache, double latitude_deg,
                                    double longitude_deg) {
    const std::shared_ptr<Ground> ground = open_ground(data, cache);
    world::CollisionGround collision(std::shared_ptr<world::Dem>(ground, &ground->dem),
                                     world::runway_surfaces(data));
    return {collision.height_above_geoid(latitude_deg, longitude_deg),
            ground->geoid.undulation(latitude_deg, longitude_deg)};
}

std::unique_ptr<gfx::TerrainTiles> open_terrain_to_measure(
    gfx::Renderer& renderer, const std::filesystem::path& data,
    const std::filesystem::path& cache, const world::GeoRectangle& region,
    gfx::Provider provider) {
    return open_terrain(renderer, data, cache, region, false, provider);
}

std::unique_ptr<gfx::TerrainTiles>
open_terrain(gfx::Renderer& renderer, const std::filesystem::path& data,
             const std::filesystem::path& cache, const world::GeoRectangle& region,
             bool imagery, gfx::Provider provider, const std::string& imagery_url,
             bool imagery_coarsest_first, bool imagery_out_of_order, bool imagery_late) {
    const std::shared_ptr<Ground> ground = open_ground(data, cache);

    gfx::TerrainOptions options;
    options.region = region;
    options.provider = provider;
    // The user's own, read at run time and never in the repository.
    options.ion_token = platform::cesium_ion_token();
    options.google_key = platform::google_maps_key();
    if (imagery) {
        options.imagery = gfx::open_imagery();
        if (!imagery_url.empty()) {
            options.imagery->url = imagery_url;
        }
        options.test_imagery_coarsest_first = imagery_coarsest_first;
        options.test_imagery_out_of_order = imagery_out_of_order;
        options.test_imagery_late = imagery_late;
    }
    // Named apart from the downloads, so that two programs sharing this
    // directory do not share one SQLite file. See platform/paths.hpp.
    options.cache_file = platform::cesium_cache_file();
    options.dem_fetched_s = [fetched = ground->fetched_ns] {
        return static_cast<double>(fetched->load()) / 1e9;
    };
    // Called from several worker threads at once, as the heights are: the
    // Dem is safe to (world::Dem), and the geoid only read.
    options.coarse_heights = [ground](double latitude_deg, double longitude_deg,
                                      double spacing_deg) {
        return world::GroundHeight{
            ground->dem.coarse_height_above_geoid(latitude_deg, longitude_deg,
                                                  spacing_deg),
            ground->geoid.undulation(latitude_deg, longitude_deg)};
    };
    options.worker_threads =
        static_cast<int>(std::clamp(std::thread::hardware_concurrency(), 2u, 8u));
    return std::make_unique<gfx::TerrainTiles>(
        renderer, options, [ground](double latitude_deg, double longitude_deg) {
            return world::GroundHeight{
                ground->dem.height_above_geoid(latitude_deg, longitude_deg),
                ground->geoid.undulation(latitude_deg, longitude_deg)};
        });
}

} // namespace glideslope::client
