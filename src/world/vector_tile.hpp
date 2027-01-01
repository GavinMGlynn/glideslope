#pragma once

// A Mapbox Vector Tile, version 2 (github.com/mapbox/vector-tile-spec): the
// tiles a PMTiles archive of buildings holds.
//
// **What it is**: a protocol buffer of layers, each of features; a feature has
// a geometry - commands on an integer grid, `extent` cells across the tile,
// y down - and properties, as indices into its layer's keys and values. Only
// polygons are read as geometry here: a building is its footprint. Its rings
// are grouped as the spec says, each exterior ring (positive area, y down)
// beginning a polygon and the interior rings after it its holes.
//
// The protocol buffer is read by hand: a few dozen lines, against a
// dependency.

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

namespace glideslope::world {

struct VectorTileError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

using TilePoint = std::array<std::int64_t, 2>; // x east, y south, in grid cells
using TileRing = std::vector<TilePoint>;       // not closed: the last is not the first again

// An exterior ring, then its holes.
struct TilePolygon {
    std::vector<TileRing> rings;
    bool operator==(const TilePolygon&) const = default;
};

using TileValue = std::variant<std::string, double, std::int64_t, bool>;

enum class TileGeometry : std::uint8_t { unknown = 0, point = 1, line = 2, polygon = 3 };

struct TileFeature {
    TileGeometry type = TileGeometry::unknown;
    std::vector<TilePolygon> polygons; // a polygon's only
    std::map<std::string, TileValue> properties;
};

struct TileLayer {
    std::string name;
    std::uint32_t extent = 4096;
    std::vector<TileFeature> features;
};

// The layers of a tile named in `wanted`, or every layer if it is empty.
// Throws VectorTileError if the tile is malformed: cut short, a property
// naming a key or value its layer has not, a geometry command past its
// parameters, a polygon ring of fewer than three points or not closed.
std::vector<TileLayer> read_vector_tile(std::span<const std::uint8_t> bytes,
                                        const std::vector<std::string>& wanted = {});

// Layers to a tile, polygons and properties as given: for a test's tiles and
// the stand-in's. A ring is written as given, whichever way it winds.
std::vector<std::uint8_t> write_vector_tile(const std::vector<TileLayer>& layers);

// A ring's area by the surveyor's formula, on the tile's grid, y down: positive
// for an exterior ring.
double ring_area(const TileRing& ring);

// A property as a number, if it is one.
std::optional<double> number_of(const TileFeature& feature, const std::string& key);
// A property as a truth, if it is one.
std::optional<bool> truth_of(const TileFeature& feature, const std::string& key);

} // namespace glideslope::world
