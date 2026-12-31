#include "world/sky.hpp"

#include "world/air_motion.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace glideslope::world {

namespace {

constexpr double metres_per_foot = 0.3048;

// The pattern's wavelengths and how much each adds.
constexpr double wavelengths_m[] = {8000.0, 4000.0, 2000.0, 1000.0};
constexpr double weights[] = {0.5, 0.25, 0.15, 0.1};
// The cloud's edge: how far across the pattern's level density goes from 0 to 1.
constexpr double edge = 0.04;
// Where the level is found: a grid over the disc the decks are drawn on.
constexpr double sampled_m = 60000.0;
constexpr int samples = 257;
// Salted so the cloud is drawn apart from the air the same seed draws.
constexpr std::uint64_t cloud_salt = 0x636c6f756473ULL; // "clouds"

double smoothstep(double t) {
    t = std::clamp(t, 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

std::uint64_t cell(std::int64_t i, std::int64_t j) {
    return static_cast<std::uint64_t>(i) * 0x9e3779b97f4a7c15ULL ^
           static_cast<std::uint64_t>(j);
}

double cover_of(Metar::CloudLayer::Cover cover) {
    switch (cover) {
    case Metar::CloudLayer::Cover::few: return 1.5 / 8.0;
    case Metar::CloudLayer::Cover::scattered: return 3.5 / 8.0;
    case Metar::CloudLayer::Cover::broken: return 6.0 / 8.0;
    case Metar::CloudLayer::Cover::overcast:
    case Metar::CloudLayer::Cover::obscured: return 1.0;
    }
    return 0.0;
}

} // namespace

double drawn_visibility_m(const Metar& metar) {
    if (!metar.visibility_m || metar.visibility_or_more) {
        return clear_visibility_m;
    }
    return std::min(*metar.visibility_m, clear_visibility_m);
}

std::vector<CloudDeck> cloud_decks(const Metar& metar, double elevation_m) {
    std::vector<CloudDeck> decks;
    for (const Metar::CloudLayer& layer : metar.clouds) {
        CloudDeck d;
        d.base_m = elevation_m + layer.base_ft * metres_per_foot;
        d.cover = cover_of(layer.cover);
        if (layer.cumulonimbus) {
            // The tower, to where its anvil begins.
            d.top_m = std::max(tropopause_m, d.base_m + 6000.0) - anvil_depth_m;
            d.cumulonimbus = true;
        } else {
            d.top_m = d.base_m + (layer.towering_cumulus ? 2000.0 : 300.0);
        }
        d.drift_m = (d.base_m + d.top_m) / 2.0;
        decks.push_back(d);
    }
    const auto lowest_first = [](const CloudDeck& a, const CloudDeck& b) {
        return a.base_m < b.base_m;
    };
    std::stable_sort(decks.begin(), decks.end(), lowest_first);
    // Each deck's pattern its own, by where it is from the ground up; and an
    // anvil above each cumulonimbus, of its tower's pattern.
    const std::size_t towers = decks.size();
    for (std::size_t i = 0; i < towers; ++i) {
        decks[i].noise = static_cast<int>(i);
        if (decks[i].cumulonimbus) {
            CloudDeck anvil = decks[i];
            anvil.cumulonimbus = false;
            anvil.anvil = true;
            anvil.base_m = decks[i].top_m;
            anvil.top_m = decks[i].top_m + anvil_depth_m;
            anvil.cover = 1.0 - (1.0 - decks[i].cover) * (1.0 - decks[i].cover);
            decks.push_back(anvil);
        }
    }
    std::stable_sort(decks.begin(), decks.end(), lowest_first);
    return decks;
}

Drift deck_drift(const CloudDeck& deck, const Metar& metar, const WindsAloft* aloft) {
    if (aloft != nullptr && !aloft->levels.empty()) {
        const AloftSample at = sample(*aloft, deck.drift_m);
        return {at.wind_east_mps, at.wind_north_mps};
    }
    if (!metar.wind_from_deg || !metar.wind_speed_kt) {
        return {};
    }
    // Towards where it blows, from where it blows from.
    constexpr double mps_per_kt = 1852.0 / 3600.0;
    const double speed = *metar.wind_speed_kt * mps_per_kt;
    const double from = *metar.wind_from_deg * 3.14159265358979323846 / 180.0;
    return {-speed * std::sin(from), -speed * std::cos(from)};
}

double haze_top_m(const std::vector<CloudDeck>& decks, double elevation_m) {
    double top = elevation_m + haze_depth_m;
    for (const CloudDeck& d : decks) {
        top = std::min(top, d.base_m);
    }
    return top;
}

CloudPattern::CloudPattern(std::uint64_t seed, int deck, double cover)
    : seed_(seed ^ cloud_salt), deck_(deck), cover_(std::clamp(cover, 0.0, 1.0)) {
    if (cover_ <= 0.0 || cover_ >= 1.0) {
        return;
    }
    // The level that leaves `cover` of the grid above it.
    std::vector<double> values;
    values.reserve(static_cast<std::size_t>(samples) * samples);
    for (int y = 0; y < samples; ++y) {
        for (int x = 0; x < samples; ++x) {
            values.push_back(noise((x / (samples - 1.0) - 0.5) * 2.0 * sampled_m,
                                   (y / (samples - 1.0) - 0.5) * 2.0 * sampled_m));
        }
    }
    const auto at = static_cast<std::size_t>(
        std::llround((1.0 - cover_) * static_cast<double>(values.size() - 1)));
    std::nth_element(values.begin(), values.begin() + static_cast<std::ptrdiff_t>(at),
                     values.end());
    level_ = values[at];
}

double CloudPattern::noise(double east_m, double north_m) const {
    double sum = 0.0;
    for (int octave = 0; octave < 4; ++octave) {
        const double x = east_m / wavelengths_m[octave];
        const double y = north_m / wavelengths_m[octave];
        const double fx = std::floor(x);
        const double fy = std::floor(y);
        const auto i = static_cast<std::int64_t>(fx);
        const auto j = static_cast<std::int64_t>(fy);
        const auto a = static_cast<std::uint64_t>(deck_ * 16 + octave);
        const auto v = [&](std::int64_t di, std::int64_t dj) {
            return seeded_uniform(seed_, a, cell(i + di, j + dj));
        };
        const double tx = smoothstep(x - fx);
        const double ty = smoothstep(y - fy);
        const double bottom = v(0, 0) + (v(1, 0) - v(0, 0)) * tx;
        const double top = v(0, 1) + (v(1, 1) - v(0, 1)) * tx;
        sum += weights[octave] * (bottom + (top - bottom) * ty);
    }
    return sum;
}

double CloudPattern::density(double east_m, double north_m) const {
    if (cover_ <= 0.0) {
        return 0.0;
    }
    if (cover_ >= 1.0) {
        return 1.0;
    }
    return smoothstep((noise(east_m, north_m) - level_ + edge / 2.0) / edge);
}

Falling precipitation_of(const Metar& metar) {
    for (const Metar::PresentWeather& w : metar.weather) {
        if (w.vicinity) {
            continue;
        }
        for (const std::string& p : w.phenomena) {
            Precipitation what = Precipitation::none;
            if (p == "RA") {
                what = Precipitation::rain;
            } else if (p == "DZ") {
                what = Precipitation::drizzle;
            } else if (p == "SN" || p == "SG") {
                what = Precipitation::snow;
            }
            if (what != Precipitation::none) {
                return {what, w.intensity};
            }
        }
    }
    return {};
}

std::vector<Outline> outline(const std::vector<double>& values, int size, double level) {
    std::vector<Outline> lines;
    const auto at = [&](int x, int y) {
        return values[static_cast<std::size_t>(y) * static_cast<std::size_t>(size) +
                      static_cast<std::size_t>(x)];
    };
    for (int y = 0; y + 1 < size; ++y) {
        for (int x = 0; x + 1 < size; ++x) {
            // The corners, around: (x, y), (x+1, y), (x+1, y+1), (x, y+1).
            const std::array<double, 4> v{at(x, y), at(x + 1, y), at(x + 1, y + 1),
                                          at(x, y + 1)};
            const std::array<std::array<double, 2>, 4> corner{
                {{0.0, 0.0}, {1.0, 0.0}, {1.0, 1.0}, {0.0, 1.0}}};
            int inside = 0;
            for (int k = 0; k < 4; ++k) {
                if (v[static_cast<std::size_t>(k)] >= level) {
                    inside |= 1 << k;
                }
            }
            if (inside == 0 || inside == 15) {
                continue;
            }
            // Where edge k, from corner k to the next, crosses the level.
            const auto crossing = [&](int k) {
                const auto a = static_cast<std::size_t>(k);
                const auto b = static_cast<std::size_t>((k + 1) % 4);
                const double t = (level - v[a]) / (v[b] - v[a]);
                return std::array<double, 2>{x + corner[a][0] + (corner[b][0] - corner[a][0]) * t,
                                             y + corner[a][1] + (corner[b][1] - corner[a][1]) * t};
            };
            const auto join = [&](int from, int to) {
                const auto p = crossing(from);
                const auto q = crossing(to);
                lines.push_back({p[0], p[1], q[0], q[1]});
            };
            // Edge k crosses when its two corners are on either side.
            std::array<int, 4> crossed{};
            int n = 0;
            for (int k = 0; k < 4; ++k) {
                if (((inside >> k) & 1) != ((inside >> ((k + 1) % 4)) & 1)) {
                    crossed[static_cast<std::size_t>(n++)] = k;
                }
            }
            if (n == 2) {
                join(crossed[0], crossed[1]);
                continue;
            }
            // Two opposite corners in, two out: the centre says whether the
            // ones in are joined across it, the lines then cutting off the
            // corners out; or not, the lines cutting off the corners in.
            const bool centre_in = (v[0] + v[1] + v[2] + v[3]) / 4.0 >= level;
            const int cut = (inside & 1) != 0 ? (centre_in ? 1 : 0) : (centre_in ? 0 : 1);
            // Corner c is cut off by the edges either side of it: c-1 and c.
            for (const int c : {cut, cut + 2}) {
                join((c + 3) % 4, c);
            }
        }
    }
    return lines;
}

double rounding_inset_m(const CloudDeck& deck, double height_m) {
    if (deck.cumulonimbus || deck.anvil) {
        return 0.0;
    }
    const double depth = deck.top_m - deck.base_m;
    const double radius = (1.0 - rounded_from) * depth;
    if (!(radius > 0.0)) {
        return 0.0;
    }
    const double u = std::clamp((height_m - deck.base_m - rounded_from * depth) / radius, 0.0, 1.0);
    return radius * (1.0 - std::sqrt(1.0 - u * u));
}

double rounding_height_m(const CloudDeck& deck, double inset_m) {
    const double depth = deck.top_m - deck.base_m;
    const double radius = (1.0 - rounded_from) * depth;
    if (!(radius > 0.0) || deck.cumulonimbus || deck.anvil) {
        return deck.top_m;
    }
    const double c = 1.0 - std::clamp(inset_m / radius, 0.0, 1.0);
    return deck.base_m + depth * rounded_from + radius * std::sqrt(1.0 - c * c);
}

bool in_rounded_cloud(const CloudPattern& pattern, const CloudDeck& deck, double east_m,
                      double north_m, double height_m, const Drift& drift, double time_s) {
    if (height_m < deck.base_m || height_m > deck.top_m ||
        pattern.density(east_m, north_m, drift, time_s) < 0.5) {
        return false;
    }
    const double r = rounding_inset_m(deck, height_m);
    if (r <= 0.0) {
        return true;
    }
    constexpr double pi = 3.14159265358979323846;
    for (int k = 0; k < 32; ++k) {
        const double a = 2.0 * pi * k / 32.0;
        if (pattern.density(east_m + r * std::sin(a), north_m + r * std::cos(a), drift,
                            time_s) < 0.5) {
            return false;
        }
    }
    return true;
}

} // namespace glideslope::world
