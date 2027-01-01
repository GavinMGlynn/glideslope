#pragma once

// One tile of the world's buildings as one mesh (gfx/buildings.hpp draws
// them): walls and flat roofs, standing on the ground. No GPU in it, so the
// unit tests hold it.

#include "gfx/scene.hpp"
#include "world/buildings.hpp"
#include "world/geodesy.hpp"

#include <array>
#include <cstddef>
#include <functional>

namespace glideslope::gfx {

// **How far a wall goes below the ground** it stands on.
inline constexpr double buildings_footing_m = 2.0;
// The ground's height above the ellipsoid at a place, in metres: the DEM's.
// Called from the threads the tiles are made on.
using GroundAt = std::function<double(double latitude_deg, double longitude_deg)>;

// One tile's buildings as one mesh, lit as it is drawn: walls and flat roofs,
// in the east, north and up of `origin`.
struct BuildingMesh {
    Mesh mesh;
    Placement placement;
    std::size_t buildings = 0; // footprints made into it
    std::size_t forced = 0;    // roofs' ears cut where none was true (world::Triangulated)
};

// **What is drawn from afar**: a building at least this tall, or this wide
// across its outline's box. Past buildings_near_m a building under both is a
// few pixels at most, and a city's tile holds thousands of them: over
// Sydney's centre, a frame of every building within 4 km was 1.5 million
// vertices, past what a software renderer draws at a frame rate.
inline constexpr double seen_afar_height_m = 10.0;
inline constexpr double seen_afar_width_m = 30.0;
bool seen_from_afar(const world::Footprint& footprint);

// `footprints` made into a mesh, each standing on `ground`, at `origin`.
BuildingMesh building_mesh(const world::TileFootprints& footprints, const GroundAt& ground,
                           const world::Geodetic& origin);

// The wall and roof colours: linear, a building's shade a little its own.
inline constexpr std::array<float, 3> wall_colour{0.60f, 0.56f, 0.50f};
inline constexpr std::array<float, 3> roof_colour{0.36f, 0.35f, 0.34f};

} // namespace glideslope::gfx
