#include "gfx/sky.hpp"

#include "gfx/terrain_colour.hpp"

#include "world/air_motion.hpp"
#include "world/geodesy.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>

namespace glideslope::gfx {

namespace {

constexpr double pi = 3.14159265358979323846;
constexpr double radians = pi / 180.0;
constexpr double metres_per_degree = 111319.49;
// The decks' disc, the width its alpha fades over, and its grid.
constexpr double disc_m = 60000.0;
constexpr double fade_m = 10000.0;
// The texture's reach past the disc, and the drift that has it made again.
constexpr double margin_m = 15000.0;
constexpr double rebake_m = 12000.0;
constexpr double texture_half_m = disc_m + margin_m;
constexpr int rings = 48;
constexpr int sectors = 96;
// 640 texels over 150 km: 234 m each, as 512 over the disc alone were.
constexpr int texture_size = 640;
// How far from the station a deck's sides stand: past where the sheets begin
// to fade, by as far as the pattern drifts before it is made again, so that
// wherever it has drifted they reach the fade. Past it, 50 km in air of the
// clearest visibility, a side keeps 2% of its contrast.
constexpr double sides_reach_m = disc_m - fade_m + rebake_m;
// How far below or above a deck's edge the whiteout takes to come on.
constexpr double cloud_edge_m = 10.0;
// The box the rain or snow falls through, and how many fall in it.
constexpr double box_m = 40.0;
// Levels of lattice at most, each four times the one inside it: the eighth's
// box is 655 km across, past any visibility.
constexpr int falling_levels_most = 8;

double smoothstep(double t) {
    t = std::clamp(t, 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

// The east-north-up axes at a place, in ECEF.
Mat3 enu_at(double latitude_deg, double longitude_deg) {
    const double sp = std::sin(latitude_deg * radians);
    const double cp = std::cos(latitude_deg * radians);
    const double sl = std::sin(longitude_deg * radians);
    const double cl = std::cos(longitude_deg * radians);
    return Mat3::columns({-sl, cl, 0.0}, {-sp * cl, -sp * sl, cp},
                         {cp * cl, cp * sl, sp});
}

float lerp(float a, float b, double t) {
    return a + (b - a) * static_cast<float>(t);
}

// How many metres a texel of a deck's texture is across.
constexpr double texel_m = 2.0 * texture_half_m / texture_size;

// **The distance field of an outline** over a `size` by `size` grid, in
// texels: at each grid point the distance to the nearest of `lines`. Found
// exactly at the points round each line, and carried across the grid by dead
// reckoning (Grevera 2004, Computer Vision and Image Understanding 95): each
// point keeps the nearest place on a line any neighbour has found, and its
// distance to that, in a pass forwards and one back. With no lines, every
// distance is infinite.
std::vector<double> outline_distance(const std::vector<world::Outline>& lines, int size) {
    const auto n = static_cast<std::size_t>(size) * static_cast<std::size_t>(size);
    std::vector<double> distance(n, std::numeric_limits<double>::infinity());
    std::vector<std::array<double, 2>> nearest(n, {0.0, 0.0});
    const auto index = [size](int x, int y) {
        return static_cast<std::size_t>(y) * static_cast<std::size_t>(size) +
               static_cast<std::size_t>(x);
    };
    for (const world::Outline& line : lines) {
        const double dx = line.x1 - line.x0;
        const double dy = line.y1 - line.y0;
        const double length2 = dx * dx + dy * dy;
        const auto cx = static_cast<int>(std::floor((line.x0 + line.x1) / 2.0));
        const auto cy = static_cast<int>(std::floor((line.y0 + line.y1) / 2.0));
        for (int y = std::max(0, cy - 1); y <= std::min(size - 1, cy + 2); ++y) {
            for (int x = std::max(0, cx - 1); x <= std::min(size - 1, cx + 2); ++x) {
                const double t =
                    length2 > 0.0
                        ? std::clamp(((x - line.x0) * dx + (y - line.y0) * dy) / length2, 0.0,
                                     1.0)
                        : 0.0;
                const double px = line.x0 + t * dx;
                const double py = line.y0 + t * dy;
                const double d = std::hypot(x - px, y - py);
                const std::size_t i = index(x, y);
                if (d < distance[i]) {
                    distance[i] = d;
                    nearest[i] = {px, py};
                }
            }
        }
    }
    const auto pass = [&](int from, int to, int step) {
        const int ahead[4][2] = {{-step, -step}, {0, -step}, {step, -step}, {-step, 0}};
        for (int y = from; y != to; y += step) {
            for (int x = from; x != to; x += step) {
                const std::size_t i = index(x, y);
                for (const auto& [ox, oy] : ahead) {
                    const int nx = x + ox;
                    const int ny = y + oy;
                    if (nx < 0 || ny < 0 || nx >= size || ny >= size) {
                        continue;
                    }
                    const std::size_t j = index(nx, ny);
                    if (!std::isfinite(distance[j])) {
                        continue;
                    }
                    const double d = std::hypot(x - nearest[j][0], y - nearest[j][1]);
                    if (d < distance[i]) {
                        distance[i] = d;
                        nearest[i] = nearest[j];
                    }
                }
            }
        }
    };
    pass(0, size, 1);
    pass(size - 1, -1, -1);
    return distance;
}

// A grid's value at (x, y) in its own coordinates, between its points,
// clamped at its edges.
double bilinear(const std::vector<float>& grid, int size, double x, double y) {
    x = std::clamp(x, 0.0, size - 1.0);
    y = std::clamp(y, 0.0, size - 1.0);
    const auto x0 = std::min(static_cast<int>(x), size - 2);
    const auto y0 = std::min(static_cast<int>(y), size - 2);
    const double fx = x - x0;
    const double fy = y - y0;
    const auto at = [&](int xx, int yy) {
        return static_cast<double>(grid[static_cast<std::size_t>(yy) *
                                            static_cast<std::size_t>(size) +
                                        static_cast<std::size_t>(xx)]);
    };
    return (at(x0, y0) * (1.0 - fx) + at(x0 + 1, y0) * fx) * (1.0 - fy) +
           (at(x0, y0 + 1) * (1.0 - fx) + at(x0 + 1, y0 + 1) * fx) * fy;
}

Colour mix(const Colour& a, const Colour& b, double t) {
    return {lerp(a.r, b.r, t), lerp(a.g, b.g, t), lerp(a.b, b.b, t), 1.0f};
}

} // namespace

double rain_extinction_per_m(const world::Falling& falling) {
    if (falling.what != world::Precipitation::rain) {
        return 0.0;
    }
    const double rate_mm_per_h = falling.intensity < 0 ? 1.0 : falling.intensity > 0 ? 15.0 : 5.0;
    return 0.3 * std::pow(rate_mm_per_h, 0.63) / 1000.0;
}

double shaft_alpha(const world::Falling& falling) {
    return 1.0 - std::exp(-rain_extinction_per_m(falling) * shaft_depth_m);
}

FallingLook falling_look(const world::Falling& falling) {
    FallingLook look;
    const bool snow = falling.what == world::Precipitation::snow;
    look.speed_mps = snow ? 1.0 : falling.what == world::Precipitation::drizzle ? 3.0 : 7.0;
    look.length_m = snow ? 0.03 : falling.what == world::Precipitation::drizzle ? 0.2 : 0.6;
    look.width_m = snow ? 0.03 : 0.012;
    look.count = (snow ? 2000 : 1500) *
                 (falling.intensity < 0   ? 1
                  : falling.intensity > 0 ? 4
                                          : 2) /
                 2;
    look.alpha = falling.intensity > 0 ? 0.5 : 0.35;
    return look;
}

double falling_seen(double width_m, double length_m, double alpha, double focal_px,
                    double visibility_m, double distance_m) {
    const double pixel = distance_m / focal_px;
    const double thinned = alpha * std::min(1.0, width_m / pixel) * std::min(1.0, length_m / pixel);
    return thinned * std::exp(-std::log(20.0) * distance_m / visibility_m);
}

double falling_reach_m(double width_m, double length_m, double alpha, double focal_px,
                       double visibility_m) {
    const auto seen = [&](double z) {
        return falling_seen(width_m, length_m, alpha, focal_px, visibility_m, z) >=
               falling_least_seen;
    };
    // What is seen only falls with distance: halved between one seen and one
    // not until within a millimetre.
    double near = 0.0;
    double far = 1.0;
    while (seen(far) && far < 1e7) {
        near = far;
        far *= 2.0;
    }
    if (!seen(near)) {
        return 0.0;
    }
    while (far - near > 1e-3) {
        const double middle = (near + far) / 2.0;
        (seen(middle) ? near : far) = middle;
    }
    return near;
}

Sky::Sky(Renderer& renderer, const world::Metar& metar, const Station& station,
         std::uint64_t seed, const world::WindsAloft* aloft)
    : renderer_(renderer), station_(station) {
    frame_.origin = world::to_ecef({station.latitude_deg, station.longitude_deg,
                                    station.elevation_m + station.geoid_m});
    frame_.world_from_local = enu_at(station.latitude_deg, station.longitude_deg);
    visibility_m_ = world::drawn_visibility_m(metar);
    decks_ = world::cloud_decks(metar, station.elevation_m);
    haze_top_m_ = world::haze_top_m(decks_, station.elevation_m) - station.elevation_m;
    falling_ = world::precipitation_of(metar);

    const double metres_east =
        metres_per_degree * std::cos(station.latitude_deg * radians);
    for (std::size_t d = 0; d < decks_.size(); ++d) {
        const world::CloudDeck& deck = decks_[d];
        patterns_.emplace_back(seed, deck);
        drifts_.push_back(world::deck_drift(deck, metar, aloft));
        textures_.push_back(no_texture);
        top_textures_.push_back(no_texture);
        distances_.emplace_back();
        sides_.emplace_back();
        side_middles_.emplace_back();
        baked_.push_back({0.0, 0.0});

        // A sheet at the base and one at the top, curved with the Earth.
        for (const bool top : {false, true}) {
            const double height = top ? deck.top_m : deck.base_m;
            const Colour colour = top ? cloud_top
                                  : deck.cumulonimbus
                                      ? Colour{0.45f, 0.47f, 0.52f, 1.0f}
                                      : cloud_base;
            Placement placement;
            placement.origin =
                world::to_ecef({station.latitude_deg, station.longitude_deg,
                                height + station.geoid_m});
            Mesh mesh;
            for (int ring = 0; ring <= rings; ++ring) {
                const double r = disc_m * ring / rings;
                const int around = ring == 0 ? 1 : sectors;
                for (int s = 0; s < around; ++s) {
                    const double a = 2.0 * pi * s / sectors;
                    const double east = r * std::sin(a);
                    const double north = r * std::cos(a);
                    const world::Ecef p = world::to_ecef(
                        {station.latitude_deg + north / metres_per_degree,
                         station.longitude_deg + east / metres_east,
                         height + station.geoid_m});
                    Vertex v;
                    v.position = {static_cast<float>(p.x - placement.origin.x),
                                  static_cast<float>(p.y - placement.origin.y),
                                  static_cast<float>(p.z - placement.origin.z)};
                    // Fading out at the disc's edge, wherever the pattern is.
                    v.colour = {colour.r, colour.g, colour.b,
                                static_cast<float>(smoothstep((disc_m - r) / fade_m))};
                    v.uv = {static_cast<float>(east / (2.0 * texture_half_m) + 0.5),
                            static_cast<float>(0.5 - north / (2.0 * texture_half_m))};
                    mesh.vertices.push_back(v);
                }
            }
            // The centre's fan, then the rings' quads.
            const auto index = [](int ring, int s) {
                return ring == 0 ? 0u
                                 : static_cast<std::uint32_t>(1 + (ring - 1) * sectors +
                                                              (s % sectors));
            };
            for (int s = 0; s < sectors; ++s) {
                mesh.indices.insert(mesh.indices.end(),
                                    {index(0, 0), index(1, s), index(1, s + 1)});
            }
            for (int ring = 1; ring < rings; ++ring) {
                for (int s = 0; s < sectors; ++s) {
                    const std::uint32_t a = index(ring, s);
                    const std::uint32_t b = index(ring, s + 1);
                    const std::uint32_t c = index(ring + 1, s);
                    const std::uint32_t e = index(ring + 1, s + 1);
                    mesh.indices.insert(mesh.indices.end(), {a, c, b, b, c, e});
                }
            }
            sheets_.push_back({renderer_.add_mesh(mesh), height});
            placements_.push_back(placement);
        }
        bake(d, 0.0, 0.0);
    }
}

void Sky::bake(std::size_t d, double east_m, double north_m) {
    // The pattern as alpha, north up, carried `east_m` and `north_m`.
    std::vector<std::uint8_t> rgba(static_cast<std::size_t>(texture_size) * texture_size * 4);
    std::vector<double> density(static_cast<std::size_t>(texture_size) * texture_size);
    for (int y = 0; y < texture_size; ++y) {
        for (int x = 0; x < texture_size; ++x) {
            const double east = ((x + 0.5) / texture_size - 0.5) * 2.0 * texture_half_m;
            const double north = (0.5 - (y + 0.5) / texture_size) * 2.0 * texture_half_m;
            const double alpha = patterns_[d].density(east - east_m, north - north_m);
            const auto texel =
                static_cast<std::size_t>(y) * texture_size + static_cast<std::size_t>(x);
            density[texel] = alpha;
            const auto at = texel * 4;
            rgba[at] = rgba[at + 1] = rgba[at + 2] = 255;
            rgba[at + 3] = static_cast<std::uint8_t>(std::lround(alpha * 255.0));
        }
    }
    if (textures_[d] != no_texture) {
        renderer_.remove_texture(textures_[d]);
    }
    textures_[d] = renderer_.add_texture(texture_size, texture_size, rgba.data());
    baked_[d] = {east_m, north_m};
    // How far each texel is inside the cloud from its base's edge.
    const std::vector<double> apart =
        outline_distance(world::outline(density, texture_size, 0.5), texture_size);
    distances_[d].resize(density.size());
    for (std::size_t i = 0; i < density.size(); ++i) {
        const double metres = std::min(apart[i] * texel_m, 1e9);
        distances_[d][i] = static_cast<float>(density[i] >= 0.5 ? metres : -metres);
    }
    // The top, where the deck is rounded: its cloud shrunk by the dome's
    // inset there, coming in across the texel inside that edge, so that
    // nothing of it stands out past the dome's top ring.
    if (top_textures_[d] != no_texture) {
        renderer_.remove_texture(top_textures_[d]);
        top_textures_[d] = no_texture;
    }
    const double top_inset = world::rounding_inset_m(decks_[d], decks_[d].top_m);
    if (top_inset > 0.0) {
        for (std::size_t i = 0; i < density.size(); ++i) {
            const double alpha = std::clamp(
                (static_cast<double>(distances_[d][i]) - top_inset) / texel_m, 0.0, 1.0);
            rgba[i * 4 + 3] = static_cast<std::uint8_t>(std::lround(alpha * 255.0));
        }
        top_textures_[d] = renderer_.add_texture(texture_size, texture_size, rgba.data());
    }
    make_sides(d, density);
}

void Sky::make_sides(std::size_t d, const std::vector<double>& density) {
    if (sides_[d]) {
        renderer_.remove_mesh(*sides_[d]);
        sides_[d].reset();
    }
    side_middles_[d].clear();
    if (d == 0 && shafts_) {
        renderer_.remove_mesh(*shafts_);
        shafts_.reset();
    }
    const double shaft = d == 0 ? shaft_alpha(falling_) : 0.0;
    // Below the lowest ground the deck could be over: the terrain hides the
    // shaft below the ground it stands on.
    const double foot_m = std::min(station_.elevation_m, 0.0) - 50.0;
    Mesh shafts;
    // From the base where the pattern crosses a half, its edge's middle, as
    // the base sheet's alpha does, up to the top: upright where the deck is
    // not rounded, and above `rounded_from` of its depth drawn in on the
    // dome (world::rounding_inset_m), each ring's ends where the distance
    // field says the cloud is as far in as the dome's inset there. Their
    // base's colour below, their top's above, so that a side meets each sheet
    // in its colour.
    const world::CloudDeck& deck = decks_[d];
    const bool rounded = world::rounding_inset_m(deck, deck.top_m) > 0.0;
    std::vector<double> ring_heights{deck.base_m};
    if (rounded) {
        // Evenly round the quarter circle, 15 degrees apart, not evenly up
        // it: near the top the dome is nearly flat, and rings evenly up it
        // would cut its corner by 30 m. So a chord is at most R (1 - cos 7.5
        // degrees) inside it, 1.5 m on a 300 m deck.
        constexpr int dome_rings = 6;
        const double depth = deck.top_m - deck.base_m;
        for (int k = 0; k <= dome_rings; ++k) {
            const double u = std::sin(pi / 2.0 * k / dome_rings);
            ring_heights.push_back(deck.base_m +
                                   depth * (world::rounded_from + (1.0 - world::rounded_from) * u));
        }
    } else {
        ring_heights.push_back(deck.top_m);
    }
    // A ring's end: from the base's, along the distance field's rise,
    // as far in as the inset - or to where it rises no more, a ridge, if the
    // cloud is narrower than that. With how far in it is: the inset, or the
    // ridge's distance, less.
    const auto drawn_in = [&](double east, double north,
                              double inset) -> std::array<double, 3> {
        if (inset <= 0.0) {
            return {east, north, inset};
        }
        const double step = texel_m / 2.0;
        double ue = distance_baked(d, east + step, north) - distance_baked(d, east - step, north);
        double un = distance_baked(d, east, north + step) - distance_baked(d, east, north - step);
        const double length = std::hypot(ue, un);
        if (!(length > 0.0)) {
            return {east, north, 0.0};
        }
        ue /= length;
        un /= length;
        const auto at = [&](double t) {
            return distance_baked(d, east + ue * t, north + un * t);
        };
        const double march = texel_m / 4.0;
        double best_t = 0.0;
        double best = at(0.0);
        double before = 0.0;
        for (double t = march; t <= 3.0 * inset + texel_m; t += march) {
            const double here = at(t);
            if (here >= inset) {
                double lo = before;
                double hi = t;
                for (int i = 0; i < 10; ++i) {
                    const double mid = (lo + hi) / 2.0;
                    (at(mid) >= inset ? hi : lo) = mid;
                }
                return {east + ue * hi, north + un * hi, inset};
            }
            if (here > best) {
                best = here;
                best_t = t;
            } else if (t - best_t > 2.0 * march) {
                break;
            }
            before = t;
        }
        return {east + ue * best_t, north + un * best_t, std::max(0.0, best)};
    };
    const double metres_east = metres_per_degree * std::cos(station_.latitude_deg * radians);
    const world::Ecef origin = placements_[2 * d].origin;
    const Colour below = deck.cumulonimbus ? Colour{0.45f, 0.47f, 0.52f, 1.0f} : cloud_base;
    const auto metres = [](double grid) {
        return ((grid + 0.5) / texture_size - 0.5) * 2.0 * texture_half_m;
    };
    Mesh mesh;
    for (const world::Outline& line : world::outline(density, texture_size, 0.5)) {
        const double east0 = metres(line.x0);
        const double north0 = -metres(line.y0);
        const double east1 = metres(line.x1);
        const double north1 = -metres(line.y1);
        if (std::hypot((east0 + east1) / 2.0, (north0 + north1) / 2.0) > sides_reach_m) {
            continue;
        }
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        {
            const double east = (east0 + east1) / 2.0;
            const double north = (north0 + north1) / 2.0;
            const world::Ecef p = world::to_ecef(
                {station_.latitude_deg + north / metres_per_degree,
                 station_.longitude_deg + east / metres_east, deck.base_m + station_.geoid_m});
            side_middles_[d].push_back({p.x - origin.x, p.y - origin.y, p.z - origin.z});
        }
        for (std::size_t k = 0; k < ring_heights.size(); ++k) {
            const double inset = world::rounding_inset_m(deck, ring_heights[k]);
            for (const auto& [east_b, north_b] :
                 {std::array<double, 2>{east0, north0}, std::array<double, 2>{east1, north1}}) {
                const auto [east, north, reached] = drawn_in(east_b, north_b, inset);
                // At a ridge, the cloud ends below this ring's height: where
                // the dome's inset is only as far in as the ridge. So the
                // rings above it meet there, and the sides close over the
                // ridge rather than standing on to the top.
                const double height = reached < inset
                                          ? world::rounding_height_m(deck, reached)
                                          : ring_heights[k];
                const Colour colour =
                    mix(below, cloud_top, (height - deck.base_m) / (deck.top_m - deck.base_m));
                const world::Ecef p = world::to_ecef(
                    {station_.latitude_deg + north / metres_per_degree,
                     station_.longitude_deg + east / metres_east, height + station_.geoid_m});
                Vertex v;
                v.position = {static_cast<float>(p.x - origin.x), static_cast<float>(p.y - origin.y),
                              static_cast<float>(p.z - origin.z)};
                v.colour = {colour.r, colour.g, colour.b, 1.0f};
                mesh.vertices.push_back(v);
            }
        }
        for (std::uint32_t k = 0; k + 1 < ring_heights.size(); ++k) {
            const std::uint32_t a = base + 2 * k;
            mesh.indices.insert(mesh.indices.end(), {a, a + 1, a + 2, a + 1, a + 3, a + 2});
        }
        if (shaft > 0.0) {
            // The rain below it, the colour of the base it falls from.
            const auto first = static_cast<std::uint32_t>(shafts.vertices.size());
            for (const bool top : {false, true}) {
                const double height = top ? deck.base_m : foot_m;
                for (const auto& [east, north] : {std::array<double, 2>{east0, north0},
                                                  std::array<double, 2>{east1, north1}}) {
                    const world::Ecef p = world::to_ecef(
                        {station_.latitude_deg + north / metres_per_degree,
                         station_.longitude_deg + east / metres_east, height + station_.geoid_m});
                    Vertex v;
                    v.position = {static_cast<float>(p.x - origin.x),
                                  static_cast<float>(p.y - origin.y),
                                  static_cast<float>(p.z - origin.z)};
                    v.colour = {below.r, below.g, below.b, static_cast<float>(shaft)};
                    shafts.vertices.push_back(v);
                }
            }
            shafts.indices.insert(shafts.indices.end(), {first, first + 1, first + 2, first + 1,
                                                         first + 3, first + 2});
        }
    }
    if (!mesh.indices.empty()) {
        sides_[d] = renderer_.add_mesh(mesh);
    }
    if (!shafts.indices.empty()) {
        shafts_ = renderer_.add_mesh(shafts);
    }
}

double Sky::distance_baked(std::size_t d, double east_m, double north_m) const {
    if (distances_[d].empty()) {
        return 0.0;
    }
    const double x = (east_m / (2.0 * texture_half_m) + 0.5) * texture_size - 0.5;
    const double y = (0.5 - north_m / (2.0 * texture_half_m)) * texture_size - 0.5;
    return bilinear(distances_[d], texture_size, x, y);
}

double Sky::distance_in(std::size_t d, double east_m, double north_m, double time_s) const {
    // What is over a place is the texture's at the place upwind of it.
    return distance_baked(d, east_m - (drifts_[d].east_mps * time_s - baked_[d][0]),
                          north_m - (drifts_[d].north_mps * time_s - baked_[d][1]));
}

Draw Sky::sides_draw(std::size_t d, double time_s) const {
    const world::Ecef carried =
        frame_.world_from_local * world::Ecef{drifts_[d].east_mps * time_s - baked_[d][0],
                                              drifts_[d].north_mps * time_s - baked_[d][1], 0.0};
    Draw draw;
    draw.mesh = sides_[d].value_or(0);
    draw.placement = placements_[2 * d];
    draw.placement.origin = {draw.placement.origin.x + carried.x,
                             draw.placement.origin.y + carried.y,
                             draw.placement.origin.z + carried.z};
    return draw;
}

std::vector<double> Sky::side_densities(double time_s, double within_m) const {
    const double metres_east = metres_per_degree * std::cos(station_.latitude_deg * radians);
    std::vector<double> found;
    for (std::size_t d = 0; d < decks_.size(); ++d) {
        if (!sides_[d]) {
            continue;
        }
        const world::Ecef origin = sides_draw(d, time_s).placement.origin;
        for (const world::Ecef& m : side_middles_[d]) {
            // Back to the metres east and north the sheets are drawn in.
            const world::Geodetic at =
                world::to_geodetic({origin.x + m.x, origin.y + m.y, origin.z + m.z});
            const double east = (at.longitude_deg - station_.longitude_deg) * metres_east;
            const double north = (at.latitude_deg - station_.latitude_deg) * metres_per_degree;
            if (std::hypot(east, north) <= within_m) {
                found.push_back(patterns_[d].density(east, north, drifts_[d], time_s));
            }
        }
    }
    return found;
}

Sky::~Sky() {
    for (const std::optional<MeshId>& sides : sides_) {
        if (sides) {
            renderer_.remove_mesh(*sides);
        }
    }
    for (const Sheet& sheet : sheets_) {
        renderer_.remove_mesh(sheet.mesh);
    }
    for (const TextureId texture : textures_) {
        renderer_.remove_texture(texture);
    }
    for (const TextureId texture : top_textures_) {
        if (texture != no_texture) {
            renderer_.remove_texture(texture);
        }
    }
    if (has_precipitation_) {
        renderer_.remove_mesh(precipitation_);
    }
    if (shafts_) {
        renderer_.remove_mesh(*shafts_);
    }
}

world::Ecef Sky::local(const Camera& camera) const {
    return transpose(frame_.world_from_local) *
           world::Ecef{camera.position.x - frame_.origin.x,
                       camera.position.y - frame_.origin.y,
                       camera.position.z - frame_.origin.z};
}

double Sky::height(const Camera& camera) const {
    return world::to_geodetic(camera.position).height_m - station_.geoid_m;
}

double Sky::cloud_at(const Camera& camera, double time_s) const {
    const double h = height(camera);
    const world::Ecef at = local(camera);
    double most = 0.0;
    for (std::size_t d = 0; d < decks_.size(); ++d) {
        const double inside = smoothstep(
            std::min(h - decks_[d].base_m, decks_[d].top_m - h) / cloud_edge_m);
        if (inside > 0.0) {
            double density = patterns_[d].density(at.x, at.y, drifts_[d], time_s);
            // Rounded: inside the dome by as much as inside the base or top.
            const double inset = world::rounding_inset_m(decks_[d], h);
            if (inset > 0.0 && density > 0.0) {
                density *= smoothstep((distance_in(d, at.x, at.y, time_s) - inset) / cloud_edge_m);
            }
            most = std::max(most, inside * density);
        }
    }
    return most;
}

Haze Sky::haze(const Camera& camera, double time_s) const {
    return haze_of(camera, time_s, true);
}

Haze Sky::haze_of(const Camera& camera, double time_s, bool grey) const {
    Haze h;
    h.station = frame_;
    h.top_m = haze_top_m_;
    h.below_m = visibility_m_;
    h.above_m = world::clear_visibility_m;
    // Lit by the terrain's sun, through the decks above the eye: each lets
    // through the share of the sky it leaves clear. What the sun does not
    // light, the cloud's base does.
    h.sun = sun_from(frame_.world_from_local * world::Ecef{0.0, 0.0, 1.0});
    const double at = height(camera);
    for (const world::CloudDeck& deck : decks_) {
        if (deck.base_m > at) {
            h.sunlit *= 1.0 - deck.cover;
        }
    }
    if (grey) {
        h.colour = mix(h.colour, cloud_base, 1.0 - h.sunlit);
    }
    const double cloud = cloud_at(camera, time_s);
    if (cloud > 0.0) {
        // Inside cloud: its visibility and colour, everywhere.
        const auto towards = [&](double v) {
            return std::exp(std::log(v) +
                            (std::log(in_cloud_visibility_m) - std::log(v)) * cloud);
        };
        h.below_m = towards(h.below_m);
        h.above_m = towards(h.above_m);
        h.colour = mix(h.colour, in_cloud, cloud);
        h.sunlit *= 1.0 - cloud;
    }
    return h;
}

Background background_through(const Haze& haze, double visibility_m, double cover) {
    const double clear = std::exp(-std::log(20.0) * 4000.0 / visibility_m);
    const double f = haze.sun ? haze_scattered * haze.sunlit : 0.0;
    const double hazy = (1.0 - clear) * (1.0 - cover);
    const auto sum = [&](double c, double s, double b) {
        return static_cast<float>(hazy * (1.0 - f) * c + clear * (1.0 - cover) * s +
                                  cover * b);
    };
    const Colour& c = haze.colour;
    Background out;
    const auto d = [](float v) { return static_cast<double>(v); };
    out.base = {sum(d(c.r), d(sky.r), d(cloud_base.r)), sum(d(c.g), d(sky.g), d(cloud_base.g)),
                sum(d(c.b), d(sky.b), d(cloud_base.b)), 1.0f};
    if (f > 0.0) {
        const auto lit = [&](float v) {
            return static_cast<float>(hazy * f * static_cast<double>(v));
        };
        out.scattered = {lit(c.r), lit(c.g), lit(c.b), 0.0f};
        out.sun = haze.sun;
    }
    return out;
}

Background Sky::background(const Camera& camera, double time_s) const {
    // Not greyed by the decks above here as well as below.
    const Haze h = haze_of(camera, time_s, false);
    // The sky seen through as much haze as lies within 4 km of the eye.
    const double eye = local(camera).z;
    const double v = eye < haze_top_m_ ? h.below_m : h.above_m;
    // Under cloud, the sky beyond the decks' disc is as grey as the lowest deck
    // above is covered.
    const double at = height(camera);
    for (const world::CloudDeck& deck : decks_) {
        if (deck.base_m > at) {
            return background_through(h, v, deck.cover);
        }
    }
    return background_through(h, v, 0.0);
}

void Sky::draw(const Camera& camera, double time_s, std::vector<Draw>& draws,
               double opacity) {
    const auto faded = static_cast<float>(opacity);
    const bool fading = opacity < 1.0;
    const double h = height(camera);
    // The sheets farthest from the eye's height first, so nearer ones blend
    // over them.
    std::vector<std::size_t> order(sheets_.size());
    for (std::size_t i = 0; i < order.size(); ++i) {
        order[i] = i;
    }
    std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        return std::abs(sheets_[a].height_m - h) > std::abs(sheets_[b].height_m - h);
    });
    // Each deck's pattern where its wind has carried it: made again past
    // the texture's margin, and moved under the sheets within it.
    for (std::size_t deck = 0; deck < decks_.size(); ++deck) {
        const double east = drifts_[deck].east_mps * time_s;
        const double north = drifts_[deck].north_mps * time_s;
        if (std::max(std::abs(east - baked_[deck][0]), std::abs(north - baked_[deck][1])) >
            rebake_m) {
            bake(deck, east, north);
        }
    }
    // The sides, opaque, carried as the texture is: what is behind them is
    // hidden, and the sheets nearer blend over them.
    for (std::size_t deck = 0; deck < decks_.size(); ++deck) {
        if (sides_[deck]) {
            Draw d = sides_draw(deck, time_s);
            d.opacity = faded;
            d.translucent = fading;
            draws.push_back(d);
        }
    }
    // The rain shafts, carried as the lowest deck's sides are, blended over
    // what is behind them. Translucent draws hide nothing, so they are
    // blended in order, farthest first: from below the lowest base the
    // shafts are nearer than the sheets above them, and go after; from
    // above it every sheet between the eye and a shaft is nearer, and goes
    // after it.
    const bool shafts_first = !decks_.empty() && h >= decks_.front().base_m;
    const auto add_shafts = [&] {
        if (shafts_) {
            Draw d = sides_draw(0, time_s);
            d.mesh = *shafts_;
            d.translucent = true;
            d.opacity = faded;
            draws.push_back(d);
        }
    };
    if (shafts_first) {
        add_shafts();
    }
    for (const std::size_t i : order) {
        const std::size_t deck = i / 2;
        const double east = drifts_[deck].east_mps * time_s - baked_[deck][0];
        const double north = drifts_[deck].north_mps * time_s - baked_[deck][1];
        Draw d;
        d.mesh = sheets_[i].mesh;
        d.placement = placements_[i];
        d.texture = i % 2 == 1 && top_textures_[deck] != no_texture ? top_textures_[deck]
                                                                    : textures_[deck];
        // What is over a place is the texture's at the place upwind of it.
        d.uv_transform = {1.0f, 1.0f, static_cast<float>(-east / (2.0 * texture_half_m)),
                          static_cast<float>(north / (2.0 * texture_half_m))};
        d.translucent = true;
        d.opacity = faded;
        draws.push_back(d);
    }
    if (!shafts_first) {
        add_shafts();
    }

    // Rain or snow, below the lowest cloud.
    if (has_precipitation_) {
        renderer_.remove_mesh(precipitation_);
        has_precipitation_ = false;
    }
    falling_drawn_ = FallingDrawn{};
    const double lowest = decks_.empty() ? 1e9 : decks_.front().base_m;
    if (falling_.what == world::Precipitation::none || h >= lowest) {
        return;
    }
    const FallingLook look = falling_look(falling_);
    const double focal_px = static_cast<double>(renderer_.height()) /
                            (2.0 * std::tan(camera.vertical_fov_rad / 2.0));
    const double reach =
        falling_reach_m(look.width_m, look.length_m, look.alpha, focal_px, visibility_m_);
    falling_drawn_.focal_px = focal_px;
    falling_drawn_.reach_m = reach;

    const world::Ecef eye = local(camera);
    // The mesh's origin: the eye's place rounded to the innermost box, in
    // the station's frame, so the floats stay small.
    const world::Ecef origin{std::floor(eye.x / box_m) * box_m, std::floor(eye.y / box_m) * box_m,
                             std::floor(eye.z / box_m) * box_m};
    Mesh mesh;
    // The lattice within 20 m of the eye, then each four times its size, the
    // one inside it left out, until a level's box reaches past the reach.
    double inner = 0.0;
    for (int level = 0; level < falling_levels_most; ++level) {
        const double box = box_m * std::pow(4.0, level);
        const std::uint64_t seed = std::uint64_t{0x7261696e} + static_cast<std::uint64_t>(level);
        const world::Ecef corner{std::floor(eye.x / box) * box, std::floor(eye.y / box) * box,
                                 std::floor(eye.z / box) * box};
        const world::Ecef e{eye.x - corner.x, eye.y - corner.y, eye.z - corner.z};
        const auto wrap = [box](double v, double centre) {
            return centre + (v - centre - box * std::floor((v - centre) / box + 0.5));
        };
        for (int i = 0; i < look.count; ++i) {
            const auto k = static_cast<std::uint64_t>(i);
            // Where it is in the lattice of boxes, falling, from the eye.
            const double x = wrap(world::seeded_uniform(seed, k, 0) * box - corner.x, e.x) - e.x;
            const double y = wrap(world::seeded_uniform(seed, k, 1) * box - corner.y, e.y) - e.y;
            const double z = wrap(world::seeded_uniform(seed, k, 2) * box -
                                      look.speed_mps * time_s - corner.z,
                                  e.z) -
                             e.z;
            if (std::abs(x) < inner / 2.0 && std::abs(y) < inner / 2.0 &&
                std::abs(z) < inner / 2.0) {
                continue;
            }
            const double distance = std::sqrt(x * x + y * y + z * z);
            const double across = std::hypot(x, y);
            if (distance > reach || across < 1e-6 ||
                station_.elevation_m + eye.z + z + look.length_m > lowest) {
                continue;
            }
            // At least a pixel each way, its alpha thinned by as much as it
            // is drawn larger (Garg and Nayar 2007, Eq. 22).
            const double pixel = distance / focal_px;
            const double width = std::max(look.width_m, pixel);
            const double length = std::max(look.length_m, pixel);
            const double alpha =
                look.alpha * (look.width_m / width) * (look.length_m / length);
            // Across the line of sight, level.
            const double ax = -y * width / 2.0 / across;
            const double ay = x * width / 2.0 / across;
            const double px = eye.x + x;
            const double py = eye.y + y;
            const double pz = eye.z + z;
            const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
            for (const auto& [dx, dy, dz] :
                 {std::array<double, 3>{-ax, -ay, 0.0}, std::array<double, 3>{ax, ay, 0.0},
                  std::array<double, 3>{-ax, -ay, length},
                  std::array<double, 3>{ax, ay, length}}) {
                Vertex v;
                v.position = {static_cast<float>(px + dx - origin.x),
                              static_cast<float>(py + dy - origin.y),
                              static_cast<float>(pz + dz - origin.z)};
                v.colour = {0.85f, 0.87f, 0.90f, static_cast<float>(alpha)};
                mesh.vertices.push_back(v);
            }
            mesh.indices.insert(mesh.indices.end(),
                                {base, base + 1, base + 2, base + 1, base + 3, base + 2});
            ++falling_drawn_.count;
            if (distance > box_m / 2.0) {
                ++falling_drawn_.beyond_box;
            }
            falling_drawn_.farthest_m = std::max(falling_drawn_.farthest_m, distance);
        }
        inner = box;
        if (box / 2.0 >= reach) {
            break;
        }
    }
    if (mesh.indices.empty()) {
        return;
    }
    const world::Ecef offset = frame_.world_from_local * origin;
    Placement placement;
    placement.world_from_local = frame_.world_from_local;
    placement.origin = {frame_.origin.x + offset.x, frame_.origin.y + offset.y,
                        frame_.origin.z + offset.z};
    precipitation_ = renderer_.add_mesh(mesh);
    has_precipitation_ = true;
    Draw d;
    d.mesh = precipitation_;
    d.placement = placement;
    d.translucent = true;
    d.opacity = faded;
    draws.push_back(d);
}

Haze mixed_haze(const std::vector<SkyShare>& skies, const Camera& camera, double time_s) {
    Haze out;
    double most = -1.0;
    double below = 0.0;
    double above = 0.0;
    double top = 0.0; // above sea level
    double elevation = 0.0;
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    double sunlit = 0.0;
    for (const SkyShare& s : skies) {
        const Haze h = s.sky->haze(camera, time_s);
        sunlit += s.share * h.sunlit;
        const auto w = static_cast<float>(s.share);
        below += s.share / h.below_m;
        above += s.share / h.above_m;
        top += s.share * (h.top_m + s.sky->station().elevation_m);
        r += w * h.colour.r;
        g += w * h.colour.g;
        b += w * h.colour.b;
        if (s.share > most) {
            most = s.share;
            out.station = h.station;
            out.sun = h.sun;
            elevation = s.sky->station().elevation_m;
        }
    }
    if (skies.empty()) {
        return out;
    }
    out.below_m = 1.0 / below;
    out.above_m = 1.0 / above;
    out.top_m = top - elevation;
    out.colour = {r, g, b, 1.0f};
    out.sunlit = sunlit;
    return out;
}

Background mixed_background(const std::vector<SkyShare>& skies, const Camera& camera,
                            double time_s) {
    if (skies.empty()) {
        return {};
    }
    Background out;
    out.base = {0.0f, 0.0f, 0.0f, 1.0f};
    double most = -1.0;
    for (const SkyShare& s : skies) {
        const Background b = s.sky->background(camera, time_s);
        const auto w = static_cast<float>(s.share);
        out.base.r += w * b.base.r;
        out.base.g += w * b.base.g;
        out.base.b += w * b.base.b;
        out.scattered.r += w * b.scattered.r;
        out.scattered.g += w * b.scattered.g;
        out.scattered.b += w * b.scattered.b;
        // Every sky's sun is the terrain's; the largest share's is taken, as
        // mixed_haze takes its frame.
        if (b.sun && s.share > most) {
            out.sun = b.sun;
            most = s.share;
        }
    }
    return out;
}

} // namespace glideslope::gfx
