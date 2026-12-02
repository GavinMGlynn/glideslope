#include "as_started.hpp"
#include "harness.hpp"

#include "sim/aircraft.hpp"
#include "sim/terrain.hpp"
#include "sim/test_pilot.hpp"
#include "world/dem.hpp"
#include "world/download.hpp"
#include "world/geoid.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <algorithm>
#include <map>
#include <memory>
#include <random>
#include <regex>
#include <string>
#include <tuple>

using glideslope::sim::Aircraft;
using glideslope::sim::AircraftState;
using glideslope::sim::Controls;
using glideslope::sim::FunctionTerrain;
using glideslope::sim::InitialConditions;
using glideslope::sim::Terrain;
using glideslope::test::check;

namespace {

constexpr double feet_per_metre = 1.0 / 0.3048;
constexpr double degrees = 180.0 / 3.14159265358979323846;
// Nose wheel to main wheels, from the model's gear locations (c172p.xml:
// x -6.8 in and 58.2 in).
constexpr double wheelbase_ft = 65.0 / 12.0;

struct Rest {
    AircraftState state;
    // Above the ellipsoid along its normal, as DEM heights are; JSBSim's
    // altitude_ft is along the Earth's radius, which at Denver's height is
    // 0.03 ft different.
    double geodetic_altitude_ft = 0.0;
    double nose_compression_ft = 0.0;
    double main_compression_ft = 0.0; // the mean of the two
    bool all_wheels_down = false;
    double ground_speed_kts = 0.0;
};

// Sets the Cessna down - engine idling, brakes on - and lets it settle for
// twenty seconds.
Rest set_down(std::shared_ptr<Terrain> terrain, double elevation_ft, double latitude,
              double longitude, double heading) {
    Aircraft a(GLIDESLOPE_TEST_DATA_DIR, "c172p");
    if (terrain) {
        a.set_terrain(terrain);
    }
    InitialConditions ic;
    ic.latitude_deg = latitude;
    ic.longitude_deg = longitude;
    ic.heading_deg = heading;
    ic.terrain_elevation_ft = elevation_ft;
    // At the surface itself: initialize() raises the aircraft until its
    // lowest wheel touches. It once left the wheels four feet under it, and
    // the struts threw the aircraft into the air - harmlessly on level
    // ground, and end over end facing down a slope.
    ic.altitude_ft = elevation_ft;
    a.initialize(ic);
    Controls c = glideslope::test::controls_as_started(a);
    c.left_brake = c.right_brake = 1.0;
    a.set_controls(c);
    for (int i = 0; i < 20 * 120; ++i) {
        a.step();
    }
    Rest r;
    r.state = a.state();
    r.geodetic_altitude_ft = a.property("position/geod-alt-ft");
    r.nose_compression_ft = a.property("gear/unit[0]/compression-ft");
    r.main_compression_ft = (a.property("gear/unit[1]/compression-ft") +
                             a.property("gear/unit[2]/compression-ft")) /
                            2;
    r.all_wheels_down = a.property("gear/unit[0]/WOW") > 0.5 &&
                        a.property("gear/unit[1]/WOW") > 0.5 &&
                        a.property("gear/unit[2]/WOW") > 0.5;
    r.ground_speed_kts = a.property("velocities/vg-fps") * 0.592484;
    return r;
}

bool at_rest(const Rest& r) {
    return r.all_wheels_down && r.ground_speed_kts < 0.01 &&
           std::abs(r.state.climb_rate_fpm) < 0.01;
}

} // namespace

GLIDESLOPE_TEST(level_terrain_holds_an_aircraft_exactly_as_jsbsims_own_ground_does) {
    // At sea level and at Denver's height: the terrain callback, level, must be
    // JSBSim's ground - the same rest, to the last digit it reports.
    for (const double metres : {0.0, 1656.0}) {
        const double feet = metres * feet_per_metre;
        const Rest own = set_down(nullptr, feet, 39.9, -104.7, 0.0);
        const Rest ours = set_down(
            std::make_shared<FunctionTerrain>([=](double, double) { return metres; }),
            feet, 39.9, -104.7, 0.0);
        const std::string where = "at " + std::to_string(metres) + " m";
        check(at_rest(own) && at_rest(ours),
              where + ": both at rest on all three wheels");
        check(std::abs(ours.state.altitude_ft - own.state.altitude_ft) < 1e-6 &&
                  std::abs(ours.state.pitch_deg - own.state.pitch_deg) < 1e-6 &&
                  std::abs(ours.state.roll_deg - own.state.roll_deg) < 1e-6 &&
                  std::abs(ours.nose_compression_ft - own.nose_compression_ft) < 1e-6,
              where + ": the same height, attitude and strut compression");
        check(std::abs(ours.state.height_above_ground_ft -
                       own.state.height_above_ground_ft) < 1e-6,
              where + ": the same height above the ground");
        check(std::abs(ours.state.terrain_elevation_ft - feet) < 1e-6,
              where + ": JSBSim sees the terrain's elevation");
    }
}

GLIDESLOPE_TEST(an_aircraft_set_down_on_a_slope_rests_tilted_by_the_slope) {
    // Rising 10% to the north. Facing up it and down it, the aircraft must come
    // to rest on all three wheels, its centre of gravity the same height above
    // the slope as above level ground, and pitched by the slope's angle - plus
    // what the struts add, which is measured, not guessed: the nose strut
    // extends as weight moves aft, the mains compress, over the wheelbase.
    constexpr double latitude = 45.0;
    constexpr double longitude = 6.0;
    constexpr double base_m = 1000.0;
    constexpr double grade = 0.10;
    const auto slope = std::make_shared<FunctionTerrain>([](double lat, double) {
        return base_m + grade * (lat - latitude) / degrees * 6378137.0;
    });
    const Rest level = set_down(
        std::make_shared<FunctionTerrain>([](double, double) { return base_m; }),
        base_m * feet_per_metre, latitude, longitude, 0.0);
    check(at_rest(level), "at rest on level ground");

    for (const double heading : {0.0, 180.0}) {
        const Rest r =
            set_down(slope, base_m * feet_per_metre, latitude, longitude, heading);
        const std::string facing = heading == 0.0 ? "facing uphill" : "facing downhill";
        check(at_rest(r), facing + ": at rest on all three wheels");
        check(std::abs(r.state.height_above_ground_ft -
                       level.state.height_above_ground_ft) < 0.1,
              facing + ": the centre of gravity " +
                  std::to_string(r.state.height_above_ground_ft) +
                  " ft above the slope, " +
                  std::to_string(level.state.height_above_ground_ft) +
                  " ft above level ground");
        const double slope_deg =
            std::atan(grade) * degrees * (heading == 0.0 ? 1.0 : -1.0);
        const double struts_deg =
            std::atan(((level.nose_compression_ft - r.nose_compression_ft) +
                       (r.main_compression_ft - level.main_compression_ft)) /
                      wheelbase_ft) *
            degrees;
        const double expected = level.state.pitch_deg + slope_deg + struts_deg;
        check(std::abs(r.state.pitch_deg - expected) < 0.1,
              facing + ": pitched " + std::to_string(r.state.pitch_deg) +
                  " degrees, expected " + std::to_string(expected) + " (level " +
                  std::to_string(level.state.pitch_deg) + ", slope " +
                  std::to_string(slope_deg) + ", struts " + std::to_string(struts_deg) +
                  ")");
    }
}

GLIDESLOPE_TEST(
    an_aircraft_with_its_brakes_off_rolls_down_a_slope_and_stays_on_level_ground) {
    // The slope's pull comes through the ground's normal: straight up, the
    // ground would hold the aircraft wherever it stood. Engine stopped, brakes
    // off, facing down a 10% slope, it must roll away; on level ground it must
    // not.
    constexpr double latitude = 45.0;
    const auto roll = [](std::shared_ptr<Terrain> terrain) {
        Aircraft a(GLIDESLOPE_TEST_DATA_DIR, "c172p");
        a.set_terrain(terrain);
        InitialConditions ic;
        ic.latitude_deg = latitude;
        ic.longitude_deg = 6.0;
        ic.heading_deg = 180.0;
        ic.altitude_ft = terrain->height_m(latitude, 6.0) * feet_per_metre;
        ic.engine_running = false;
        a.initialize(ic);
        Controls c = glideslope::test::controls_as_started(a);
        c.mixture = 0.0;
        a.set_controls(c);
        for (int i = 0; i < 10 * 120; ++i) {
            a.step();
        }
        return a.property("velocities/vg-fps") * 0.592484;
    };
    const double on_slope =
        roll(std::make_shared<FunctionTerrain>([](double lat, double) {
            return 1000.0 + 0.10 * (lat - latitude) / degrees * 6378137.0;
        }));
    const double on_level =
        roll(std::make_shared<FunctionTerrain>([](double, double) { return 1000.0; }));
    check(on_slope > 5.0,
          "down the slope at " + std::to_string(on_slope) + " kt after ten seconds");
    check(on_level < 0.1, "still on level ground: " + std::to_string(on_level) + " kt");
}

GLIDESLOPE_TEST(
    an_aircraft_set_down_on_the_dem_rests_on_its_surface_at_sea_level_a_high_airfield_and_a_slope) {
    // On the real terrain: Boston Logan's runway 33L, 4.8 m above the sea;
    // Denver's 34L, at 1,624 m; and halfway up Courchevel's runway, whose
    // ground rises some 18% towards its top.
    const std::filesystem::path source(GLIDESLOPE_TEST_SOURCE_DIR);
    const std::filesystem::path downloads(GLIDESLOPE_TEST_DOWNLOADS_DIR);
    std::ifstream coverage_file(source / "../assets/dem/coverage.txt",
                                std::ios::binary);
    const glideslope::world::DemCoverage coverage(
        std::string(std::istreambuf_iterator<char>(coverage_file), {}));
    const glideslope::world::Fetch fetch = glideslope::world::http_fetch();
    glideslope::world::DownloadedTiles tiles(downloads, fetch);
    std::shared_ptr<glideslope::world::Geoid> geoid;
    try {
        geoid = std::make_shared<glideslope::world::Geoid>(
            glideslope::world::egm2008_geoid(downloads, fetch));
    } catch (const glideslope::world::DemError& e) {
        if (!glideslope::test::network_required()) {
            glideslope::test::skip(std::string("the geoid could not be had: ") +
                                   e.what());
        }
        throw;
    }
    auto dem = std::make_shared<glideslope::world::Dem>(coverage, tiles, geoid.get());
    const auto terrain =
        std::make_shared<FunctionTerrain>([dem](double lat, double lon) {
            return dem->height_above_ellipsoid(lat, lon);
        });

    struct Place {
        const char* name;
        double latitude;
        double longitude;
        double heading;
    };
    for (const Place& p : {Place{"Boston 33L", 42.35465078, -70.99158605, 330.0},
                           Place{"Denver 34L", 39.85188683, -104.69658795, 0.5},
                           Place{"Courchevel", 45.39772, 6.63538, 222.0}}) {
        const double ground_m = dem->height_above_ellipsoid(p.latitude, p.longitude);
        const Rest r = set_down(terrain, ground_m * feet_per_metre, p.latitude,
                                p.longitude, p.heading);
        const std::string name = p.name;
        check(at_rest(r), name + ": at rest on all three wheels");
        const double below_ft =
            dem->height_above_ellipsoid(r.state.latitude_deg, r.state.longitude_deg) *
            feet_per_metre;
        check(std::abs((r.geodetic_altitude_ft - below_ft) -
                       r.state.height_above_ground_ft) < 0.01,
              name +
                  ": the ground JSBSim stands on is the DEM's, where it came to rest");
        check(r.state.height_above_ground_ft > 4.0 &&
                  r.state.height_above_ground_ft < 5.0,
              name + ": its centre of gravity " +
                  std::to_string(r.state.height_above_ground_ft) +
                  " ft above the DEM, as on its wheels");

        if (name == "Courchevel") {
            // Tilted by the DEM's own slope under it, along its heading.
            const Rest level =
                set_down(std::make_shared<FunctionTerrain>(
                             [=](double, double) { return ground_m; }),
                         ground_m * feet_per_metre, p.latitude, p.longitude, p.heading);
            const double heading = r.state.heading_deg / degrees;
            const double lat = r.state.latitude_deg;
            const double lon = r.state.longitude_deg;
            constexpr double half_m = 2.7; // half the wheelbase
            const double d_lat = half_m * std::cos(heading) / 6378137.0 * degrees;
            const double d_lon = half_m * std::sin(heading) /
                                 (6378137.0 * std::cos(lat / degrees)) * degrees;
            const double rise = dem->height_above_ellipsoid(lat + d_lat, lon + d_lon) -
                                dem->height_above_ellipsoid(lat - d_lat, lon - d_lon);
            const double slope_deg = std::atan(rise / (2 * half_m)) * degrees;
            const double struts_deg =
                std::atan(((level.nose_compression_ft - r.nose_compression_ft) +
                           (r.main_compression_ft - level.main_compression_ft)) /
                          wheelbase_ft) *
                degrees;
            const double expected = level.state.pitch_deg + slope_deg + struts_deg;
            check(slope_deg > 5.0,
                  "Courchevel's slope here is steep: " + std::to_string(slope_deg));
            check(std::abs(r.state.pitch_deg - expected) < 0.5,
                  "Courchevel: pitched " + std::to_string(r.state.pitch_deg) +
                      " degrees, expected " + std::to_string(expected) + " (slope " +
                      std::to_string(slope_deg) + ")");
        }
    }
}

GLIDESLOPE_TEST(the_ground_under_an_aircraft_is_water_or_land_where_the_dem_water_mask_says) {
    // The pinned tile south of Sydney and its water body mask, read from the
    // downloads directory as a directory of tiles.
    const std::filesystem::path source(GLIDESLOPE_TEST_SOURCE_DIR);
    const std::filesystem::path downloads(GLIDESLOPE_TEST_DOWNLOADS_DIR);
    for (const char* name : {"Copernicus_DSM_COG_10_S34_00_E151_00_DEM.tif",
                             "Copernicus_DSM_COG_10_S34_00_E151_00_WBM.tif"}) {
        if (!std::filesystem::exists(downloads / name)) {
            glideslope::test::skip(std::string(name) + " was not fetched");
        }
    }
    std::ifstream coverage_file(source / "../assets/dem/coverage.txt", std::ios::binary);
    const glideslope::world::DemCoverage coverage(
        std::string(std::istreambuf_iterator<char>(coverage_file), {}));
    glideslope::world::DirectoryTiles tiles(downloads);
    auto dem = std::make_shared<glideslope::world::Dem>(coverage, tiles, nullptr);
    const auto terrain = std::make_shared<FunctionTerrain>(
        [dem](double lat, double lon) { return dem->height_above_geoid(lat, lon); },
        [dem](double lat, double lon) {
            return dem->water(lat, lon) != glideslope::world::Water::none;
        });

    using glideslope::world::Water;
    // Each at least a kilometre from a shore. The mask calls the harbours and
    // bays, where rivers meet the sea, river.
    struct Place {
        const char* name;
        double latitude;
        double longitude;
        Water water;
    };
    for (const Place& p :
         {Place{"the Tasman Sea, 8 km off Bondi", -33.90, 151.35, Water::ocean},
          Place{"the Tasman Sea, 2 km off Maroubra", -33.95, 151.28, Water::ocean},
          Place{"Maroubra, 1.5 km inland", -33.95, 151.24, Water::none},
          Place{"Lake Macquarie", -33.08, 151.60, Water::lake},
          Place{"Tuggerah Lake", -33.32, 151.49, Water::lake},
          Place{"Sydney Harbour, off Bradleys Head", -33.851, 151.255, Water::river},
          Place{"Botany Bay", -33.99, 151.19, Water::river},
          Place{"Broken Bay, the Hawkesbury's mouth", -33.57, 151.30, Water::river},
          Place{"Sydney airport, beside runway 16R", -33.9461, 151.1772, Water::none},
          Place{"Hyde Park, Sydney", -33.873, 151.211, Water::none},
          Place{"Parramatta", -33.815, 151.003, Water::none}}) {
        const std::string name = p.name;
        check(dem->water(p.latitude, p.longitude) == p.water,
              name + ": the mask says what it is");
        // Flying 1,000 ft over it: the ground JSBSim is given below is water
        // or land as the mask says.
        Aircraft a(GLIDESLOPE_TEST_DATA_DIR, "c172p");
        a.set_terrain(terrain);
        InitialConditions ic;
        ic.latitude_deg = p.latitude;
        ic.longitude_deg = p.longitude;
        ic.altitude_ft = dem->height_above_geoid(p.latitude, p.longitude) * feet_per_metre +
                         1000.0;
        ic.airspeed_kts = 100.0;
        a.initialize(ic);
        a.step();
        const AircraftState s = a.state();
        check(s.on_water == (p.water != Water::none),
              name + ": the ground under the aircraft is " +
                  (s.on_water ? "water" : "land"));
        check(!s.ditched, name + ": in the air, nothing has ditched");
    }
}

GLIDESLOPE_TEST(the_short_s23_takes_off_from_the_sea_and_from_a_lake_within_its_published_run) {
    // On the real water: the pinned tile south of Sydney, its water body mask
    // and the geoid, the surface of the sea and of a lake where the DEM puts
    // it above the ellipsoid.
    const std::filesystem::path source(GLIDESLOPE_TEST_SOURCE_DIR);
    const std::filesystem::path downloads(GLIDESLOPE_TEST_DOWNLOADS_DIR);
    for (const char* name :
         {"Copernicus_DSM_COG_10_S34_00_E151_00_DEM.tif",
          "Copernicus_DSM_COG_10_S34_00_E151_00_WBM.tif", "egm2008-5.zip"}) {
        if (!std::filesystem::exists(downloads / name)) {
            glideslope::test::skip(std::string(name) + " was not fetched");
        }
    }
    std::ifstream coverage_file(source / "../assets/dem/coverage.txt", std::ios::binary);
    const glideslope::world::DemCoverage coverage(
        std::string(std::istreambuf_iterator<char>(coverage_file), {}));
    glideslope::world::DirectoryTiles tiles(downloads);
    const auto geoid = std::make_shared<glideslope::world::Geoid>(
        glideslope::world::egm2008_geoid(downloads, glideslope::world::http_fetch()));
    auto dem = std::make_shared<glideslope::world::Dem>(coverage, tiles, geoid.get());
    const auto terrain = std::make_shared<FunctionTerrain>(
        [dem](double lat, double lon) { return dem->height_above_ellipsoid(lat, lon); },
        [dem](double lat, double lon) {
            return dem->water(lat, lon) != glideslope::world::Water::none;
        });

    // Gouge's take-off tests at 45,000 lb (Flight, 17 December 1936, p. 649):
    // 30.5 s from full throttle and a run of 795 yards, flown as the figure
    // flight flies them (src/sim/figures.cpp, water_takeoff) - each within a
    // seventh, as the figures file holds them. The runs are at least 200 m
    // from any shore.
    struct Place {
        const char* name;
        double latitude;
        double longitude;
        double heading;
    };
    for (const Place& p : {Place{"the Tasman Sea off Sydney", -33.90, 151.35, 0.0},
                           Place{"Lake Macquarie", -33.055, 151.615, 180.0}}) {
        const std::string name = p.name;
        Aircraft a(GLIDESLOPE_TEST_DATA_DIR, "short_s23");
        glideslope::sim::Loading long_range;
        long_range.pointmass_lbs[5] = 10283.0; // assets/figures/short_s23.xml
        a.load(long_range);
        a.set_terrain(terrain);
        InitialConditions ic;
        ic.latitude_deg = p.latitude;
        ic.longitude_deg = p.longitude;
        ic.heading_deg = p.heading;
        ic.altitude_ft = dem->height_above_ellipsoid(p.latitude, p.longitude) *
                             feet_per_metre +
                         6.0;
        ic.engine_running = true;
        a.initialize(ic);
        check(std::abs(a.property("inertia/weight-lbs") - 45000.0) < 1.0,
              name + ": at 45,000 lb");
        Controls c = glideslope::test::controls_as_started(a);
        c.propeller = 1.0;
        c.mixture = 1.0;
        for (int i = 0; i < 20 * 120; ++i) { // afloat within four seconds
            a.set_controls(c);
            a.step();
        }
        const AircraftState afloat = a.state();
        check(afloat.on_water && !afloat.ditched && a.property("hydro/active-norm") > 0.0,
              name + ": afloat, on water the mask gives");

        glideslope::sim::TestPilot pilot(a);
        constexpr double opening_s = 3.25;
        double yards = 0.0;
        double seconds = -1.0;
        for (int i = 0; i < 120 * 120; ++i) {
            const double t = i / 120.0;
            c.throttle = std::min(t / opening_s, 1.0);
            c.elevator = pilot.pitch_to(a.property("velocities/vc-kts") >= 60.0 ? 11.0 : 8.0);
            c.aileron = pilot.roll_to(0.0);
            a.set_controls(c);
            a.step();
            yards += a.property("velocities/vg-fps") / 120.0 / 3.0;
            if (t > opening_s && a.property("hydro/active-norm") <= 0.0) {
                seconds = t - opening_s;
                break;
            }
            check(a.state().on_water, name + ": the run stays on the water");
        }
        std::printf("%s: off the water %.1f s from full throttle, after %.0f yd\n", p.name,
                    seconds, yards);
        check(seconds > 0.0, name + ": off the water within two minutes");
        check(std::abs(seconds - 30.5) <= 4.6,
              name + ": " + std::to_string(seconds) + " s from full throttle, Gouge's 30.5");
        check(std::abs(yards - 795.0) <= 119.0,
              name + ": a run of " + std::to_string(yards) + " yd, Gouge's 795");
    }
}

GLIDESLOPE_TEST(the_ground_under_an_aircraft_is_worked_out_once_for_a_place_however_often_it_is_read) {
    // Every read of the height above the ground, or of the ground's
    // elevation, asks JSBSim's ground about the aircraft's location; asked
    // about a place again, the ground answers from what it found there. In the
    // air over level ground, after a few steps, a hundred reads of the state
    // ask the terrain nothing, and read the same figures every time.
    auto asked = std::make_shared<long>(0);
    Aircraft a(GLIDESLOPE_TEST_DATA_DIR, "c172p");
    a.set_terrain(std::make_shared<FunctionTerrain>([asked](double, double) {
        ++*asked;
        return 100.0;
    }));
    InitialConditions ic;
    ic.latitude_deg = 45.0;
    ic.longitude_deg = 6.0;
    ic.altitude_ft = 3000.0;
    ic.airspeed_kts = 100.0;
    a.initialize(ic);
    for (int i = 0; i < 10; ++i) {
        a.step();
    }
    const AircraftState first = a.state();
    const long before = *asked;
    int same = 0;
    constexpr int reads = 100;
    for (int i = 0; i < reads; ++i) {
        const AircraftState s = a.state();
        same += s.height_above_ground_ft == first.height_above_ground_ft &&
                s.terrain_elevation_ft == first.terrain_elevation_ft;
    }
    check(*asked == before, std::to_string(reads) + " reads of the state asked the terrain " +
                                std::to_string(*asked - before) + " times, not none");
    check(same == reads, std::to_string(same) + " of " + std::to_string(reads) +
                             " reads gave the first read's figures");
    check(std::abs(first.terrain_elevation_ft - 100.0 * feet_per_metre) < 1e-6,
          "the ground is the terrain's: " + std::to_string(first.terrain_elevation_ft) + " ft");
}

GLIDESLOPE_TEST(the_ground_found_at_a_place_is_the_terrains_there_however_near_a_place_found_before) {
    // Nothing near a place stands for it: a cliff 300 m high runs along a
    // parallel, and an aircraft put a hair south of it, then a hair north -
    // 0.2 mm apart - finds the ground at the foot and then at the top. A
    // ground that took a place near enough for the same would find the foot
    // both times.
    constexpr double edge = 45.0;
    constexpr double hair_deg = 1e-9; // 0.1 mm of latitude
    Aircraft a(GLIDESLOPE_TEST_DATA_DIR, "c172p");
    a.set_terrain(std::make_shared<FunctionTerrain>(
        [](double lat, double) { return lat >= edge ? 300.0 : 0.0; }));
    InitialConditions ic;
    ic.longitude_deg = 6.0;
    ic.altitude_ft = 5000.0;
    ic.airspeed_kts = 100.0;
    ic.latitude_deg = edge - hair_deg;
    a.initialize(ic);
    const AircraftState south = a.state();
    ic.latitude_deg = edge + hair_deg;
    a.initialize(ic);
    const AircraftState north = a.state();
    check(std::abs(south.terrain_elevation_ft) < 1e-6,
          "a hair south of the cliff, the ground is at its foot: " +
              std::to_string(south.terrain_elevation_ft) + " ft");
    check(std::abs(north.terrain_elevation_ft - 300.0 * feet_per_metre) < 1e-6,
          "a hair north of it, the ground is at its top: " +
              std::to_string(north.terrain_elevation_ft) + " ft");
    check(std::abs(north.height_above_ground_ft -
                   (south.height_above_ground_ft - 300.0 * feet_per_metre)) < 1e-3,
          "and the height above it is 300 m less: " +
              std::to_string(south.height_above_ground_ft) + " ft, then " +
              std::to_string(north.height_above_ground_ft) + " ft");
}

namespace {

// **Every flight model, copied with each contact's damping scaled by
// `factor`**: each `damping_coeff` and `damping_coeff_rebound`, and where a
// strut's force is a function of its compression speed (the Cub's mains,
// tools/make_j3cub.py), each term that multiplies that speed. Returns the
// copy's directory; `scaled` is set to the number of contacts, per model, at
// least one of whose damping terms was scaled.
std::filesystem::path damping_scaled(const std::filesystem::path& into, double factor,
                                     std::map<std::string, int>& scaled) {
    std::filesystem::remove_all(into);
    std::filesystem::create_directories(into);
    std::filesystem::copy(std::filesystem::path(GLIDESLOPE_TEST_DATA_DIR), into,
                          std::filesystem::copy_options::recursive);
    const std::regex coeff(R"((<damping_coeff(?:_rebound)?[^>]*>\s*)([-+0-9.eE]+)())");
    const std::regex speed_term(R"((<value>\s*)([-+0-9.eE]+)(\s*</value>\s*<property>)"
                                R"(gear/unit\[\d+\]/compression-velocity-fps))");
    const auto scale = [factor](const std::regex& re, const std::string& s, bool& hit) {
        std::string result;
        std::size_t last = 0;
        for (auto m = std::sregex_iterator(s.begin(), s.end(), re);
             m != std::sregex_iterator(); ++m) {
            hit = true;
            result += s.substr(last, static_cast<std::size_t>(m->position()) - last);
            char value[64];
            std::snprintf(value, sizeof value, "%.17g", std::stod((*m)[2].str()) * factor);
            result += (*m)[1].str() + value + (*m)[3].str();
            last = static_cast<std::size_t>(m->position() + m->length());
        }
        return result + s.substr(last);
    };
    for (const auto& dir : std::filesystem::directory_iterator(into / "aircraft")) {
        const std::string id = dir.path().filename().string();
        const std::filesystem::path file = dir.path() / (id + ".xml");
        std::string text;
        {
            std::ifstream in(file, std::ios::binary);
            text.assign(std::istreambuf_iterator<char>(in), {});
        }
        std::string out;
        int contacts = 0;
        std::size_t at = 0;
        // Contact by contact, so that each is counted once.
        for (std::size_t open = text.find("<contact", at); open != std::string::npos;
             open = text.find("<contact", at)) {
            const std::size_t close = text.find("</contact>", open);
            out += text.substr(at, open - at);
            bool hit = false;
            out += scale(speed_term, scale(coeff, text.substr(open, close - open), hit), hit);
            contacts += hit ? 1 : 0;
            at = close;
        }
        out += text.substr(at);
        scaled[id] = contacts;
        std::ofstream(file, std::ios::binary) << out;
    }
    return into;
}

} // namespace

GLIDESLOPE_TEST(
    an_aircraft_set_down_on_a_slope_starts_and_rests_in_the_same_place_whatever_its_contacts_damping) {
    // **A start does not hang on a damper.** Every flight model is set down
    // at rest, brakes on, on ground rising 18% to the north-east -
    // Courchevel's slope - facing up it, across it and down it, once with
    // its contacts' damping as committed and again with a quarter of it and
    // with four times it. Straight after initialize, before a step, each must
    // be at exactly the same place and attitude whatever its damping; and ten
    // seconds on, resting at the same attitude within two degrees - where
    // started level the dampers sat ten of them on their tails or noses at
    // one damping and on three wheels at another, 10 to 22 degrees apart.
    // Not the same place: braked tyres on an 18% slope slip while she
    // settles, by up to 3 ft, and the damping changes how far. Started level on Courchevel's slope, the C172P fell from
    // her nose wheel on to her mains and over them on to her tail, and her
    // model's tail-strike damping, 1,692 lb/ft/s, brought her back to her
    // nose wheel where damped for the mass it moves, 391, she sat on her tail.
    constexpr double latitude = 45.39772;
    constexpr double longitude = 6.63538;
    constexpr double base_m = 2000.0;
    constexpr double grade = 0.18;
    const auto slope = std::make_shared<FunctionTerrain>([](double lat, double lon) {
        const double north_m = (lat - latitude) / degrees * 6378137.0;
        const double east_m =
            (lon - longitude) / degrees * 6378137.0 * std::cos(latitude / degrees);
        return base_m + grade * (north_m + east_m) / std::sqrt(2.0);
    });
    const std::filesystem::path scratch =
        std::filesystem::temp_directory_path() /
        ("glideslope_damping_scaled_" + std::to_string(std::random_device{}()));
    struct Place {
        double latitude, longitude, altitude, pitch, roll, heading;
    };
    const auto where = [](const Aircraft& a) {
        return Place{a.property("position/lat-geod-deg"), a.property("position/long-gc-deg"),
                     a.property("position/geod-alt-ft"),  a.property("attitude/theta-deg"),
                     a.property("attitude/phi-deg"),      a.property("attitude/psi-deg")};
    };
    const auto apart = [](const Place& a, const Place& b) {
        const double earth_ft = 6378137.0 * feet_per_metre;
        const double ft = std::hypot((b.latitude - a.latitude) / degrees * earth_ft,
                                     (b.longitude - a.longitude) / degrees * earth_ft *
                                         std::cos(latitude / degrees),
                                     b.altitude - a.altitude);
        const double deg = std::max({std::abs(b.pitch - a.pitch), std::abs(b.roll - a.roll),
                                     std::abs(b.heading - a.heading)});
        return std::pair{ft, deg};
    };
    constexpr int seconds = 10;
    const auto put_down = [&](const std::filesystem::path& jsbsim, const std::string& model,
                              double heading) {
        Aircraft a(jsbsim, model);
        a.set_terrain(slope);
        InitialConditions ic;
        ic.latitude_deg = latitude;
        ic.longitude_deg = longitude;
        ic.heading_deg = heading;
        ic.terrain_elevation_ft = base_m * feet_per_metre;
        ic.altitude_ft = base_m * feet_per_metre;
        a.initialize(ic);
        const Place start = where(a);
        Controls c = glideslope::test::controls_as_started(a);
        c.left_brake = c.right_brake = 1.0;
        a.set_controls(c);
        for (int i = 0; i < seconds * 120; ++i) {
            a.step();
        }
        return std::pair{start, where(a)};
    };
    std::map<std::string, int> committed_count;
    const std::filesystem::path committed =
        damping_scaled(scratch / "committed", 1.0, committed_count);
    const double headings[] = {45.0, 135.0, 225.0}; // up, across and down the slope
    std::size_t models = 0;
    std::size_t compared = 0;
    std::string moved; // every set-down its damping moved, each on a line
    std::map<std::pair<std::string, double>, std::pair<Place, Place>> as_committed;
    // **Left out of the rest, and why**: two that rest where their committed
    // damping does not because the slope puts them at the edge of tipping,
    // so that how a settling ends picks a side. Each starts in the same place
    // all the same, and that is still checked. The 737-300 facing up it,
    // empty, has her centre of gravity all but over her main wheels: she
    // sits on her tail at her model's damping and a quarter of it, and comes
    // back to her nose wheel at four times it. The Mosquito facing down it,
    // brakes on, stands on her tail wheel at her model's damping and four
    // times it, and at a quarter of it noses over.
    const std::map<std::tuple<std::string, double, double>, const char*> left_out{
        {{"737-300", 45.0, 4.0}, "the 737-300 facing up the slope, at the edge of sitting on her tail"},
        {{"mosquito-fb6", 225.0, 0.25}, "the Mosquito facing down the slope, braked, at the edge of nosing over"},
    };
    std::size_t named_seen = 0;
    for (const double factor : {0.25, 4.0}) {
        std::map<std::string, int> count;
        const std::filesystem::path scaled =
            damping_scaled(scratch / (factor < 1.0 ? "quarter" : "fourfold"), factor, count);
        for (const auto& [model, contacts] : count) {
            // Every contact of the model is damped, so every one is scaled:
            // as many as `<contact` appears in its file.
            std::string text;
            {
                std::ifstream in(committed / "aircraft" / model / (model + ".xml"),
                                 std::ios::binary);
                text.assign(std::istreambuf_iterator<char>(in), {});
            }
            int written = 0;
            for (std::size_t at = text.find("<contact"); at != std::string::npos;
                 at = text.find("<contact", at + 1)) {
                ++written;
            }
            check(contacts == written, model + ": " + std::to_string(contacts) + " of its " +
                                           std::to_string(written) + " contacts scaled");
            for (const double heading : headings) {
                const auto key = std::pair{model, heading};
                if (as_committed.count(key) == 0) {
                    as_committed[key] = put_down(committed, model, heading);
                }
                const Place start_a = as_committed[key].first;
                const Place rest_a = as_committed[key].second;
                const auto [start_b, rest_b] = put_down(scaled, model, heading);
                const auto [start_ft, start_deg] = apart(start_a, start_b);
                const auto [rest_ft, rest_deg] = apart(rest_a, rest_b);
                char line[320];
                std::snprintf(line, sizeof line,
                              "%s facing %.0f, damping x%.2f: started %.2g ft and %.2g "
                              "degrees, and rested %.4f ft and %.4f degrees, from her "
                              "committed damping's (pitch at rest %.3f, against %.3f)",
                              model.c_str(), heading, factor, start_ft, start_deg, rest_ft,
                              rest_deg, rest_b.pitch, rest_a.pitch);
                std::printf("  %s\n", line);
                const auto left = left_out.find({model, heading, factor});
                if (left != left_out.end()) {
                    ++named_seen;
                    std::printf("    left out of the rest: %s\n", left->second);
                    if (!(start_ft < 1e-6 && start_deg < 1e-6)) {
                        moved += std::string("\n    ") + line;
                    }
                } else if (!(start_ft < 1e-6 && start_deg < 1e-6 && rest_deg < 2.0)) {
                    moved += std::string("\n    ") + line;
                }
                ++compared;
            }
        }
        models = count.size();
    }
    std::filesystem::remove_all(scratch);
    check(moved.empty(), "set down elsewhere for another damping:" + moved);
    check(named_seen == left_out.size(), std::to_string(named_seen) + " of the " +
                                             std::to_string(left_out.size()) +
                                             " left out of the rest were met");
    // **Coverage, asserted**: every flight model, each way on the slope, at
    // both scalings.
    const std::size_t space = 2 * std::size(headings) * models;
    check(models == 16, std::to_string(models) + " flight models walked, not sixteen");
    check(compared == space,
          std::to_string(compared) + " set-downs compared, of " + std::to_string(space));
}

GLIDESLOPE_TEST(on_level_terrain_a_start_at_rest_is_tilted_not_at_all) {
    // **Level ground is as it was before a start was tilted with the
    // ground** (2026-12-02): on terrain of one height everywhere the ground's
    // tilt is exactly nought - not a rounding of it - so a start at rest
    // takes the very path it took before, bit for bit (initialize runs her
    // initial conditions again only for a tilt or a tail wheel): a nose-wheel
    // aeroplane level, a tail-wheel one at her standing pitch, neither
    // rolled. Every flight model, facing every eighth of a turn, north and
    // south of the equator, at sea level and at a high airfield.
    std::map<std::string, int> count;
    const std::filesystem::path jsbsim = damping_scaled(
        std::filesystem::temp_directory_path() /
            ("glideslope_level_" + std::to_string(std::random_device{}())),
        1.0, count);
    std::size_t walked = 0;
    std::string tilted;
    for (const auto& [model, contacts] : count) {
        for (const double latitude : {45.39772, -33.9461}) {
            for (const double metres : {0.0, 2000.0}) {
                for (int eighth = 0; eighth < 8; ++eighth) {
                    const double heading = 45.0 * eighth;
                    Aircraft a(jsbsim, model);
                    a.set_terrain(std::make_shared<FunctionTerrain>(
                        [metres](double, double) { return metres; }));
                    InitialConditions ic;
                    ic.latitude_deg = latitude;
                    ic.longitude_deg = 6.63538;
                    ic.heading_deg = heading;
                    ic.terrain_elevation_ft = metres * feet_per_metre;
                    ic.altitude_ft = metres * feet_per_metre;
                    a.initialize(ic);
                    const auto tilt = a.ground_tilt(latitude, ic.longitude_deg, heading);
                    const auto s = a.stance();
                    const double standing =
                        s.found && s.tail_wheel ? s.standing_pitch_deg : 0.0;
                    const double pitch = a.property("attitude/theta-deg");
                    const double roll = a.property("attitude/phi-deg");
                    char line[220];
                    std::snprintf(line, sizeof line,
                                  "%s at %.2f, %.0f m, facing %.0f: tilt %.3g, %.3g; pitch "
                                  "%.17g against %.17g, roll %.3g",
                                  model.c_str(), latitude, metres, heading, tilt.pitch_deg,
                                  tilt.roll_deg, pitch, standing, roll);
                    if (tilt.pitch_deg != 0.0 || tilt.roll_deg != 0.0 ||
                        std::abs(pitch - standing) > 1e-9 || std::abs(roll) > 1e-9) {
                        tilted += std::string("\n    ") + line;
                    }
                    ++walked;
                }
            }
        }
    }
    std::filesystem::remove_all(jsbsim);
    check(tilted.empty(), "tilted on level ground:" + tilted);
    // **Coverage, asserted.**
    const std::size_t space = count.size() * 2 * 2 * 8;
    check(count.size() == 16, std::to_string(count.size()) + " flight models, not sixteen");
    check(walked == space,
          std::to_string(walked) + " starts walked, of " + std::to_string(space));
}
