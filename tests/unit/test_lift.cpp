#include "as_started.hpp"
#include "harness.hpp"

#include "sim/aircraft.hpp"
#include "sim/test_pilot.hpp"
#include "sim/weather.hpp"

#include "world/lift.hpp"
#include "world/weather.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using glideslope::test::check;
using glideslope::world::Convection;
using glideslope::world::Enu;

namespace {

constexpr double pi = 3.14159265358979323846;

// Allen's example: his mean convective scales from Desert Rock, Nevada (his
// table 1), with which his figures 10 to 12 were drawn.
constexpr Convection allens{1401.0, 2.56};

// Queney's ridge: a bell, h0 a^2 / (a^2 + x^2).
double ridge(double h0, double a, double x) {
    return h0 * a * a / (a * a + x * x);
}

} // namespace

GLIDESLOPE_TEST(allens_updrafts_have_the_size_and_speed_his_paper_gives) {
    using glideslope::world::allen_mean_updraught;
    using glideslope::world::allen_radius;
    using glideslope::world::allen_updraught;

    // His worked example: 280 m up, an outer radius of 79.4 m.
    check(std::abs(allen_radius(allens, 280.0) - 79.4) < 0.05,
          "an updraft 280 m up in his example is 79.4 m across its outer radius");

    // His figure 5: the mean updraft is fastest, 0.45 w*, about a quarter of
    // the way up, and sinks above nine-tenths of the way.
    double fastest = 0.0;
    double fastest_at = 0.0;
    for (double f = 0.001; f < 1.0; f += 0.001) {
        const double w = allen_mean_updraught(allens, f * allens.depth_m);
        if (w > fastest) {
            fastest = w;
            fastest_at = f;
        }
    }
    check(
        std::abs(fastest / allens.velocity_mps - 0.45) < 0.01 &&
            std::abs(fastest_at - 0.25) < 0.03,
        "the mean updraft is fastest, 0.45 w*, about a quarter of the way up; it is " +
            std::to_string(fastest / allens.velocity_mps) + " w* at " +
            std::to_string(fastest_at));
    check(allen_mean_updraught(allens, 0.89 * allens.depth_m) > 0.0 &&
              allen_mean_updraught(allens, 0.92 * allens.depth_m) < 0.0,
          "the mean updraft sinks above nine-tenths of the way up");

    // His figure 10, as read from it: an updraft's speed at its centre at four
    // heights, and the sinking ring about it 0.8 of the way up, deepest about
    // 160 m out. Drawn without the sink between updrafts.
    const struct {
        double height_ratio;
        double distance_m;
        double speed_mps;
    } figure[] = {{0.2, 0.0, 2.73}, {0.4, 0.0, 2.42},    {0.6, 0.0, 1.68},
                  {0.8, 0.0, 0.65}, {0.8, 160.0, -0.11}, {0.2, 110.0, 0.0},
                  {0.4, 120.0, 0.0}};
    for (const auto& p : figure) {
        const double w = allen_updraught(allens, p.height_ratio * allens.depth_m,
                                         p.distance_m, 1.0, 0.0);
        check(std::abs(w - p.speed_mps) < 0.05,
              std::to_string(p.distance_m) + " m from an updraft's centre " +
                  std::to_string(p.height_ratio) +
                  " of the way up: " + std::to_string(w) +
                  " m/s, where his figure 10 has " + std::to_string(p.speed_mps));
    }
}

GLIDESLOPE_TEST(the_convective_layer_is_as_deep_as_a_warmer_parcel_rises) {
    using glideslope::world::convection;
    const double ground = 500.0;
    const double surface = 30.0;

    // Under the standard atmosphere's lapse, 6.5 C a kilometre, a parcel 1 C
    // warmer cooling at 9.8 C a kilometre is as cool as the air 1/3.3 km up.
    const auto standard = [&](double h) { return surface - 0.0065 * (h - ground); };
    const Convection shallow = convection(surface, ground, 3.0, standard);
    check(std::abs(shallow.depth_m - 1000.0 / 3.3) < 1e-6,
          "under the standard lapse the layer is 303 m deep; it is " +
              std::to_string(shallow.depth_m));
    check(std::abs(shallow.velocity_mps - 2.0 * std::cbrt(shallow.depth_m / 1500.0)) <
              1e-12,
          "its convective velocity grows with the cube root of its depth");

    // Air 2 C cooler than the parcel's adiabat up to 1,200 m, and warming at
    // 5 C a kilometre above: the parcel meets it 1,402.7 m up.
    const auto capped = [&](double h) {
        const double up = (h - ground) / 1000.0;
        const double top = surface - 2.0 - 9.8 * 1.2;
        return up <= 1.2 ? surface - 2.0 - 9.8 * up : top + 5.0 * (up - 1.2);
    };
    const Convection deep = convection(surface, ground, 3.0, capped);
    check(std::abs(deep.depth_m - 1000.0 * 20.76 / 14.8) < 1e-6,
          "under an inversion 1,200 m up the layer is 1,402.7 m deep; it is " +
              std::to_string(deep.depth_m));

    // A surface cooler than the air above has none; a wind over 25 kt stops the
    // thermals but not the layer; and none rises past 4 km.
    check(convection(
              surface, ground, 3.0,
              [&](double h) {
                  return surface + 2.0 + 0.0 * h;
              }).depth_m == 0.0,
          "a surface under warmer air has no convective layer");
    const Convection windy =
        convection(surface, ground, 26.0 * 1852.0 / 3600.0, capped);
    check(windy.velocity_mps == 0.0 && windy.depth_m == deep.depth_m,
          "a surface wind over 25 kt stops the thermals");
    const Convection unstable = convection(
        surface, ground, 3.0, [&](double h) { return surface - 0.02 * (h - ground); });
    check(unstable.depth_m == 4000.0, "no convective layer is deeper than 4 km");
    check(convection(
              surface, ground, 3.0,
              [&](double h) {
                  return surface - 0.0050 * (h - ground);
              }).velocity_mps == 0.0,
          "a layer under 300 m deep has no thermals");
}

GLIDESLOPE_TEST(
    each_thermal_in_its_prime_is_allens_updraft_and_between_them_the_air_sinks) {
    using glideslope::world::allen_radius;
    using glideslope::world::allen_updraught;
    using glideslope::world::environment_sink;
    using glideslope::world::thermal_in_cell;
    using glideslope::world::thermal_spacing_m;
    using glideslope::world::thermal_updraught;
    const std::uint64_t seed = 0x5eed;
    const double spacing = thermal_spacing_m(allens);
    check(std::abs(spacing - std::sqrt(allens.depth_m * 0.102 * std::cbrt(0.4) * 0.9 *
                                       allens.depth_m / 0.6)) < 1e-9,
          "one thermal to zi r2 / 0.6, r2 at 0.4 of the way up, as Allen counts them");

    // Every thermal in a block of cells at a moment, for finding which are
    // near a point.
    const auto thermals_about = [&](double east, double north, double time_s) {
        std::vector<glideslope::world::Thermal> out;
        for (int dr = -2; dr <= 2; ++dr) {
            for (int dc = -2; dc <= 2; ++dc) {
                out.push_back(thermal_in_cell(seed, allens, east + dc * spacing,
                                              north + dr * spacing, time_s));
            }
        }
        return out;
    };

    int primes = 0;
    int probes = 0;
    int between = 0;
    for (int cell = 0; cell < 200 && primes < 40; ++cell) {
        const double east = (cell % 20) * spacing + 0.5 * spacing;
        const double north = (cell / 20) * spacing + 0.5 * spacing;
        // A moment in the thermal's prime.
        double time_s = 0.0;
        glideslope::world::Thermal t;
        for (time_s = 0.0; time_s < 1200.0; time_s += 30.0) {
            t = thermal_in_cell(seed, allens, east, north, time_s);
            if (t.life == 1.0) {
                break;
            }
        }
        check(t.life == 1.0, "every thermal has a prime in its twenty minutes");
        check(t.gain >= 0.7 && t.gain <= 1.3,
              "a thermal is 0.7 to 1.3 times Allen's mean");
        const auto others = thermals_about(east, north, time_s);
        for (const double ratio : {0.1, 0.3, 0.5, 0.7, 0.85}) {
            const double z = ratio * allens.depth_m;
            const double reach = 2.0 * allen_radius(allens, z);
            const double sink = environment_sink(allens, z);
            for (double d = 0.0; d <= 3.0 * reach; d += reach / 8.0) {
                const Enu p{t.east + d * 0.6, t.north + d * 0.8, z};
                bool alone = true;
                for (const auto& o : others) {
                    const bool itself = o.east == t.east && o.north == t.north;
                    if (!itself && o.life > 0.0 &&
                        std::hypot(p.east - o.east, p.north - o.north) < reach) {
                        alone = false;
                    }
                }
                if (!alone) {
                    continue;
                }
                ++probes;
                const double w = thermal_updraught(seed, allens, p, time_s);
                const double expected = allen_updraught(allens, z, d, t.gain, sink);
                check(std::abs(w - expected) < 1e-12,
                      "at " + std::to_string(d) + " m from a thermal in its prime, " +
                          std::to_string(ratio) + " of the way up, Allen's updraft: " +
                          std::to_string(w) + " against " + std::to_string(expected));
                if (d >= reach) {
                    ++between;
                    check(std::abs(w - sink) < 1e-12 && sink < 0.0,
                          "beyond a thermal's reach the air sinks as Allen's sink");
                }
            }
        }
        ++primes;
    }
    check(primes == 40 && probes > 1000 && between > 200,
          "forty thermals were found in their prime, and probed about and between: " +
              std::to_string(primes) + ", " + std::to_string(probes) + ", " +
              std::to_string(between));

    // Over the whole pattern and a thermal's life, the air sinks about as much
    // as it rises.
    for (const double ratio : {0.2, 0.4, 0.6}) {
        const double z = ratio * allens.depth_m;
        double sum = 0.0;
        double rising = 0.0;
        int count = 0;
        for (double time_s = 0.0; time_s < 1200.0; time_s += 300.0) {
            for (double north = 0.0; north < 8.0 * spacing; north += 10.0) {
                for (double east = 0.0; east < 8.0 * spacing; east += 10.0) {
                    const double w =
                        thermal_updraught(seed, allens, {east, north, z}, time_s);
                    sum += w;
                    rising += std::max(0.0, w);
                    ++count;
                }
            }
        }
        check(std::abs(sum) < 0.15 * rising,
              "the air sinks about as much as it rises " + std::to_string(ratio) +
                  " of the way up: on average " + std::to_string(sum / count) +
                  " m/s, where the rising air alone is " +
                  std::to_string(rising / count));
    }
}

GLIDESLOPE_TEST(
    a_thermal_grows_lives_and_fades_and_the_next_rises_elsewhere_in_its_cell) {
    using glideslope::world::thermal_in_cell;
    using glideslope::world::thermal_updraught;
    const std::uint64_t seed = 42;
    const double east = 1234.0;
    const double north = -5678.0;
    glideslope::world::Thermal before = thermal_in_cell(seed, allens, east, north, 0.0);
    int generations = 0;
    double most_change = 0.0;
    for (double time_s = 1.0; time_s < 3.0 * 1200.0; time_s += 1.0) {
        const glideslope::world::Thermal now =
            thermal_in_cell(seed, allens, east, north, time_s);
        if (now.east != before.east || now.north != before.north) {
            ++generations;
            check(before.life < 1e-4 && now.life < 1e-4,
                  "a thermal is gone before the next rises in its cell");
        }
        most_change = std::max(most_change, std::abs(now.life - before.life));
        before = now;
    }
    check(generations == 3, "a cell has a thermal every twenty minutes: " +
                                std::to_string(generations) + " in an hour");
    check(most_change < 0.01, "a thermal grows and fades smoothly: " +
                                  std::to_string(most_change) + " a second at most");

    // The air changes smoothly with place and time.
    double most_step = 0.0;
    for (double x = 0.0; x < 3000.0; x += 1.0) {
        const Enu a{x, 0.3 * x, 400.0};
        const Enu b{x + 1.0, 0.3 * (x + 1.0), 400.0};
        most_step =
            std::max(most_step, std::abs(thermal_updraught(seed, allens, a, 600.0) -
                                         thermal_updraught(seed, allens, b, 600.0)));
    }
    check(most_step < 0.1, "the thermals' air changes by under 0.1 m/s a metre: " +
                               std::to_string(most_step));
}

// **Up through the top of the layer the air steps nothing.** Allen's mean
// updraught at the top is not nought but -0.1 w* (w* (z/zi)^(1/3) (1 - 1.1
// z/zi) at z = zi), and his model ends there: above the layer no thermals;
// and his ring of sinking air and the sink's share of it end 0.9 of the way
// up at all of themselves. So those are held from 0.9 up, the thermals fade
// to nothing over the layer's top tenth, and a flight whose
// height above the ground crosses the top - climbing, or over ground falling
// away beneath her - meets no step. Walked up in metre steps from 0.85 to 1.05
// of the layer's depth over every point 20 m apart across four cells, at a
// thermal's birth, its prime and its fading; the walk states its size and how
// much of it met air that moved.
GLIDESLOPE_TEST(up_through_the_top_of_the_convective_layer_the_thermals_air_steps_nothing) {
    using glideslope::world::thermal_spacing_m;
    using glideslope::world::thermal_updraught;
    const std::uint64_t seed = 7;
    const double spacing = thermal_spacing_m(allens);
    const double zi = allens.depth_m;
    constexpr double step_m = 1.0;
    constexpr double most_mps = 0.01; // a metre's; 0.0059 measured, a tenth of a metre 0.00059: no step left
    const int across = static_cast<int>(2.0 * spacing / 20.0);
    const int heights = static_cast<int>((0.2 * zi) / step_m);
    int walks = 0;
    int moving = 0;
    long steps = 0;
    double most_step = 0.0;
    for (const double time_s : {90.0, 600.0, 1110.0}) {
        for (int i = 0; i < across; ++i) {
            for (int j = 0; j < across; ++j) {
                const double east = i * 20.0;
                const double north = j * 20.0;
                double last = thermal_updraught(seed, allens, {east, north, 0.85 * zi}, time_s);
                bool moved = std::abs(last) > 0.01;
                for (int k = 1; k <= heights; ++k) {
                    const double z = 0.85 * zi + k * step_m;
                    const double w = thermal_updraught(seed, allens, {east, north, z}, time_s);
                    most_step = std::max(most_step, std::abs(w - last));
                    last = w;
                    ++steps;
                }
                ++walks;
                moving += moved ? 1 : 0;
            }
        }
    }
    // Allen's layer has cells 470 m wide, so 47 points across two of them, at
    // three moments: 6,627 walks; and 0.2 of its 1,401 m in metre steps, 280.
    constexpr int expected_walks = 6627;
    constexpr long expected_steps = 6627L * 280L;
    check(walks == expected_walks && steps == expected_steps,
          "every walk was made, every step of it: " + std::to_string(walks) + " walks of " +
              std::to_string(expected_walks) + ", " + std::to_string(steps) + " steps of " +
              std::to_string(expected_steps));
    check(moving > walks / 4,
          "the air 0.85 of the way up moved in most of the walks, so the top was crossed in "
          "air that had something to lose: " + std::to_string(moving) + " of " +
              std::to_string(walks));
    check(most_step < most_mps,
          "up through the layer's top the thermals' air changed by at most " +
              std::to_string(most_step) + " m/s in a metre, against " + std::to_string(most_mps));
}

GLIDESLOPE_TEST(a_ridge_in_stable_air_makes_the_mountain_waves_of_linear_theory) {
    using glideslope::world::terrain_updraught;
    // Linear theory's vertical wind over Queney's ridge, whose transform is
    // pi h0 a e^(-|k| a):
    //   w = -U h0 a [ int_0^l k e^(-ka) sin(kx + sqrt(l^2 - k^2) z) dk
    //               + int_l^inf k e^(-ka) e^(-sqrt(k^2 - l^2) z) sin(kx) dk ],
    // integrated here over k = l sin t and k = l cosh u, which keep the square
    // roots smooth. Where every wave is much longer than l, it is Queney's
    // hydrostatic solution.
    const auto simpson = [](const auto& f, double lo, double hi) {
        constexpr int n = 2000;
        const double step = (hi - lo) / n;
        double sum = f(lo) + f(hi);
        for (int i = 1; i < n; ++i) {
            sum += f(lo + i * step) * (i % 2 != 0 ? 4.0 : 2.0);
        }
        return sum * step / 3.0;
    };
    const auto linear = [&](double h0, double a, double speed, double l, double x,
                            double z) {
        const double top = 60.0 / a;
        const double waves = simpson(
            [&](double t) {
                const double k = l * std::sin(t);
                return k * std::exp(-k * a) * std::sin(k * x + l * std::cos(t) * z) *
                       l * std::cos(t);
            },
            0.0, pi / 2.0);
        const double dying = simpson(
            [&](double u) {
                const double k = l * std::cosh(u);
                return k * std::exp(-k * a) * std::exp(-l * std::sinh(u) * z) *
                       std::sin(k * x) * l * std::sinh(u);
            },
            0.0, std::acosh(top / l));
        return -speed * h0 * a * (waves + dying);
    };

    // A wide ridge, whose waves are all but hydrostatic - N a / U is 20 - and
    // a narrow one, where they are not: N a / U is 2.
    const struct {
        double h0;
        double a;
        double speed;
        double n;
    } ridges[] = {{50.0, 5000.0, 5.0, 0.02}, {100.0, 2000.0, 10.0, 0.01}};
    for (const auto& r : ridges) {
        double most = 0.0;
        double worst = 0.0;
        for (const double z : {2000.0, 3000.0, 4000.0, 6000.0}) {
            for (double x = -15000.0; x <= 15000.0; x += 1000.0) {
                const double w = terrain_updraught(
                    [&](double along) { return ridge(r.h0, r.a, x + along); }, z,
                    r.speed, r.n);
                const double expected = linear(r.h0, r.a, r.speed, r.n / r.speed, x, z);
                most = std::max(most, std::abs(expected));
                worst = std::max(worst, std::abs(w - expected));
            }
        }
        check(worst < 0.04 * most,
              "the waves over a ridge " + std::to_string(r.a) +
                  " m wide are linear theory's, within 4% of the strongest: at worst " +
                  std::to_string(worst) + " m/s off, the strongest " +
                  std::to_string(most));
    }
}

GLIDESLOPE_TEST(without_stability_the_wind_over_a_ridge_is_potential_flow) {
    using glideslope::world::terrain_updraught;
    const double h0 = 100.0;
    const double a = 1000.0;
    const double speed = 10.0;
    double most = 0.0;
    double worst_ground = 0.0;
    double worst_aloft = 0.0;
    for (double x = -5000.0; x <= 5000.0; x += 100.0) {
        const auto terrain = [&](double along) { return ridge(h0, a, x + along); };
        // At the ground, the terrain's slope.
        const double slope = -2.0 * h0 * a * a * x / std::pow(a * a + x * x, 2.0);
        const double ground = terrain_updraught(terrain, ridge(h0, a, x), speed, 0.0);
        most = std::max(most, std::abs(speed * slope));
        worst_ground = std::max(worst_ground, std::abs(ground - speed * slope));
        // Aloft: eta = h0 a (a + z) / (x^2 + (a + z)^2).
        for (const double z : {2000.0, 3000.0, 5000.0}) {
            const double b = a + z;
            const double expected =
                speed * -2.0 * h0 * a * b * x / std::pow(x * x + b * b, 2.0);
            worst_aloft = std::max(
                worst_aloft,
                std::abs(terrain_updraught(terrain, z, speed, 0.0) - expected));
        }
    }
    check(worst_ground < 0.02 * most,
          "at the ground the wind rises and falls with the ridge's slope: at worst " +
              std::to_string(worst_ground) + " m/s off, the most " +
              std::to_string(most));
    check(worst_aloft < 0.02 * most, "aloft it is potential flow's: at worst " +
                                         std::to_string(worst_aloft) + " m/s off");

    // Flat ground lifts nothing, and no wind lifts nothing.
    check(terrain_updraught([](double) { return 300.0; }, 1000.0, speed, 0.01) == 0.0,
          "flat ground makes no lift");
    check(terrain_updraught([&](double along) { return ridge(h0, a, along - 500.0); },
                            200.0, 0.5, 0.01) == 0.0,
          "a wind under 1 m/s makes no lift");
}

GLIDESLOPE_TEST(
    a_warm_afternoons_report_lifts_the_air_in_thermals_and_over_its_ridges) {
    namespace world = glideslope::world;
    world::WeatherReport report;
    report.surface.metar =
        world::parse_metar("KXYZ 182100Z 27008KT 9999 SKC 32/04 A3002");
    report.surface.latitude_deg = 35.0;
    report.surface.longitude_deg = -106.0;
    report.surface.elevation_m = 1600.0;
    report.air_seed = world::air_seed_of(report.surface.metar);
    // A forecast profile: warm and well mixed to 3 km above the station, then
    // stable, and a westerly strengthening with height.
    world::WindsAloft aloft;
    aloft.latitude_deg = 35.0;
    aloft.longitude_deg = -106.0;
    const struct {
        double pressure;
        double height;
        double temperature;
        double east;
    } levels[] = {{800.0, 2000.0, 25.0, 6.0},
                  {700.0, 3100.0, 14.2, 9.0},
                  {600.0, 4300.0, 8.0, 12.0},
                  {500.0, 5700.0, -2.0, 16.0},
                  {400.0, 7300.0, -14.0, 20.0}};
    for (const auto& l : levels) {
        world::AloftLevel level;
        level.pressure_hpa = l.pressure;
        level.height_m = l.height;
        level.temperature_c = l.temperature;
        level.wind_east_mps = l.east;
        aloft.levels.push_back(level);
    }
    report.aloft = aloft;

    const world::Lift lift = world::lift_of(report);

    // A parcel from 33 C at 1,600 m, cooling at 9.8 C a kilometre, meets the
    // forecast's air between its 700 and 600 hPa levels, where that cools
    // from 14.2 C at 3,100 m to 8.0 C at 4,300 m.
    const double top = (33.0 + 0.0098 * 1600.0 - 14.2 - 3100.0 * 6.2 / 1200.0) /
                       (0.0098 - 6.2 / 1200.0);
    check(std::abs(lift.convection.depth_m - (top - 1600.0)) < 1e-6,
          "the afternoon's convective layer reaches where the parcel meets the "
          "forecast's air: " +
              std::to_string(lift.convection.depth_m) + " m deep, against " +
              std::to_string(top - 1600.0));
    check(std::abs(lift.convection.velocity_mps -
                   2.0 * std::cbrt(lift.convection.depth_m / 1500.0)) < 1e-12,
          "its thermals are as strong as its depth makes them");
    // The waves' air: between 2,600 and 5,600 m, from 19.1 C to -1.3 C.
    const double low = 25.0 + (14.2 - 25.0) * 600.0 / 1100.0;
    const double high = 8.0 + (-2.0 - 8.0) * 1300.0 / 1400.0;
    const double n2 =
        9.80665 / (0.5 * (low + high) + 273.15) * ((high - low) / 3000.0 + 0.0098);
    check(
        std::abs(lift.buoyancy_frequency - std::sqrt(n2)) < 1e-12,
        "the waves' buoyancy frequency is from the lapse 1 to 4 km above the station");
    check(lift.drift_east_mps ==
              world::conditions_at(report, 1600.0 + 0.5 * lift.convection.depth_m)
                  .wind_east_mps,
          "the thermals drift with the wind halfway up their layer");

    // A ridge running north and south 9 km east of the station, 400 m high and
    // 2 km wide, in the westerly: over its windward slope the air rises, in
    // its lee it sinks, and with the thermals that is all the air does.
    constexpr double metres_per_degree = 111319.49;
    const double cosine = std::cos(35.0 * pi / 180.0);
    const double crest = -106.0 + 9000.0 / (metres_per_degree * cosine);
    const world::GroundAt ground = [&](double, double lon) {
        return 1600.0 +
               ridge(400.0, 2000.0, (lon - crest) * metres_per_degree * cosine);
    };
    const double wind = world::conditions_at(report, 2600.0).wind_east_mps;
    for (const double x : {-1500.0, -700.0, 700.0, 1500.0}) {
        const double lat = 35.0;
        const double lon = crest + x / (metres_per_degree * cosine);
        const double height = ground(lat, lon) + 150.0;
        const double time_s = 1800.0;
        const glideslope::sim::Conditions c = world::with_air_motion(
            report, lift, ground, world::conditions_at(report, height), lat, lon,
            height, time_s);
        const double lifted = world::terrain_updraught(
            [&](double along) {
                return ground(lat, lon + along / (metres_per_degree * cosine));
            },
            height, wind, lift.scorer);
        const Enu drifted{(lon + 106.0) * metres_per_degree * cosine -
                              lift.drift_east_mps * time_s,
                          -lift.drift_north_mps * time_s, 150.0};
        const double rising =
            world::thermal_updraught(report.air_seed, lift.convection, drifted, time_s);
        check(std::abs(-c.wind_down_mps - (lifted + rising)) < 1e-9,
              "over the ridge the air rises with its thermals and the ridge's lift");
        check(x < 0.0 ? lifted > 0.25 : lifted < -0.25,
              std::to_string(x) + " m from the crest, 150 m up, the ridge's air " +
                  (x < 0.0 ? "rises" : "sinks") + ": " + std::to_string(lifted) +
                  " m/s");
    }
}

namespace {

// The weather it wraps, with its air neither rising nor sinking.
class StillAir : public glideslope::sim::Weather {
public:
    explicit StillAir(std::shared_ptr<glideslope::sim::Weather> weather)
        : weather_(std::move(weather)) {}
    glideslope::sim::Conditions at(double latitude_deg, double longitude_deg,
                                   double height_m, double time_s) override {
        glideslope::sim::Conditions c =
            weather_->at(latitude_deg, longitude_deg, height_m, time_s);
        c.wind_down_mps = 0.0;
        return c;
    }

private:
    std::shared_ptr<glideslope::sim::Weather> weather_;
};

} // namespace

GLIDESLOPE_TEST(
    an_aircraft_circling_in_a_thermal_climbs_by_as_much_as_the_model_lifts_it) {
    namespace world = glideslope::world;
    namespace sim = glideslope::sim;
    // A hot, calm afternoon by the sea under a layer mixed nearly dry-
    // adiabatically to 4 km: the deepest the model makes, its thermals the
    // widest, a C172's circle well inside one.
    world::WeatherReport report;
    report.surface.metar =
        world::parse_metar("KXYZ 181900Z 00000KT 9999 SKC 35/00 A2992");
    report.surface.latitude_deg = 35.0;
    report.surface.longitude_deg = -106.0;
    report.surface.elevation_m = 0.0;
    report.air_seed = world::air_seed_of(report.surface.metar);
    world::WindsAloft aloft;
    aloft.latitude_deg = 35.0;
    aloft.longitude_deg = -106.0;
    const struct {
        double pressure;
        double height;
        double temperature;
    } levels[] = {{1000.0, 100.0, 34.0},  {850.0, 1500.0, 20.5},
                  {700.0, 3100.0, 5.0},   {600.0, 4300.0, -6.5},
                  {500.0, 5700.0, -15.0}, {400.0, 7300.0, -28.0}};
    for (const auto& l : levels) {
        world::AloftLevel level;
        level.pressure_hpa = l.pressure;
        level.height_m = l.height;
        level.temperature_c = l.temperature;
        aloft.levels.push_back(level);
    }
    report.aloft = aloft;
    const world::Lift lift = world::lift_of(report);
    const Convection& layer = lift.convection;
    check(layer.depth_m == 4000.0 && layer.velocity_mps > 2.5,
          "the afternoon's layer is 4 km deep, its thermals strong: " +
              std::to_string(layer.depth_m) + " m, " +
              std::to_string(layer.velocity_mps) + " m/s");

    // A thermal in its prime for the whole flight.
    const double spacing = world::thermal_spacing_m(layer);
    const double flight_s = 180.0;
    world::Thermal thermal;
    for (int cell = 0; cell < 100; ++cell) {
        const double east = (cell % 10 + 0.5) * spacing;
        const double north = (cell / 10 + 0.5) * spacing;
        const world::Thermal first =
            world::thermal_in_cell(report.air_seed, layer, east, north, 0.0);
        const world::Thermal last =
            world::thermal_in_cell(report.air_seed, layer, east, north, flight_s);
        if (first.life == 1.0 && last.life == 1.0 && first.east == last.east) {
            thermal = first;
            break;
        }
    }
    check(thermal.life == 1.0, "a thermal is found in its prime for three minutes");

    // Gliding at 65 KCAS in a 45-degree bank, from 0.45 of the way up the
    // layer, from a place: each step after the first minute, where the
    // aircraft is, how fast it climbs, and the model's updraught there.
    constexpr double metres_per_degree = 111319.49;
    const double cosine = std::cos(35.0 * pi / 180.0);
    struct Sample {
        double east;
        double north;
        double height;
        double climb;
        double updraught;
    };
    const auto fly = [&](double east, double north, bool rising) {
        auto reported = std::make_shared<world::ReportedWeather>(report, nullptr, 0.0);
        sim::InitialConditions ic;
        ic.latitude_deg = 35.0 + north / metres_per_degree;
        ic.longitude_deg = -106.0 + east / (metres_per_degree * cosine);
        ic.altitude_ft = 0.45 * layer.depth_m / 0.3048;
        ic.airspeed_kts = 65.0;
        ic.engine_running = false;
        sim::Aircraft a(GLIDESLOPE_TEST_DATA_DIR, "c172p");
        if (rising) {
            a.set_weather(reported);
        } else {
            a.set_weather(std::make_shared<StillAir>(reported));
        }
        a.initialize(ic);
        sim::TestPilot pilot(a);
        sim::Controls c = glideslope::test::controls_as_started(a);
        c.mixture = 0.0;
        std::vector<Sample> out;
        for (int i = 0; i < static_cast<int>(flight_s) * 120; ++i) {
            c.elevator = pilot.pitch_to(pilot.pitch_for_speed(65.0));
            c.aileron = pilot.roll_to(45.0);
            c.rudder = pilot.coordinate();
            a.set_controls(c);
            a.step();
            if (i >= 60 * 120) {
                Sample p;
                p.east = (a.property("position/long-gc-deg") + 106.0) *
                         metres_per_degree * cosine;
                p.north =
                    (a.property("position/lat-geod-deg") - 35.0) * metres_per_degree;
                p.height = a.property("position/geod-alt-ft") * 0.3048;
                p.climb = a.property("velocities/h-dot-fps") * 0.3048;
                p.updraught = world::thermal_updraught(
                    report.air_seed, layer, {p.east, p.north, p.height},
                    a.property("simulation/sim-time-sec"));
                out.push_back(p);
            }
        }
        return out;
    };
    const auto mean = [](const std::vector<Sample>& v, double Sample::* field) {
        double sum = 0.0;
        for (const Sample& p : v) {
            sum += p.*field;
        }
        return sum / static_cast<double>(v.size());
    };

    // In still air, to find where the circle is from where it starts, and how
    // fast the aircraft sinks at each height - thinner air, higher up, makes it
    // fly faster and sink faster - as a straight line fitted through it.
    const std::vector<Sample> still = fly(0.0, 0.0, false);
    const double still_east = mean(still, &Sample::east);
    const double still_north = mean(still, &Sample::north);
    const double h0 = mean(still, &Sample::height);
    const double c0 = mean(still, &Sample::climb);
    double hh = 0.0;
    double hc = 0.0;
    for (const Sample& p : still) {
        hh += (p.height - h0) * (p.height - h0);
        hc += (p.height - h0) * (p.climb - c0);
    }
    const double per_metre = hc / hh;

    // Then round the thermal: each moment it should climb as it would in still
    // air at that height, and as fast again as the air rises there.
    const std::vector<Sample> lifted =
        fly(thermal.east - still_east, thermal.north - still_north, true);
    double expected = 0.0;
    for (const Sample& p : lifted) {
        expected += c0 + per_metre * (p.height - h0) + p.updraught;
    }
    expected /= static_cast<double>(lifted.size());
    const double climb = mean(lifted, &Sample::climb);
    const double updraught = mean(lifted, &Sample::updraught);
    check(std::hypot(mean(lifted, &Sample::east) - thermal.east,
                     mean(lifted, &Sample::north) - thermal.north) < 30.0,
          "the aircraft circles round the thermal's centre");
    check(updraught > 1.0, "the thermal raises the air it circles in by over 1 m/s: " +
                               std::to_string(updraught) + " m/s");
    check(std::abs(climb - expected) < 0.02 * updraught,
          "round the thermal it climbs at " + std::to_string(climb) +
              " m/s, where its still-air sink and the model's updraught make " +
              std::to_string(expected) + " m/s; the updraught is " +
              std::to_string(updraught) + " m/s");
}

namespace {

// Hills inland of a coast: 200 m about a mean of 250, in ridges a few
// kilometres apart, falling to the sea, at nought, over the 2 km to a coast
// 9 km east.
double hills(double latitude_deg, double longitude_deg) {
    const double north = (latitude_deg + 33.45) * 111319.49;
    const double east = (longitude_deg - 151.3) * 111319.49 * std::cos(33.45 * pi / 180.0);
    const double inland = std::clamp((9000.0 - east) / 2000.0, 0.0, 1.0);
    const double bell = (east - 3000.0) / 2000.0;
    return inland * inland * (3.0 - 2.0 * inland) *
           std::max(0.0, 250.0 + 200.0 * std::sin(east / 1800.0) * std::cos(north / 2600.0) +
                             150.0 * std::exp(-bell * bell));
}

// A 40 kt wind from 250 degrees - towards 070 - and stable air.
const double wind_north = 20.6 * std::cos(70.0 * pi / 180.0);
const double wind_east = 20.6 * std::sin(70.0 * pi / 180.0);
constexpr double stability = 0.01;

// The exact lift over the hills at a place, as with_air_motion makes it
// without a lattice.
double exact_lift(double lat, double lon, double height) {
    const double speed = std::hypot(wind_north, wind_east);
    const double cosine = std::cos(lat * pi / 180.0);
    return glideslope::world::terrain_updraught(
        [&](double along) {
            return hills(lat + wind_north / speed * along / 111319.49,
                         lon + wind_east / speed * along / (111319.49 * cosine));
        },
        height, speed, stability);
}

} // namespace

GLIDESLOPE_TEST(the_ground_lifts_lattice_is_its_exact_lift_at_each_of_its_places) {
    using glideslope::world::ground_lift_lattice_deg;
    glideslope::world::GroundLift lattice(hills);
    const auto row0 = static_cast<long>(std::floor(-33.47 / ground_lift_lattice_deg));
    const auto column0 = static_cast<long>(std::floor(151.29 / ground_lift_lattice_deg));
    int compared = 0;
    int same = 0;
    for (long r = 0; r < 8; ++r) {
        for (long c = 0; c < 16; ++c) {
            const double lat = static_cast<double>(row0 + r) * ground_lift_lattice_deg;
            const double lon = static_cast<double>(column0 + c) * ground_lift_lattice_deg;
            for (const double above : {30.0, 150.0, 600.0, 2500.0}) {
                const double height = hills(lat, lon) + above;
                const double cheap =
                    lattice.updraught(lat, lon, height, wind_north, wind_east, stability, 0.0);
                const double exact = exact_lift(lat, lon, height);
                // Not to the last bit: a place's latitude over the lattice's
                // spacing may fall a bit short of its row, and the place
                // beside it is given a share as small.
                check(std::abs(cheap - exact) < 1e-9,
                      "at a place of the lattice its lift is the exact lift: " +
                          std::to_string(cheap) + " against " + std::to_string(exact) +
                          " m/s");
                same += std::abs(cheap - exact) < 1e-9 ? 1 : 0;
                ++compared;
            }
        }
    }
    check(compared == 8 * 16 * 4 && same == compared,
          "every place and height was compared, " + std::to_string(compared) + ", and " +
              std::to_string(same) + " were the same to 1e-9 m/s");
}

GLIDESLOPE_TEST(between_its_places_the_ground_lifts_lattice_is_within_3_percent_of_the_strongest_lift) {
    glideslope::world::GroundLift lattice(hills);
    double most = 0.0;
    double worst = 0.0;
    double worst_lat = 0.0;
    double worst_lon = 0.0;
    double worst_above = 0.0;
    int compared = 0;
    // Every 74 m north and 100 m east across the hills, from 12 km inland to
    // the sea, at each height from 30 m above the ground to 2,500 m.
    for (int i = 0; i < 60; ++i) {
        const double lat = -33.47 + 74.0 * i / 111319.49;
        for (int j = 0; j < 210; ++j) {
            const double lon = 151.17 + 0.0011 * j;
            for (const double above : {30.0, 150.0, 600.0, 2500.0}) {
                const double height = hills(lat, lon) + above;
                const double cheap =
                    lattice.updraught(lat, lon, height, wind_north, wind_east, stability, 0.0);
                const double exact = exact_lift(lat, lon, height);
                most = std::max(most, std::abs(exact));
                if (std::abs(cheap - exact) > worst) {
                    worst = std::abs(cheap - exact);
                    worst_lat = lat;
                    worst_lon = lon;
                    worst_above = above;
                }
                ++compared;
            }
        }
    }
    std::printf("the lattice's lift over %d places: at worst %.4f m/s off at %.5f, %.5f, "
                "%.0f m up, the strongest %.3f m/s; %zu transforms made\n",
                compared, worst, worst_lat, worst_lon, worst_above, most,
                lattice.transforms_made());
    check(compared == 60 * 210 * 4, "every place and height was compared");
    check(most > 2.0, "the hills lift the air strongly: the strongest " + std::to_string(most));
    check(worst < 0.03 * most, "between its places the lattice is within 3% of the "
                              "strongest lift: at worst " +
                                  std::to_string(worst) + " m/s off");
}

GLIDESLOPE_TEST(the_ground_lifts_lattice_is_the_same_whatever_was_made_before) {
    using glideslope::world::GroundLift;
    using glideslope::world::ground_lift_lattice_deg;
    std::vector<std::pair<double, double>> places;
    for (int i = 0; i < 200; ++i) {
        places.emplace_back(-33.47 + 0.00013 * i, 151.20 + 0.00071 * i);
    }
    GroundLift forward(hills);
    GroundLift backward(hills);
    std::vector<double> ahead;
    for (const auto& [lat, lon] : places) {
        ahead.push_back(forward.updraught(lat, lon, hills(lat, lon) + 100.0, wind_north,
                                          wind_east, stability, 0.0));
    }
    std::size_t same = 0;
    for (std::size_t i = places.size(); i-- > 0;) {
        const auto [lat, lon] = places[i];
        same += backward.updraught(lat, lon, hills(lat, lon) + 100.0, wind_north, wind_east,
                                   stability, 0.0) == ahead[i]
                    ? 1u
                    : 0u;
    }
    check(same == places.size(), "flown backwards the lattice's lift is the same at " +
                                     std::to_string(same) + " of " +
                                     std::to_string(places.size()) + " places");

    // Once more transforms are wanted than are kept, all are let go, and made
    // again the same.
    const auto [lat0, lon0] = places[0];
    std::size_t wanted = 0;
    for (long r = 0; forward.transforms_made() <= GroundLift::most_kept + 8; ++r) {
        const double lat = -33.0 + static_cast<double>(r) * ground_lift_lattice_deg;
        forward.updraught(lat, 151.0, 500.0, wind_north, wind_east, stability, 0.0);
        ++wanted;
    }
    const std::size_t before = forward.transforms_made();
    const double again = forward.updraught(lat0, lon0, hills(lat0, lon0) + 100.0, wind_north,
                                           wind_east, stability, 0.0);
    check(forward.transforms_made() > before,
          "the first place's transforms had been let go, and were made again");
    check(again == ahead[0], "made again, the lift is the same: " + std::to_string(again) +
                                 " against " + std::to_string(ahead[0]) + " after " +
                                 std::to_string(wanted) + " places");
}

GLIDESLOPE_TEST(a_minutes_flight_over_hills_makes_two_of_the_ground_lifts_transforms_a_cell) {
    using glideslope::world::ground_lift_lattice_deg;
    glideslope::world::GroundLift lattice(hills);
    // Sixty seconds at 60 m/s, north-east across the hills, 120 steps a
    // second, each flown three times as a predicting client flies it again.
    constexpr int steps = 60 * 120;
    const double cosine = std::cos(33.45 * pi / 180.0);
    std::size_t cells = 0;
    long last_row = 0;
    long last_column = 0;
    const auto start = std::chrono::steady_clock::now();
    for (int s = 0; s < steps; ++s) {
        const double travelled = 60.0 * s / 120.0;
        const double lat = -33.47 + travelled * std::sqrt(0.5) / 111319.49;
        const double lon = 151.22 + travelled * std::sqrt(0.5) / (111319.49 * cosine);
        const auto row = static_cast<long>(std::floor(lat / ground_lift_lattice_deg));
        const auto column = static_cast<long>(std::floor(lon / ground_lift_lattice_deg));
        if (s == 0 || row != last_row || column != last_column) {
            ++cells;
            last_row = row;
            last_column = column;
        }
        for (int again = 0; again < 3; ++again) {
            lattice.updraught(lat, lon, hills(lat, lon) + 300.0, wind_north, wind_east,
                              stability, 0.0);
        }
    }
    const double lattice_s =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    const auto exact_start = std::chrono::steady_clock::now();
    double sum = 0.0;
    for (int s = 0; s < 120; ++s) {
        const double lat = -33.47 + s * 0.5 / 111319.49;
        sum += exact_lift(lat, 151.22, 600.0);
    }
    const double exact_s =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - exact_start).count();
    std::printf("a minute's flight over the hills, each step three times: %zu cells, %zu "
                "transforms, %.1f us a step flown; the exact lift %.1f us a step (%.3f)\n",
                cells, lattice.transforms_made(), 1e6 * lattice_s / (3.0 * steps),
                1e6 * exact_s / 120.0, sum / 120.0);
    // Each cell entered wants at most the two places ahead of it that the
    // last did not; the first, four.
    check(cells > 20 && lattice.transforms_made() <= 4 + 2 * (cells - 1),
          "each cell entered made at most two transforms: " +
              std::to_string(lattice.transforms_made()) + " for " + std::to_string(cells) +
              " cells");
}

GLIDESLOPE_TEST(a_place_whose_ground_is_not_had_lifts_nothing_is_not_kept_and_lifts_once_it_is_had) {
    using glideslope::world::GroundLift;
    using glideslope::world::GroundNotHad;
    // The ground east of 151.25 not had - a tile being fetched - and then
    // had; and the same with a fetch that failed.
    for (const bool failed : {false, true}) {
        bool had = false;
        int asked_while_not = 0;
        GroundLift lattice([&](double lat, double lon) {
            if (!had && lon > 151.25) {
                ++asked_while_not;
                if (failed) {
                    throw std::runtime_error("the tile's fetch failed");
                }
                throw GroundNotHad("the tile is being fetched");
            }
            return hills(lat, lon);
        });
        GroundLift whole(hills);
        const double lat = -33.4512;
        const double lon = 151.2301;
        const double height = hills(lat, lon) + 150.0;
        const std::string why = failed ? "a fetch that failed" : "a tile being fetched";
        check(lattice.updraught(lat, lon, height, wind_north, wind_east, stability, 0.0) == 0.0,
              "with " + why + " the place lifts nothing");
        check(lattice.transforms_made() == 0 && lattice.not_had() > 0 && asked_while_not > 0,
              "and nothing is kept: " + std::to_string(lattice.transforms_made()) +
                  " transforms made, " + std::to_string(lattice.not_had()) + " not had");
        check(lattice.updraught(lat, lon, height, wind_north, wind_east, stability, 0.0) == 0.0,
              "asked again before it is had, it still lifts nothing");
        had = true;
        check(lattice.updraught(lat, lon, height, wind_north, wind_east, stability, 0.0) == 0.0,
              "had, a step flown again from before meets nothing, as it did");
        const double now = lattice.updraught(lat, lon, height, wind_north, wind_east, stability,
                                             glideslope::world::ground_arrives_over_s);
        const double always = whole.updraught(lat, lon, height, wind_north, wind_east, stability, 0.0);
        check(now == always && std::abs(now) > 0.05,
              "had, after " + why + ", it lifts as a lattice that always had it: " +
                  std::to_string(now) + " against " + std::to_string(always) + " m/s");
    }
}

// **Built, not hoped for**: the tile arrives at a step of the flight that the
// test names, with the aircraft where it lifts and where it does not, or
// never, and she flies into its edge.
GLIDESLOPE_TEST(ground_arriving_in_flight_comes_in_over_seconds_and_steps_the_wind_no_more_than_flight_does) {
    using glideslope::world::GroundLift;
    using glideslope::world::GroundNotHad;
    using glideslope::world::ground_arrives_over_s;
    constexpr double never = 1e9;
    constexpr double latitude = -33.43; // on the hills' side, north and south
    constexpr double bound_mps = 0.05; // server_stations.cmake's
    constexpr double otherwise_m = 6.0;
    struct Case {
        const char* name;
        double north, east; // the wind
        double edge_deg;
        double arrives_s;
    };
    // A minute at 60 m/s east from 151.22 ends at 151.2588. A tile's edge is
    // on the lattice, as every DEM tile's is, or between its places.
    const Case cases[] = {
        {"a tile within the wind's reach", wind_north, wind_east, 151.25, 20.0},
        {"a tile she is over", wind_north, wind_east, 151.23, 30.0},
        {"a tile she is over, the wind along its edge", 20.6, 0.0, 151.23, 30.0},
        {"a tile that never comes, the wind along its edge", 20.6, 0.0, 151.24, never},
        {"a tile that never comes, its edge on the lattice", 20.6, 0.0, 151.2375, never},
        {"no tile missing", wind_north, wind_east, 152.5, never},
    };
    std::size_t flown = 0;
    for (const Case& c : cases) {
        double now_s = 0.0;
        bool arrived = false;
        const auto ground = [&](double lat, double lon) {
            if (!arrived && lon >= c.edge_deg) {
                throw GroundNotHad("the tile is being fetched");
            }
            return hills(lat, lon);
        };
        GroundLift lattice(ground);
        GroundLift whole(hills);
        const double cosine = std::cos(33.45 * pi / 180.0);
        const auto lift = [&](GroundLift& g, int step) {
            const double t = step / 120.0;
            const double lon = 151.22 + 60.0 * t / (111319.49 * cosine);
            return g.updraught(latitude, lon, 700.0, c.north, c.east, stability, t);
        };
        const auto under = [&](GroundLift& g, int step) {
            const double t = step / 120.0;
            const double lon = 151.22 + 60.0 * t / (111319.49 * cosine);
            return g.beneath(latitude, lon, otherwise_m, t);
        };
        double worst = 0.0;
        double worst_whole = 0.0;
        double worst_under = 0.0;
        double worst_under_whole = 0.0;
        double most_missed = 0.0;
        std::size_t same_after = 0;
        std::size_t after = 0;
        std::size_t again_same = 0;
        std::vector<double> met;
        std::vector<double> stood;
        for (int step = 0; step < 60 * 120; ++step) {
            now_s = step / 120.0;
            if (!arrived && now_s >= c.arrives_s) {
                arrived = true;
                // The last quarter second flown again, as a client does.
                for (int back = step - 30; back < step; ++back) {
                    again_same += lift(lattice, back) == met[static_cast<std::size_t>(back)] &&
                                          under(lattice, back) ==
                                              stood[static_cast<std::size_t>(back)]
                                      ? 1u
                                      : 0u;
                }
            }
            const double w = lift(lattice, step);
            const double u = under(lattice, step);
            const double all = lift(whole, step);
            const double all_under = under(whole, step);
            if (step > 0) {
                worst = std::max(worst, std::abs(w - met.back()));
                worst_under = std::max(worst_under, std::abs(u - stood.back()));
                worst_whole = std::max(worst_whole, std::abs(all - lift(whole, step - 1)));
                worst_under_whole =
                    std::max(worst_under_whole, std::abs(all_under - under(whole, step - 1)));
            }
            most_missed = std::max(most_missed, std::abs(all - w));
            if (arrived ? now_s >= c.arrives_s + ground_arrives_over_s + 0.02
                        : c.edge_deg > 152.0) {
                ++after;
                same_after += w == all && u == all_under ? 1u : 0u;
            }
            met.push_back(w);
            stood.push_back(u);
            ++flown;
        }
        std::printf("%s: the lift at most %.4f m/s off, stepping at most %.5f m/s (%.5f always "
                    "had), the ground beneath at most %.3f m (%.3f)\n",
                    c.name, most_missed, worst, worst_whole, worst_under, worst_under_whole);
        const std::string name = c.name;
        check(worst <= bound_mps, name + ": the lift stepped " + std::to_string(worst) + " m/s");
        // 600 m over five seconds is 1 m a step, and over a cell flown across
        // in 3.2 s, 1.6 m.
        check(worst_under <= 2.0,
              name + ": the ground beneath stepped " + std::to_string(worst_under) + " m");
        check(c.edge_deg > 152.0 || most_missed > 2.0 * bound_mps,
              name + ": the missing lift, " + std::to_string(most_missed) +
                  " m/s, would not show a step: this tests nothing");
        check(same_after == after && (c.arrives_s == never || after > 1000),
              name + ": once in, the same to the last bit at " + std::to_string(same_after) +
                  " of " + std::to_string(after) + " steps");
        check(c.arrives_s == never || again_same == 30,
              name + ": " + std::to_string(again_same) +
                  " of 30 steps flown again as it arrived met what they had");
    }
    check(flown == 6u * 7200u, "six flights of 7,200 steps, " + std::to_string(flown));
}

// **Thermals rise only from land.** A coast running north and south through
// the pattern's origin, the sea east of it, and the wind carrying the
// thermals 3 m/s out to sea. Over every point 20 m apart in a block of air
// three cells square, at heights from a tenth to nine tenths of the layer,
// every five minutes for an hour:
// - **far out at sea** - farther than a thermal is carried in its life, and
//   than its cell reaches - the air neither rises nor sinks: exactly none;
// - **far inland** it is the thermals' air without the coast, exactly;
// - **between them**, out to sea, thermals that rose from the coast are
//   carried on, and some air rises;
// and walking across the coast in metre steps, and standing over it a second
// at a time, the air steps no more than the thermals' own bound
// (a_thermal_grows_lives_and_fades...): the sink between thermals eases out
// to sea with them.
GLIDESLOPE_TEST(thermals_rise_only_from_land_and_across_the_coast_the_air_steps_nothing) {
    using glideslope::world::thermal_spacing_m;
    using glideslope::world::thermal_updraught;
    const std::uint64_t seed = 0xc0a57;
    const double spacing = thermal_spacing_m(allens);
    constexpr double drift = 3.0;
    constexpr double life_s = 1200.0;
    glideslope::world::ThermalFeet feet;
    feet.land = [](double east_m, double) { return east_m < 0.0; };
    feet.drift_east_mps = drift;
    // Where the pattern is, over a place `east` metres from the coast, at a time.
    const auto at = [&](double east, double north, double z, double time_s) {
        return Enu{east - drift * time_s, north, z};
    };
    const double carried = drift * life_s + 2.0 * spacing;
    const double block = 3.0 * spacing;
    int at_sea = 0;
    int inland = 0;
    int between = 0;
    int rising_between = 0;
    double most_at_sea = 0.0;
    double most_inland = 0.0;
    for (double time_s = 0.0; time_s <= 3600.0; time_s += 300.0) {
        for (const double ratio : {0.1, 0.3, 0.5, 0.7, 0.9}) {
            const double z = ratio * allens.depth_m;
            for (double north = 0.0; north < block; north += 20.0) {
                for (double e = 0.0; e < block; e += 20.0) {
                    const Enu sea = at(carried + 100.0 + e, north, z, time_s);
                    most_at_sea = std::max(
                        most_at_sea, std::abs(thermal_updraught(seed, allens, sea, time_s, feet)));
                    ++at_sea;
                    const Enu land = at(-2.0 * spacing - 100.0 - e, north, z, time_s);
                    most_inland = std::max(
                        most_inland,
                        std::abs(thermal_updraught(seed, allens, land, time_s, feet) -
                                 thermal_updraught(seed, allens, land, time_s)));
                    ++inland;
                    const Enu off = at(200.0 + e, north, z, time_s);
                    rising_between +=
                        thermal_updraught(seed, allens, off, time_s, feet) > 0.5 ? 1 : 0;
                    ++between;
                }
            }
        }
    }
    // 13 moments, 5 heights, and a block 3 cells square in 20 m steps.
    const int across = static_cast<int>(std::ceil(block / 20.0));
    const int expected = 13 * 5 * across * across;
    check(at_sea == expected && inland == expected && between == expected,
          "every point of each block was asked of: " + std::to_string(at_sea) + ", " +
              std::to_string(inland) + " and " + std::to_string(between) + " of " +
              std::to_string(expected));
    check(most_at_sea == 0.0, "far out at sea the air neither rises nor sinks: at most " +
                                  std::to_string(most_at_sea) + " m/s");
    check(most_inland == 0.0, "far inland it is the thermals' air without the coast: " +
                                  std::to_string(most_inland) + " m/s apart at most");
    check(rising_between > expected / 100,
          "just out to sea thermals carried off the coast still rise: " +
              std::to_string(rising_between) + " points over 0.5 m/s");

    // Across the coast, a metre at a time, and over it a second at a time.
    double most_step = 0.0;
    long steps = 0;
    for (const double time_s : {300.0, 900.0, 1500.0}) {
        for (const double north : {0.0, 0.37 * spacing, 1.61 * spacing}) {
            const double z = 0.4 * allens.depth_m;
            double last = thermal_updraught(seed, allens, at(-carried, north, z, time_s),
                                            time_s, feet);
            for (double e = -carried + 1.0; e <= carried; e += 1.0) {
                const double w =
                    thermal_updraught(seed, allens, at(e, north, z, time_s), time_s, feet);
                most_step = std::max(most_step, std::abs(w - last));
                last = w;
                ++steps;
            }
        }
    }
    // Over it a second at a time, with no drift, so that what changes is the
    // thermals' lives and the sink's easing alone - the coast through a cell,
    // so that one generation of its thermals rises from land and the next
    // may not: held to the same walk with no coast, whose air changes only
    // with the lives. Every point 0.1 of a cell apart over four cells across
    // the coast and three along it, for a thermal's whole life and more.
    glideslope::world::ThermalFeet still;
    const double coast = 0.37 * spacing;
    still.land = [coast](double east_m, double) { return east_m < coast; };
    double most_tick = 0.0;
    double most_tick_plain = 0.0;
    long ticks = 0;
    for (int i = -20; i <= 20; ++i) {
        for (int j = 0; j <= 30; ++j) {
            const Enu p{0.1 * i * spacing, 0.1 * j * spacing, 0.4 * allens.depth_m};
            double last = thermal_updraught(seed, allens, p, 0.0, still);
            double last_plain = thermal_updraught(seed, allens, p, 0.0);
            for (double time_s = 1.0; time_s <= 1500.0; time_s += 1.0) {
                const double w = thermal_updraught(seed, allens, p, time_s, still);
                const double plain = thermal_updraught(seed, allens, p, time_s);
                most_tick = std::max(most_tick, std::abs(w - last));
                most_tick_plain = std::max(most_tick_plain, std::abs(plain - last_plain));
                last = w;
                last_plain = plain;
                ++ticks;
            }
        }
    }
    // The rule the second-by-second walk is for: a cell across the coast
    // whose thermal rose from land in one generation and from the sea in the
    // next, or the other way, within the walk.
    int turns = 0;
    for (int column = -2; column <= 1; ++column) {
        for (int row = 0; row <= 2; ++row) {
            const double east = (column + 0.5) * spacing;
            const double north = (row + 0.5) * spacing;
            glideslope::world::Thermal last =
                glideslope::world::thermal_in_cell(seed, allens, east, north, 0.0);
            for (double time_s = 1.0; time_s <= 1500.0; time_s += 1.0) {
                const glideslope::world::Thermal t =
                    glideslope::world::thermal_in_cell(seed, allens, east, north, time_s);
                if (t.born_s != last.born_s && (t.east < coast) != (last.east < coast)) {
                    ++turns;
                }
                last = t;
            }
        }
    }
    check(turns > 0, "within the walk a cell's thermals turned from land to sea or back: " +
                         std::to_string(turns));
    std::printf("  at sea %.3g m/s at most; inland %.3g apart; %d of %d just offshore over "
                "0.5 m/s; across the coast %.4f m/s a metre; %.4f a second (%.4f with no "
                "coast); %d turns of a cell between land and sea\n",
                most_at_sea, most_inland, rising_between, expected, most_step, most_tick,
                most_tick_plain, turns);
    const auto per_walk = static_cast<long>(std::floor(2.0 * carried));
    check(steps == 3L * 3L * per_walk && ticks == 41L * 31L * 1500L,
          "the walks were walked: " + std::to_string(steps) + " metres and " +
              std::to_string(ticks) + " seconds");
    check(most_step < 0.1, "across the coast the air changes by under 0.1 m/s a metre: " +
                               std::to_string(most_step));
    check(most_tick < most_tick_plain + 0.005,
          "over it, by no more a second than the thermals' lives change it with no "
          "coast, and 0.005 m/s: " +
              std::to_string(most_tick) + " against " + std::to_string(most_tick_plain));
}

namespace {

// A ridge with nothing beyond it: 300 m, cos^2 over 3 km each side of its
// crest, and level ground at 0 m everywhere else, so its samples' median is
// nought and the taper at their ends touches none of it.
double compact_ridge(double x) {
    constexpr double half_width = 3000.0;
    return std::abs(x) < half_width ? 300.0 * std::pow(std::cos(0.5 * pi * x / half_width), 2)
                                    : 0.0;
}

// Gauss-Legendre's nodes and weights on [-1, 1], by Newton's method on the
// Legendre polynomial.
void gauss_legendre(int n, std::vector<double>& node, std::vector<double>& weight) {
    node.assign(static_cast<std::size_t>(n), 0.0);
    weight.assign(static_cast<std::size_t>(n), 0.0);
    for (int i = 0; i < n; ++i) {
        double x = std::cos(pi * (i + 0.75) / (n + 0.5));
        double derivative = 0.0;
        for (int it = 0; it < 100; ++it) {
            double p0 = 1.0;
            double p1 = x;
            for (int j = 2; j <= n; ++j) {
                const double p2 = ((2.0 * j - 1.0) * x * p1 - (j - 1.0) * p0) / j;
                p0 = p1;
                p1 = p2;
            }
            derivative = n * (x * p1 - p0) / (x * x - 1.0);
            const double step = p1 / derivative;
            x -= step;
            if (std::abs(step) < 1e-15) {
                break;
            }
        }
        node[static_cast<std::size_t>(i)] = x;
        weight[static_cast<std::size_t>(i)] = 2.0 / ((1.0 - x * x) * derivative * derivative);
    }
}

} // namespace

GLIDESLOPE_TEST(two_layers_trap_lee_waves_at_scorers_wavelength_downwind_of_a_ridge_and_none_upwind) {
    namespace world = glideslope::world;
    using Complex = std::complex<double>;
    // Scorer's two layers: a stable layer 3 km deep under air a quarter as
    // stable, in a 15 m/s wind, over flat ground at sea level with one ridge.
    constexpr double wind = 15.0;
    constexpr double depth = 3000.0;
    const double l1 = 0.02 / wind;
    const double l2 = 0.005 / wind;
    const world::Scorer scorer{l1, l2, depth};
    check((l1 * l1 - l2 * l2) * depth * depth > pi * pi / 4.0,
          "the lower layer enough the stabler to trap a wave");

    // **Scorer's wavelength**, worked out here: the root of tan(m1 H) = -m1/q
    // in m1, between pi/2 and pi over H, where it must lie, by bisection on
    // the tangent's own form.
    const double most = std::sqrt(l1 * l1 - l2 * l2);
    check(most * depth > pi / 2.0 && most * depth < 3.0 * pi / 2.0,
          "one trapped wave, no more: m1's most times H between pi/2 and 3 pi/2");
    double low = 0.5 * pi / depth + 1e-12;
    double high = std::min(pi / depth, most) - 1e-12;
    const auto residual = [&](double m) {
        return std::tan(m * depth) + m / std::sqrt(most * most - m * m);
    };
    for (int i = 0; i < 200; ++i) {
        const double mid = 0.5 * (low + high);
        (residual(mid) > 0.0 ? high : low) = mid;
    }
    const double m1 = 0.5 * (low + high);
    const double scorers_k = std::sqrt(l1 * l1 - m1 * m1);
    const double scorers_wavelength = 2.0 * pi / scorers_k;
    const std::vector<double> trapped = world::trapped_wavenumbers(scorer, depth);
    check(trapped.size() == 1, "one wave trapped, not " + std::to_string(trapped.size()));
    check(std::abs(trapped[0] - scorers_k) < 1e-9 * scorers_k,
          "the program's trapped wavenumber is Scorer's: " + std::to_string(trapped[0]) +
              " against " + std::to_string(scorers_k));

    const auto lift = [&](double x, double height) {
        return world::terrain_updraught([x](double along) { return compact_ridge(x + along); },
                                        height, wind, scorer);
    };

    // **The wavelength flown**: the vertical wind 2,500 m up, every 50 m from
    // 6 to 21 km downwind of the crest, and the distance between its upward
    // crossings of nought.
    std::vector<double> crossings;
    double before = lift(6000.0, 2500.0);
    double strongest = std::abs(before);
    int walked = 1;
    for (double x = 6050.0; x <= 21000.0; x += 50.0) {
        const double w = lift(x, 2500.0);
        ++walked;
        strongest = std::max(strongest, std::abs(w));
        if (before < 0.0 && w >= 0.0) {
            crossings.push_back(x - 50.0 * w / (w - before));
        }
        before = w;
    }
    check(walked == 301, "301 places walked, not " + std::to_string(walked));
    check(crossings.size() >= 2,
          "at least two upward crossings to measure a wavelength between, not " +
              std::to_string(crossings.size()));
    const double flown = (crossings.back() - crossings.front()) /
                         static_cast<double>(crossings.size() - 1);
    std::printf("Scorer's wavelength %.1f m, flown %.1f m over %zu crossings; strongest %.3f m/s\n",
                scorers_wavelength, flown, crossings.size(), strongest);
    check(std::abs(flown - scorers_wavelength) < 0.01 * scorers_wavelength,
          "the waves flown downwind at Scorer's wavelength, within 1%");
    check(strongest > 1.0, "the waves downwind over 1 m/s");

    // **The whole of it, against the integral worked out here**: the
    // vertical wind is (1/pi) Re of the integral over k > 0 of i k U h(k)
    // E(k) e^(ikx), E the two layers' displacement. Here E is taken a little
    // below the real axis, k - i 2e-8, which puts the resonance where the
    // radiation condition has it, and the integral is by Gauss-Legendre over
    // panels, fine about the resonance - no residue, no transform.
    std::vector<double> node;
    std::vector<double> weight;
    gauss_legendre(16, node, weight);
    const double nyquist = pi / world::terrain_sample_spacing_m;
    std::vector<double> edges;
    for (int i = 0; i <= 2000; ++i) {
        edges.push_back(nyquist * i / 2000.0);
    }
    for (int i = 0; i <= 60; ++i) {
        const double f = std::pow(10.0, -9.0 + 7.0 * i / 60.0);
        edges.push_back(scorers_k * (1.0 - f));
        edges.push_back(scorers_k * (1.0 + f));
    }
    edges.push_back(scorers_k);
    std::sort(edges.begin(), edges.end());
    const auto displacement = [&](Complex k, double z, double h_top) {
        const Complex q = std::sqrt(k * k - l2 * l2);
        const Complex m = std::sqrt(l1 * l1 - k * k);
        const auto f = [&](double u) { return std::cos(m * u) + q * std::sin(m * u) / m; };
        return z < h_top ? f(h_top - z) / f(h_top) : std::exp(-q * (z - h_top)) / f(h_top);
    };
    const auto integral = [&](double x, double z, double h_top) {
        Complex sum = 0.0;
        for (std::size_t p = 0; p + 1 < edges.size(); ++p) {
            const double a = edges[p];
            const double b = edges[p + 1];
            if (!(b > a)) {
                continue;
            }
            for (std::size_t g = 0; g < node.size(); ++g) {
                const double k = 0.5 * (b - a) * node[g] + 0.5 * (a + b);
                // The samples' transform, those with ground in them: the
                // aircraft at x, the crest -x from it.
                Complex h = 0.0;
                for (int j = -12; j <= 12; ++j) {
                    const double at = j * world::terrain_sample_spacing_m;
                    h += compact_ridge(at) * std::exp(Complex(0.0, -k * (at - x)));
                }
                h *= world::terrain_sample_spacing_m;
                sum += 0.5 * (b - a) * weight[g] * Complex(0.0, k) * wind * h *
                       displacement(Complex(k, -2e-8), z, h_top);
            }
        }
        return sum.real() / pi;
    };
    double worst = 0.0;
    double upwind_most = 0.0;
    int compared = 0;
    for (double x = -18000.0; x <= 21000.0; x += 3000.0) {
        for (const double z : {1000.0, 2500.0, 4000.0}) {
            const double program = lift(x, z);
            const double worked = integral(x, z, depth);
            worst = std::max(worst, std::abs(program - worked));
            if (x <= -8000.0) {
                upwind_most = std::max(upwind_most, std::abs(program));
            }
            ++compared;
        }
    }
    std::printf("against the integral: %d places, worst %.4f m/s; upwind at most %.4f m/s\n",
                compared, worst, upwind_most);
    check(compared == 14 * 3, "14 places by 3 heights compared, not " + std::to_string(compared));
    check(worst < 0.02, "within 0.02 m/s of the integral everywhere");
    check(upwind_most < 0.1, "no wave 8 km and more upwind: under 0.1 m/s");

    // **A resonance on one of the transform's own wavenumbers**: the top
    // set where the 24th, 2 pi 24 / (512 x 250 m), is trapped - m1 H = pi -
    // atan(m1 / q) - so the sum meets it head on and takes its limit. Edges
    // about the new resonance are added to the integral's panels.
    {
        const double on_k = 2.0 * pi * 24.0 / (512.0 * world::terrain_sample_spacing_m);
        const double on_m = std::sqrt(l1 * l1 - on_k * on_k);
        const double on_depth = (pi - std::atan(on_m / std::sqrt(on_k * on_k - l2 * l2))) / on_m;
        const std::vector<double> on_trapped =
            world::trapped_wavenumbers({l1, l2, on_depth}, on_depth);
        check(std::any_of(on_trapped.begin(), on_trapped.end(),
                          [&](double k) { return std::abs(k - on_k) < 1e-9 * on_k; }),
              "a resonance within a billionth of the 24th wavenumber");
        for (const double k : on_trapped) {
            for (int i = 0; i <= 60; ++i) {
                const double f = std::pow(10.0, -9.0 + 7.0 * i / 60.0);
                edges.push_back(k * (1.0 - f));
                edges.push_back(k * (1.0 + f));
            }
            edges.push_back(k);
        }
        std::sort(edges.begin(), edges.end());
        double on_worst = 0.0;
        for (const double x : {6000.0, 12000.0, 18000.0}) {
            const double program = world::terrain_updraught(
                [x](double along) { return compact_ridge(x + along); }, 1000.0, wind,
                world::Scorer{l1, l2, on_depth});
            check(std::isfinite(program), "the lift on the resonance a number");
            on_worst = std::max(on_worst, std::abs(program - integral(x, 1000.0, on_depth)));
        }
        std::printf("on the 24th wavenumber (top %.1f m): worst %.4f m/s from the integral\n",
                    on_depth, on_worst);
        check(on_worst < 0.02, "on the resonance, within 0.02 m/s of the integral");
    }

    // **What it costs**, printed: a place's transform made once, the lift
    // from it 20,000 times in each.
    {
        const world::TerrainSpectrum spectrum =
            world::terrain_spectrum([](double along) { return compact_ridge(9000.0 + along); });
        const auto time = [&](const world::Scorer& layers) {
            double sum = 0.0;
            const auto start = std::chrono::steady_clock::now();
            for (int i = 0; i < 20000; ++i) {
                sum += world::terrain_updraught(spectrum, 0.0, 1000.0 + 0.1 * i, wind, layers);
            }
            const std::chrono::duration<double, std::micro> took =
                std::chrono::steady_clock::now() - start;
            check(std::isfinite(sum), "the lift is a number");
            return took.count() / 20000.0;
        };
        const double one_us = time(world::one_layer(l1 * wind, wind));
        const double two_us = time(scorer);
        std::printf("a lift from its transform: %.2f us in one layer, %.2f us in two\n", one_us,
                    two_us);
    }

    // **Too weak a layer traps nothing**, and the same l above and below is
    // one layer, to the last bit.
    check(world::trapped_wavenumbers({l2 * 1.05, l2, depth}, depth).empty(),
          "a lower layer only 5% the stabler traps nothing");
    const world::Scorer one_l = world::one_layer(l1 * wind, wind);
    for (const double x : {-9000.0, 0.0, 4000.0}) {
        const double one =
            world::terrain_updraught([x](double along) { return compact_ridge(x + along); },
                                     2500.0, wind, l1 * wind);
        check(world::terrain_updraught([x](double along) { return compact_ridge(x + along); },
                                       2500.0, wind,
                                       world::Scorer{one_l.lower_per_m, one_l.upper_per_m,
                                                     depth}) == one,
              "one layer's l above and below is one layer, to the last bit");
    }
}

GLIDESLOPE_TEST(a_forecast_inversion_under_neutral_air_is_fitted_as_two_layers_whose_waves_the_air_flies) {
    namespace world = glideslope::world;
    world::WeatherReport report;
    report.surface.metar = world::parse_metar("KXYZ 182100Z 27019KT 9999 SKC 20/04 A3002");
    report.surface.latitude_deg = 35.0;
    report.surface.longitude_deg = -106.0;
    report.surface.elevation_m = 0.0;
    report.air_seed = world::air_seed_of(report.surface.metar);
    // Isothermal to 1,500 m, warming 4 C to 3,000 m - an inversion - and
    // cooling at the dry adiabatic above it, neutral; a westerly of 10 m/s
    // to 3,000 m and 20 m/s above 4,200 m.
    world::WindsAloft aloft;
    aloft.latitude_deg = 35.0;
    aloft.longitude_deg = -106.0;
    const struct {
        double pressure;
        double height;
        double temperature;
        double east;
    } levels[] = {{1000.0, 100.0, 20.0, 10.0},
                  {850.0, 1500.0, 20.0, 10.0},
                  {700.0, 3000.0, 24.0, 10.0},
                  {600.0, 4200.0, 24.0 - 0.0098 * 1200.0, 20.0},
                  {500.0, 5600.0, 24.0 - 0.0098 * 2600.0, 20.0},
                  {400.0, 7200.0, 24.0 - 0.0098 * 4200.0, 20.0}};
    for (const auto& l : levels) {
        world::AloftLevel level;
        level.pressure_hpa = l.pressure;
        level.height_m = l.height;
        level.temperature_c = l.temperature;
        level.wind_east_mps = l.east;
        aloft.levels.push_back(level);
    }
    report.aloft = aloft;
    const world::Lift lift = world::lift_of(report);

    // Worked out here: l^2 in each 250 m from 1 to 7 km; below 3 km N^2 is
    // g/T (dT/dz + 0.0098) in a 10 m/s wind, above it nought.
    double lower = 0.0;
    for (int i = 0; i < 8; ++i) {
        const double from = 1000.0 + 250.0 * i;
        const auto t = [](double h) {
            return h <= 1500.0 ? 20.0 : 20.0 + 4.0 * (h - 1500.0) / 1500.0;
        };
        const double n2 = 9.80665 / (0.5 * (t(from) + t(from + 250.0)) + 273.15) *
                          ((t(from + 250.0) - t(from)) / 250.0 + 0.0098);
        lower += n2 / 100.0;
    }
    lower = std::sqrt(lower / 8.0);
    std::printf("fitted: l1 %.6g (worked %.6g), l2 %.3g, top %.0f m; one layer's N %.5f\n",
                lift.scorer.lower_per_m, lower, lift.scorer.upper_per_m, lift.scorer.top_msl_m,
                lift.buoyancy_frequency);
    check(lift.scorer.top_msl_m == 3000.0, "the two layers meet at the inversion's top, 3,000 m");
    check(std::abs(lift.scorer.lower_per_m - lower) < 1e-9 * lower,
          "the lower layer's l the root mean square of its own");
    check(lift.scorer.upper_per_m < 1e-7, "the neutral air above has no l");
    const std::vector<double> trapped =
        world::trapped_wavenumbers(lift.scorer, lift.scorer.top_msl_m);
    check(trapped.size() == 2, "it traps two waves, not " + std::to_string(trapped.size()));
    std::printf("trapped wavelengths %.0f and %.0f m\n", 2.0 * pi / trapped[0],
                2.0 * pi / trapped[1]);

    // **The air flies them**: over a ridge 9 km upwind, 300 m high, the
    // report's air moves as two layers make it, and not as one.
    constexpr double metres_per_degree = 111319.49;
    const double cosine = std::cos(35.0 * pi / 180.0);
    const world::GroundAt ground = [&](double, double lon) {
        return compact_ridge((lon + 106.0) * metres_per_degree * cosine + 9000.0);
    };
    const double wind = std::hypot(lift.wind_north_mps, lift.wind_east_mps);
    double most_apart = 0.0;
    int flown = 0;
    for (double x = 0.0; x <= 12000.0; x += 1000.0) {
        const double lon = -106.0 + x / (metres_per_degree * cosine);
        const double height = 2000.0;
        const glideslope::sim::Conditions c = world::with_air_motion(
            report, lift, ground, world::conditions_at(report, height), 35.0, lon, height, 0.0);
        const auto along = [&](double a) {
            return ground(35.0, lon + a / (metres_per_degree * cosine));
        };
        const double two = world::terrain_updraught(along, height, wind, lift.scorer);
        const double one = world::terrain_updraught(along, height, wind, lift.buoyancy_frequency);
        const Enu drifted{x - lift.drift_east_mps * 0.0, 0.0, height};
        const double rising =
            world::thermal_updraught(report.air_seed, lift.convection, drifted, 0.0);
        check(std::abs(-c.wind_down_mps - (two + rising)) < 1e-9,
              "the report's air rises as its two layers make it, at " + std::to_string(x));
        most_apart = std::max(most_apart, std::abs(two - one));
        ++flown;
    }
    check(flown == 13, "13 places flown, not " + std::to_string(flown));
    std::printf("two layers against one, downwind: %.3f m/s apart at most\n", most_apart);
    check(most_apart > 0.5, "the two layers' waves are not one layer's");

    // **Not near a critical level**: the same forecast with the wind above
    // 4,200 m turned to blow from the east is one layer.
    world::WeatherReport turned = report;
    for (world::AloftLevel& level : turned.aloft->levels) {
        if (level.height_m >= 4200.0) {
            level.wind_east_mps = -10.0;
        }
    }
    const world::Lift turned_lift = world::lift_of(turned);
    check(turned_lift.scorer.lower_per_m == turned_lift.scorer.upper_per_m,
          "with the wind turning against itself aloft, one layer");

    // **No forecast, no layers**: the standard atmosphere is one layer.
    world::WeatherReport bare = report;
    bare.aloft.reset();
    const world::Lift plain = world::lift_of(bare);
    const world::Scorer one = world::one_layer(
        plain.buoyancy_frequency, std::hypot(plain.wind_north_mps, plain.wind_east_mps));
    check(plain.scorer.lower_per_m == one.lower_per_m &&
              plain.scorer.upper_per_m == one.upper_per_m,
          "without a forecast, one layer as before");
}
