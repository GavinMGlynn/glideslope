#include "gfx/building_mesh.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <utility>
#include <vector>

namespace glideslope::gfx {

namespace {

constexpr double degrees = std::numbers::pi / 180.0;
constexpr double metres_a_degree = 111'320.0;

// East, north and up at a place, as the columns of the map from them to ECEF.
Mat3 enu_at(const world::Geodetic& at) {
    const double lat = at.latitude_deg * degrees;
    const double lon = at.longitude_deg * degrees;
    const world::Ecef east{-std::sin(lon), std::cos(lon), 0.0};
    const world::Ecef north{-std::sin(lat) * std::cos(lon), -std::sin(lat) * std::sin(lon),
                            std::cos(lat)};
    const world::Ecef up{std::cos(lat) * std::cos(lon), std::cos(lat) * std::sin(lon),
                         std::sin(lat)};
    return Mat3::columns(east, north, up);
}

// A building's shade, a little its own: 0.9 to 1.1, from where it is.
float shade_of(const std::array<double, 2>& place) {
    const auto bits = static_cast<std::uint64_t>(std::llround(place[0] * 1e7)) * 0x9e3779b97f4a7c15ull ^
                      static_cast<std::uint64_t>(std::llround(place[1] * 1e7)) * 0xc2b2ae3d27d4eb4full;
    return 0.9f + 0.2f * static_cast<float>((bits >> 40) & 0xffff) / 65535.0f;
}

std::array<float, 4> colour(const std::array<float, 3>& c, float shade) {
    return {c[0] * shade, c[1] * shade, c[2] * shade, 1.0f};
}

} // namespace

double distance_to_building_tile(const world::Geodetic& at, BuildingTile tile) {
    const auto [north, west] = world::tile_place(world::buildings_zoom, tile.first, tile.second);
    const auto [south, east] =
        world::tile_place(world::buildings_zoom, tile.first + 1.0, tile.second + 1.0);
    const double dlat = std::clamp(at.latitude_deg, south, north) - at.latitude_deg;
    // The eye's longitude taken the short way round to the tile, so that
    // tiles across 180 degrees are as near as they are.
    double lon = at.longitude_deg;
    const double middle = (west + east) / 2;
    if (lon - middle > 180.0) {
        lon -= 360.0;
    } else if (lon - middle < -180.0) {
        lon += 360.0;
    }
    const double dlon = std::clamp(lon, west, east) - lon;
    return std::hypot(dlat * metres_a_degree,
                      dlon * metres_a_degree * std::cos(at.latitude_deg * degrees));
}

std::vector<std::pair<double, BuildingTile>>
building_tiles_in_range(const world::Geodetic& eye, std::optional<double> ground_m,
                        double range_m) {
    const double above = ground_m ? std::max(0.0, eye.height_m - *ground_m) : 0.0;
    std::vector<std::pair<double, BuildingTile>> wanted;
    if (above > range_m) {
        return wanted;
    }
    const auto [cx, cy] =
        world::tile_holding(eye.latitude_deg, eye.longitude_deg, world::buildings_zoom);
    const std::uint32_t last = (std::uint32_t{1} << world::buildings_zoom) - 1;
    const double tile_m = 2.0 * std::numbers::pi * world::Wgs84::a *
                          std::cos(std::min(std::abs(eye.latitude_deg), 85.06) * degrees) /
                          static_cast<double>(std::uint32_t{1} << world::buildings_zoom);
    const int reach = static_cast<int>(std::ceil(range_m / tile_m)) + 1;
    for (int dy = -reach; dy <= reach; ++dy) {
        for (int dx = -reach; dx <= reach; ++dx) {
            const long long x = static_cast<long long>(cx) + dx;
            const long long y = static_cast<long long>(cy) + dy;
            if (y < 0 || y > static_cast<long long>(last)) {
                continue;
            }
            const auto wrapped = static_cast<std::uint32_t>(
                ((x % (last + 1)) + (last + 1)) % (last + 1));
            const BuildingTile key{wrapped, static_cast<std::uint32_t>(y)};
            const double d = std::hypot(distance_to_building_tile(eye, key), above);
            if (d <= range_m) {
                wanted.emplace_back(d, key);
            }
        }
    }
    std::sort(wanted.begin(), wanted.end());
    return wanted;
}

bool seen_from_afar(const world::Footprint& footprint) {
    if (footprint.height_m >= seen_afar_height_m) {
        return true;
    }
    if (footprint.rings.empty() || footprint.rings[0].empty()) {
        return false;
    }
    double south = 90;
    double north = -90;
    double west = 180;
    double east = -180;
    for (const auto& p : footprint.rings[0]) {
        south = std::min(south, p[0]);
        north = std::max(north, p[0]);
        west = std::min(west, p[1]);
        east = std::max(east, p[1]);
    }
    const double across = std::hypot((north - south) * metres_a_degree,
                                     (east - west) * metres_a_degree * std::cos(south * degrees));
    return across >= seen_afar_width_m;
}

BuildingMesh building_mesh(const world::TileFootprints& footprints, const GroundAt& ground,
                           const world::Geodetic& origin) {
    BuildingMesh out;
    out.placement.origin = world::to_ecef(origin);
    out.placement.world_from_local = enu_at(origin);
    const Mat3 local_from_world = transpose(out.placement.world_from_local);
    const auto local = [&](double latitude, double longitude, double height) {
        const world::Ecef e = world::to_ecef({latitude, longitude, height});
        const world::Ecef d{e.x - out.placement.origin.x, e.y - out.placement.origin.y,
                            e.z - out.placement.origin.z};
        const world::Ecef l = local_from_world * d;
        return std::array<double, 3>{l.x, l.y, l.z};
    };
    const auto narrow = [](const std::array<double, 3>& p) {
        return std::array<float, 3>{static_cast<float>(p[0]), static_cast<float>(p[1]),
                                    static_cast<float>(p[2])};
    };
    Mesh& mesh = out.mesh;
    for (const world::Footprint& footprint : footprints.footprints) {
        if (footprint.rings.empty() || footprint.rings[0].size() < 3) {
            continue;
        }
        double lowest = std::numeric_limits<double>::infinity();
        for (const auto& place : footprint.rings[0]) {
            lowest = std::min(lowest, ground(place[0], place[1]));
        }
        const double top = lowest + footprint.height_m;
        const double bottom = footprint.min_height_m > 0 ? lowest + footprint.min_height_m
                                                         : lowest - buildings_footing_m;
        const float shade = shade_of(footprint.rings[0][0]);

        // Each ring at its top and its bottom, in the mesh's frame, and the
        // roof's plane: east and north.
        std::vector<std::vector<std::array<double, 3>>> tops;
        std::vector<std::vector<std::array<double, 3>>> bottoms;
        std::vector<std::vector<std::array<double, 2>>> plane;
        for (const auto& ring : footprint.rings) {
            auto& t = tops.emplace_back();
            auto& b = bottoms.emplace_back();
            auto& p = plane.emplace_back();
            for (const auto& place : ring) {
                t.push_back(local(place[0], place[1], top));
                b.push_back(local(place[0], place[1], bottom));
                // **The roof is cut in latitude and longitude**, scaled to
                // metres about the building's first point, not in the mesh's
                // plane: a footprint cut at a tile's edge runs along a
                // parallel, straight in degrees and a little bent in the
                // plane, and its points in line there were no longer so -
                // over Sydney's centre 31 of 43,128 roofs had ears forced.
                // The triangles are the same indices either way.
                const auto& first = footprint.rings[0][0];
                p.push_back({(place[1] - first[1]) * metres_a_degree *
                                 std::cos(first[0] * degrees),
                             (place[0] - first[0]) * metres_a_degree});
            }
        }
        // The roof.
        const world::Triangulated roof = world::triangulate(plane);
        out.forced += roof.forced;
        const auto roof_from = static_cast<std::uint32_t>(mesh.vertices.size());
        for (const auto& ring : tops) {
            for (const auto& p : ring) {
                mesh.vertices.push_back({narrow(p), colour(roof_colour, shade), {0.0f, 0.0f}});
                mesh.normals.push_back({0.0f, 0.0f, 1.0f});
            }
        }
        for (const std::uint32_t i : roof.triangles) {
            mesh.indices.push_back(roof_from + i);
        }
        // The walls: each edge a quad facing out of the building, whichever
        // way its ring winds - the exterior anticlockwise, each hole the
        // other way, so that out is always to the right of the way round.
        for (std::size_t r = 0; r < footprint.rings.size(); ++r) {
            const bool exterior = r == 0;
            const bool anticlockwise = world::signed_area(plane[r]) > 0;
            const bool reverse = exterior != anticlockwise;
            const std::size_t n = plane[r].size();
            for (std::size_t k = 0; k < n; ++k) {
                std::size_t i = k;
                std::size_t j = (k + 1) % n;
                if (reverse) {
                    std::swap(i, j);
                }
                const double dx = plane[r][j][0] - plane[r][i][0];
                const double dy = plane[r][j][1] - plane[r][i][1];
                const double length = std::hypot(dx, dy);
                if (length == 0) {
                    continue;
                }
                const std::array<float, 3> normal{static_cast<float>(dy / length),
                                                  static_cast<float>(-dx / length), 0.0f};
                const auto from = static_cast<std::uint32_t>(mesh.vertices.size());
                for (const auto& p : {bottoms[r][i], bottoms[r][j], tops[r][j], tops[r][i]}) {
                    mesh.vertices.push_back({narrow(p), colour(wall_colour, shade), {0.0f, 0.0f}});
                    mesh.normals.push_back(normal);
                }
                mesh.indices.insert(mesh.indices.end(),
                                    {from, from + 1, from + 2, from, from + 2, from + 3});
            }
        }
        ++out.buildings;
    }
    return out;
}

} // namespace glideslope::gfx
