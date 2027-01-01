#pragma once

// The world's buildings drawn on the open terrain (world/buildings.hpp):
// each tile of the archive around the eye had on a thread of its own, made
// into one mesh standing on the DEM, and put on the GPU.
//
// **Drawn near, not far.** A city's tile holds thousands of buildings, and a
// building a few metres high is a pixel at a few kilometres; so tiles within
// buildings_range_m of the eye are had and drawn, those past it let go. The
// haze hides where they end.
//
// **They stand on the DEM**, the surface the open terrain is drawn from: each
// building's walls rise from the lowest ground under its outline, and go a
// little below it, so that a coarse terrain tile seen from afar does not show
// light beneath them.

#include "gfx/building_mesh.hpp"
#include "gfx/renderer.hpp"
#include "gfx/scene.hpp"
#include "world/buildings.hpp"
#include "world/geodesy.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace glideslope::gfx {

// **How far from the eye buildings are drawn**: from the eye to the nearest
// of a tile, along the ground and up to the eye's height above it.
inline constexpr double buildings_range_m = 4000.0;
// **Within this of the eye a tile draws every building**; past it, only those
// seen from afar (gfx::seen_from_afar).
inline constexpr double buildings_near_m = 1500.0;
// **How far a tile drawn goes before it is let go**: past the range by a
// margin, so that a tile on the edge is not had and let go again as the eye
// moves about it.
inline constexpr double buildings_kept_m = 6000.0;
// How long after a tile failed it is asked for again.
inline constexpr std::chrono::seconds buildings_retry{60};

// **Where a tile's footprints come from**: an archive in the world, or a
// test's own. Called from the threads the tiles are made on.
using BuildingSource =
    std::function<std::optional<world::TileFootprints>(std::uint32_t x, std::uint32_t y)>;

class BuildingTiles {
public:
    BuildingTiles(Renderer& renderer, BuildingSource source, GroundAt ground,
                  int workers = 4);
    ~BuildingTiles();
    BuildingTiles(const BuildingTiles&) = delete;
    BuildingTiles& operator=(const BuildingTiles&) = delete;

    // **The draws of the buildings around the camera**, each lit by `sun`
    // (ECEF, a unit vector towards it). Tiles newly within range are asked
    // for, nearest first; those made since the last update are put on the
    // GPU; those past buildings_kept_m are let go. With `complete`, waits
    // until every tile within range is had, or has failed, so that one view
    // draws the same buildings every time; `stop`, if given, ends the wait
    // early when it says so.
    std::vector<Draw> update(const Camera& camera, const world::Ecef& sun, bool complete,
                             const std::function<bool()>& stop = {});

    struct Counts {
        std::size_t drawn = 0;     // tiles in the last update's draws
        std::size_t buildings = 0; // buildings in them
        std::size_t empty = 0;     // tiles within range with no buildings
        std::size_t pending = 0;   // tiles within range asked for and not yet had
        std::size_t failed = 0;    // tiles that failed, ever
        std::size_t failed_downloading = 0; // of them, because a fetch failed past its tries
        std::size_t forced = 0;    // forced ears in the tiles drawn
        // **What is held**: the tiles on the GPU, whether or not in range, and
        // their meshes' bytes; and those put there and let go again, ever.
        std::size_t held = 0;
        std::size_t held_bytes = 0;
        std::size_t let_go = 0;
        std::size_t let_go_bytes = 0;
    };
    Counts counts() const;

    // Why the last tile that failed did, or empty.
    std::string last_failure() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace glideslope::gfx
