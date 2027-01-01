#pragma once

// The open-data terrain the client draws: the Copernicus DEM over the whole
// Earth, through Cesium Native.

#include "gfx/buildings.hpp"
#include "gfx/renderer.hpp"
#include "gfx/terrain_tiles.hpp"
#include "world/terrain_mesh.hpp"

#include <filesystem>
#include <memory>
#include <optional>
#include <utility>

namespace glideslope::client {

// Terrain over the whole Earth, drawn by `renderer`, from the DEM's tiles and the geoid
// in `cache` - fetched there when missing - with the coverage in `data`, and
// with the open imagery on it, or tinted by height. Its DEM is its own, not
// shared with the simulation's: tiles are made on worker threads. Imagery
// tiles are kept in `cache` too, as long as their caching headers allow.
// `provider` says where the drawn terrain comes from; the open one is the
// DEM below, and the others are streamed with the user's own key, read at run
// time by platform/paths.hpp. Throws std::runtime_error, saying what is
// missing, for a provider whose key the user has not given. A test may give
// `imagery_url`, a template in place of the open imagery's own, and
// `imagery_coarsest_first` (gfx::TerrainOptions::test_imagery_coarsest_first)
// `imagery_out_of_order` (gfx::TerrainOptions::test_imagery_out_of_order) and
// `imagery_late` (gfx::TerrainOptions::test_imagery_late), and `only_cell`
// (gfx::TerrainOptions::test_only_cell); and `cached_bytes`, the tiles' bound
// (gfx::TerrainOptions::cached_bytes).
//
// **With `buildings`, the world's buildings too** (gfx/buildings.hpp), put
// there: Overture's, fetched into `cache` as they are near, standing on this
// terrain's own DEM, read through the same ground under one lock.
std::unique_ptr<gfx::TerrainTiles>
open_terrain(gfx::Renderer& renderer, const std::filesystem::path& data,
             const std::filesystem::path& cache, bool imagery, gfx::Provider provider, const std::string& imagery_url = {},
             bool imagery_coarsest_first = false, bool imagery_out_of_order = false,
             bool imagery_late = false,
             std::optional<std::pair<int, int>> only_cell = std::nullopt,
             long long cached_bytes = gfx::terrain_cached_bytes,
             std::unique_ptr<gfx::BuildingTiles>* buildings = nullptr);

// Terrain for `provider`, as above, but for measuring rather
// than drawing: no imagery is draped on it, because what is being asked of it
// is where its surface is and not what colour.
std::unique_ptr<gfx::TerrainTiles> open_terrain_to_measure(
    gfx::Renderer& renderer, const std::filesystem::path& data,
    const std::filesystem::path& cache, gfx::Provider provider);

// The ground's height at a place, above sea level and the geoid's there, from
// the same DEM and geoid.
world::GroundHeight ground_at(const std::filesystem::path& data,
                              const std::filesystem::path& cache, double latitude_deg,
                              double longitude_deg);

// **The ground an aircraft meets** there, as ground_at gives it: the DEM, with
// every runway its own surface (world/runway_ground.hpp). What the drawn
// terrain is measured against.
world::GroundHeight flown_ground_at(const std::filesystem::path& data,
                                    const std::filesystem::path& cache, double latitude_deg,
                                    double longitude_deg);

} // namespace glideslope::client
