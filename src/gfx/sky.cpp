#include "gfx/sky.hpp"

#include "gfx/terrain_colour.hpp"

#include "world/air_motion.hpp"
#include "world/geodesy.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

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
    // Upright from base to top where the pattern crosses a half, its edge's
    // middle, as the sheets' alpha does: their base's colour below, their
    // top's above, so that a side meets each sheet in its colour.
    const world::CloudDeck& deck = decks_[d];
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
        for (const bool top : {false, true}) {
            const double height = top ? deck.top_m : deck.base_m;
            const Colour colour = top ? cloud_top : below;
            for (const auto& [east, north] :
                 {std::array<double, 2>{east0, north0}, std::array<double, 2>{east1, north1}}) {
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
        mesh.indices.insert(mesh.indices.end(),
                            {base, base + 1, base + 2, base + 1, base + 3, base + 2});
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
            most = std::max(most,
                            inside * patterns_[d].density(at.x, at.y, drifts_[d], time_s));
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
        d.texture = textures_[deck];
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
    const double lowest = decks_.empty() ? 1e9 : decks_.front().base_m;
    if (falling_.what == world::Precipitation::none || h >= lowest) {
        return;
    }
    const bool snow = falling_.what == world::Precipitation::snow;
    const double speed = snow                                             ? 1.0
                         : falling_.what == world::Precipitation::drizzle ? 3.0
                                                                          : 7.0;
    const double length = snow                                             ? 0.03
                          : falling_.what == world::Precipitation::drizzle ? 0.2
                                                                           : 0.6;
    const double width = snow ? 0.03 : 0.012;
    const int count = (snow ? 2000 : 1500) *
                      (falling_.intensity < 0   ? 1
                       : falling_.intensity > 0 ? 4
                                                : 2) /
                      2;
    const float alpha = falling_.intensity > 0 ? 0.5f : 0.35f;

    // In a frame at the station's axes, its origin the box's corner nearest
    // below the eye, so the floats stay small.
    const world::Ecef eye = local(camera);
    const world::Ecef corner{std::floor(eye.x / box_m) * box_m,
                             std::floor(eye.y / box_m) * box_m,
                             std::floor(eye.z / box_m) * box_m};
    const world::Ecef offset = frame_.world_from_local * corner;
    Placement placement;
    placement.world_from_local = frame_.world_from_local;
    placement.origin = {frame_.origin.x + offset.x, frame_.origin.y + offset.y,
                        frame_.origin.z + offset.z};
    const world::Ecef e{eye.x - corner.x, eye.y - corner.y, eye.z - corner.z};
    Mesh mesh;
    const auto wrap = [](double v, double centre) {
        return centre + (v - centre - box_m * std::floor((v - centre) / box_m + 0.5));
    };
    for (int i = 0; i < count; ++i) {
        const auto k = static_cast<std::uint64_t>(i);
        // Where it is in the lattice of boxes, falling.
        const double x0 = world::seeded_uniform(0x7261696eULL, k, 0) * box_m - corner.x;
        const double y0 = world::seeded_uniform(0x7261696eULL, k, 1) * box_m - corner.y;
        const double z0 = world::seeded_uniform(0x7261696eULL, k, 2) * box_m -
                          speed * time_s - corner.z;
        const double x = wrap(x0, e.x);
        const double y = wrap(y0, e.y);
        const double z = wrap(z0, e.z);
        // Across the line of sight, level.
        double ax = -(y - e.y);
        double ay = x - e.x;
        const double across = std::hypot(ax, ay);
        if (across < 1e-6) {
            continue;
        }
        ax *= width / 2.0 / across;
        ay *= width / 2.0 / across;
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        for (const auto& [dx, dy, dz] :
             {std::array<double, 3>{-ax, -ay, 0.0}, std::array<double, 3>{ax, ay, 0.0},
              std::array<double, 3>{-ax, -ay, length},
              std::array<double, 3>{ax, ay, length}}) {
            Vertex v;
            v.position = {static_cast<float>(x + dx), static_cast<float>(y + dy),
                          static_cast<float>(z + dz)};
            v.colour = {0.85f, 0.87f, 0.90f, alpha};
            mesh.vertices.push_back(v);
        }
        mesh.indices.insert(mesh.indices.end(),
                            {base, base + 1, base + 2, base + 1, base + 3, base + 2});
    }
    if (mesh.indices.empty()) {
        return;
    }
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
