#include "world/lift.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <map>
#include <stdexcept>
#include <utility>
#include <vector>

namespace glideslope::world {

namespace {

constexpr double pi = 3.14159265358979323846;

// A thermal's life, and how long it takes to grow and to fade.
constexpr double thermal_life_s = 20.0 * 60.0;
constexpr double thermal_ramp = 3.0 / 20.0; // of its life, at each end
// How alive a thermal is on average over its life: its prime, and half of
// each ramp.
constexpr double mean_life = 1.0 - thermal_ramp;
// How much stronger or weaker than Allen's mean a thermal may be.
constexpr double least_gain = 0.7;
constexpr double most_gain = 1.3;
// Salted so the thermals are drawn apart from the gusts and turbulence the
// same seed draws.
constexpr std::uint64_t thermal_salt = 0x7468726d616c73ULL; // "thermals"

// Allen's shape constants for his bell (his table 3, as his code has them):
// r1/r2, then k1, k2, k3 and the linear term his code takes from its fourth
// column.
struct Shape {
    double r1r2;
    double ka;
    double kb;
    double kc;
    double kd;
};
constexpr std::array<Shape, 7> shapes{{
    {0.14, 1.5352, 2.5826, -0.0113, -0.1950},
    {0.25, 1.5265, 3.6054, -0.0176, -0.1265},
    {0.36, 1.4866, 4.8356, -0.0320, -0.0818},
    {0.47, 1.2042, 7.7904, 0.0848, -0.0445},
    {0.58, 0.8816, 13.9720, 0.3404, -0.0216},
    {0.69, 0.7067, 23.9940, 0.5689, -0.0099},
    {0.80, 0.6189, 42.7965, 0.7157, -0.0033},
}};

// The shape whose r1/r2 is nearest, as Allen's code picks it.
const Shape& shape_for(double r1r2) {
    for (std::size_t i = 0; i + 1 < shapes.size(); ++i) {
        if (r1r2 < 0.5 * (shapes[i].r1r2 + shapes[i + 1].r1r2)) {
            return shapes[i];
        }
    }
    return shapes.back();
}

// Allen's mean radius before its 10 m floor.
double mean_radius(const Convection& c, double height_m) {
    const double zzi = height_m / c.depth_m;
    return 0.102 * std::cbrt(zzi) * (1.0 - 0.25 * zzi) * c.depth_m;
}

double smoothstep(double t) {
    t = std::clamp(t, 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

// The index a cell's thermals are drawn with.
std::uint64_t cell_index(std::int64_t column, std::int64_t row) {
    return static_cast<std::uint64_t>(column) * 0x9e3779b97f4a7c15ULL ^
           static_cast<std::uint64_t>(row);
}

// Which of a cell's thermals rises at a time, and how far through its life.
struct CellGeneration {
    std::int64_t generation = 0;
    double phase = 0.0;  // 0 born, 1 gone
    double offset = 0.0; // of a life: its generations out of step with the next cell's
};

CellGeneration cell_generation(std::uint64_t s, std::uint64_t cell, double time_s) {
    CellGeneration g;
    // Each cell's generations are out of step with its neighbours'.
    g.offset = seeded_uniform(s, cell, 0);
    const double age = time_s / thermal_life_s + g.offset;
    const double generation = std::floor(age);
    g.phase = age - generation;
    g.generation = static_cast<std::int64_t>(generation);
    return g;
}

// One generation's thermal of a cell: where it stands, how strong, and when
// it began; not how alive.
Thermal generation_thermal(std::uint64_t s, std::uint64_t cell, double spacing,
                           std::int64_t column, std::int64_t row, std::int64_t generation,
                           double offset) {
    const auto g = static_cast<std::uint64_t>(generation);
    Thermal t;
    t.east =
        (static_cast<double>(column) + seeded_uniform(s, cell, 4 * g + 1)) * spacing;
    t.north = (static_cast<double>(row) + seeded_uniform(s, cell, 4 * g + 2)) * spacing;
    t.gain = least_gain + (most_gain - least_gain) * seeded_uniform(s, cell, 4 * g + 3);
    t.born_s = (static_cast<double>(generation) - offset) * thermal_life_s;
    return t;
}

// The thermal of one cell at a time.
Thermal cell_thermal(std::uint64_t seed, double spacing, std::int64_t column,
                     std::int64_t row, double time_s) {
    const std::uint64_t s = seed ^ thermal_salt;
    const std::uint64_t cell = cell_index(column, row);
    const CellGeneration g = cell_generation(s, cell, time_s);
    Thermal t = generation_thermal(s, cell, spacing, column, row, g.generation, g.offset);
    t.life = std::min(smoothstep(g.phase / thermal_ramp),
                      smoothstep((1.0 - g.phase) / thermal_ramp));
    return t;
}

// Whether a thermal rose from land: its foot where it began.
bool rose_from_land(const Thermal& t, const ThermalFeet& feet) {
    return feet.land(t.east + feet.drift_east_mps * t.born_s,
                     t.north + feet.drift_north_mps * t.born_s);
}

// **A cell's share of the sink between thermals**: 1 if its thermal rose
// from land, 0 if not, eased to the mean of its and the one before's as it
// grows and of its and the one after's as it fades - so that between two
// generations, where neither is alive, the share is the same from either
// side.
double cell_sink_share(std::uint64_t seed, double spacing, std::int64_t column,
                       std::int64_t row, double time_s, const ThermalFeet& feet) {
    const std::uint64_t s = seed ^ thermal_salt;
    const std::uint64_t cell = cell_index(column, row);
    const CellGeneration g = cell_generation(s, cell, time_s);
    const auto land = [&](std::int64_t generation) {
        return rose_from_land(
                   generation_thermal(s, cell, spacing, column, row, generation, g.offset),
                   feet)
                   ? 1.0
                   : 0.0;
    };
    const double life = std::min(smoothstep(g.phase / thermal_ramp),
                                 smoothstep((1.0 - g.phase) / thermal_ramp));
    const double now = land(g.generation);
    if (life >= 1.0) {
        return now;
    }
    const double other = g.phase < 0.5 ? land(g.generation - 1) : land(g.generation + 1);
    return now * life + 0.5 * (now + other) * (1.0 - life);
}

// The terrain's transform: its samples, and as many again of level ground
// beyond them, so that the transform's copies of the terrain - it takes it to
// repeat - stand twice the samples' length away rather than once, too far to
// be felt. Where they stood once away, a mountain's own waves, whose slopes
// fall off only as the square of the distance, were a fifth stronger.
constexpr int transform_size = 2 * terrain_samples;

// Its twiddle factors, cos and sin of 2 pi q / transform_size.
struct Twiddles {
    std::array<double, transform_size> cos{};
    std::array<double, transform_size> sin{};
    Twiddles() {
        for (int q = 0; q < transform_size; ++q) {
            const double a = 2.0 * pi * q / transform_size;
            cos[static_cast<std::size_t>(q)] = std::cos(a);
            sin[static_cast<std::size_t>(q)] = std::sin(a);
        }
    }
};

} // namespace

Convection convection(double surface_temperature_c, double ground_m,
                      double surface_wind_mps,
                      const std::function<double(double height_msl_m)>& environment_c) {
    constexpr double excess_c = 1.0;
    constexpr double dry_lapse_c_per_m = 0.0098;
    constexpr double step_m = 10.0;
    constexpr double highest_m = 4000.0;
    constexpr double shallowest_m = 300.0;
    constexpr double windiest_mps = 25.0 * 1852.0 / 3600.0;

    double warmer = surface_temperature_c + excess_c - environment_c(ground_m);
    if (warmer <= 0.0) {
        return {};
    }
    double depth = highest_m;
    for (double h = step_m; h <= highest_m; h += step_m) {
        const double next = surface_temperature_c + excess_c - dry_lapse_c_per_m * h -
                            environment_c(ground_m + h);
        if (next <= 0.0) {
            // Where the parcel is as warm as the air, between the steps.
            depth = h - step_m + step_m * warmer / (warmer - next);
            break;
        }
        warmer = next;
    }
    if (depth < shallowest_m) {
        return {};
    }
    Convection c;
    c.depth_m = depth;
    c.velocity_mps =
        surface_wind_mps > windiest_mps ? 0.0 : 2.0 * std::cbrt(depth / 1500.0);
    return c;
}

double allen_mean_updraught(const Convection& c, double height_m) {
    if (c.depth_m <= 0.0 || height_m <= 0.0) {
        return 0.0;
    }
    const double zzi = height_m / c.depth_m;
    return std::cbrt(zzi) * (1.0 - 1.1 * zzi) * c.velocity_mps;
}

double allen_radius(const Convection& c, double height_m) {
    if (c.depth_m <= 0.0 || height_m <= 0.0) {
        return 10.0;
    }
    return std::max(10.0, mean_radius(c, height_m));
}

double thermal_spacing_m(const Convection& c) {
    // Allen's count, N = 0.6 X Y / (zi r2), is one updraft to zi r2 / 0.6.
    return std::sqrt(c.depth_m * mean_radius(c, 0.4 * c.depth_m) / 0.6);
}

double environment_sink(const Convection& c, double height_m) {
    if (c.depth_m <= 0.0 || c.velocity_mps <= 0.0 || height_m <= 0.0) {
        return 0.0;
    }
    const double zzi = height_m / c.depth_m;
    const double rbar = mean_radius(c, height_m);
    const double wtbar = allen_mean_updraught(c, height_m);
    // Allen's downdraft share rises from nought halfway up to all of it 0.9 of
    // the way up, where his ends; held there, not dropped, so that the air
    // steps nothing (thermal_updraught fades it all over the top tenth).
    const double swd = zzi > 0.5 ? std::min(1.0, 2.5 * (zzi - 0.5)) : 0.0;
    const double spacing = thermal_spacing_m(c);
    const double area = spacing * spacing;
    const double updrafts = mean_life * pi * rbar * rbar;
    return std::min(0.0, -(updrafts * wtbar * (1.0 - swd)) / (area - updrafts));
}

double allen_updraught(const Convection& c, double height_m, double distance_m,
                       double gain, double sink_mps) {
    if (c.depth_m <= 0.0 || c.velocity_mps <= 0.0 || height_m <= 0.0) {
        return 0.0;
    }
    const double z = height_m;
    const double zi = c.depth_m;
    const double zzi = z / zi;
    const double r2 = allen_radius(c, z);
    const double r1r2 = r2 < 600.0 ? 0.0011 * r2 + 0.14 : 0.8;
    const double r1 = r1r2 * r2;
    const double wt = allen_mean_updraught(c, z) * gain;
    const double wc =
        (3.0 * wt * (r2 * r2 * r2 - r2 * r2 * r1)) / (r2 * r2 * r2 - r1 * r1 * r1);
    const double r = distance_m;
    const double rr2 = r / r2;

    // The bell.
    double ws = 0.0;
    if (z < zi) {
        const Shape& k = shape_for(r1r2);
        ws = 1.0 / (1.0 + std::pow(k.ka * std::abs(rr2 + k.kc), k.kb)) + k.kd * rr2;
        ws = std::max(ws, 0.0);
    }

    // The ring of sinking air at its edge, in the layer's upper half.
    const double w1 = r > r1 && rr2 < 2.0 ? (pi / 6.0) * std::sin(pi * rr2) : 0.0;
    double wd = 0.0;
    if (zzi > 0.5) {
        // Held above 0.9 of the way up as the sink's share is.
        wd = std::min(0.0, std::min(1.0, 2.5 * (zzi - 0.5)) * w1);
    }
    const double w2 = ws * wc + wd * wt;

    // Outside its core, stretched to meet the sink between updrafts.
    if (r > r1) {
        if (wc == 0.0) {
            return sink_mps;
        }
        return w2 * (1.0 - sink_mps / wc) + sink_mps;
    }
    return w2;
}

Thermal thermal_in_cell(std::uint64_t seed, const Convection& c, double east,
                        double north, double time_s) {
    if (c.depth_m <= 0.0 || c.velocity_mps <= 0.0) {
        return {};
    }
    const double spacing = thermal_spacing_m(c);
    const auto column = static_cast<std::int64_t>(std::floor(east / spacing));
    const auto row = static_cast<std::int64_t>(std::floor(north / spacing));
    return cell_thermal(seed, spacing, column, row, time_s);
}

namespace {

double thermals_at(std::uint64_t seed, const Convection& c, const Enu& position,
                   double time_s, const ThermalFeet* feet) {
    if (c.depth_m <= 0.0 || c.velocity_mps <= 0.0 || position.up <= 0.0 ||
        position.up >= c.depth_m) {
        return 0.0;
    }
    const double z = position.up;
    const double spacing = thermal_spacing_m(c);
    double sink = environment_sink(c, z);
    if (feet != nullptr) {
        // The cells' shares about the place, bilinearly between their centres.
        const double u = position.east / spacing - 0.5;
        const double v = position.north / spacing - 0.5;
        const double u0 = std::floor(u);
        const double v0 = std::floor(v);
        const double a = u - u0;
        const double b = v - v0;
        const auto c0 = static_cast<std::int64_t>(u0);
        const auto r0 = static_cast<std::int64_t>(v0);
        const double s00 = cell_sink_share(seed, spacing, c0, r0, time_s, *feet);
        const double s10 = cell_sink_share(seed, spacing, c0 + 1, r0, time_s, *feet);
        const double s01 = cell_sink_share(seed, spacing, c0, r0 + 1, time_s, *feet);
        const double s11 = cell_sink_share(seed, spacing, c0 + 1, r0 + 1, time_s, *feet);
        // All land is the sink as it is, exactly.
        if (s00 < 1.0 || s10 < 1.0 || s01 < 1.0 || s11 < 1.0) {
            sink *= (1.0 - a) * (1.0 - b) * s00 + a * (1.0 - b) * s10 +
                    (1.0 - a) * b * s01 + a * b * s11;
        }
    }
    const auto column = static_cast<std::int64_t>(std::floor(position.east / spacing));
    const auto row = static_cast<std::int64_t>(std::floor(position.north / spacing));
    // An updraft reaches no further than twice its radius, never as far as a
    // cell's width: the thermals of the cells about this one are all that can.
    double w = sink;
    for (std::int64_t dr = -1; dr <= 1; ++dr) {
        for (std::int64_t dc = -1; dc <= 1; ++dc) {
            const Thermal t =
                cell_thermal(seed, spacing, column + dc, row + dr, time_s);
            if (t.life <= 0.0 || (feet != nullptr && !rose_from_land(t, *feet))) {
                continue;
            }
            const double distance =
                std::hypot(position.east - t.east, position.north - t.north);
            w += t.life * (allen_updraught(c, z, distance, t.gain, sink) - sink);
        }
    }
    // **Fading to nothing over the layer's top tenth.** Allen's mean
    // updraught at the top is -0.1 w*, not nought, and above it there are no
    // thermals: without this a flight crossing the top - climbing, or over
    // ground falling away beneath her - met a step in the wind.
    const double top = 0.1 * c.depth_m;
    return w * std::min(1.0, (c.depth_m - z) / top);
}

} // namespace

double thermal_updraught(std::uint64_t seed, const Convection& c, const Enu& position,
                         double time_s) {
    return thermals_at(seed, c, position, time_s, nullptr);
}

double thermal_updraught(std::uint64_t seed, const Convection& c, const Enu& position,
                         double time_s, const ThermalFeet& feet) {
    return thermals_at(seed, c, position, time_s, feet.land ? &feet : nullptr);
}

TerrainSpectrum terrain_spectrum(const TerrainAlong& terrain) {
    constexpr int n = terrain_samples;
    constexpr int half = n / 2;
    constexpr int size = transform_size;
    constexpr int taper = 32; // samples: 8 km
    static const Twiddles twiddles;

    // The samples, from the farthest upwind to the farthest downwind less one;
    // the aircraft is over the middle one.
    std::array<double, n> h{};
    for (int j = 0; j < n; ++j) {
        h[static_cast<std::size_t>(j)] = terrain((j - half) * terrain_sample_spacing_m);
    }
    std::array<double, n> sorted = h;
    std::nth_element(sorted.begin(), sorted.begin() + half, sorted.end());
    TerrainSpectrum s;
    s.reference_m = sorted[half];
    for (int j = 0; j < n; ++j) {
        const int from_end = std::min(j, n - 1 - j);
        const double weight =
            from_end >= taper ? 1.0 : 0.5 * (1.0 - std::cos(pi * from_end / taper));
        h[static_cast<std::size_t>(j)] =
            (h[static_cast<std::size_t>(j)] - s.reference_m) * weight;
    }
    for (int i = 0; i <= half; ++i) {
        s.upwind[static_cast<std::size_t>(i)] = h[static_cast<std::size_t>(half - i)];
    }

    // Each wavenumber but the mean, which has no slope, and the highest,
    // which is not seen. In the transform the aircraft is at its start: the
    // samples downwind follow it, and those upwind wrap round to its end.
    for (int k = 1; k < size / 2; ++k) {
        double re = 0.0;
        double im = 0.0;
        for (int j = 0; j < n; ++j) {
            const int at = (j - half + size) & (size - 1);
            const auto q = static_cast<std::size_t>((at * k) & (size - 1));
            re += h[static_cast<std::size_t>(j)] * twiddles.cos[q];
            im -= h[static_cast<std::size_t>(j)] * twiddles.sin[q];
        }
        s.re[static_cast<std::size_t>(k)] = re;
        s.im[static_cast<std::size_t>(k)] = im;
    }
    return s;
}

namespace {

using Complex = std::complex<double>;

// **The lower layer's displacement**, cos(m u) + q sin(m u) / m for m^2 =
// `mu`, as `value` times e^`log_scale`: where the layer is evanescent, mu < 0
// and p = sqrt(-mu), it grows as e^(p u), which is taken out of it so that
// nothing past what a double holds is ever made.
struct Scaled {
    Complex value;
    double log_scale = 0.0;
};
Scaled lower_layer(double mu, Complex q, double u) {
    if (mu > 0.0) {
        const double m = std::sqrt(mu);
        return {std::cos(m * u) + q * (std::sin(m * u) / m), 0.0};
    }
    if (mu == 0.0) {
        return {1.0 + q * u, 0.0};
    }
    const double p = std::sqrt(-mu);
    const Complex r = q / p;
    return {0.5 * ((1.0 + r) + (1.0 - r) * std::exp(-2.0 * p * u)), p * u};
}

// The upper layer's q: sqrt(k^2 - l2^2) where the wave dies away above, and
// -i sqrt(l2^2 - k^2) where it carries its energy up, e^(-q z) = e^(i m z).
Complex upper_q(double k, double l2) {
    const double d = k * k - l2 * l2;
    return d >= 0.0 ? Complex(std::sqrt(d), 0.0) : Complex(0.0, -std::sqrt(-d));
}

// **The displacement of wavenumber `k`** at `z` above the waves' base, for
// unit terrain, in two layers matched `depth` above the base: below it
// F(depth - z) / F(depth), F the lower layer's (above) - the displacement
// and its slope matched, -q times it, at the top - and above it
// e^(-q (z - depth)) / F(depth).
Complex two_layer_displacement(double k, double z, double l1, double l2, double depth) {
    const Complex q = upper_q(k, l2);
    const double mu = l1 * l1 - k * k;
    const Scaled top = lower_layer(mu, q, depth);
    if (z < depth) {
        const Scaled at = lower_layer(mu, q, depth - z);
        return std::exp(at.log_scale - top.log_scale) * at.value / top.value;
    }
    return std::exp(-q * (z - depth) - top.log_scale) / top.value;
}

// A trapped wave: its wavenumber, and the residue of the displacement's
// resonance there at the height asked - the displacement near it goes as
// residue / (k - wavenumber).
struct Trapped {
    double k = 0.0;
    double residue = 0.0;
};

Trapped trapped_at(double k, double z, double l1, double l2, double depth) {
    const double mu = l1 * l1 - k * k; // m1^2, above nought between l2 and l1
    const double m = std::sqrt(mu);
    const double q = std::sqrt(k * k - l2 * l2);
    const double c = std::cos(m * depth);
    const double s = std::sin(m * depth) / m;
    // d/dk of F(depth) = c + q s: dc/dk = k H s, ds/dk = -k (H c - s) / m^2,
    // dq/dk = k / q.
    const double slope = k * depth * s - k * q * (depth * c - s) / mu + k * s / q;
    const double shape = z < depth ? std::cos(m * (depth - z)) +
                                         q * std::sin(m * (depth - z)) / m
                                   : std::exp(-q * (z - depth));
    return {k, shape / slope};
}

// The slope of the displaced air under the aircraft, from the terrain's
// transform - `spectrum(k, re, im)` giving each wavenumber's - over the ground
// `beneath_m` and the terrain's median `reference_m`; times the wind, the
// vertical wind. `upwind(i)` is the terrain i samples upwind, less the
// median, tapered, which a trapped wave is made from.
template <typename Spectrum, typename Upwind>
double updraught_of(const Spectrum& spectrum, const Upwind& upwind, double reference_m,
                    double beneath_m, double height_msl_m, double speed_mps,
                    const Scorer& scorer) {
    constexpr int size = transform_size;
    constexpr double ground_fade_m = 500.0;
    // The height in the waves: above the median, but near the ground above the
    // ground beneath.
    const double above_ground = std::max(0.0, height_msl_m - beneath_m);
    const double base =
        reference_m + (beneath_m - reference_m) * std::exp(-above_ground / ground_fade_m);
    const double z = std::max(0.0, height_msl_m - base);
    const double depth = scorer.top_msl_m - base;

    if (scorer.lower_per_m == scorer.upper_per_m || !(depth > 0.0)) {
        // **One layer.**
        const double l = depth > 0.0 ? scorer.lower_per_m : scorer.upper_per_m;
        // Each positive wavenumber with its negative, the complex conjugate.
        double slope = 0.0;
        for (int k = 1; k < size / 2; ++k) {
            double re = 0.0;
            double im = 0.0;
            spectrum(static_cast<std::size_t>(k), re, im);
            const double kappa = 2.0 * pi * k / (size * terrain_sample_spacing_m);
            double er = 0.0;
            double ei = 0.0;
            if (kappa < l) {
                const double m = std::sqrt(l * l - kappa * kappa);
                er = std::cos(m * z);
                ei = std::sin(m * z);
            } else {
                er = std::exp(-std::sqrt(kappa * kappa - l * l) * z);
            }
            // The real part of i kappa h(k) e^(i m z).
            slope -= kappa * (re * ei + im * er);
        }
        return speed_mps * slope * 2.0 / size;
    }

    // **Two layers.** Each trapped wave's resonance is taken out of the sum -
    // residue (1 / (k - k*) - 1 / (k + k*)) at each wavenumber, the negative's
    // with it - and put back as the integral over every wavenumber makes it
    // of the terrain: a wave downwind of each sample, none upwind, -2 k* U
    // residue cos(k* x) per metre of height x upwind (half of it beneath).
    // What is left is smooth, and the transform's sum takes it as in one
    // layer. The integral's indentation below the resonance, which puts the
    // wave downwind, is the radiation condition (Scorer 1949, section 7).
    const double l1 = scorer.lower_per_m;
    const double l2 = scorer.upper_per_m;
    std::vector<Trapped> trapped;
    for (const double k : trapped_wavenumbers(scorer, depth)) {
        trapped.push_back(trapped_at(k, z, l1, l2, depth));
    }
    const auto smooth = [&](double kappa) {
        Complex e = two_layer_displacement(kappa, z, l1, l2, depth);
        for (const Trapped& t : trapped) {
            e -= t.residue * 2.0 * t.k / (kappa * kappa - t.k * t.k);
        }
        return e;
    };
    double slope = 0.0;
    for (int k = 1; k < size / 2; ++k) {
        double re = 0.0;
        double im = 0.0;
        spectrum(static_cast<std::size_t>(k), re, im);
        const double kappa = 2.0 * pi * k / (size * terrain_sample_spacing_m);
        // On a resonance itself what is left is its limit, taken from either
        // side: the two halves cancel nearer than this.
        bool on = false;
        for (const Trapped& t : trapped) {
            on = on || std::abs(kappa - t.k) < 1e-9 * t.k;
        }
        const Complex e = on ? 0.5 * (smooth(kappa * (1.0 + 1e-6)) + smooth(kappa * (1.0 - 1e-6)))
                             : smooth(kappa);
        slope -= kappa * (re * e.imag() + im * e.real());
    }
    double w = speed_mps * slope * 2.0 / size;
    for (const Trapped& t : trapped) {
        double sum = 0.5 * upwind(std::size_t{0});
        for (int i = 1; i <= terrain_samples / 2; ++i) {
            sum += upwind(static_cast<std::size_t>(i)) *
                   std::cos(t.k * i * terrain_sample_spacing_m);
        }
        w -= 2.0 * t.k * speed_mps * t.residue * terrain_sample_spacing_m * sum;
    }
    return w;
}

} // namespace

Scorer one_layer(double buoyancy_frequency, double speed_mps) {
    const double l =
        buoyancy_frequency > 0.0 && speed_mps > 0.0 ? buoyancy_frequency / speed_mps : 0.0;
    return {l, l, 0.0};
}

std::vector<double> trapped_wavenumbers(const Scorer& scorer, double depth_m) {
    const double l1 = scorer.lower_per_m;
    const double l2 = scorer.upper_per_m;
    std::vector<double> found;
    if (!(l1 > l2) || !(depth_m > 0.0)) {
        return found;
    }
    // In m1, from 0 to sqrt(l1^2 - l2^2): F(H) = cos(m1 H) + q sin(m1 H) / m1,
    // q = sqrt(l1^2 - l2^2 - m1^2), has one root in each ((n - 1/2) pi, n pi)
    // / H, where its cosine and sine differ in sign, and none in the first
    // quarter, where neither does - the last only if F changes sign before
    // the end.
    const double most = std::sqrt(l1 * l1 - l2 * l2);
    const auto f = [&](double m) {
        const double q = std::sqrt(std::max(0.0, most * most - m * m));
        return std::cos(m * depth_m) + q * std::sin(m * depth_m) / m;
    };
    for (int n = 1;; ++n) {
        double low = (n - 0.5) * pi / depth_m;
        if (!(low < most)) {
            break;
        }
        double high = std::min(n * pi / depth_m, most);
        const bool low_positive = f(low) > 0.0;
        if ((f(high) > 0.0) == low_positive) {
            break;
        }
        for (int i = 0; i < 200 && high - low > 1e-15 * high; ++i) {
            const double mid = 0.5 * (low + high);
            ((f(mid) > 0.0) == low_positive ? low : high) = mid;
        }
        const double m = 0.5 * (low + high);
        found.push_back(std::sqrt(l1 * l1 - m * m));
    }
    return found;
}

double terrain_updraught(const TerrainSpectrum& spectrum, double beneath_m,
                         double height_msl_m, double speed_mps, const Scorer& scorer) {
    if (speed_mps < 1.0) {
        return 0.0;
    }
    return updraught_of(
        [&](std::size_t k, double& re, double& im) {
            re = spectrum.re[k];
            im = spectrum.im[k];
        },
        [&](std::size_t i) { return spectrum.upwind[i]; }, spectrum.reference_m, beneath_m,
        height_msl_m, speed_mps, scorer);
}

double terrain_updraught(const TerrainSpectrum& spectrum, double beneath_m,
                         double height_msl_m, double speed_mps, double buoyancy_frequency) {
    return terrain_updraught(spectrum, beneath_m, height_msl_m, speed_mps,
                             one_layer(buoyancy_frequency, speed_mps));
}

double terrain_updraught(const TerrainAlong& terrain, double height_msl_m,
                         double speed_mps, const Scorer& scorer) {
    if (speed_mps < 1.0) {
        return 0.0;
    }
    return terrain_updraught(terrain_spectrum(terrain), terrain(0.0), height_msl_m, speed_mps,
                             scorer);
}

double terrain_updraught(const TerrainAlong& terrain, double height_msl_m,
                         double speed_mps, double buoyancy_frequency) {
    return terrain_updraught(terrain, height_msl_m, speed_mps,
                             one_layer(buoyancy_frequency, speed_mps));
}

namespace {

// The four places of the lattice about a point, and how near it is to each.
struct About {
    long row = 0;
    long column = 0;
    std::array<double, 4> weight{};
};

About about(double latitude_deg, double longitude_deg) {
    const double rows = latitude_deg / ground_lift_lattice_deg;
    const double columns = longitude_deg / ground_lift_lattice_deg;
    const double row_below = std::floor(rows);
    const double column_below = std::floor(columns);
    const double fn = rows - row_below;
    const double fe = columns - column_below;
    return {static_cast<long>(row_below), static_cast<long>(column_below),
            {(1.0 - fn) * (1.0 - fe), (1.0 - fn) * fe, fn * (1.0 - fe), fn * fe}};
}

} // namespace

void GroundLift::missing_at(Missing& missing, long row, long column, double time_s) {
    ++not_had_;
    // A step flown again is earlier than one already found missing.
    const auto [at, fresh] = missing.try_emplace({row, column}, time_s);
    if (!fresh) {
        at->second = std::max(at->second, time_s);
    }
    // Bounded: those not found missing for a minute are in, or far behind.
    if (missing.size() > most_kept) {
        std::erase_if(missing, [&](const auto& m) { return m.second < time_s - 60.0; });
    }
}

double GroundLift::share(const Missing& missing, long row, long column, double time_s) {
    const auto found = missing.find({row, column});
    return found == missing.end()
               ? 1.0
               : std::clamp((time_s - found->second) / ground_arrives_over_s, 0.0, 1.0);
}

double GroundLift::beneath(double latitude_deg, double longitude_deg, double otherwise_m,
                           double time_s) {
    const About at = about(latitude_deg, longitude_deg);
    double in = 0.0;
    double corners_m = 0.0;
    bool all = true;
    for (int c = 0; c < 4; ++c) {
        const long row = at.row + c / 2;
        const long column = at.column + c % 2;
        try {
            const double ground_m = ground_(static_cast<double>(row) * ground_lift_lattice_deg,
                                            static_cast<double>(column) * ground_lift_lattice_deg);
            const double s = share(beneath_missing_, row, column, time_s);
            const double w = at.weight[static_cast<std::size_t>(c)] * s;
            all = all && s >= 1.0;
            in += w;
            corners_m += w * ground_m;
        } catch (const std::runtime_error&) {
            missing_at(beneath_missing_, row, column, time_s);
            all = false;
        }
    }
    if (!(in > 0.0)) {
        return otherwise_m;
    }
    return all ? corners_m : corners_m + (1.0 - in) * otherwise_m;
}

const GroundLift::Place* GroundLift::place(std::size_t direction, long row, long column,
                                           double time_s) {
    Direction& d = directions_[direction];
    const auto found = d.places.find({row, column});
    if (found != d.places.end()) {
        return &found->second;
    }
    if (kept_ >= most_kept) {
        for (Direction& each : directions_) {
            each.places.clear();
        }
        kept_ = 0;
    }
    constexpr double metres_per_degree = 111319.49;
    const double latitude = static_cast<double>(row) * ground_lift_lattice_deg;
    const double longitude = static_cast<double>(column) * ground_lift_lattice_deg;
    const double cosine = std::cos(latitude * pi / 180.0);
    const double north = d.north;
    const double east = d.east;
    Place p;
    const auto along = [&](double along_m) {
        return ground_(latitude + north * along_m / metres_per_degree,
                       longitude + east * along_m / (metres_per_degree * cosine));
    };
    try {
        // The farthest downwind first: not had, it is found so in one look,
        // not after 255, at every step until it is.
        static_cast<void>(along((terrain_samples / 2 - 1) * terrain_sample_spacing_m));
        p.spectrum = terrain_spectrum(along);
        p.ground_m = along(0.0);
    } catch (const std::runtime_error&) {
        // Not kept: made again when next wanted, its ground had by then or not.
        missing_at(d.missing, row, column, time_s);
        return nullptr;
    }
    ++kept_;
    ++made_;
    return &d.places.emplace(std::pair{row, column}, p).first->second;
}

double GroundLift::updraught(double latitude_deg, double longitude_deg, double height_msl_m,
                             double wind_north_mps, double wind_east_mps,
                             double buoyancy_frequency, double time_s) {
    return updraught(latitude_deg, longitude_deg, height_msl_m, wind_north_mps, wind_east_mps,
                     one_layer(buoyancy_frequency, std::hypot(wind_north_mps, wind_east_mps)),
                     time_s);
}

double GroundLift::updraught(double latitude_deg, double longitude_deg, double height_msl_m,
                             double wind_north_mps, double wind_east_mps, const Scorer& scorer,
                             double time_s) {
    const double speed = std::hypot(wind_north_mps, wind_east_mps);
    if (speed < 1.0) {
        return 0.0;
    }
    const double north = wind_north_mps / speed;
    const double east = wind_east_mps / speed;
    std::size_t direction = 0;
    while (direction < directions_.size() &&
           !(directions_[direction].north == north && directions_[direction].east == east)) {
        ++direction;
    }
    if (direction == directions_.size()) {
        directions_.push_back({north, east, {}, {}});
    }

    const About at = about(latitude_deg, longitude_deg);
    std::array<bool, 4> had{};
    for (int c = 0; c < 4; ++c) {
        // Made one at a time: a place made may let go of those before.
        had[static_cast<std::size_t>(c)] =
            place(direction, at.row + c / 2, at.column + c % 2, time_s) != nullptr;
    }
    // Each place's weight: how near it is, and how much of it has come in. One
    // with none weighs nothing, whatever it points at.
    static const Place nothing{};
    std::array<const Place*, 4> corner{&nothing, &nothing, &nothing, &nothing};
    std::array<double, 4> weight{};
    double in = 0.0;
    double reference = 0.0;
    double corners_m = 0.0;
    bool all = true;
    for (std::size_t c = 0; c < 4; ++c) {
        const long row = at.row + static_cast<long>(c / 2);
        const long column = at.column + static_cast<long>(c % 2);
        const Place* p = had[c] ? place(direction, row, column, time_s) : nullptr;
        if (p == nullptr) {
            all = false;
            continue;
        }
        const double s = share(directions_[direction].missing, row, column, time_s);
        all = all && s >= 1.0;
        corner[c] = p;
        weight[c] = at.weight[c] * s;
        in += weight[c];
        reference += weight[c] * p->spectrum.reference_m;
        corners_m += weight[c] * p->ground_m;
    }
    if (!(in > 0.0)) {
        return 0.0;
    }
    if (!all) {
        // The median and the ground beneath of those in, as they are in.
        reference /= in;
        corners_m /= in;
    }
    return updraught_of(
        [&](std::size_t k, double& re, double& im) {
            re = weight[0] * corner[0]->spectrum.re[k] + weight[1] * corner[1]->spectrum.re[k] +
                 weight[2] * corner[2]->spectrum.re[k] + weight[3] * corner[3]->spectrum.re[k];
            im = weight[0] * corner[0]->spectrum.im[k] + weight[1] * corner[1]->spectrum.im[k] +
                 weight[2] * corner[2]->spectrum.im[k] + weight[3] * corner[3]->spectrum.im[k];
        },
        [&](std::size_t i) {
            return weight[0] * corner[0]->spectrum.upwind[i] +
                   weight[1] * corner[1]->spectrum.upwind[i] +
                   weight[2] * corner[2]->spectrum.upwind[i] +
                   weight[3] * corner[3]->spectrum.upwind[i];
        },
        reference, corners_m, height_msl_m, speed, scorer);
}

} // namespace glideslope::world
