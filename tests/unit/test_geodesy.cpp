#include "harness.hpp"

#include "world/geodesy.hpp"

#include <math/FGLocation.h>

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using glideslope::test::check;
using glideslope::test::fail;
using glideslope::world::distance;
using glideslope::world::Ecef;
using glideslope::world::Geodetic;
using glideslope::world::to_ecef;
using glideslope::world::to_geodetic;
using glideslope::world::Wgs84;

namespace {

// Every latitude that matters to a conversion's edge cases: both poles exactly
// and a hair away, the equator exactly and a hair away, and places in between.
const std::vector<double> latitudes = {-90.0, -89.9999999, -60.0, -45.0, -33.9461,
                                       -1e-9, 0.0,         1e-9,  30.0,  45.0,
                                       60.0,  89.9999999,  90.0};
// Both sides of the date line, the prime meridian, and places in between.
const std::vector<double> longitudes = {-180.0, -179.9999999, -90.0,       -1e-9, 0.0,
                                        90.0,   151.1772,     179.9999999, 180.0};
// From below sea level (the Dead Sea shore) to cruising altitude and beyond.
const std::vector<double> heights = {-430.0, 0.0,     6.4,    1000.0,
                                     8848.0, 12500.0, 40000.0};

double longitude_difference(double a, double b) {
    double d = std::fmod(std::abs(a - b), 360.0);
    return d > 180.0 ? 360.0 - d : d;
}

} // namespace

GLIDESLOPE_TEST(wgs84_reference_points_convert_exactly) {
    const auto near = [](const Ecef& e, double x, double y, double z) {
        return std::abs(e.x - x) < 1e-6 && std::abs(e.y - y) < 1e-6 &&
               std::abs(e.z - z) < 1e-6;
    };
    check(near(to_ecef({0.0, 0.0, 0.0}), Wgs84::a, 0.0, 0.0),
          "the equator at the prime meridian is a metres along x");
    check(near(to_ecef({0.0, 90.0, 0.0}), 0.0, Wgs84::a, 0.0),
          "90 E is a metres along y");
    check(near(to_ecef({0.0, 180.0, 0.0}), -Wgs84::a, 0.0, 0.0),
          "180 is a metres along -x");
    check(near(to_ecef({90.0, 0.0, 0.0}), 0.0, 0.0, Wgs84::b),
          "the North Pole is b along z");
    check(near(to_ecef({-90.0, 37.0, 100.0}), 0.0, 0.0, -Wgs84::b - 100.0),
          "100 m above the South Pole is b + 100 along -z, whatever the longitude");
    // b is defined by a and f; the published semi-minor axis is 6356752.314245 m.
    check(std::abs(Wgs84::b - 6356752.314245) < 1e-6, "WGS84's semi-minor axis");
}

GLIDESLOPE_TEST(geodetic_positions_round_trip_through_ecef_within_a_millimetre) {
    int walked = 0;
    double worst_m = 0.0;
    std::string failures;
    for (double lat : latitudes) {
        for (double lon : longitudes) {
            for (double h : heights) {
                const Geodetic g{lat, lon, h};
                const Ecef e = to_ecef(g);
                const Geodetic back = to_geodetic(e);
                const Ecef again = to_ecef(back);
                const double moved_m = distance(e, again);
                const double height_m = std::abs(back.height_m - h);
                const double lat_deg = std::abs(back.latitude_deg - lat);
                const bool pole = std::abs(lat) == 90.0;
                const double lon_deg =
                    pole ? 0.0 : longitude_difference(back.longitude_deg, lon);
                worst_m = std::max({worst_m, moved_m, height_m});
                // A billionth of a degree of latitude is 0.1 mm; of longitude, less.
                if (moved_m > 0.001 || height_m > 0.001 || lat_deg > 1e-9 ||
                    lon_deg > 1e-9) {
                    failures += "\n  " + std::to_string(lat) + ", " +
                                std::to_string(lon) + ", " + std::to_string(h) +
                                " m: moved " + std::to_string(moved_m) +
                                " m, height off " + std::to_string(height_m) + " m";
                }
                ++walked;
            }
        }
    }
    const int expected =
        static_cast<int>(latitudes.size() * longitudes.size() * heights.size());
    std::printf("walked %d of %d positions; worst %.3g m\n", walked, expected, worst_m);
    check(walked == expected, "walked every position");
    if (!failures.empty()) {
        fail("round trips off by more than a millimetre:" + failures);
    }
}

// JSBSim converts ECEF to geodetic its own way; the two must agree.
GLIDESLOPE_TEST(the_geodetic_conversion_agrees_with_jsbsims_within_a_millimetre) {
    constexpr double ft = 0.3048;
    constexpr double to_rad = 3.141592653589793 / 180.0;
    int walked = 0;
    std::string failures;
    for (double lat : latitudes) {
        for (double lon : longitudes) {
            for (double h : heights) {
                const Ecef e = to_ecef({lat, lon, h});
                JSBSim::FGLocation jsb;
                // JSBSim's own WGS84 axes, in feet, as its FGInertial states
                // them - not this project's constants, so that a wrong constant
                // here cannot agree with itself.
                jsb.SetEllipse(20925646.32546, 20855486.5951);
                jsb(1) = e.x / ft;
                jsb(2) = e.y / ft;
                jsb(3) = e.z / ft;
                const Geodetic ours = to_geodetic(e);
                const double lat_deg =
                    std::abs(jsb.GetGeodLatitudeRad() / to_rad - ours.latitude_deg);
                const double height_m =
                    std::abs(jsb.GetGeodAltitude() * ft - ours.height_m);
                if (lat_deg > 1e-8 || height_m > 0.001) {
                    failures += "\n  " + std::to_string(lat) + ", " +
                                std::to_string(lon) + ", " + std::to_string(h) +
                                " m: latitude differs by " + std::to_string(lat_deg) +
                                " deg, height by " + std::to_string(height_m) + " m";
                }
                ++walked;
            }
        }
    }
    check(walked ==
              static_cast<int>(latitudes.size() * longitudes.size() * heights.size()),
          "walked every position");
    if (!failures.empty()) {
        fail("disagrees with JSBSim:" + failures);
    }
}

// **A velocity where the aircraft is, in the frame the world is kept in.** The
// rotation is a rotation: it keeps lengths and angles, and it puts north, east
// and down where they belong at every point on the Earth.
GLIDESLOPE_TEST(a_local_velocity_becomes_the_same_velocity_in_the_earths_frame) {
    using glideslope::world::Ecef;
    using glideslope::world::Geodetic;
    using glideslope::world::ned_to_ecef;

    const auto length = [](const Ecef& v) {
        return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    };
    const auto dot = [](const Ecef& a, const Ecef& b) {
        return a.x * b.x + a.y * b.y + a.z * b.z;
    };

    // **The three places where the answer can be written down.** At latitude
    // and longitude nought the local axes line up with ECEF's, so each of the
    // three has one answer and only one.
    const Geodetic origin{0.0, 0.0, 0.0};
    const Ecef n = ned_to_ecef(origin, 1.0, 0.0, 0.0);
    check(std::abs(n.x) < 1e-12 && std::abs(n.y) < 1e-12 && std::abs(n.z - 1.0) < 1e-12,
          "at 0, 0 north is towards the pole");
    const Ecef e = ned_to_ecef(origin, 0.0, 1.0, 0.0);
    check(std::abs(e.x) < 1e-12 && std::abs(e.y - 1.0) < 1e-12 && std::abs(e.z) < 1e-12,
          "and east is towards 90 east");
    const Ecef d = ned_to_ecef(origin, 0.0, 0.0, 1.0);
    check(std::abs(d.x + 1.0) < 1e-12 && std::abs(d.y) < 1e-12 && std::abs(d.z) < 1e-12,
          "and down is towards the centre");

    // At the North Pole, north points along the prime meridian, backwards.
    const Ecef pole_north = ned_to_ecef({90.0, 0.0, 0.0}, 1.0, 0.0, 0.0);
    check(std::abs(pole_north.x + 1.0) < 1e-12 && std::abs(pole_north.z) < 1e-12,
          "at the pole, north runs down the prime meridian");

    // **Walked over the whole Earth**, not sampled near the equator: every
    // ten degrees of latitude and twenty of longitude, which is 19 by 19.
    std::size_t walked = 0;
    for (int lat_deg = -90; lat_deg <= 90; lat_deg += 10) {
        for (int lon_deg = -180; lon_deg <= 180; lon_deg += 20) {
            const Geodetic at{static_cast<double>(lat_deg), static_cast<double>(lon_deg),
                              1234.0};
            const Ecef north = ned_to_ecef(at, 1.0, 0.0, 0.0);
            const Ecef east = ned_to_ecef(at, 0.0, 1.0, 0.0);
            const Ecef down = ned_to_ecef(at, 0.0, 0.0, 1.0);
            // A rotation: each axis a unit vector, and the three at right
            // angles to each other.
            check(std::abs(length(north) - 1.0) < 1e-12, "north is a unit vector");
            check(std::abs(length(east) - 1.0) < 1e-12, "east is a unit vector");
            check(std::abs(length(down) - 1.0) < 1e-12, "down is a unit vector");
            check(std::abs(dot(north, east)) < 1e-12, "north and east are at 90");
            check(std::abs(dot(north, down)) < 1e-12, "north and down are at 90");
            check(std::abs(dot(east, down)) < 1e-12, "east and down are at 90");

            // Length is kept, for a velocity that is not along an axis.
            const Ecef v = ned_to_ecef(at, 120.0, -85.0, 3.0);
            const double was = std::sqrt(120.0 * 120.0 + 85.0 * 85.0 + 3.0 * 3.0);
            check(std::abs(length(v) - was) < 1e-9,
                  "a velocity keeps its speed at " + std::to_string(lat_deg) + ", " +
                      std::to_string(lon_deg));

            // **Down is towards the ellipsoid, not the centre**, which is the
            // whole reason this takes a geodetic latitude. Away from the
            // equator and the poles the two differ, and here they must.
            const Ecef here = glideslope::world::to_ecef(at);
            const double to_centre = std::sqrt(here.x * here.x + here.y * here.y +
                                               here.z * here.z);
            const double along =
                -(down.x * here.x + down.y * here.y + down.z * here.z) / to_centre;
            if (lat_deg != 0 && lat_deg != 90 && lat_deg != -90) {
                check(along < 1.0 - 1e-9,
                      "down is not straight at the centre at latitude " +
                          std::to_string(lat_deg));
            } else {
                check(std::abs(along - 1.0) < 1e-9,
                      "and is at the equator and the poles");
            }
            ++walked;
        }
    }
    check(walked == 19 * 19,
          "19 latitudes by 19 longitudes were walked, not " + std::to_string(walked));
}

// **A route along a great circle**, as the terrain screen's eye flies one:
// Sydney's airport to Melbourne's is 705 km on the sphere, every
// place along it is that far from its ends between them, and the height goes
// between its ends' as the distance does, and on past them along the circle.
GLIDESLOPE_TEST(a_great_circle_from_sydney_to_melbourne_is_walked_end_to_end) {
    const glideslope::world::GreatCircle way{{-33.9461, 151.1772, 10000.0},
                                             {-37.6690, 144.8410, 2000.0}};
    const double length = way.length_m();
    check(std::abs(length - 705300.0) < 100.0,
          "Sydney to Melbourne is " + std::to_string(length) + " m, not 705.3 km");
    const auto apart = [](const glideslope::world::Geodetic& p,
                          const glideslope::world::Geodetic& q) {
        return glideslope::world::GreatCircle{p, q}.length_m();
    };
    int walked = 0;
    for (int i = 0; i <= 100; ++i) {
        const double flown = length * i / 100.0;
        const glideslope::world::Geodetic here = way.at(flown);
        check(std::abs(apart(way.from, here) - flown) < 0.01 &&
                  std::abs(apart(here, way.to) - (length - flown)) < 0.01,
              "a place along the way is as far from either end as flown, at " +
                  std::to_string(i) + "%");
        check(std::abs(here.height_m - (10000.0 - 8000.0 * i / 100.0)) < 1e-6,
              "its height between its ends' at " + std::to_string(i) + "%");
        ++walked;
    }
    check(walked == 101, "101 places were walked, not " + std::to_string(walked));
    // Past either end, on along the same circle, at that end's height.
    const glideslope::world::Geodetic before = way.at(-30000.0);
    const glideslope::world::Geodetic after = way.at(length + 30000.0);
    check(std::abs(apart(before, way.from) - 30000.0) < 0.01 &&
              std::abs(apart(before, way.to) - (length + 30000.0)) < 0.01 &&
              before.height_m == way.from.height_m,
          "30 km before its start it is on along the circle, at its start's height");
    check(std::abs(apart(after, way.to) - 30000.0) < 0.01 &&
              std::abs(apart(after, way.from) - (length + 30000.0)) < 0.01 &&
              after.height_m == way.to.height_m,
          "30 km past its end it is on along the circle, at its end's height");
}
