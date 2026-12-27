#include "as_started.hpp"
#include "harness.hpp"

#include "sim/aircraft.hpp"
#include "sim/plan.hpp"
#include "sim/runway_condition.hpp"
#include "sim/terrain.hpp"
#include "sim/test_pilot.hpp"
#include "sim/weather.hpp"
#include "world/json.hpp"
#include "world/metar.hpp"
#include "world/weather.hpp"
#include "world/winds_aloft.hpp"
#include "net/messages.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <future>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using glideslope::test::check;
using glideslope::test::fail;
using glideslope::world::Metar;
using glideslope::world::MetarError;
using glideslope::world::parse_metar;

namespace {

std::string recorded_metars() {
    std::ifstream in(std::filesystem::path(GLIDESLOPE_TEST_SOURCE_DIR) /
                         "data/weather/aviationweather-metars-2026-09-17T1600Z.json",
                     std::ios::binary);
    check(static_cast<bool>(in), "can read the recorded METARs");
    return std::string(std::istreambuf_iterator<char>(in), {});
}

bool near(double a, double b, double tolerance) {
    return std::abs(a - b) <= tolerance;
}

} // namespace

GLIDESLOPE_TEST(every_recorded_metar_is_read_as_aviationweather_decodes_it) {
    // aviationweather.gov sends its own decoding of each report beside the raw
    // text: an independent reading to hold this one to.
    const std::string text = recorded_metars();
    const auto doc = glideslope::world::parse_json(text);
    const auto reports = glideslope::world::parse_aviationweather(text);
    check(reports.size() == 10 && doc.array().size() == 10, "ten reports");
    for (std::size_t i = 0; i < reports.size(); ++i) {
        const Metar& m = reports[i].metar;
        const auto& theirs = doc.array()[i];
        const std::string name = m.station;
        check(m.station == theirs.at("icaoId").string(), name + ": the station");
        check(m.temperature_c &&
                  near(*m.temperature_c, theirs.at("temp").number(), 0.05),
              name + ": the temperature");
        check(m.dewpoint_c && near(*m.dewpoint_c, theirs.at("dewp").number(), 0.05),
              name + ": the dew point");
        // Their speeds are whole knots, converted from metres a second where
        // the report gives those.
        check(
            m.wind_speed_kt && near(*m.wind_speed_kt, theirs.at("wspd").number(), 0.5),
            name + ": the wind speed, " + std::to_string(m.wind_speed_kt.value_or(-1)));
        const auto& wdir = theirs.at("wdir");
        if (wdir.kind() == glideslope::world::Json::Kind::string) {
            check(!m.wind_from_deg, name + ": a variable wind has no direction");
        } else {
            check(m.wind_from_deg && *m.wind_from_deg == wdir.number(),
                  name + ": the direction");
        }
        // Their altimeter settings are in hectopascals to a tenth, and an
        // A group is in hundredths of an inch - to within 0.17 hPa - so they
        // can differ by a quarter of a hectopascal.
        check(m.qnh_hpa && near(*m.qnh_hpa, theirs.at("altim").number(), 0.25),
              name + ": the pressure, " + std::to_string(m.qnh_hpa.value_or(-1)));
    }
}

GLIDESLOPE_TEST(
    every_recorded_metars_visibility_weather_and_cloud_are_read_as_aviationweather_decodes_them) {
    constexpr double metres_per_mile = 1609.344;
    int count = 0;
    for (const char* file : {"aviationweather-metars-2026-09-17T1600Z.json",
                             "aviationweather-gusts-2026-09-18T0800Z.json",
                             "aviationweather-shear-2026-09-18.json"}) {
        std::ifstream in(std::filesystem::path(GLIDESLOPE_TEST_SOURCE_DIR) /
                             "data/weather" / file,
                         std::ios::binary);
        check(static_cast<bool>(in), std::string("can read ") + file);
        const std::string text(std::istreambuf_iterator<char>(in), {});
        const auto doc = glideslope::world::parse_json(text);
        const auto reports = glideslope::world::parse_aviationweather(text);
        check(reports.size() == doc.array().size(),
              std::string("every report in ") + file);
        for (std::size_t i = 0; i < reports.size(); ++i) {
            ++count;
            const Metar& m = reports[i].metar;
            const auto& theirs = doc.array()[i];
            const std::string name = m.station;

            // Their visibility is in statute miles, to two decimals, or "6+"
            // and "10+" for at least that many; a report without one has none.
            const auto* visib = theirs.find("visib");
            if (visib == nullptr || visib->is_null()) {
                check(!m.visibility_m, name + ": no visibility reported, none read");
            } else if (visib->kind() == glideslope::world::Json::Kind::string) {
                const std::string v = visib->string();
                const double least = std::stod(v.substr(0, v.size() - 1));
                check(v.back() == '+' && m.visibility_m &&
                          *m.visibility_m >= least * metres_per_mile * 0.999,
                      name + ": a visibility of at least " + v + " miles");
            } else {
                check(m.visibility_m && near(*m.visibility_m / metres_per_mile,
                                             visib->number(), 0.006),
                      name + ": a visibility of " + std::to_string(visib->number()) +
                          " miles, read as " +
                          std::to_string(m.visibility_m.value_or(-1)) + " m");
            }

            // Their weather is the groups, as written, space-separated.
            std::string ours;
            for (const Metar::PresentWeather& w : m.weather) {
                if (!ours.empty()) {
                    ours += ' ';
                }
                ours += w.vicinity        ? "VC"
                        : w.intensity < 0 ? "-"
                        : w.intensity > 0 ? "+"
                                          : "";
                ours += w.descriptor;
                for (const std::string& p : w.phenomena) {
                    ours += p;
                }
            }
            const auto* wx = theirs.find("wxString");
            const std::string their_wx =
                wx != nullptr && !wx->is_null() ? wx->string() : "";
            check(ours == their_wx, name + ": the weather present, \"" + ours +
                                        "\" against \"" + their_wx + "\"");

            // Their cloud: each layer's cover and base, VV as OVX.
            const auto& clouds = theirs.at("clouds").array();
            check(m.clouds.size() == clouds.size(), name + ": every cloud layer");
            for (std::size_t c = 0; c < clouds.size() && c < m.clouds.size(); ++c) {
                using Cover = Metar::CloudLayer::Cover;
                const Cover cover = m.clouds[c].cover;
                const std::string code = cover == Cover::few         ? "FEW"
                                         : cover == Cover::scattered ? "SCT"
                                         : cover == Cover::broken    ? "BKN"
                                         : cover == Cover::overcast  ? "OVC"
                                                                     : "OVX";
                check(code == clouds[c].at("cover").string() &&
                          m.clouds[c].base_ft == clouds[c].at("base").number(),
                      name + ": cloud layer " + std::to_string(c + 1));
            }
        }
    }
    check(count == 18, "eighteen recorded reports");

    // What their decoding does not hold: cumulonimbus and towering cumulus,
    // CAVOK, and the reports of no cloud.
    const Metar abq = parse_metar("SPECI KABQ 180759Z COR 18027G37KT 3SM VCTS +RA BR "
                                  "SCT036CB BKN046 OVC100 18/16 "
                                  "A3039");
    check(abq.clouds.at(0).cumulonimbus && !abq.clouds.at(1).cumulonimbus,
          "KABQ's scattered layer at 3,600 ft is cumulonimbus");
    check(parse_metar("METAR XXXX 181200Z 27010KT 9999 FEW030TCU 20/10 Q1010")
              .clouds.at(0)
              .towering_cumulus,
          "towering cumulus");
    const Metar uuee = parse_metar(
        "METAR UUEE 171600Z 19004MPS CAVOK 18/09 Q1012 R24L/CLRD62 R24C/CLRD62 NOSIG");
    check(uuee.cavok && uuee.visibility_or_more && uuee.clouds.empty() &&
              uuee.weather.empty(),
          "CAVOK: 10 km or more, no cloud, no weather");
    check(parse_metar("METAR YSSY 171600Z AUTO 35005KT 9999 // NCD 11/07 Q1028")
                  .no_cloud &&
              parse_metar("METAR EGLL 171550Z AUTO 29014KT 9999 NCD 20/07 Q1010")
                  .no_cloud,
          "NCD: no cloud detected");

    // Statute miles as a whole number and a fraction, less than, and more than:
    // forms the recordings do not hold.
    const Metar mixed =
        parse_metar("METAR KXYZ 181200Z 00000KT 1 1/2SM BR OVC004 10/09 A2992");
    check(mixed.visibility_m &&
              near(*mixed.visibility_m, 1.5 * metres_per_mile, 1e-9) &&
              mixed.weather.size() == 1,
          "1 1/2SM is a mile and a half");
    const Metar low =
        parse_metar("METAR KXYZ 181200Z 00000KT M1/4SM FG VV002 10/10 A2992");
    check(low.visibility_or_less &&
              near(*low.visibility_m, 0.25 * metres_per_mile, 1e-9),
          "M1/4SM is less than a quarter of a mile");
    const Metar high = parse_metar("METAR KXYZ 181200Z 00000KT P6SM SKC 10/00 A2992");
    check(high.visibility_or_more &&
              near(*high.visibility_m, 6.0 * metres_per_mile, 1e-9) && high.no_cloud,
          "P6SM is more than six miles");
    // A trend's cloud is forecast, not observed.
    check(
        parse_metar("METAR RJAA 180630Z 03018KT 9999 BKN015 22/18 Q1021 WS R34R TEMPO "
                    "BKN014")
                .clouds.size() == 1,
        "a trend's cloud is not read as observed");
}

GLIDESLOPE_TEST(
    metar_groups_are_read_in_every_form_and_trends_are_not_read_as_observations) {
    Metar m = parse_metar(
        "SPECI KXYZ 051230Z COR 24015G28KT 200V280 3SM M05/M12 A2992 RMK AO2");
    check(m.station == "KXYZ" && m.day == 5 && m.hour == 12 && m.minute == 30,
          "station and time");
    check(*m.wind_from_deg == 240.0 && *m.wind_speed_kt == 15.0 && *m.gust_kt == 28.0,
          "wind with gusts");
    check(*m.wind_varies_from_deg == 200.0 && *m.wind_varies_to_deg == 280.0,
          "variability");
    check(*m.temperature_c == -5.0 && *m.dewpoint_c == -12.0, "negative temperatures");
    check(near(*m.qnh_hpa, 29.92 * 33.8639, 1e-9), "inches of mercury to hectopascals");

    m = parse_metar("UUEE 171600Z 19004G09MPS CAVOK 18/09 Q1012");
    check(near(*m.wind_speed_kt, 4 * 3600.0 / 1852.0, 1e-9) &&
              near(*m.gust_kt, 9 * 3600.0 / 1852.0, 1e-9),
          "metres a second to knots");
    m = parse_metar("LXXX 171600Z 27036KMH 9999 12/M01 Q0998");
    check(near(*m.wind_speed_kt, 36 / 1.852, 1e-9), "kilometres an hour to knots");
    check(*m.qnh_hpa == 998.0 && *m.dewpoint_c == -1.0,
          "a QNH below 1000 and a negative dew point");
    m = parse_metar("EGXX 171600Z 00000KT 9999 20/ Q1020");
    check(*m.wind_speed_kt == 0.0 && *m.wind_from_deg == 0.0, "calm");
    check(*m.temperature_c == 20.0 && !m.dewpoint_c, "a temperature with no dew point");
    m = parse_metar("EGXX 171600Z /////KT 9999 ///// Q////");
    check(!m.wind_speed_kt && !m.wind_from_deg && !m.temperature_c && !m.qnh_hpa,
          "unreported groups are unreported");
    m = parse_metar("KBOS 171554Z 08011KT 8SM 22/18 A3022 RMK AO2 SLP233 T02220178");
    check(*m.temperature_c == 22.2 && *m.dewpoint_c == 17.8, "the T remark's tenths");
    m = parse_metar("PABR 171553Z AUTO 30005KT 10SM 00/M04 A2984 RMK AO2 T00001039");
    check(*m.temperature_c == 0.0 && near(*m.dewpoint_c, -3.9, 1e-12),
          "a negative T remark");
    m = parse_metar(
        "ZBAA 171600Z 11003MPS 2800 BR 23/20 Q1018 BECMG TL1640 27015KT 3200 25/15");
    check(*m.wind_from_deg == 110.0 && *m.temperature_c == 23.0,
          "a trend's wind and temperature are not the observation's");

    for (const char* bad : {"", "171600Z 27010KT", "YSSY 27010KT 9999", "METAR"}) {
        try {
            parse_metar(bad);
            fail(std::string("accepted \"") + bad + "\"");
        } catch (const MetarError&) {
        }
    }
}

GLIDESLOPE_TEST(
    a_recorded_metar_sets_the_surface_wind_temperature_and_pressure_it_reports) {
    constexpr double fps_per_knot = 1852.0 / 3600.0 / 0.3048;
    constexpr double radians = 3.14159265358979323846 / 180.0;
    for (const auto& report :
         glideslope::world::parse_aviationweather(recorded_metars())) {
        const Metar& m = report.metar;
        const std::string name = m.station;
        glideslope::sim::Aircraft aircraft(GLIDESLOPE_TEST_DATA_DIR, "c172p");
        glideslope::sim::InitialConditions ic;
        ic.latitude_deg = report.latitude_deg;
        ic.longitude_deg = report.longitude_deg;
        ic.terrain_elevation_ft = report.elevation_m / 0.3048;
        ic.altitude_ft = ic.terrain_elevation_ft;
        aircraft.initialize(ic);
        aircraft.set_weather(std::make_shared<glideslope::sim::SteadyWeather>(
            glideslope::world::surface_conditions(report)));
        aircraft.step();

        // The wind blows from where the report says, as fast.
        double north = 0.0;
        double east = 0.0;
        if (m.wind_from_deg) {
            north =
                -*m.wind_speed_kt * fps_per_knot * std::cos(*m.wind_from_deg * radians);
            east =
                -*m.wind_speed_kt * fps_per_knot * std::sin(*m.wind_from_deg * radians);
        }
        check(near(aircraft.property("atmosphere/wind-north-fps"), north, 0.01) &&
                  near(aircraft.property("atmosphere/wind-east-fps"), east, 0.01),
              name + ": the wind");
        // The air at the station is the temperature the report says.
        const double celsius = aircraft.property("atmosphere/T-R") / 1.8 - 273.15;
        check(near(celsius, *m.temperature_c, 0.05),
              name + ": " + std::to_string(celsius) + " C at the station, the report " +
                  std::to_string(*m.temperature_c));
        // And the sea-level pressure is its QNH.
        const double hpa = aircraft.property("atmosphere/P-sl-psf") / 2.0885434233;
        check(near(hpa, *m.qnh_hpa, 0.01), name + ": QNH " + std::to_string(hpa) +
                                               ", the report " +
                                               std::to_string(*m.qnh_hpa));
    }
}

namespace {

std::string recorded_winds_aloft() {
    std::ifstream in(std::filesystem::path(GLIDESLOPE_TEST_SOURCE_DIR) /
                         "data/weather/open-meteo-sydney-2026-09-17.json",
                     std::ios::binary);
    check(static_cast<bool>(in), "can read the recorded winds aloft");
    return std::string(std::istreambuf_iterator<char>(in), {});
}

glideslope::world::SurfaceReport sydney_metar() {
    for (auto& r : glideslope::world::parse_aviationweather(recorded_metars())) {
        if (r.metar.station == "YSSY") {
            return r;
        }
    }
    fail("no YSSY report");
}

constexpr double fps_per_mps = 1.0 / 0.3048;

// The wind JSBSim is given at `height_m`, one step into a flight there.
std::pair<double, double> jsbsim_wind(std::shared_ptr<glideslope::sim::Weather> weather,
                                      double height_m) {
    glideslope::sim::Aircraft aircraft(GLIDESLOPE_TEST_DATA_DIR, "c172p");
    glideslope::sim::InitialConditions ic;
    ic.latitude_deg = -33.95;
    ic.longitude_deg = 151.18;
    ic.altitude_ft = height_m * fps_per_mps;
    ic.terrain_elevation_ft = 0.0;
    ic.airspeed_kts = 100.0;
    aircraft.set_weather(std::move(weather));
    aircraft.initialize(ic);
    aircraft.step();
    return {aircraft.property("atmosphere/wind-north-fps"),
            aircraft.property("atmosphere/wind-east-fps")};
}

} // namespace

GLIDESLOPE_TEST(
    a_recorded_winds_aloft_response_sets_the_wind_at_every_level_it_reports_and_between) {
    const std::string text = recorded_winds_aloft();
    const auto profile = glideslope::world::parse_open_meteo(text, "2026-09-17T16:00");
    check(profile.levels.size() == 19, "all 19 pressure levels");

    // Each level as the response gives it, read here from the JSON directly.
    const auto doc = glideslope::world::parse_json(text);
    const auto& hourly = doc.at("hourly");
    constexpr std::size_t hour = 16;
    for (const auto& level : profile.levels) {
        const std::string l =
            std::to_string(static_cast<int>(level.pressure_hpa)) + "hPa";
        const double speed = hourly.at("wind_speed_" + l).array()[hour].number();
        const double from = hourly.at("wind_direction_" + l).array()[hour].number() *
                            3.14159265358979323846 / 180;
        const double h = hourly.at("geopotential_height_" + l).array()[hour].number();
        check(near(level.wind_north_mps, -speed * std::cos(from), 1e-9) &&
                  near(level.wind_east_mps, -speed * std::sin(from), 1e-9) &&
                  near(level.temperature_c,
                       hourly.at("temperature_" + l).array()[hour].number(), 1e-9),
              l + ": the wind and temperature the response gives");
        // Geometric height is geopotential height a little stretched: by 90 m
        // at 24 km.
        check(level.height_m >= h && level.height_m - h < h * h / 6.0e6,
              l + ": its height");
    }

    glideslope::world::WeatherReport report;
    report.surface = sydney_metar();
    report.aloft = profile;
    const auto weather =
        std::make_shared<glideslope::world::ReportedWeather>(report, nullptr, 0.0);
    const double surface = report.surface.elevation_m + 10.0;
    const auto surface_wind = glideslope::world::surface_conditions(report.surface);

    int levels = 0;
    const glideslope::world::AloftLevel* below = nullptr;
    for (const auto& level : profile.levels) {
        if (level.height_m <= surface) {
            continue; // under the ground's wind
        }
        const auto [north, east] = jsbsim_wind(weather, level.height_m);
        check(near(north, level.wind_north_mps * fps_per_mps, 0.01) &&
                  near(east, level.wind_east_mps * fps_per_mps, 0.01),
              std::to_string(level.pressure_hpa) +
                  " hPa: JSBSim's wind at the level's height");
        // Halfway up from the level below - or from the surface - the wind is
        // halfway between.
        const double from_height = below != nullptr ? below->height_m : surface;
        const double from_north =
            below != nullptr ? below->wind_north_mps : surface_wind.wind_north_mps;
        const double from_east =
            below != nullptr ? below->wind_east_mps : surface_wind.wind_east_mps;
        const auto [mid_north, mid_east] =
            jsbsim_wind(weather, (from_height + level.height_m) / 2);
        check(near(mid_north, (from_north + level.wind_north_mps) / 2 * fps_per_mps,
                   0.01) &&
                  near(mid_east, (from_east + level.wind_east_mps) / 2 * fps_per_mps,
                       0.01),
              std::to_string(level.pressure_hpa) +
                  " hPa: halfway up to it, the wind halfway");
        below = &level;
        ++levels;
    }
    check(levels == 19,
          "every level above the surface - all 19 at Sydney - was flown through");
}

namespace {

struct Drift {
    double east_m = 0.0; // over the measured minute
    double turbulence_rms_fps[3] = {0.0, 0.0, 0.0};
    double turbulence_max_fps = 0.0;
    double worst_bank_deg = 0.0;
    double final_latitude = 0.0;
};

// Sixty seconds held on a northerly heading at 3,000 ft, after ten to settle,
// in `weather`.
Drift fly_north(std::shared_ptr<glideslope::sim::Weather> weather) {
    glideslope::sim::Aircraft aircraft(GLIDESLOPE_TEST_DATA_DIR, "c172p");
    glideslope::sim::InitialConditions ic;
    ic.latitude_deg = 0.0;
    ic.longitude_deg = 20.0;
    ic.altitude_ft = 3000.0;
    ic.terrain_elevation_ft = 0.0;
    ic.heading_deg = 0.0;
    ic.airspeed_kts = 100.0;
    if (weather) {
        aircraft.set_weather(std::move(weather));
    }
    aircraft.initialize(ic);
    glideslope::sim::TestPilot pilot(aircraft);
    Drift d;
    double start_longitude = 0.0;
    double sums[3] = {0.0, 0.0, 0.0};
    int samples = 0;
    for (int i = 0; i < 70 * 120; ++i) {
        const auto s = aircraft.state();
        double error = std::remainder(0.0 - s.heading_deg, 360.0);
        glideslope::sim::Controls c = glideslope::test::controls_as_started(aircraft);
        c.throttle = 0.7;
        c.elevator = pilot.pitch_to(pilot.pitch_for_altitude(3000.0));
        c.aileron = pilot.roll_to(std::clamp(error * 2.0, -15.0, 15.0));
        c.rudder = pilot.coordinate();
        aircraft.set_controls(c);
        aircraft.step();
        if (i == 10 * 120) {
            start_longitude = aircraft.state().longitude_deg;
        }
        if (i >= 10 * 120) {
            int k = 0;
            for (const char* p :
                 {"atmosphere/turb-north-fps", "atmosphere/turb-east-fps",
                  "atmosphere/turb-down-fps"}) {
                const double v = aircraft.property(p);
                sums[k++] += v * v;
                d.turbulence_max_fps = std::max(d.turbulence_max_fps, std::abs(v));
            }
            ++samples;
            d.worst_bank_deg =
                std::max(d.worst_bank_deg, std::abs(aircraft.state().roll_deg));
        }
    }
    const auto s = aircraft.state();
    // On the equator a degree of longitude is 111,319.5 m.
    d.east_m = (s.longitude_deg - start_longitude) * 111319.49;
    for (int k = 0; k < 3; ++k) {
        d.turbulence_rms_fps[k] = std::sqrt(sums[k] / samples);
    }
    d.final_latitude = s.latitude_deg;
    return d;
}

} // namespace

GLIDESLOPE_TEST(
    an_aircraft_in_a_steady_crosswind_drifts_with_it_and_turbulence_disturbs_it_only_when_on) {
    constexpr double knot = 1852.0 / 3600.0;
    const Drift still = fly_north(nullptr);

    // Twenty knots from the west, no turbulence: a minute on a northerly
    // heading drifts the aircraft east by what twenty knots covers in a minute.
    glideslope::sim::Conditions westerly;
    westerly.wind_east_mps = 20.0 * knot;
    westerly.wind_at_20ft_mps = 20.0 * knot;
    const Drift drifted =
        fly_north(std::make_shared<glideslope::sim::SteadyWeather>(westerly));
    const double expected = 20.0 * knot * 60.0;
    const double drift = drifted.east_m - still.east_m;
    check(std::abs(drift - expected) < 0.02 * expected,
          "drifted " + std::to_string(drift) + " m east, the wind predicts " +
              std::to_string(expected));
    check(drifted.turbulence_max_fps == 0.0,
          "no turbulence when it is off: not a single step's worth");

    // The same wind with moderate turbulence (severity 3): JSBSim's MIL-F-8785C
    // intensity at 3,000 ft is 7.21 ft/s. Each component's RMS over the minute
    // must be within 0.4 and 1.6 of it, no gust over five times it, and the
    // aircraft - still held on its heading - never banked past 30 degrees.
    glideslope::sim::Conditions rough = westerly;
    rough.turbulence_severity = 3;
    const Drift shaken =
        fly_north(std::make_shared<glideslope::sim::SteadyWeather>(rough));
    constexpr double sigma = 6.9 + (3000.0 - 1750.0) / (3750.0 - 1750.0) * (7.4 - 6.9);
    for (int k = 0; k < 3; ++k) {
        check(shaken.turbulence_rms_fps[k] > 0.4 * sigma &&
                  shaken.turbulence_rms_fps[k] < 1.6 * sigma,
              "turbulence component " + std::to_string(k) + " RMS " +
                  std::to_string(shaken.turbulence_rms_fps[k]) + " ft/s, sigma " +
                  std::to_string(sigma));
    }
    check(shaken.turbulence_max_fps < 5.0 * sigma,
          "no gust over five sigma: " + std::to_string(shaken.turbulence_max_fps));
    check(shaken.worst_bank_deg < 30.0,
          "banked at most " + std::to_string(shaken.worst_bank_deg));
    check(shaken.final_latitude != drifted.final_latitude,
          "and it did disturb the flight");

    // The same turbulence twice is the same flight.
    const Drift again =
        fly_north(std::make_shared<glideslope::sim::SteadyWeather>(rough));
    check(again.final_latitude == shaken.final_latitude &&
              again.east_m == shaken.east_m,
          "turbulence repeats exactly");
}

GLIDESLOPE_TEST(
    a_new_weather_report_blends_in_over_its_interval_with_no_step_in_the_wind) {
    // Ten knots from the west, then at thirty seconds a report of thirty knots
    // from the east and 10 hPa lower, blended over sixty seconds.
    glideslope::world::WeatherReport before;
    before.surface = sydney_metar();
    before.surface.metar.wind_from_deg = 270.0;
    before.surface.metar.wind_speed_kt = 10.0;
    before.surface.metar.qnh_hpa = 1013.0;
    glideslope::world::WeatherReport after = before;
    after.surface.metar.wind_from_deg = 90.0;
    after.surface.metar.wind_speed_kt = 30.0;
    after.surface.metar.qnh_hpa = 1003.0;
    const auto weather =
        std::make_shared<glideslope::world::ReportedWeather>(before, nullptr, 60.0);

    glideslope::sim::Aircraft aircraft(GLIDESLOPE_TEST_DATA_DIR, "c172p");
    glideslope::sim::InitialConditions ic;
    ic.latitude_deg = -33.95;
    ic.longitude_deg = 151.18;
    ic.altitude_ft = 3000.0;
    ic.airspeed_kts = 100.0;
    aircraft.set_weather(weather);
    aircraft.initialize(ic);

    constexpr double fps_per_knot = 1852.0 / 3600.0 / 0.3048;
    const double east_before = 10.0 * fps_per_knot;
    const double east_after = -30.0 * fps_per_knot;
    // The most the wind may change in a step: the whole change spread evenly.
    const double largest_step = std::abs(east_after - east_before) / (60.0 * 120.0);
    double previous = 0.0;
    double worst_step = 0.0;
    bool updated = false;
    for (int i = 0; i < 100 * 120; ++i) {
        const double t = aircraft.state().sim_time_s;
        if (!updated && t >= 30.0) {
            weather->update(after, t);
            updated = true;
        }
        aircraft.step();
        const double east = aircraft.property("atmosphere/wind-east-fps");
        if (i > 0) {
            worst_step = std::max(worst_step, std::abs(east - previous));
        }
        previous = east;
        const double now = aircraft.state().sim_time_s;
        if (i == 25 * 120) {
            check(near(east, east_before, 1e-6), "before the report, the old wind");
        }
        if (i == 60 * 120) {
            check(near(east, (east_before + east_after) / 2, 0.1),
                  "halfway through, the wind halfway: " + std::to_string(east) +
                      " at " + std::to_string(now) + " s");
            check(near(aircraft.property("atmosphere/P-sl-psf") / 2.0885434233, 1008.0,
                       0.1),
                  "and the pressure halfway");
        }
    }
    check(near(previous, east_after, 1e-6), "after the interval, the new wind");
    check(worst_step <= largest_step * 1.01 + 1e-9,
          "no step larger than an even spread of the change: " +
              std::to_string(worst_step) + " ft/s against " +
              std::to_string(largest_step));
}

GLIDESLOPE_TEST(
    an_instant_is_named_by_the_utc_hour_it_falls_in_as_open_meteo_names_hours) {
    using namespace std::chrono;
    using glideslope::world::utc_hour;
    check(utc_hour(sys_days{2026y / September / 17} + 16h + 59min + 59s) ==
              "2026-09-17T16:00",
          "the hour an instant falls in");
    check(utc_hour(sys_days{2024y / February / 29}) == "2024-02-29T00:00",
          "midnight on a leap day");
    check(utc_hour(sys_days{1969y / December / 31} + 23h + 30min) == "1969-12-31T23:00",
          "before 1970, still the hour it falls in");
}

GLIDESLOPE_TEST(
    the_weather_now_at_an_airfield_is_fetched_from_aviationweather_and_open_meteo) {
    // What is not a station never reaches a URL.
    const glideslope::world::Fetch never =
        [](const std::string& url) -> glideslope::platform::HttpResponse {
        fail("fetched " + url);
    };
    for (const char* bad : {"", "YSS", "YSSYX", "YS&Y", "YS Y", "Y%53Y"}) {
        try {
            glideslope::world::fetch_metar(bad, never);
            fail(std::string("accepted the station \"") + bad + "\"");
        } catch (const MetarError&) {
        }
    }

    const auto now = std::chrono::system_clock::now();
    const std::string hour = glideslope::world::utc_hour(now);
    const glideslope::world::Fetch fetch = glideslope::world::http_fetch();
    glideslope::world::WeatherReport report;
    // **A service that does not answer is a skip, wherever the network is
    // required**: the weather is live and somebody else's, and never kept, as
    // the HUD tests have it (client.cmake). An answer that is not the report
    // asked for - a refusal, JSON that is not a METAR - is a failure.
    try {
        report = glideslope::world::fetch_weather("yssy", hour, fetch);
    } catch (const glideslope::world::ServiceUnavailable& e) {
        // The service and the status are in what it says: "the weather could
        // not be had: could not download https://aviationweather.gov/...:
        // status 403 ...", or the timeout's own words.
        glideslope::test::skip(e.what());
    }

    // Sydney's latest METAR: its station, where it is, and weather that could be
    // Sydney's, observed today or yesterday.
    const Metar& m = report.surface.metar;
    check(m.station == "YSSY", "the station asked for, in capitals");
    check(near(report.surface.latitude_deg, -33.946, 0.01) &&
              near(report.surface.longitude_deg, 151.177, 0.01) &&
              near(report.surface.elevation_m, 6.0, 10.0),
          "where Sydney airport is");
    const std::chrono::year_month_day today(std::chrono::floor<std::chrono::days>(now));
    const std::chrono::year_month_day yesterday(
        std::chrono::floor<std::chrono::days>(now) - std::chrono::days(1));
    check(m.day == static_cast<int>(static_cast<unsigned>(today.day())) ||
              m.day == static_cast<int>(static_cast<unsigned>(yesterday.day())),
          "observed today or yesterday: day " + std::to_string(m.day));
    // **A wind, or none and that said**: a station whose anemometer is out
    // reports `/////KT` (Sydney's 0030Z, 2026-12-01), and the forecast's 10 m
    // wind stands in for it
    // (a_report_with_no_wind_flies_the_forecasts_wind_at_10_m_and_says_so).
    if (m.wind_speed_kt) {
        check(*m.wind_speed_kt >= 0.0 && *m.wind_speed_kt < 100.0, "a wind");
    } else {
        // Not a group the parser missed (`27015P99KT`): every word of the
        // report in knots, metres or kilometres an hour is a missing wind,
        // `/////KT`, or there is none.
        std::istringstream words(m.raw);
        for (std::string w; words >> w;) {
            const bool a_speed = w.ends_with("KT") || w.ends_with("MPS") || w.ends_with("KMH");
            check(!a_speed || w.starts_with("/////"),
                  "no wind read, but the report has the wind group " + w + ": " + m.raw);
        }
        const std::string said = glideslope::world::surface_wind_said(report);
        std::printf("%s reports no wind: %s\n", m.raw.c_str(), said.c_str());
        check(said.find("the forecast's at 10 m") != std::string::npos,
              "no wind reported, and the forecast's flown instead: " + said);
    }
    check(m.temperature_c && *m.temperature_c > -10.0 && *m.temperature_c < 50.0,
          "a temperature");
    check(m.qnh_hpa && *m.qnh_hpa > 950.0 && *m.qnh_hpa < 1060.0, "a pressure");

    // The winds aloft over it, for this hour: every level, each higher and so
    // at lower pressure than the one below, colder in the jet stream's levels
    // than near the ground, and 500 hPa where 500 hPa is.
    const auto& aloft = *report.aloft;
    check(aloft.time == hour, "the hour asked for");
    check(near(aloft.latitude_deg, report.surface.latitude_deg, 0.25) &&
              near(aloft.longitude_deg, report.surface.longitude_deg, 0.25),
          "over the station");
    check(aloft.levels.size() == 19, "all 19 levels");
    for (std::size_t i = 1; i < aloft.levels.size(); ++i) {
        check(aloft.levels[i].height_m > aloft.levels[i - 1].height_m &&
                  aloft.levels[i].pressure_hpa < aloft.levels[i - 1].pressure_hpa,
              "levels in order of height and pressure");
    }
    for (const auto& level : aloft.levels) {
        if (level.pressure_hpa == 500.0) {
            check(level.height_m > 5000.0 && level.height_m < 6200.0,
                  "500 hPa at " + std::to_string(level.height_m) + " m");
        }
        if (level.pressure_hpa == 200.0) {
            check(level.temperature_c < -30.0, "200 hPa is cold");
        }
    }

    // A station with nothing to report says so.
    try {
        glideslope::world::fetch_metar("ZZZZ", fetch);
        fail("a METAR for ZZZZ");
    } catch (const MetarError& e) {
        check(std::string(e.what()).find("no METAR for ZZZZ") != std::string::npos,
              e.what());
    }
}

GLIDESLOPE_TEST(
    a_recorded_response_sets_the_wind_near_the_ground_through_its_boundary_layer) {
    std::ifstream in(std::filesystem::path(GLIDESLOPE_TEST_SOURCE_DIR) /
                         "data/weather/open-meteo-sydney-2026-09-18.json",
                     std::ios::binary);
    check(static_cast<bool>(in),
          "can read the recorded forecast with near-ground winds");
    const std::string text(std::istreambuf_iterator<char>(in), {});
    const auto profile = glideslope::world::parse_open_meteo(text, "2026-09-18T08:00");

    // The forecast's winds near the ground, as the response gives them.
    const auto doc = glideslope::world::parse_json(text);
    const auto& hourly = doc.at("hourly");
    constexpr std::size_t hour = 8;
    constexpr double radians = 3.14159265358979323846 / 180.0;
    check(profile.near_ground.size() == 4, "four heights near the ground");
    for (const auto& w : profile.near_ground) {
        const std::string h = std::to_string(static_cast<int>(w.height_m)) + "m";
        const double speed = hourly.at("wind_speed_" + h).array()[hour].number();
        const double from =
            hourly.at("wind_direction_" + h).array()[hour].number() * radians;
        check(near(w.wind_north_mps, -speed * std::cos(from), 1e-9) &&
                  near(w.wind_east_mps, -speed * std::sin(from), 1e-9),
              h + ": the wind the response gives");
    }

    glideslope::world::WeatherReport report;
    report.surface = sydney_metar();
    report.aloft = profile;
    const double ground = report.surface.elevation_m;
    const auto surface = glideslope::world::surface_conditions(report.surface);
    const auto wind_at = [&](double above_ground) {
        return glideslope::world::conditions_at(report, ground + above_ground);
    };

    // At 80, 120 and 180 m the forecast's wind; at 10 m the METAR's.
    for (const auto& w : profile.near_ground) {
        const auto c = wind_at(w.height_m);
        const auto& expected = w.height_m > 10.0 ? w : profile.near_ground.front();
        const double north =
            w.height_m > 10.0 ? expected.wind_north_mps : surface.wind_north_mps;
        const double east =
            w.height_m > 10.0 ? expected.wind_east_mps : surface.wind_east_mps;
        check(near(c.wind_north_mps, north, 1e-9) && near(c.wind_east_mps, east, 1e-9),
              std::to_string(w.height_m) + " m: the wind there");
    }
    // Between them, logarithmic in height: at 30 m, between 10 and 80.
    const auto& at80 = profile.near_ground[1];
    const double t = std::log(30.0 / 10.0) / std::log(80.0 / 10.0);
    const auto c30 = wind_at(30.0);
    check(near(c30.wind_north_mps,
               surface.wind_north_mps +
                   t * (at80.wind_north_mps - surface.wind_north_mps),
               1e-9),
          "30 m: logarithmically between 10 and 80 m");
    // Below the anemometer, falling logarithmically to nothing at 3 cm.
    const double factor = std::log(2.0 / 0.03) / std::log(10.0 / 0.03);
    const auto c2 = wind_at(2.0);
    check(near(c2.wind_north_mps, surface.wind_north_mps * factor, 1e-9) &&
              near(c2.wind_east_mps, surface.wind_east_mps * factor, 1e-9),
          "2 m: the METAR's wind, " + std::to_string(factor) + " of it");
    check(wind_at(0.02).wind_north_mps == 0.0, "below 3 cm, still air");

    // A 3-degree approach from 300 m flies down through the profile: the wind
    // JSBSim is given, before every step, is the profile's at the aircraft's
    // height.
    auto weather =
        std::make_shared<glideslope::world::ReportedWeather>(report, nullptr, 0.0);
    glideslope::sim::Aircraft aircraft(GLIDESLOPE_TEST_DATA_DIR, "c172p");
    glideslope::sim::InitialConditions ic;
    ic.latitude_deg = report.surface.latitude_deg;
    ic.longitude_deg = report.surface.longitude_deg;
    ic.altitude_ft = (ground + 300.0) / 0.3048;
    ic.terrain_elevation_ft = ground / 0.3048;
    ic.airspeed_kts = 70.0;
    ic.engine_running = true;
    aircraft.set_weather(weather);
    aircraft.initialize(ic);
    glideslope::sim::TestPilot pilot(aircraft);
    const double descent_mps = 70.0 * 1852.0 / 3600.0 * std::tan(3.0 * radians);
    double worst = 0.0;
    double lowest_m = 300.0;
    double first_north = 0.0;
    double last_north = 0.0;
    for (int i = 0; i < 180 * 120; ++i) {
        const double height =
            aircraft.property("position/geod-alt-ft") * 0.3048 - ground;
        if (height < 15.0) {
            break;
        }
        const double target = ground + std::max(10.0, 300.0 - descent_mps * i / 120.0);
        glideslope::sim::Controls c = glideslope::test::controls_as_started(aircraft);
        c.throttle = 0.35;
        c.elevator = pilot.pitch_to(pilot.pitch_for_altitude(target / 0.3048));
        c.aileron = pilot.roll_to(0.0);
        c.rudder = pilot.coordinate();
        aircraft.set_controls(c);
        const auto expected = glideslope::world::conditions_at(report, ground + height);
        aircraft.step();
        const double north = aircraft.property("atmosphere/wind-north-fps");
        worst =
            std::max(worst, std::abs(north - expected.wind_north_mps * fps_per_mps));
        if (i == 0) {
            first_north = north;
        }
        last_north = north;
        lowest_m = std::min(lowest_m, height);
    }
    check(lowest_m < 30.0, "the approach reached 30 m: " + std::to_string(lowest_m));
    check(worst < 0.01,
          "the wind all the way down is the profile's, within 0.01 ft/s: " +
              std::to_string(worst));
    check(std::abs(first_north - last_north) > 0.5, "and it changed on the way down");
}

GLIDESLOPE_TEST(
    a_report_with_no_wind_flies_the_forecasts_wind_at_10_m_and_says_so) {
    // Sydney's 0030Z report on 2026-12-01, as aviationweather.gov gave it:
    // `/////KT`, its anemometer out, and no wdir or wspd in its JSON.
    const auto read = [](const char* name) {
        std::ifstream in(std::filesystem::path(GLIDESLOPE_TEST_SOURCE_DIR) / "data/weather" / name,
                         std::ios::binary);
        check(static_cast<bool>(in), std::string("can read ") + name);
        return std::string(std::istreambuf_iterator<char>(in), {});
    };
    const std::string json = read("aviationweather-no-wind-yssy-2026-12-01T0030Z.json");
    const auto doc = glideslope::world::parse_json(json);
    check(doc.array().size() == 1, "one report recorded");
    const auto& item = doc.array().front();
    check(item.at("rawOb").string().find(" /////KT ") != std::string::npos &&
              item.find("wdir") == nullptr && item.find("wspd") == nullptr,
          "the recording is a missing wind, with no wdir or wspd");

    // Read: no wind, and everything else it reports.
    const auto reports = glideslope::world::parse_aviationweather(json);
    check(reports.size() == 1, "one report read");
    glideslope::world::WeatherReport report;
    report.surface = reports.front();
    const Metar& m = report.surface.metar;
    check(m.station == "YSSY" && m.day == 1 && m.hour == 0 && m.minute == 30,
          "Sydney at 0030Z on the 1st");
    check(!m.wind_speed_kt && !m.wind_from_deg && !m.gust_kt, "no wind read");
    check(m.temperature_c && *m.temperature_c == 22.0 && m.qnh_hpa && *m.qnh_hpa == 1024.0 &&
              m.visibility_m && *m.visibility_m == 10000.0 && m.clouds.size() == 2,
          "its temperature, QNH, visibility and cloud read");

    // With no forecast over it, calm air, and that said.
    {
        const auto c = glideslope::world::surface_conditions(report);
        check(c.wind_north_mps == 0.0 && c.wind_east_mps == 0.0, "no forecast: calm");
        check(glideslope::world::surface_wind_said(report) ==
                  "no wind reported, and no forecast wind near the ground: calm",
              "no forecast: said calm, not " + glideslope::world::surface_wind_said(report));
    }

    // With the forecast over it, the forecast's wind 10 m above the ground -
    // the anemometer's height - stands in for the METAR's, and is said.
    report.aloft = glideslope::world::parse_open_meteo(
        read("open-meteo-sydney-2026-09-18.json"), "2026-09-18T08:00");
    const auto& at10 = report.aloft->near_ground.front();
    check(at10.height_m == 10.0, "the forecast's lowest wind is at 10 m");
    const double ten_kt = std::hypot(at10.wind_north_mps, at10.wind_east_mps) * 3600.0 / 1852.0;
    check(ten_kt > 1.0, "the forecast's 10 m wind is a wind: " + std::to_string(ten_kt) + " kt");
    const auto c = glideslope::world::surface_conditions(report);
    check(c.wind_north_mps == at10.wind_north_mps && c.wind_east_mps == at10.wind_east_mps,
          "at the station, the forecast's 10 m wind");
    check(c.temperature_offset_c ==
                  glideslope::world::surface_conditions(report.surface).temperature_offset_c &&
              c.sea_level_pressure_hpa == 1024.0,
          "and the report's temperature and pressure");
    const double ground = report.surface.elevation_m;
    const auto at = [&](double above_ground) {
        return glideslope::world::conditions_at(report, ground + above_ground);
    };
    check(near(at(10.0).wind_north_mps, at10.wind_north_mps, 1e-9) &&
              near(at(10.0).wind_east_mps, at10.wind_east_mps, 1e-9),
          "10 m above the ground: the forecast's 10 m wind");
    const double factor = std::log(2.0 / 0.03) / std::log(10.0 / 0.03);
    check(near(at(2.0).wind_north_mps, at10.wind_north_mps * factor, 1e-9) &&
              near(at(2.0).wind_east_mps, at10.wind_east_mps * factor, 1e-9),
          "2 m: falling logarithmically below it, as a reported wind does");
    constexpr double degrees = 180.0 / 3.14159265358979323846;
    const double from = std::fmod(
        std::atan2(-at10.wind_east_mps, -at10.wind_north_mps) * degrees + 360.0, 360.0);
    char expected[128];
    std::snprintf(expected, sizeof(expected),
                  "no wind reported; the forecast's at 10 m, from %03.0f at %.0f kt", from,
                  ten_kt);
    check(glideslope::world::surface_wind_said(report) == expected,
          "said: " + glideslope::world::surface_wind_said(report) + ", not " + expected);

    // JSBSim is given it, at the station.
    glideslope::sim::Aircraft aircraft(GLIDESLOPE_TEST_DATA_DIR, "c172p");
    glideslope::sim::InitialConditions ic;
    ic.latitude_deg = report.surface.latitude_deg;
    ic.longitude_deg = report.surface.longitude_deg;
    ic.terrain_elevation_ft = ground / 0.3048;
    ic.altitude_ft = ic.terrain_elevation_ft;
    aircraft.initialize(ic);
    aircraft.set_weather(std::make_shared<glideslope::sim::SteadyWeather>(c));
    aircraft.step();
    check(near(aircraft.property("atmosphere/wind-north-fps"), at10.wind_north_mps / 0.3048,
               0.01) &&
              near(aircraft.property("atmosphere/wind-east-fps"), at10.wind_east_mps / 0.3048,
                   0.01),
          "JSBSim flies the forecast's wind");

    // A report with a wind keeps its own, and says nothing.
    glideslope::world::WeatherReport windy;
    windy.surface = sydney_metar();
    windy.aloft = report.aloft;
    check(windy.surface.metar.wind_speed_kt.has_value(), "the other recording has a wind");
    check(glideslope::world::surface_wind_said(windy).empty(), "a reported wind is not said");
    const auto own = glideslope::world::surface_conditions(windy.surface);
    const auto flown = glideslope::world::surface_conditions(windy);
    check(flown.wind_north_mps == own.wind_north_mps && flown.wind_east_mps == own.wind_east_mps,
          "a reported wind is the METAR's");
}

GLIDESLOPE_TEST(reported_wind_shear_is_read_and_gives_the_approach_the_models_shear) {
    std::ifstream in(std::filesystem::path(GLIDESLOPE_TEST_SOURCE_DIR) /
                         "data/weather/aviationweather-shear-2026-09-18.json",
                     std::ios::binary);
    check(static_cast<bool>(in), "can read the recorded reports of shear");
    const auto reports = glideslope::world::parse_aviationweather(
        std::string(std::istreambuf_iterator<char>(in), {}));
    check(reports.size() == 5, "five reports");
    const auto& lisbon = reports[0].metar;
    const auto& narita = reports[1].metar;
    const auto& jackson = reports[2].metar;
    const auto& camp = reports[3].metar;
    const auto& albuquerque = reports[4].metar;
    check(lisbon.station == "LPPT" &&
              lisbon.wind_shear_runways == std::vector<std::string>{"02"} &&
              !lisbon.wind_shear_all_runways,
          "LPPT: WS R02");
    check(narita.station == "RJAA" &&
              narita.wind_shear_runways == std::vector<std::string>{"34R"},
          "RJAA: WS R34R, before its TEMPO");
    check(jackson.station == "KJAC" && jackson.wind_shift &&
              jackson.wind_shift->hour == 7 && jackson.wind_shift->minute == 43 &&
              !jackson.wind_shift->frontal,
          "KJAC: WSHFT 0743");
    check(camp.station == "KCQC" && camp.peak_wind &&
              camp.peak_wind->from_deg == 220.0 && camp.peak_wind->speed_kt == 33.0 &&
              camp.peak_wind->hour == 8 && camp.peak_wind->minute == 32,
          "KCQC: PK WND 22033/0832");
    check(albuquerque.peak_wind && albuquerque.peak_wind->speed_kt == 37.0 &&
              albuquerque.peak_wind->hour == 7 && albuquerque.peak_wind->minute == 59,
          "KABQ: PK WND 17037/0759");

    // The other forms, as written.
    Metar m = parse_metar("EGXX 181200Z 27015KT 9999 12/08 Q1010 WS ALL RWY");
    check(m.wind_shear_all_runways && m.wind_shear_runways.empty(), "WS ALL RWY");
    m = parse_metar("EGXX 181200Z 27015KT 9999 12/08 Q1010 WS RWY27");
    check(m.wind_shear_runways == std::vector<std::string>{"27"}, "WS RWY27");
    m = parse_metar(
        "EGXX 181200Z 27015KT 9999 12/08 Q1010 WS TKOF RWY20 WS LDG RWY09L");
    check(m.wind_shear_runways == std::vector<std::string>{"20", "09L"},
          "WS TKOF RWY20 and WS LDG RWY09L");
    m = parse_metar("KXYZ 181253Z 28030G45KT 10SM 12/08 A2992 RMK PK WND 28045/15 "
                    "WSHFT 30 FROPA");
    check(m.peak_wind && m.peak_wind->hour == 12 && m.peak_wind->minute == 15 &&
              m.peak_wind->speed_kt == 45.0,
          "PK WND with minutes only is in the report's hour");
    check(m.wind_shift && m.wind_shift->hour == 12 && m.wind_shift->minute == 30 &&
              m.wind_shift->frontal,
          "WSHFT 30 FROPA");

    // Lisbon's WS R02 on runway 02's approach: from the south-south-west, the
    // headwind along 020 degrees is the surface wind's plus the model's.
    glideslope::world::WeatherReport report;
    report.surface = reports[0];
    report.air_seed = glideslope::world::air_seed_of(lisbon);
    report.turbulence_severity = 0;
    glideslope::world::WeatherReport clear = report;
    clear.surface.metar.wind_shear_runways.clear();
    constexpr double radians = 3.14159265358979323846 / 180.0;
    constexpr double mps_per_knot = 1852.0 / 3600.0;
    const double heading = 20.0 * radians;
    const auto headwind = [&](const glideslope::world::WeatherReport& r, double back_m,
                              double above_m) {
        // A point `back_m` before the runway, on its extended centreline.
        const double lat =
            r.surface.latitude_deg - back_m * std::cos(heading) / 111319.49;
        const double lon = r.surface.longitude_deg -
                           back_m * std::sin(heading) /
                               (111319.49 * std::cos(r.surface.latitude_deg * radians));
        const auto c = glideslope::world::with_air_motion(
            r, glideslope::world::lift_of(r), {},
            glideslope::world::conditions_at(r, r.surface.elevation_m + above_m), lat,
            lon, r.surface.elevation_m + above_m, 100.0);
        // Air moving towards 200 degrees is a headwind on 020.
        return -(c.wind_north_mps * std::cos(heading) +
                 c.wind_east_mps * std::sin(heading));
    };
    const struct {
        double back_m;
        double above_m;
        double extra_kt;
    } points[] = {{8500.0, 450.0, 0.0}, {5000.0, 450.0, 15.0}, {5000.0, 700.0, 0.0},
                  {3400.0, 180.0, 7.5}, {1100.0, 60.0, 0.0},   {5700.0, 300.0, 15.0},
                  {4000.0, 525.0, 7.5}};
    for (const auto& p : points) {
        const double extra = (headwind(report, p.back_m, p.above_m) -
                              headwind(clear, p.back_m, p.above_m)) /
                             mps_per_knot;
        check(near(extra, p.extra_kt, 1e-9),
              std::to_string(p.back_m) + " m back, " + std::to_string(p.above_m) +
                  " m up: " + std::to_string(extra) + " kt more headwind, the model " +
                  std::to_string(p.extra_kt));
    }
}

// **An answer that is not JSON is fetched again, and then taken for a failed
// download.** Both services have now and then answered a 200 whose body was
// not their JSON, and a client gave up on it. Here a stand-in for the network
// answers with a page of HTML twice and then with a recorded report - which
// must be read - and then, on every try, with a body plainly not JSON (HTML,
// nothing, only white space) - which after the three tries must be the
// service not answering, ServiceUnavailable - or with one that begins as
// JSON and does not parse - which must stay a failure, never a skip, in
// case the parser is what broke. Both services, every case, each counted.
GLIDESLOPE_TEST(an_answer_that_is_not_json_is_fetched_again_and_then_taken_for_a_failed_download) {
    const auto recorded = [](const char* name) {
        std::ifstream in(std::filesystem::path(GLIDESLOPE_TEST_SOURCE_DIR) / "data/weather" / name,
                         std::ios::binary);
        const std::string text(std::istreambuf_iterator<char>(in), {});
        return std::vector<std::uint8_t>(text.begin(), text.end());
    };
    const std::string html = "<html><body>Service unavailable</body></html>";
    const auto flaky = [&](std::vector<std::uint8_t> good, int bad_first, int& calls) {
        return glideslope::world::Fetch([&calls, bad_first, good, html](const std::string&) {
            glideslope::platform::HttpResponse r;
            r.status = 200;
            ++calls;
            r.body = calls <= bad_first ? std::vector<std::uint8_t>(html.begin(), html.end())
                                        : good;
            return r;
        });
    };
    std::size_t cases = 0;

    int calls = 0;
    const auto metar = glideslope::world::fetch_metar(
        "CYYZ", flaky(recorded("aviationweather-metars-2026-09-17T1600Z.json"), 2, calls));
    check(metar.metar.station == "CYYZ" && calls == 3,
          "the METAR read on the third try, " + std::to_string(calls) + " fetches");
    ++cases;

    calls = 0;
    const auto aloft = glideslope::world::fetch_winds_aloft(
        -33.95, 151.18, "2026-09-18T08:00",
        flaky(recorded("open-meteo-sydney-2026-09-18.json"), 2, calls));
    check(!aloft.levels.empty() && calls == 3,
          "the forecast read on the third try, " + std::to_string(calls) + " fetches");
    ++cases;

    struct Body {
        std::string text;
        bool plainly_not_json;
    };
    const std::vector<Body> bodies{{html, true},
                                   {"", true},
                                   {" \r\n\t", true},
                                   {"Service unavailable", true},
                                   {R"({"truncated": [1, 2)", false},
                                   {"  [1, 2,]", false}};
    for (const bool is_metar : {true, false}) {
        for (const Body& body : bodies) {
            const std::string name = std::string(is_metar ? "the METAR" : "the forecast") +
                                     ", answered \"" + body.text + "\"";
            calls = 0;
            const auto always = flaky(std::vector<std::uint8_t>(body.text.begin(),
                                                                 body.text.end()),
                                      0, calls);
            bool unavailable = false;
            std::string said;
            try {
                if (is_metar) {
                    (void)glideslope::world::fetch_metar("CYYZ", always,
                                                         std::chrono::milliseconds(0));
                } else {
                    (void)glideslope::world::fetch_winds_aloft(
                        -33.95, 151.18, "2026-09-18T08:00", always, std::chrono::milliseconds(0));
                }
                fail(name + ": read");
            } catch (const glideslope::world::ServiceUnavailable& e) {
                unavailable = true;
                said = e.what();
            } catch (const glideslope::world::DemError& e) {
                said = e.what();
            }
            const bool download = said.find("could not download") != std::string::npos;
            check(unavailable == body.plainly_not_json && download == body.plainly_not_json,
                  name + (body.plainly_not_json
                              ? ": should be the service not answering, and is: "
                              : ": should be a failure that is not a download's, and is: ") +
                      said);
            // An empty 200 is also fetched again within each try, as a
            // failed fetch is (fetch_with_retries, five times).
            const int fetches = glideslope::world::parse_attempts * (body.text.empty() ? 5 : 1);
            check(calls == fetches, name + ": " + std::to_string(calls) + " fetches, not " +
                                        std::to_string(fetches));
            ++cases;
        }
    }
    check(cases == 2 + 2 * bodies.size() && cases == 14,
          std::to_string(cases) + " cases: both services read on a retry, and each "
                                  "given up on for every body");
}

GLIDESLOPE_TEST(only_a_weather_service_that_does_not_answer_is_weather_not_to_be_had) {
    // **Every way a weather fetch can fail, at both services**: which of them
    // is "the weather could not be had" - ServiceUnavailable, which the HUD
    // tests skip on - and which is a fault to be fixed, and stays one. A
    // misspelt Open-Meteo variable is answered 400; that must never read as a
    // service having a bad minute, or the tests that fly in the weather would
    // skip for good.
    const auto recorded = [](const char* name) {
        std::ifstream in(std::filesystem::path(GLIDESLOPE_TEST_SOURCE_DIR) / "data/weather" / name,
                         std::ios::binary);
        const std::string text(std::istreambuf_iterator<char>(in), {});
        return std::vector<std::uint8_t>(text.begin(), text.end());
    };
    const auto metar = recorded("aviationweather-metars-2026-09-17T1600Z.json");
    struct Failure {
        const char* what;
        int status; // 0: nothing answers
        std::string body;
        bool unavailable;
        // Whether it is not a fault at aviationweather.gov, where it differs.
        bool metar_unavailable = false;
        bool metar_differs = false;
    };
    const std::vector<Failure> failures{
        {"nothing answers", 0, "", true},
        {"a 500 to every retry", 500, "", true},
        {"a 502 to every retry", 502, "", true},
        {"a 503 to every retry", 503, "", true},
        {"a 504 to every retry", 504, "", true},
        {"a 400, as a misspelt variable is answered", 400,
         R"({"error":true,"reason":"Cannot initialize WeatherVariable"})", false},
        {"a 401", 401, "", false},
        // aviationweather.gov turned a Windows CI runner away with a 403
        // (2026-11), as bot filtering does: weather not to be had, there only.
        {"a 403", 403, "", false, true, true},
        {"a 404", 404, "", false},
        {"a 429 to every retry, as Open-Meteo answered CI on 2026-09-27", 429, "", true},
        {"a 200 that is never JSON", 200, "<html>Service unavailable</html>", true},
        {"an empty 200, as Open-Meteo answered CI on 2026-09-26", 200, "", true},
        {"a 200 that begins as JSON and does not parse", 200, R"({"hourly": {"time": [)",
         false},
        {"a 200 of JSON that is not an answer", 200, R"({"unexpected": [1, 2, 3]})", false},
    };
    std::size_t cases = 0;
    for (const bool at_metar : {true, false}) {
        for (const Failure& f : failures) {
            const std::string name =
                std::string(at_metar ? "aviationweather.gov: " : "Open-Meteo: ") + f.what;
            int asked = 0;
            const glideslope::world::Fetch fetch =
                [&](const std::string& url) -> glideslope::platform::HttpResponse {
                glideslope::platform::HttpResponse r;
                const bool failing =
                    (url.find("aviationweather") != std::string::npos) == at_metar;
                if (!failing) {
                    r.status = 200;
                    r.body = metar;
                    return r;
                }
                ++asked;
                if (f.status == 0) {
                    throw glideslope::platform::HttpError(url + ": no response");
                }
                r.status = f.status;
                r.body.assign(f.body.begin(), f.body.end());
                return r;
            };
            bool unavailable = false;
            std::string said;
            try {
                (void)glideslope::world::fetch_weather("CYYZ", "2026-09-17T16:00", fetch,
                                                      std::chrono::milliseconds(0));
                fail(name + ": the weather was had");
            } catch (const glideslope::world::ServiceUnavailable& e) {
                unavailable = true;
                said = e.what();
            } catch (const std::exception& e) {
                said = e.what();
            }
            const bool says_so = said.find("the weather could not be had") != std::string::npos;
            const bool expected = f.metar_differs && at_metar ? f.metar_unavailable
                                                              : f.unavailable;
            check(unavailable == expected && says_so == expected,
                  name + (expected ? ": should be weather not to be had, "
                                        : ": should be a fault, not weather not to be had, ") +
                      "and is: " + said);
            check(asked >= 1, name + ": the failing service was asked");
            // A 200 that is ours to mend names the service it came from, and
            // is not a download's failure, which a test may skip on.
            if (f.metar_differs && at_metar && f.metar_unavailable) {
                check(said.find("aviationweather.gov") != std::string::npos &&
                          said.find("status " + std::to_string(f.status)) != std::string::npos,
                      name + ": should name the service and the status: " + said);
            }
            if (f.status == 200 && !f.unavailable) {
                check(said.find(at_metar ? "https://aviationweather.gov/"
                                         : "https://api.open-meteo.com/") != std::string::npos &&
                          said.find("could not download") == std::string::npos,
                      name + ": should name the service and not be a download's failure: " +
                          said);
            }
            ++cases;
        }
    }
    check(cases == 2 * failures.size() && cases == 28,
          std::to_string(cases) + " cases, not every failure at both services");
}

GLIDESLOPE_TEST(a_weather_fetch_let_go_while_it_waits_to_try_again_ends_at_once) {
    // **A flight quit during a weather refresh ends at once**, not when the
    // service's retries run out: about 30 s of them after a 503, and more
    // after an answer that is not JSON, and up to 10 s a wait after a 429
    // asking for them. Every wait a weather fetch makes
    // between tries is walked: each fetch is let go just after its first ask,
    // in its first wait, with the waits as long as a flight's, and must be over
    // within `bound` of being let go. Without the waits given up, the shortest
    // of them still has 3 s to run. A transfer under way is given up by the
    // platform's own HttpRequest::abandon, which http_fetch is handed.
    using glideslope::platform::HttpResponse;
    const auto bound = std::chrono::seconds(2);
    const std::string metars = recorded_metars();
    const std::string aloft = recorded_winds_aloft();
    struct Wait {
        const char* what;
        int status; // 0: nothing answers
        std::string body;
    };
    const std::vector<Wait> waits{
        {"between retries of a 503", 503, ""},
        {"between retries when nothing answers", 0, ""},
        {"between fetches of an answer that is not JSON", 200, "<html>Service unavailable</html>"},
        {"after a 429 asking for ten seconds", 429, ""},
    };
    std::size_t cases = 0;
    for (const Wait& w : waits) {
        std::promise<void> asked;
        std::atomic<int> asks{0};
        const glideslope::world::Fetch fetch = [&](const std::string& url) -> HttpResponse {
            if (asks++ == 0) {
                asked.set_value();
            }
            if (w.status == 0) {
                throw glideslope::platform::HttpError(url + ": no response");
            }
            HttpResponse r;
            r.status = w.status;
            r.body.assign(w.body.begin(), w.body.end());
            if (w.status == 429) {
                r.headers["retry-after"] = "10";
            }
            return r;
        };
        std::optional<glideslope::world::WeatherFetch> fetching;
        fetching.emplace("CYYZ", "2026-09-17T00:00", fetch);
        // Asked, or over without asking - a fetch_weather that throws before
        // its first fetch would leave nothing to let go, and must fail this
        // rather than hang it.
        std::future<void> first_ask = asked.get_future();
        while (first_ask.wait_for(std::chrono::milliseconds(10)) != std::future_status::ready) {
            if (fetching->done()) {
                std::string why = "nothing thrown";
                try {
                    (void)fetching->get();
                } catch (const std::exception& e) {
                    why = e.what();
                }
                fail(std::string(w.what) + ": the fetch ended before it asked: " + why);
            }
        }
        const auto let_go = std::chrono::steady_clock::now();
        fetching.reset();
        const auto took = std::chrono::steady_clock::now() - let_go;
        check(took < bound,
              std::string(w.what) + ": let go, it took " +
                  std::to_string(std::chrono::duration<double>(took).count()) +
                  " s to end, not under 2 s");
        ++cases;
    }
    check(cases == waits.size() && cases == 4,
          std::to_string(cases) + " of the 4 waits walked");

    // And one kept until it is done is the weather fetch_weather gives.
    const glideslope::world::Fetch answering = [&](const std::string& url) {
        const std::string& text =
            url.find("aviationweather") != std::string::npos ? metars : aloft;
        HttpResponse r;
        r.status = 200;
        r.body.assign(text.begin(), text.end());
        return r;
    };
    glideslope::world::WeatherFetch kept("CYYZ", "2026-09-17T00:00", answering);
    const glideslope::world::WeatherReport report = kept.get();
    check(report.surface.metar.station == "CYYZ" && report.aloft && !report.aloft->levels.empty(),
          "a fetch kept until it is done gives the weather");
}

GLIDESLOPE_TEST(the_weather_may_be_asked_elsewhere_only_over_https_or_of_the_loopback) {
    using glideslope::world::weather_service_allowed;
    const std::vector<std::string> allowed{
        "https://aviationweather.gov", "https://api.open-meteo.com", "https://example.org:8443",
        "http://127.0.0.1",            "http://127.0.0.1:1",         "http://127.0.0.1:65535",
        "http://localhost",            "http://localhost:8080"};
    const std::vector<std::string> refused{"",
                                           "http://example.org",
                                           "http://127.0.0.1.example.org",
                                           "http://localhost.example.org",
                                           "http://127.0.0.1:80/path",
                                           "http://127.0.0.1:",
                                           "http://127.0.0.1:123456",
                                           "http://127.0.0.1@example.org",
                                           "http://localhost:8080@example.org",
                                           "http://10.0.0.1",
                                           "ftp://127.0.0.1",
                                           "file:///etc/passwd",
                                           "https://",
                                           "https://example.org/path",
                                           "https://user@example.org",
                                           "https://example.org?x",
                                           "HTTP://example.org",
                                           "127.0.0.1:1"};
    for (const std::string& s : allowed) {
        check(weather_service_allowed(s), "should be allowed: " + s);
    }
    for (const std::string& s : refused) {
        check(!weather_service_allowed(s), "should be refused: " + s);
    }
    check(allowed.size() == 8 && refused.size() == 18, "8 allowed and 18 refused");
}

// **A METAR reporting precipitation at the station wets the runway; none
// leaves it dry.** Every precipitation a METAR names (WMO code table 4678:
// DZ, RA, SN, SG, PL, GR, GS, UP), light, moderate and heavy, and as showers,
// thunderstorms or freezing where a METAR may say so, is runway condition
// code 5; showers or a thunderstorm in the vicinity only, every obscuration
// and other phenomenon, and no weather at all, are 6. A METAR says nothing of
// depth, so nothing worse than 5 comes from one.
GLIDESLOPE_TEST(a_metar_reporting_precipitation_at_the_station_wets_the_runway_and_none_leaves_it_dry) {
    const std::vector<std::string> precipitation{"DZ", "RA", "SN", "SG", "PL", "GR", "GS", "UP"};
    const std::vector<std::string> dry{"BR", "FG", "FU", "VA", "DU", "SA", "HZ",  "PY",
                                       "PO", "SQ", "FC", "SS", "DS", "VCSH", "VCTS"};
    const auto code_of = [](const std::string& group) {
        const Metar m = parse_metar("METAR YSSY 100600Z 18010KT 9999 " +
                                    (group.empty() ? std::string() : group + " ") +
                                    "SCT020 15/10 Q1015");
        check(m.weather.empty() == group.empty(), "the group '" + group + "' is read");
        return glideslope::world::runway_condition_of(m);
    };
    std::size_t walked = 0;
    for (const std::string& p : precipitation) {
        std::vector<std::string> forms{"-" + p, p, "+" + p, "TS" + p};
        if (p != "DZ" && p != "SG") {
            forms.push_back("SH" + p);
        }
        if (p == "RA" || p == "DZ" || p == "UP") {
            forms.push_back("FZ" + p);
        }
        for (const std::string& form : forms) {
            check(code_of(form) == glideslope::sim::wet_runway, form + " wets the runway");
            ++walked;
        }
    }
    for (const std::string& group : dry) {
        check(code_of(group) == glideslope::sim::dry_runway, group + " leaves the runway dry");
        ++walked;
    }
    check(code_of("") == glideslope::sim::dry_runway, "no weather leaves the runway dry");
    ++walked;
    // 8 precipitations in 4 forms, 6 of them as showers and 3 freezing: 41;
    // 15 groups that are not precipitation at the station; and no weather.
    constexpr std::size_t space = 8 * 4 + 6 + 3 + 15 + 1;
    check(walked == space, "every form walked: " + std::to_string(walked) + " of " +
                               std::to_string(space));
    // And it reaches the conditions the aircraft flies in.
    glideslope::world::SurfaceReport wet;
    wet.metar = parse_metar("METAR YSSY 100600Z 18010KT 9999 -RA SCT020 15/10 Q1015");
    check(glideslope::world::surface_conditions(wet).runway_condition ==
              glideslope::sim::wet_runway,
          "light rain at the station is a wet runway in the conditions flown");
}

// **Each runway condition code's wheel braking coefficient is AC 25-32's**
// table 2, for a fully modulating anti-skid: code 5 is 14 CFR 25.109(c)'s
// 100 psi curve times 0.80 - 0.643 at a standstill, 0.381 at 50 kt, 0.220 at
// 100 kt - and 4, 3 and 1 are 0.203, 0.163 and 0.083; 2 is half code 5's,
// no more than 0.163, below 76.5 kt (85 per cent of 9 sqrt(100)) and 0.053
// from it. Dry is the model's own and has none here, nor has any code not
// from 1 to 6.
GLIDESLOPE_TEST(each_runway_condition_codes_wheel_braking_coefficient_is_ac_25_32s) {
    const auto wheel_braking_coefficient = [](int code, double kts) {
        return glideslope::sim::wheel_braking_coefficient(code, kts,
                                                          glideslope::sim::reference_wheel_brakes);
    };
    const auto near3 = [](double a, double b) { return std::abs(a - b) < 0.0005; };
    check(near3(wheel_braking_coefficient(5, 0.0), 0.8 * 0.804), "code 5 at a standstill");
    check(near3(wheel_braking_coefficient(5, 50.0), 0.381),
          "code 5 at 50 kt: " + std::to_string(wheel_braking_coefficient(5, 50.0)));
    check(near3(wheel_braking_coefficient(5, 100.0), 0.220),
          "code 5 at 100 kt: " + std::to_string(wheel_braking_coefficient(5, 100.0)));
    check(wheel_braking_coefficient(4, 80.0) == 0.203 &&
              wheel_braking_coefficient(3, 80.0) == 0.163 &&
              wheel_braking_coefficient(1, 80.0) == 0.083,
          "codes 4, 3 and 1");
    check(wheel_braking_coefficient(2, 20.0) == 0.163 &&
              near3(wheel_braking_coefficient(2, 76.0), 0.5 * wheel_braking_coefficient(5, 76.0)) &&
              wheel_braking_coefficient(2, 77.0) == 0.053,
          "code 2 either side of 85 per cent of the hydroplaning speed");
    // Every code, from a standstill to 200 kt, grips and never grips more
    // for going faster.
    std::size_t codes = 0;
    for (int code = 1; code <= 5; ++code) {
        double last = 1.0;
        for (int kts = 0; kts <= 200; ++kts) {
            const double mu = wheel_braking_coefficient(code, kts);
            check(mu > 0.0 && mu <= last + 1e-12, "code " + std::to_string(code) +
                                                      " grips no more faster, at " +
                                                      std::to_string(kts) + " kt");
            last = mu;
        }
        ++codes;
    }
    std::size_t refused = 0;
    for (const int code : {6, 0, 7, -1}) {
        try {
            (void)wheel_braking_coefficient(code, 50.0);
        } catch (const std::invalid_argument& e) {
            const std::string said = e.what();
            const std::string meant =
                "no wheel braking coefficient for runway condition code " + std::to_string(code);
            check(said == meant, "code " + std::to_string(code) + " refused as '" + meant +
                                     "', not '" + said + "'");
            ++refused;
        }
    }
    check(codes == 5 && refused == 4,
          "codes 1 to 5 given a coefficient and 6, 0, 7 and -1 refused: " +
              std::to_string(codes) + " and " + std::to_string(refused));
}

// **A wet runway's grip is read for the tyre's pressure and the brakes'
// anti-skid.** 14 CFR 25.109(c)(1)'s four curves, at 50, 100, 200 and 300
// psi, are each given at its own pressure, interpolated linearly between
// them, and held at their ends; a softer tyre never grips less, at every
// whole pound from 20 to 320 psi and every knot from 0 to 170 - left out,
// 171 to 200, where the rule's own 200 and 300 psi fits cross (at 174 kt,
// 300 psi's is the higher by 0.004 at 200 kt), faster than any landplane
// here touches. (c)(2)'s
// anti-skids take 0.80, 0.50 and 0.30 of it, and a wheel without one, its
// locked wheel's share (glideslope::sim::no_anti_skid_share); AC 25-32 table 2's other codes
// take each the same share over 0.80, its note 3, at every code, kind and
// knot. Code 2's hydroplaning speed is the tyre's own, 9 sqrt(P).
GLIDESLOPE_TEST(a_wet_runways_grip_is_read_for_the_tyres_pressure_and_the_anti_skid) {
    using glideslope::sim::AntiSkid;
    using glideslope::sim::WheelBrakes;
    using glideslope::sim::wet_runway_maximum_coefficient;
    using glideslope::sim::wheel_braking_coefficient;
    const auto near6 = [](double a, double b) { return std::abs(a - b) < 1e-6; };
    // Each curve at a standstill is its constant, and at 100 kt the sum of
    // its coefficients.
    const std::vector<std::array<double, 3>> curves{
        {50.0, 0.883, -0.0350 + 0.306 - 0.851 + 0.883},
        {100.0, 0.804, -0.0437 + 0.320 - 0.805 + 0.804},
        {200.0, 0.692, -0.0331 + 0.252 - 0.658 + 0.692},
        {300.0, 0.614, -0.0401 + 0.263 - 0.611 + 0.614}};
    for (const auto& [psi, standing, at_100] : curves) {
        check(near6(wet_runway_maximum_coefficient(0.0, psi), standing) &&
                  near6(wet_runway_maximum_coefficient(100.0, psi), at_100),
              std::to_string(psi) + " psi's curve: " +
                  std::to_string(wet_runway_maximum_coefficient(0.0, psi)) + " standing, " +
                  std::to_string(wet_runway_maximum_coefficient(100.0, psi)) + " at 100 kt");
    }
    for (const double kts : {0.0, 50.0, 100.0, 150.0}) {
        check(near6(wet_runway_maximum_coefficient(kts, 150.0),
                    0.5 * (wet_runway_maximum_coefficient(kts, 100.0) +
                           wet_runway_maximum_coefficient(kts, 200.0))),
              "150 psi halfway between 100 and 200 at " + std::to_string(kts) + " kt");
        check(wet_runway_maximum_coefficient(kts, 29.0) ==
                      wet_runway_maximum_coefficient(kts, 50.0) &&
                  wet_runway_maximum_coefficient(kts, 305.0) ==
                      wet_runway_maximum_coefficient(kts, 300.0),
              "held at 50 psi below it and 300 above, at " + std::to_string(kts) + " kt");
    }
    std::size_t walked = 0;
    for (int kts = 0; kts <= 170; ++kts) {
        double softer = std::numeric_limits<double>::infinity();
        for (int psi = 20; psi <= 320; ++psi) {
            const double mu = wet_runway_maximum_coefficient(kts, psi);
            check(mu <= softer + 1e-12 && mu > 0.0,
                  std::to_string(psi) + " psi grips no more than softer at " +
                      std::to_string(kts) + " kt");
            softer = mu;
            ++walked;
        }
    }
    check(walked == 171u * 301u,
          "every knot to 170 and pound walked: " + std::to_string(walked) + " of " +
              std::to_string(171u * 301u));

    const std::vector<std::pair<AntiSkid, double>> kinds{
        {AntiSkid::fully_modulating, 0.80},
        {AntiSkid::quasi_modulating, 0.50},
        {AntiSkid::on_off, 0.30},
        {AntiSkid::none, glideslope::sim::no_anti_skid_share}};
    std::size_t scaled = 0;
    for (const auto& [kind, share] : kinds) {
        check(glideslope::sim::anti_skid_efficiency(kind) == share, "the anti-skid's share");
        const WheelBrakes these{150.0, kind};
        const WheelBrakes modulating{150.0, AntiSkid::fully_modulating};
        for (int code = 1; code <= 5; ++code) {
            for (int kts = 0; kts <= 200; ++kts) {
                check(near6(wheel_braking_coefficient(code, kts, these),
                            share / 0.80 * wheel_braking_coefficient(code, kts, modulating)),
                      "code " + std::to_string(code) + " at " + std::to_string(kts) +
                          " kt, its anti-skid's share of the fully modulating");
                ++scaled;
            }
        }
    }
    check(scaled == 4u * 5u * 201u, "every kind, code and knot: " + std::to_string(scaled));
    check(near6(glideslope::sim::wet_wheel_braking_coefficient(0.0, {29.0, AntiSkid::none}),
                glideslope::sim::no_anti_skid_share * 0.883),
          "a 29 psi tyre without anti-skid at a standstill");
    // A 29 psi tyre hydroplanes at 9 sqrt(29), 48.5 kt; 85 per cent, 41.2.
    const WheelBrakes soft{29.0, AntiSkid::fully_modulating};
    check(wheel_braking_coefficient(2, 41.0, soft) > 0.053 &&
              wheel_braking_coefficient(2, 41.5, soft) == 0.053,
          "code 2's hydroplaning at the tyre's own pressure");
}

// **A wet runway's side grip is NASA's measurement of it.** TN D-7743
// (Dreher and Tanner, 1974) table II, transcribed: for each of its five
// 30 x 11.5-14.5 tyres, on damp concrete, the unyawed tyre's maximum braking
// coefficient and the unbraked cornering coefficient at 4, 8 and 12 degrees
// of yaw, at about 5, 50 and 100 knots. The share used at each speed is the
// mean over the five tyres of the most cornering over the braking, to three
// places; read linearly between and held beyond. Then the mapping is held
// to a second report it was not made from: TN D-7351 (Tanner and Dreher,
// 1973) figure 7, a 40 x 14-16 tyre at 155 psi and 10 degrees of yaw,
// whose damp fairing reads 0.44 at 5 kt, 0.26 at 50 and 0.20 at 100 -
// predicted by the share times 25.109(c)(1)'s curve at 155 psi within 0.05;
// its dry fairing (0.48 to 0.43) is the dry coefficient. The share of dry
// side grip is above 0 and at most 1 on every code, 1 on a dry runway, and
// on a wet one falls from 5 to 100 kt for every tyre pressure the
// catalogue has, at every knot.
GLIDESLOPE_TEST(a_wet_runways_side_grip_is_nasas_measurement_of_a_wet_tyres_cornering) {
    using glideslope::sim::cornering_coefficient;
    using glideslope::sim::side_grip_share;
    using glideslope::sim::wet_cornering_share;
    struct Row {
        char tyre;
        double kts;                     // the unyawed run's groundspeed
        double braking;                 // its maximum braking coefficient, damp
        std::array<double, 3> cornering; // unbraked, at 4, 8 and 12 degrees of yaw
    };
    // Table II, the damp ("dry or damp surface") columns, at the three speeds.
    const std::vector<Row> table{
        {'A', 5, 0.56, {0.27, 0.31, 0.32}},   {'A', 47, 0.35, {0.19, 0.20, 0.16}},
        {'A', 98, 0.30, {0.14, 0.10, 0.10}},  {'B', 5, 0.64, {0.25, 0.32, 0.33}},
        {'B', 56, 0.36, {0.22, 0.18, 0.18}},  {'B', 103, 0.20, {0.21, 0.13, 0.07}},
        {'C', 5, 0.57, {0.27, 0.34, 0.41}},   {'C', 51, 0.44, {0.21, 0.22, 0.23}},
        {'C', 106, 0.26, {0.20, 0.16, 0.15}}, {'D', 5, 0.64, {0.26, 0.32, 0.36}},
        {'D', 53, 0.31, {0.20, 0.20, 0.20}},  {'D', 102, 0.21, {0.18, 0.12, 0.15}},
        {'E', 5, 0.64, {0.23, 0.27, 0.31}},   {'E', 54, 0.30, {0.18, 0.20, 0.16}},
        {'E', 97, 0.20, {0.14, 0.10, 0.05}}};
    std::size_t rows = 0;
    for (const double nominal : {5.0, 50.0, 100.0}) {
        double sum = 0.0;
        int tyres = 0;
        for (const Row& r : table) {
            if (std::abs(r.kts - nominal) > 10.0) {
                continue;
            }
            const double most = std::max({r.cornering[0], r.cornering[1], r.cornering[2]});
            std::printf("  TN D-7743 tyre %c at %3.0f kt: cornering %.2f over braking %.2f, "
                        "%.3f\n",
                        r.tyre, r.kts, most, r.braking, most / r.braking);
            sum += most / r.braking;
            ++tyres;
            ++rows;
        }
        const double mean = sum / tyres;
        check(tyres == 5 && std::abs(wet_cornering_share(nominal) - mean) < 0.0005,
              "the share at " + std::to_string(nominal) + " kt is the five tyres' mean " +
                  std::to_string(mean) + ", not " + std::to_string(wet_cornering_share(nominal)));
    }
    check(rows == table.size() && rows == 15,
          "every row of the table used: " + std::to_string(rows));
    check(wet_cornering_share(0.0) == wet_cornering_share(5.0) &&
              wet_cornering_share(150.0) == wet_cornering_share(100.0) &&
              std::abs(wet_cornering_share(75.0) - 0.5 * (0.603 + 0.769)) < 1e-12 &&
              std::abs(wet_cornering_share(27.5) - 0.5 * (0.571 + 0.603)) < 1e-12 &&
              std::abs(wet_cornering_share(49.999) - 0.603) < 1e-5,
          "read linearly between and held beyond");

    // TN D-7351 figure 7, read: damp 0.44, 0.26 and 0.20; dry 0.48 to 0.43.
    const std::vector<std::pair<double, double>> damp{{5.0, 0.44}, {50.0, 0.26}, {100.0, 0.20}};
    for (const auto& [kts, read] : damp) {
        const double predicted = cornering_coefficient(glideslope::sim::wet_runway, kts, 155.0);
        std::printf("  TN D-7351 at %3.0f kt: damp cornering %.2f read, %.3f predicted\n", kts,
                    read, predicted);
        check(std::abs(predicted - read) < 0.05,
              "TN D-7351's damp cornering at " + std::to_string(kts) + " kt, " +
                  std::to_string(read) + ", predicted as " + std::to_string(predicted));
    }
    check(glideslope::sim::dry_cornering_coefficient(5.0) == 0.48 &&
              glideslope::sim::dry_cornering_coefficient(100.0) == 0.43,
          "the dry cornering is TN D-7351's dry fairing");

    std::size_t walked = 0;
    for (const double psi : {29.0, 30.0, 35.0, 45.0, 100.0, 155.0, 200.0, 228.0, 305.0}) {
        check(side_grip_share(glideslope::sim::dry_runway, 50.0, psi) == 1.0,
              "a dry runway takes nothing");
        double last = 1.0;
        for (int kts = 0; kts <= 160; ++kts) {
            const double wet = side_grip_share(glideslope::sim::wet_runway, kts, psi);
            if (kts >= 5 && kts <= 100) {
                check(wet <= last + 1e-12, std::to_string(psi) +
                                               " psi grips no more sideways faster, at " +
                                               std::to_string(kts) + " kt");
            }
            last = wet;
            // Codes 1 to 4 (snow, slush, ice) are an extrapolation: the wet
            // runway's share carried to their own coefficients, measured by
            // no source here. Only their bounds are checked.
            for (int code = 1; code <= 5; ++code) {
                const double share = side_grip_share(code, kts, psi);
                check(share > 0.0 && share <= 1.0,
                      "code " + std::to_string(code) + "'s share is above 0 and at most 1");
            }
            ++walked;
        }
    }
    check(walked == 9u * 161u, "every pressure and knot: " + std::to_string(walked));
}

namespace {

// A report of `metar` at a station on the equator's meridian, 0, 0.
glideslope::world::WeatherReport reported_at_the_origin(const std::string& metar) {
    glideslope::world::WeatherReport r;
    r.surface.metar = parse_metar(metar);
    return r;
}

const char* const raining_metar = "METAR XXXX 100600Z 18010KT 6000 -RA BKN015 14/12 Q1012";
const char* const dry_metar = "METAR XXXX 100600Z 18010KT 9999 FEW030 14/08 Q1012";

} // namespace

// **A METAR wets the runways only near its station**: within 8 km
// (world::metar_radius_m) - what its present weather reaches, ICAO Annex 3's
// aerodrome and not its vicinity - and dry beyond, as the aircraft flying the
// report is given it: 7.9 km north of a raining station the runway is code 5,
// 8.1 km north code 6, and at the station 5.
GLIDESLOPE_TEST(a_metars_rain_wets_the_runways_within_8_km_of_its_station_and_none_beyond) {
    glideslope::world::ReportedWeather weather(reported_at_the_origin(raining_metar), nullptr,
                                               0.0);
    const auto code_at = [&](double north_m) {
        return weather.at(north_m / 111195.0, 0.0, 10.0, 0.0).runway_condition;
    };
    check(glideslope::world::metar_radius_m == 8000.0, "a METAR reaches 8 km");
    check(code_at(0.0) == glideslope::sim::wet_runway, "wet at the station");
    check(code_at(7900.0) == glideslope::sim::wet_runway, "wet 7.9 km from it");
    check(code_at(8100.0) == glideslope::sim::dry_runway, "dry 8.1 km from it");
}

// **A change of runway is taken halfway through the blend**, as a code cannot
// be mixed: a dry report blended into a wet one over 300 s gives code 6 at
// 149 s and code 5 at 151 s; and back from wet to dry the same, but for the
// rain's still lying (world::still_wet_after_rain_s): halfway, at 150 s, it
// stops, and the runway dries 1,800 s after that. Coverage: both directions,
// either side of the turn.
GLIDESLOPE_TEST(a_runway_turning_wet_or_dry_in_a_blend_turns_halfway_through_it) {
    std::size_t walked = 0;
    for (const bool to_wet : {true, false}) {
        glideslope::world::ReportedWeather weather(
            reported_at_the_origin(to_wet ? dry_metar : raining_metar), nullptr, 300.0);
        weather.update(reported_at_the_origin(to_wet ? raining_metar : dry_metar), 0.0);
        const int before = to_wet ? glideslope::sim::dry_runway : glideslope::sim::wet_runway;
        const int after = to_wet ? glideslope::sim::wet_runway : glideslope::sim::dry_runway;
        const double turn = to_wet ? 150.0 : 150.0 + glideslope::world::still_wet_after_rain_s;
        const int at_149 = weather.at(0.0, 0.0, 10.0, turn - 1.0).runway_condition;
        const int at_151 = weather.at(0.0, 0.0, 10.0, turn + 1.0).runway_condition;
        check(at_149 == before && at_151 == after,
              std::string(to_wet ? "dry to wet" : "wet to dry") + ": " +
                  std::to_string(at_149) + " a second before " + std::to_string(turn) +
                  " s and " + std::to_string(at_151) + " a second after");
        ++walked;
    }
    check(walked == 2, "both directions walked");
}

namespace {

// A METAR at `temperature` with `group` after its QNH.
Metar with_runway_state(const std::string& group, const std::string& temperature = "00/M02") {
    return parse_metar("METAR UUEE 100600Z 18005MPS 9999 OVC010 " + temperature + " Q1012 " +
                       group);
}

} // namespace

// **Each runway-state deposit and depth gives its runway condition code**:
// WMO-No. 306's code tables read into the FAA's matrix (AC 25-32 table 2), as
// world::runway_condition_of says. Every deposit of table 0919 (0 to 9, and /
// not reported) at every depth of table 1079 (00 to 90, 92 to 99, and //)
// over 51 per cent of the runway or more - 11 x 100 groups - each read back
// as it was written and given its code; compacted snow and frozen ruts at
// -15 C and -14 C; every extent of table 0519 (1, 2, 5, 9 and /) with every
// deposit; every braking action of table 0366 (91 to 95) on every deposit;
// and CLRD and SNOCLO. Left out, named: a measured friction coefficient (00
// to 90) is walked only once, as it gives no code (the matrix's column is
// braking action, not a measured coefficient).
GLIDESLOPE_TEST(every_runway_state_deposit_and_depth_maps_to_its_runway_condition_code) {
    using glideslope::world::runway_condition_of;
    // The matrix, by deposit: the code at 3 mm or less (or a depth that does
    // not matter), deeper, and on a runway closed with its depth not said; 0
    // where there is no code.
    struct Expected {
        char deposit;
        int shallow, deep, closed;
    };
    const std::vector<Expected> matrix{
        {'0', 6, 6, 6}, {'1', 5, 5, 5}, {'2', 5, 2, 1}, {'3', 5, 5, 5},
        {'4', 5, 3, 1}, {'5', 5, 3, 1}, {'6', 5, 2, 1}, {'7', 1, 1, 1},
        {'8', 3, 3, 3}, {'9', 3, 3, 3}, {'/', 0, 0, 0},
    };
    std::vector<std::string> depths;
    for (int d = 0; d <= 99; ++d) {
        if (d != 91) {
            depths.push_back((d < 10 ? "0" : "") + std::to_string(d));
        }
    }
    depths.push_back("//");
    std::size_t walked = 0;
    for (const Expected& e : matrix) {
        for (const std::string& depth : depths) {
            const std::string group = std::string("R24/") + e.deposit + "9" + depth + "//";
            const Metar m = with_runway_state(group);
            check(m.runway_states.size() == 1 && m.runway_states_refused.empty(),
                  group + " is read");
            const Metar::RunwayState& s = m.runway_states.front();
            check(s.runway == "24" && s.extent == 9 && !s.friction,
                  group + ": its runway and extent");
            check(e.deposit == '/' ? !s.deposit : s.deposit == e.deposit - '0',
                  group + ": its deposit");
            check(depth == "//" ? !s.depth : s.depth == std::stoi(depth), group + ": its depth");
            const int d = depth == "//" ? 0 : std::stoi(depth);
            const int expected = d == 99 ? e.closed : (d > 3 ? e.deep : e.shallow);
            const std::optional<int> code = runway_condition_of(s, m.temperature_c);
            check(expected == 0 ? !code : code == expected,
                  group + " is code " + std::to_string(expected) + ", not " +
                      (code ? std::to_string(*code) : std::string("none")));
            ++walked;
        }
    }
    constexpr std::size_t groups = 11 * 100;
    check(walked == groups && depths.size() == 100,
          "every deposit at every depth: " + std::to_string(walked) + " of " +
              std::to_string(groups));

    // Compacted snow and frozen ruts are 4 at -15 C and colder, 3 warmer.
    std::size_t cold = 0;
    for (const char deposit : {'8', '9'}) {
        const std::string group = std::string("R24/") + deposit + "905//";
        for (const auto& [temperature, code] :
             std::vector<std::pair<std::string, int>>{{"M15/M18", 4}, {"M14/M18", 3}}) {
            const Metar m = with_runway_state(group, temperature);
            check(runway_condition_of(m.runway_states.front(), m.temperature_c) == code,
                  group + " at " + temperature + " is code " + std::to_string(code));
            ++cold;
        }
    }
    check(cold == 4, "both deposits either side of -15 C");

    // 25 per cent or less covered is dry, whatever lies there; more, or not
    // said, is the deposit's.
    std::size_t extents = 0;
    for (const Expected& e : matrix) {
        for (const char extent : {'1', '2', '5', '9', '/'}) {
            const std::string group = std::string("R24/") + e.deposit + extent + "10//";
            const Metar m = with_runway_state(group);
            const int expected = extent == '1' || extent == '2' ? 6 : e.deep;
            const std::optional<int> code =
                runway_condition_of(m.runway_states.front(), m.temperature_c);
            check(expected == 0 ? !code : code == expected,
                  group + " is code " + std::to_string(expected));
            ++extents;
        }
    }
    check(extents == 11 * 5, "every extent with every deposit");

    // Braking action: 91 poor, 1, to 95 good, 5, alone, and the more slippery
    // of it and a deposit's code; a measured coefficient gives nothing.
    std::size_t braking = 0;
    for (int action = 91; action <= 95; ++action) {
        for (const Expected& e : matrix) {
            const std::string group =
                std::string("R24/") + e.deposit + "910" + std::to_string(action);
            const Metar m = with_runway_state(group);
            const int by_braking = action - 90;
            const int expected = e.deposit == '/' ? by_braking : std::min(e.deep, by_braking);
            check(runway_condition_of(m.runway_states.front(), m.temperature_c) == expected,
                  group + " is code " + std::to_string(expected));
            ++braking;
        }
    }
    check(braking == 5 * 11, "every braking action on every deposit");
    check(!runway_condition_of(with_runway_state("R24/////45").runway_states.front(), 0.0),
          "a measured coefficient alone gives no code");

    // CLRD is dry; SNOCLO, the aerodrome closed by snow, the most slippery.
    const Metar cleared = with_runway_state("R24L/CLRD//");
    check(cleared.runway_states.size() == 1 && cleared.runway_states.front().cleared &&
              cleared.runway_states.front().runway == "24L" &&
              runway_condition_of(cleared.runway_states.front(), 0.0) == 6,
          "CLRD is code 6");
    for (const std::string closed : {"R/SNOCLO", "SNOCLO"}) {
        const Metar m = with_runway_state(closed);
        check(m.runway_states.size() == 1 && m.runway_states.front().snow_closed &&
                  m.runway_states.front().all_runways &&
                  runway_condition_of(m.runway_states.front(), 0.0) == 1,
              closed + " is code 1 on every runway");
    }
}

// **The older eight figures and the newer group name their runways**: 24,
// and 74 - 24 with 50 added - its right parallel, 24R; 88 all runways and 99
// all of them repeated; R24L/ its left. A runway visual range (R24/P1500N)
// is not a state. And a state names its runway from either end: 24 is 06's
// runway, 24R 06L's, and a number alone names its left parallel too.
GLIDESLOPE_TEST(a_runway_states_eight_figures_and_its_newer_group_name_the_same_runways) {
    const Metar m = with_runway_state(
        "R24/P1500N 24290195 74290195 88290195 99290195 R24L/290195 R88/290195");
    check(m.runway_states_refused.empty(), "nothing refused");
    check(m.runway_states.size() == 6, "six states, and no visual range among them: " +
                                           std::to_string(m.runway_states.size()));
    check(m.runway_states[0].runway == "24" && m.runway_states[1].runway == "24R" &&
              m.runway_states[2].all_runways && !m.runway_states[2].repeated &&
              m.runway_states[3].all_runways && m.runway_states[3].repeated &&
              m.runway_states[4].runway == "24L" && m.runway_states[5].all_runways,
          "each names its runway");
    check(m.runway_states[1].deposit == 2 && m.runway_states[1].extent == 9 &&
              m.runway_states[1].depth == 1 && m.runway_states[1].friction == 95,
          "the eight figures read as the group's six");
    const auto end = [](const std::string& ident) {
        glideslope::world::RunwayEnd e;
        e.ident = ident;
        return e;
    };
    using glideslope::world::names;
    Metar::RunwayState s;
    s.runway = "24";
    check(names(s, end("24")) && names(s, end("06")) && names(s, end("24L")) &&
              names(s, end("06R")) && !names(s, end("24R")) && !names(s, end("15")),
          "24 names 24 and 06, and their left parallel");
    s.runway = "24R";
    check(names(s, end("24R")) && names(s, end("06L")) && !names(s, end("24L")) &&
              !names(s, end("06R")),
          "24R names 24R and 06L only");
    s.runway = "36";
    check(names(s, end("18")) && names(s, end("36")), "36 names 18");
}

// **A runway-state group that is not one is refused, saying why**, and the
// rest of the report read: every way a group can be wrong - a character no
// table has, a reserved extent, depth or friction, a runway that cannot be
// one in either form, 88 with a letter, a depth half reported, CLRD followed
// by neither // nor figures. None of them is a state, and the QNH after them
// is read.
GLIDESLOPE_TEST(a_malformed_runway_state_group_is_refused_with_its_reason) {
    const std::vector<std::pair<std::string, std::string>> malformed{
        {"R24/2X0195", "'X' is in no runway-state code table"},
        {"R24/230195", "extent 3 is reserved in code table 0519 (1, 2, 5 or 9)"},
        {"R24/299195", "depth 91 is reserved in code table 1079"},
        {"R24/290197", "friction 97 is reserved in code table 0366"},
        {"R37/290195", "runway 37 is not 01 to 36, 88 or 99"},
        {"R74/290195", "runway 74 is not 01 to 36, 88 or 99"},
        {"37290195", "runway 37 is not 01 to 36, 51 to 86 (a right parallel), 88 or 99"},
        {"R88L/290195", "88 and 99 are all runways, and take no letter"},
        {"R24/29/195", "a depth or friction is two figures or //, not one of each"},
        {"R24/CLRDX9", "CLRD is followed by // or a friction's two figures"},
    };
    std::size_t refused = 0;
    for (const auto& [group, why] : malformed) {
        const Metar m = parse_metar("METAR UUEE 100600Z 18005MPS 9999 OVC010 00/M02 " + group +
                                    " Q1012");
        check(m.runway_states.empty(), group + " is no state");
        check(m.runway_states_refused.size() == 1 &&
                  m.runway_states_refused.front() == group + ": " + why,
              group + " refused as '" + why + "', not '" +
                  (m.runway_states_refused.empty() ? std::string()
                                                   : m.runway_states_refused.front()) +
                  "'");
        check(m.qnh_hpa == 1012.0, group + ": the report read on past it");
        ++refused;
    }
    check(refused == malformed.size() && refused == 10, "all ten refused");
}

// **Rain that has stopped leaves the runway wet**: recent rain, drizzle or
// snow (RERA, REDZ, RESHSN, RETSRA, REFZRA) at the station is code 5 as rain
// falling is, and recent fog is not; and a report of rain followed by a dry
// one leaves the runways near the station wet for half an hour
// (world::still_wet_after_rain_s) from when the dry one takes over, then dry
// - and none of it 8.1 km away.
GLIDESLOPE_TEST(a_runway_is_still_wet_after_the_rain_stops) {
    std::size_t recent = 0;
    for (const std::string group : {"RERA", "REDZ", "RESHSN", "RETSRA", "REFZRA"}) {
        const Metar m =
            parse_metar("METAR XXXX 100600Z 18010KT 9999 FEW030 14/08 Q1012 " + group);
        check(m.recent_weather.size() == 1, group + " is read as recent weather");
        check(glideslope::world::runway_condition_of(m) == glideslope::sim::wet_runway,
              group + " wets the runway");
        ++recent;
    }
    check(recent == 5, "five recent weathers");
    check(glideslope::world::runway_condition_of(
              parse_metar("METAR XXXX 100600Z 18010KT 9999 FEW030 14/08 Q1012 REFG")) ==
              glideslope::sim::dry_runway,
          "recent fog does not");

    glideslope::world::ReportedWeather weather(reported_at_the_origin(raining_metar), nullptr,
                                               0.0);
    weather.update(reported_at_the_origin(dry_metar), 600.0);
    const auto code = [&](double north_m, double t) {
        return weather.at(north_m / 111195.0, 0.0, 10.0, t).runway_condition;
    };
    check(code(0.0, 600.0 + 1799.0) == glideslope::sim::wet_runway,
          "wet 29 min 59 s after the rain stopped");
    check(code(0.0, 600.0 + 1801.0) == glideslope::sim::dry_runway, "dry at 30 min 1 s");
    check(code(8100.0, 700.0) == glideslope::sim::dry_runway, "dry beyond the station's reach");
}

namespace {

// **A C172P rolled to 40 kt along runway 24 and braked to a stop**, in the
// weather `metar` reports from her threshold: how far she rolled braking,
// metres, the runway condition code she stopped on, and how far from the
// centreline she ever was.
struct Stopped {
    double distance_m = 0.0;
    int code = 0;
    double across_m = 0.0;
};

Stopped braked_on_runway_24(const std::string& metar) {
    constexpr double radians = 3.14159265358979323846 / 180.0;
    constexpr double metres_per_degree = 111319.49;
    constexpr double latitude = 55.97;
    constexpr double longitude = 37.41;
    glideslope::world::WeatherReport report;
    report.surface.metar = parse_metar(metar);
    report.surface.latitude_deg = latitude;
    report.surface.longitude_deg = longitude;
    // Runway 24, 3,000 m from its threshold here, and 06 from its far end.
    glideslope::world::RunwayEnd end24;
    end24.airport = "UUEE";
    end24.ident = "24";
    end24.latitude_deg = latitude;
    end24.longitude_deg = longitude;
    end24.heading_deg = 240.0;
    end24.length_m = 3000.0;
    glideslope::world::RunwayEnd end06 = end24;
    end06.ident = "06";
    end06.heading_deg = 60.0;
    end06.latitude_deg = latitude + 3000.0 * std::cos(240.0 * radians) / metres_per_degree;
    end06.longitude_deg = longitude + 3000.0 * std::sin(240.0 * radians) /
                                          (metres_per_degree * std::cos(latitude * radians));
    report.contaminated =
        glideslope::world::contaminated_runways(report.surface.metar, {end24, end06});

    glideslope::sim::Aircraft aircraft(GLIDESLOPE_TEST_DATA_DIR, "c172p");
    aircraft.set_terrain(std::make_shared<glideslope::sim::FunctionTerrain>(
        [](double, double) { return 0.0; }, [](double, double) { return false; }));
    aircraft.set_weather(
        std::make_shared<glideslope::world::ReportedWeather>(report, nullptr, 0.0));
    glideslope::sim::InitialConditions ic;
    ic.latitude_deg = latitude;
    ic.longitude_deg = longitude;
    ic.heading_deg = 240.0;
    ic.airspeed_kts = 0.0;
    ic.engine_running = true;
    ic.gear = 1.0;
    aircraft.initialize(ic);
    const auto along_and_across = [&] {
        const glideslope::sim::AircraftState s = aircraft.state();
        const double east =
            (s.longitude_deg - longitude) * metres_per_degree * std::cos(latitude * radians);
        const double north = (s.latitude_deg - latitude) * metres_per_degree;
        const double h = 240.0 * radians;
        return std::pair<double, double>{east * std::sin(h) + north * std::cos(h),
                                         east * std::cos(h) - north * std::sin(h)};
    };
    // Full power to 40 kt along the runway, then idle and both brakes held
    // until she stops.
    glideslope::sim::TestPilot pilot(aircraft);
    bool braking = false;
    double from = 0.0;
    Stopped out;
    for (int step = 0; step < 300 * 120; ++step) {
        const double kts = aircraft.property("velocities/vg-fps") / 1.68781;
        if (!braking && kts >= 40.0) {
            braking = true;
            from = along_and_across().first;
        }
        if (braking && kts < 0.5) {
            break;
        }
        glideslope::sim::Controls c = glideslope::test::controls_as_started(aircraft);
        c.throttle = braking ? 0.0 : 1.0;
        c.left_brake = braking ? 1.0 : 0.0;
        c.right_brake = c.left_brake;
        c.rudder = pilot.steer_to(240.0);
        aircraft.set_controls(c);
        aircraft.step();
        out.across_m = std::max(out.across_m, std::abs(along_and_across().second));
    }
    out.distance_m = along_and_across().first - from;
    out.code = aircraft.runway_condition();
    return out;
}

} // namespace

// **A METAR's slush or ice on a runway makes that runway slippery to the
// aircraft braking on it.** A C172P braked from 40 kt on runway 24 of a
// station whose METAR reports slush 20 mm deep on 24 (R24/6920//) stops on
// code 2 and rolls farther than dry; ice (R24/7901//, and in the older eight
// figures 24790195) on code 1 and farther still; ice reported on runway 15,
// another, leaves 24 as dry as no report does, as does slush over 25 per
// cent of 24 or less (R24/6220//). Each roll on the runway, within 30 m of
// its centreline.
GLIDESLOPE_TEST(a_metar_reporting_slush_or_ice_on_a_runway_makes_it_slippery_to_an_aircraft_braking_on_it) {
    const std::string base = "METAR UUEE 100600Z 00000KT 9999 OVC010 M02/M04 Q1012";
    const Stopped dry = braked_on_runway_24(base);
    const Stopped slush = braked_on_runway_24(base + " R24/6920//");
    const Stopped ice = braked_on_runway_24(base + " R24/7901//");
    const Stopped ice_older = braked_on_runway_24(base + " 24790195");
    const Stopped elsewhere = braked_on_runway_24(base + " R15/7901//");
    const Stopped patches = braked_on_runway_24(base + " R24/6220//");
    for (const auto& [name, s] : std::vector<std::pair<std::string, Stopped>>{
             {"dry", dry},
             {"slush", slush},
             {"ice", ice},
             {"ice, eight figures", ice_older},
             {"ice on 15", elsewhere},
             {"slush on a quarter", patches}}) {
        std::printf("  %-20s code %d, stopped in %6.1f m, %.1f m from the centreline\n",
                    name.c_str(), s.code, s.distance_m, s.across_m);
        check(s.across_m < 30.0, name + ": on the runway throughout");
    }
    check(dry.code == 6 && slush.code == 2 && ice.code == 1 && ice_older.code == 1 &&
              elsewhere.code == 6 && patches.code == 6,
          "the codes she stopped on: dry 6, slush 2, ice 1, ice elsewhere 6, patches 6");
    check(slush.distance_m > 1.5 * dry.distance_m,
          "slush stops her in " + std::to_string(slush.distance_m) + " m, against " +
              std::to_string(dry.distance_m) + " dry");
    check(ice.distance_m > slush.distance_m,
          "ice stops her in " + std::to_string(ice.distance_m) + " m, against slush's " +
              std::to_string(slush.distance_m));
    check(std::abs(ice_older.distance_m - ice.distance_m) < 0.01, "the older figures alike");
    check(std::abs(elsewhere.distance_m - dry.distance_m) < 0.01 &&
              std::abs(patches.distance_m - dry.distance_m) < 0.01,
          "ice on another runway and slush on a quarter of this one stop her as dry");
}

// **Real reports carrying a runway's state are read, every group, and each
// given its code.** aviationweather.gov's response for ULLI, USSS, UUEE and
// UUWW at 15:00 UTC on 2026-10-13 (tests/data/weather/, docs/ASSETS.md):
// Russia's METARs still carry the group, where those of the US never did and
// most of Europe's stopped with the GRF in November 2021. Six groups in four
// reports, none refused: ULLI's 28R (290050, wet, under 1 mm, friction
// 0.50), USSS's 26R (250060, wet over 26 to 50 per cent), UUEE's 06R and 06C
// (290245, wet 2 mm) and UUWW's 24 (290050) are all code 5, and USSS's 26L
// (CLRD60, cleared, friction 0.60) code 6. USSS's remark R26L/QFE752/1002 is
// a remark, and not read as a state.
GLIDESLOPE_TEST(real_metars_carrying_a_runways_state_are_read_and_each_given_its_code) {
    std::ifstream in(std::filesystem::path(GLIDESLOPE_TEST_SOURCE_DIR) /
                         "data/weather/aviationweather-runway-states-2026-10-13.json",
                     std::ios::binary);
    check(static_cast<bool>(in), "can read the recorded runway states");
    const auto reports = glideslope::world::parse_aviationweather(
        std::string(std::istreambuf_iterator<char>(in), {}));
    check(reports.size() == 4, "four reports");
    const std::vector<std::tuple<std::string, std::string, bool, int>> expected{
        {"ULLI", "28R", false, 5}, {"USSS", "26L", true, 6}, {"USSS", "26R", false, 5},
        {"UUEE", "06R", false, 5}, {"UUEE", "06C", false, 5}, {"UUWW", "24", false, 5}};
    std::size_t read = 0;
    for (const glideslope::world::SurfaceReport& r : reports) {
        const Metar& m = r.metar;
        check(m.runway_states_refused.empty(), m.station + ": nothing refused");
        for (const Metar::RunwayState& s : m.runway_states) {
            check(read < expected.size(), "no more states than expected");
            const auto& [station, runway, cleared, code] = expected[read];
            check(m.station == station && s.runway == runway && s.cleared == cleared,
                  station + " " + runway + " read as " + m.station + " " + s.runway);
            check(glideslope::world::runway_condition_of(s, m.temperature_c) == code,
                  station + " " + runway + " is code " + std::to_string(code));
            ++read;
        }
    }
    check(read == expected.size() && read == 6,
          "every state read: " + std::to_string(read) + " of 6");
}

// **An end no client would read is never laid.** Ice on all runways (R88/)
// at a station whose runways are a 3,000 m one, and four no client's reader
// of `RUNWAY_CONDITIONS` takes - 25,000 m long, of no length, heading 361
// degrees, at latitude 91 - and one whose heading is not a number: only the
// 3,000 m one is laid, so a server never says what every client refuses.
GLIDESLOPE_TEST(a_runway_end_no_client_would_read_is_never_laid) {
    glideslope::world::RunwayEnd good;
    good.ident = "24";
    good.latitude_deg = 55.97;
    good.longitude_deg = 37.41;
    good.heading_deg = 240.0;
    good.length_m = 3000.0;
    std::vector<glideslope::world::RunwayEnd> ends{good};
    const std::vector<std::string> wrong{"25,000 m long", "of no length", "heading 361",
                                         "at latitude 91", "heading not a number"};
    for (std::size_t i = 0; i < wrong.size(); ++i) {
        glideslope::world::RunwayEnd e = good;
        e.ident = std::to_string(10 + i);
        if (i == 0) e.length_m = 25000.0;
        if (i == 1) e.length_m = 0.0;
        if (i == 2) e.heading_deg = 361.0;
        if (i == 3) e.latitude_deg = 91.0;
        if (i == 4) e.heading_deg = std::numeric_limits<double>::quiet_NaN();
        ends.push_back(e);
    }
    const Metar m = parse_metar("METAR UUEE 140800Z 18005KT 9999 FEW030 M02/M04 Q1013 R88/7901//");
    const auto laid = glideslope::world::contaminated_runways(m, ends);
    check(laid.size() == 1 && laid.front().end.ident == "24" && laid.front().code == 1,
          "only the 3,000 m runway is laid, of " + std::to_string(ends.size()) + ": " +
              std::to_string(laid.size()));
    check(ends.size() == 1 + wrong.size() && wrong.size() == 5, "five wrong ends walked");
    check(glideslope::world::longest_runway_laid_m == glideslope::net::most_runway_m,
          "the longest laid is the longest a client reads");
}

namespace {

// A station's weather from a METAR, at a place, with its own seed.
std::shared_ptr<glideslope::world::ReportedWeather>
station_at(const std::string& metar, double latitude_deg, double longitude_deg) {
    glideslope::world::WeatherReport r;
    r.surface.metar = glideslope::world::parse_metar(metar);
    r.surface.latitude_deg = latitude_deg;
    r.surface.longitude_deg = longitude_deg;
    r.surface.elevation_m = 5.0;
    r.air_seed = glideslope::world::air_seed_of(r.surface.metar);
    return std::make_shared<glideslope::world::ReportedWeather>(r, nullptr, 0.0);
}

bool same_air(const glideslope::sim::Conditions& a, const glideslope::sim::Conditions& b) {
    return a.wind_north_mps == b.wind_north_mps && a.wind_east_mps == b.wind_east_mps &&
           a.wind_down_mps == b.wind_down_mps &&
           a.temperature_offset_c == b.temperature_offset_c &&
           a.sea_level_pressure_hpa == b.sea_level_pressure_hpa &&
           a.runway_condition == b.runway_condition && a.gust_factor_kt == b.gust_factor_kt;
}

double wind_apart(const glideslope::sim::Conditions& a, const glideslope::sim::Conditions& b) {
    return std::hypot(a.wind_north_mps - b.wind_north_mps, a.wind_east_mps - b.wind_east_mps,
                      a.wind_down_mps - b.wind_down_mps);
}

} // namespace

// **A flight from one station to another flies the nearer's weather**, and
// changes between them across station_blend_m with no step in the wind. Two
// stations 60 km apart on a meridian, their winds opposed and their pressures
// 10 hPa apart, flown straight from one to the other at 300 m above the
// first, one 120 Hz step at a time. Every scenario: each way, at 50 and
// 250 m/s, in steady air and in gusts - eight flights. At every step:
// - where one station is nearer by station_blend_m or more, the air is that
//   station's own, to the bit;
// - the wind moves by no more than the blend allows - its share's change, at
//   most 2 s / station_blend_m for a step of s metres, times the two
//   stations' winds' difference there - plus the most either station's own
//   air moved in the step (its gusts), and the last bit.
// (No flight flies more than one station yet: the server and the wire carry
// one - COMPLETION_PLAN.md.)
GLIDESLOPE_TEST(a_flight_between_two_stations_flies_the_nearers_weather_with_no_step_in_the_wind) {
    using glideslope::sim::Conditions;
    // The band as claimed, not as the code has it: a narrower one must fail.
    constexpr double station_blend_m = 20000.0;
    constexpr double south = -33.95;
    constexpr double north = south + 60000.0 / 110950.0; // about 60 km north
    constexpr double longitude = 151.18;
    constexpr double height_m = 300.0;
    constexpr double dt = 1.0 / 120.0;
    const std::array<std::pair<std::string, std::string>, 2> airs{{
        {"YAAA 111200Z 27010KT 9999 FEW030 20/10 Q1013",
         "YBBB 111200Z 09020KT 9999 FEW030 15/10 Q1003"},
        {"YAAA 111200Z 27010G25KT 9999 FEW030 20/10 Q1013",
         "YBBB 111200Z 09020G35KT 9999 FEW030 15/10 Q1003"},
    }};
    const std::array<double, 2> speeds{50.0, 250.0};
    const std::array<bool, 2> northwards{true, false};
    constexpr int scenarios = 2 * 2 * 2;
    int flown = 0;
    for (const auto& [metar_a, metar_b] : airs) {
        for (const double speed : speeds) {
            for (const bool up : northwards) {
                const auto a = station_at(metar_a, south, longitude);
                const auto b = station_at(metar_b, north, longitude);
                glideslope::world::StationsWeather both({a, b});
                const double from = up ? south : north;
                const double to = up ? north : south;
                const double length =
                    glideslope::sim::distance_m(from, longitude, to, longitude);
                const double step_m = speed * dt;
                const int steps = static_cast<int>(std::ceil(length / step_m));
                std::optional<Conditions> before;
                Conditions a_before, b_before;
                double worst_step = 0.0;
                int alone_a = 0, alone_b = 0, blended = 0;
                const std::string name =
                    std::string(metar_a.find('G') != std::string::npos ? "gusts" : "steady") +
                    ", " + std::to_string(static_cast<int>(speed)) + " m/s, " +
                    (up ? "a to b" : "b to a");
                for (int i = 0; i <= steps; ++i) {
                    const double f = std::min(1.0, i * step_m / length);
                    const double lat = from + f * (to - from);
                    const double t = i * dt;
                    const Conditions air = both.at(lat, longitude, height_m, t);
                    const Conditions on_a = a->at(lat, longitude, height_m, t);
                    const Conditions on_b = b->at(lat, longitude, height_m, t);
                    const double da =
                        glideslope::sim::distance_m(lat, longitude, south, longitude);
                    const double db =
                        glideslope::sim::distance_m(lat, longitude, north, longitude);
                    if (db - da >= station_blend_m) {
                        ++alone_a;
                        check(same_air(air, on_a), name + ": a's air alone near a, step " +
                                                       std::to_string(i));
                    } else if (da - db >= station_blend_m) {
                        ++alone_b;
                        check(same_air(air, on_b), name + ": b's air alone near b, step " +
                                                       std::to_string(i));
                    } else {
                        ++blended;
                    }
                    if (i == 0) {
                        check(same_air(air, up ? on_a : on_b), name + ": its start's air");
                    }
                    if (i == steps) {
                        check(same_air(air, up ? on_b : on_a), name + ": its end's air");
                    }
                    if (before) {
                        const double allowed =
                            2.0 * step_m / station_blend_m * wind_apart(on_a, on_b) +
                            std::max(wind_apart(on_a, a_before), wind_apart(on_b, b_before)) +
                            1e-9;
                        const double moved = wind_apart(air, *before);
                        worst_step = std::max(worst_step, moved);
                        check(moved <= allowed, name + ": the wind stepped " +
                                                    std::to_string(moved) + " m/s at step " +
                                                    std::to_string(i) + ", more than " +
                                                    std::to_string(allowed));
                    }
                    before = air;
                    a_before = on_a;
                    b_before = on_b;
                }
                check(alone_a > 0 && alone_b > 0,
                      name + ": flown in each station's air alone");
                // The band is station_blend_m across along the line: as many
                // steps as that takes, give or take one at each edge.
                const double band_steps = station_blend_m / step_m;
                check(std::abs(blended - band_steps) <= 2.0,
                      name + ": " + std::to_string(blended) + " steps in the blend, not " +
                          std::to_string(band_steps));
                std::printf("%s: worst step %.5f m/s, %d steps blended\n", name.c_str(),
                            worst_step, blended);
                ++flown;
            }
        }
    }
    check(flown == scenarios,
          "every scenario flown: " + std::to_string(flown) + " of " + std::to_string(scenarios));
}

// **Every station's share is whole and continuous over a grid**: three
// stations at the corners of a triangle about 50 km on a side, and every
// place of a grid 1 km apart over 100 km square around them. At every place
// the shares sum to one and the nearest station's is the greatest; where
// the next is station_blend_m farther it is all of it; and between
// neighbouring places no share moves by more than 2 n s / station_blend_m,
// n stations and s metres apart - continuous across every band and where
// the bands meet.
GLIDESLOPE_TEST(every_stations_share_of_the_weather_is_whole_and_continuous_over_a_grid) {
    // The band as claimed, not as the code has it: a narrower one must fail.
    constexpr double station_blend_m = 20000.0;
    const std::vector<std::pair<double, double>> stations{
        {-34.0, 151.0}, {-34.0, 151.0 + 50000.0 / 92300.0}, {-34.0 + 43301.0 / 110950.0, 151.27}};
    constexpr int side = 101;
    constexpr double spacing_m = 1000.0;
    constexpr double lat0 = -34.45;
    constexpr double lon0 = 150.73;
    const double dlat = spacing_m / 110950.0;
    const double dlon = spacing_m / 92300.0;
    std::vector<std::vector<double>> row_before;
    std::vector<std::vector<double>> row;
    int places = 0;
    int alone = 0;
    int shared = 0;
    for (int y = 0; y < side; ++y) {
        row.clear();
        for (int x = 0; x < side; ++x) {
            const double lat = lat0 + y * dlat;
            const double lon = lon0 + x * dlon;
            std::vector<double> w = glideslope::world::station_weights(stations, lat, lon);
            check(w.size() == stations.size(), "a share for each station");
            double sum = 0.0;
            for (const double v : w) {
                check(v >= 0.0, "no share below nought");
                sum += v;
            }
            check(std::abs(sum - 1.0) < 1e-12, "the shares are whole");
            std::vector<double> d;
            for (const auto& [slat, slon] : stations) {
                d.push_back(glideslope::sim::distance_m(lat, lon, slat, slon));
            }
            std::vector<double> sorted = d;
            std::sort(sorted.begin(), sorted.end());
            const auto near =
                static_cast<std::size_t>(std::min_element(d.begin(), d.end()) - d.begin());
            check(*std::max_element(w.begin(), w.end()) == w[near],
                  "the nearest station's share the greatest");
            if (sorted[1] - sorted[0] >= station_blend_m) {
                ++alone;
                check(w[near] == 1.0, "the nearest's alone outside the band");
            } else {
                ++shared;
            }
            const double allowed = 2.0 * 3.0 * spacing_m * 1.01 / station_blend_m;
            for (std::size_t i = 0; i < w.size(); ++i) {
                if (x > 0) {
                    check(std::abs(w[i] - row.back()[i]) <= allowed,
                          "no share steps between places east and west");
                }
                if (y > 0) {
                    check(std::abs(w[i] - row_before[static_cast<std::size_t>(x)][i]) <= allowed,
                          "no share steps between places north and south");
                }
            }
            row.push_back(std::move(w));
            ++places;
        }
        row_before = row;
    }
    check(places == side * side, "every place of the grid: " + std::to_string(places));
    check(alone > 0 && shared > 0, "places in one station's weather and in a band: " +
                                       std::to_string(alone) + " and " + std::to_string(shared));
    check(glideslope::world::station_weights({}, 0.0, 0.0).empty(), "no stations, no shares");
    check(glideslope::world::station_weights({{1.0, 2.0}}, 40.0, 50.0) ==
              std::vector<double>{1.0},
          "one station's weather everywhere");
}

// **A station found or let go blends in, and steps nothing.** Two stations
// 60 km apart, their winds opposed (as above). Slot 0 flies the first alone;
// at 100 s the second is found (slot 1), and at 400 s the first is let go,
// each blended over 60 s from when the stations changed. At a place nearer
// the second, every 120th of a second from 0 to 600 s:
// - before 100 s, the first's air alone, to the bit; from 160 s to 400 s,
//   the two stations' (StationsWeather), to the bit; from 460 s, the
//   second's alone, to the bit;
// - and the wind never moves by more than an even spread of each change
//   over its blend.
// A slot's new report of the same station is no change of stations: it
// blends as ReportedWeather does. The first stations, from none, are flown
// whole at once.
GLIDESLOPE_TEST(a_station_found_or_let_go_blends_in_over_the_blend_and_steps_nothing) {
    using glideslope::sim::Conditions;
    constexpr double south = -33.95;
    constexpr double north = south + 60000.0 / 110950.0;
    constexpr double longitude = 151.18;
    constexpr double blend_s = 60.0;
    const auto report = [](const std::string& metar, double lat) {
        glideslope::world::WeatherReport r;
        r.surface.metar = glideslope::world::parse_metar(metar);
        r.surface.latitude_deg = lat;
        r.surface.longitude_deg = longitude;
        r.surface.elevation_m = 5.0;
        r.air_seed = glideslope::world::air_seed_of(r.surface.metar);
        return r;
    };
    const auto a = report("YAAA 111200Z 27010KT 9999 FEW030 20/10 Q1013", south);
    const auto b = report("YBBB 111200Z 09020KT 9999 FEW030 15/10 Q1003", north);
    glideslope::world::StationSlots slots(nullptr);
    slots.set(0, a, 0.0, blend_s, 0.0);
    const auto only_a = std::make_shared<glideslope::world::ReportedWeather>(a, nullptr, blend_s);
    const auto only_b = std::make_shared<glideslope::world::ReportedWeather>(b, nullptr, blend_s);
    glideslope::world::StationsWeather both({only_a, only_b});
    // Nearer the second, within the band: both have a share.
    const double lat = south + 0.6 * (north - south);
    constexpr double height_m = 300.0;
    const double largest =
        wind_apart(only_a->at(lat, longitude, height_m, 0.0), both.at(lat, longitude, height_m, 0.0)) +
        wind_apart(both.at(lat, longitude, height_m, 0.0), only_b->at(lat, longitude, height_m, 0.0));
    std::optional<Conditions> before;
    double worst = 0.0;
    std::size_t steps = 0;
    std::size_t alone_a = 0;
    std::size_t together = 0;
    std::size_t alone_b = 0;
    bool found = false;
    bool let_go = false;
    for (int i = 0; i <= 600 * 120; ++i) {
        const double t = i / 120.0;
        if (!found && t >= 100.0) {
            found = true;
            slots.set(1, b, t, blend_s, t);
        }
        if (!let_go && t >= 400.0) {
            let_go = true;
            slots.set(0, std::nullopt, t, blend_s, t);
        }
        const Conditions air = slots.at(lat, longitude, height_m, t);
        if (t < 100.0) {
            check(same_air(air, only_a->at(lat, longitude, height_m, t)), "the first's alone");
            ++alone_a;
        } else if (t >= 160.0 && t < 400.0) {
            check(same_air(air, both.at(lat, longitude, height_m, t)), "the two stations'");
            ++together;
        } else if (t >= 460.0) {
            check(same_air(air, only_b->at(lat, longitude, height_m, t)), "the second's alone");
            ++alone_b;
        }
        if (before) {
            worst = std::max(worst, wind_apart(air, *before));
        }
        before = air;
        ++steps;
    }
    // Each change spread evenly over its blend's steps, the larger of them.
    const double allowed = largest / (blend_s * 120.0) * 1.001 + 1e-9;
    check(worst <= allowed, "the wind stepped " + std::to_string(worst) + " m/s, more than " +
                                std::to_string(allowed));
    check(steps == 600 * 120 + 1 && alone_a == 100 * 120 && together == 240 * 120 &&
              alone_b == 140 * 120 + 1,
          "every step flown and judged: " + std::to_string(steps) + ", " +
              std::to_string(alone_a) + ", " + std::to_string(together) + ", " +
              std::to_string(alone_b));
    std::printf("  the worst step %.6f m/s against %.6f allowed\n", worst, allowed);

    // A new report of the same station is no change of stations.
    glideslope::world::StationSlots refreshed(nullptr);
    refreshed.set(0, a, 0.0, blend_s, 0.0);
    auto a_later = a;
    a_later.surface.metar = glideslope::world::parse_metar("YAAA 111230Z 30015KT 9999 19/10 Q1011");
    refreshed.set(0, a_later, 50.0, blend_s, 50.0);
    check(refreshed.set_changed_at_s() == 0.0 && refreshed.slots()[0]->blending_from(60.0),
          "a station's new report blends in as its own, the stations unchanged");
    check(slots.nearest(north, longitude) == slots.slots()[1] && !slots.slots()[0],
          "the second station nearest, the first let go");
}

// **The stations kept around each place** (world::stations_around): the six
// nearest within 200 km of each, each station once, in order of the first
// place they are nearest to. Built: eight stations 10 to 80 km north of the
// first place, one 250 km away, one with no name, and one reported twice; a
// second place 1,000 km away with one station of its own. The first place
// keeps its six nearest; the second its one; nothing else.
GLIDESLOPE_TEST(the_stations_kept_are_the_six_nearest_within_200_km_of_each_aircraft) {
    std::vector<glideslope::world::SurfaceReport> reports;
    const auto station = [&reports](const std::string& name, double lat, double lon) {
        glideslope::world::SurfaceReport r;
        r.metar = glideslope::world::parse_metar("YXXX 111200Z 27010KT 9999 20/10 Q1013");
        r.metar.station = name;
        r.latitude_deg = lat;
        r.longitude_deg = lon;
        reports.push_back(r);
    };
    for (int i = 8; i >= 1; --i) {
        station("YS0" + std::to_string(i), -34.0 + i * 10000.0 / 110950.0, 151.0);
    }
    station("YFAR", -34.0 + 250000.0 / 110950.0, 151.0);
    station("", -34.0, 151.01);
    station("YS01", -34.0 + 10000.0 / 110950.0, 151.0);
    station("NZXX", -40.0, 160.0);
    const auto kept =
        glideslope::world::stations_around(reports, {{-34.0, 151.0}, {-40.01, 160.0}});
    std::vector<std::string> names;
    for (const auto& r : kept) {
        names.push_back(r.metar.station);
    }
    const std::vector<std::string> expected{"YS01", "YS02", "YS03", "YS04", "YS05", "YS06", "NZXX"};
    std::string said;
    for (const auto& n : names) {
        said += n + " ";
    }
    check(names == expected, "kept " + said);
    check(glideslope::world::stations_around(reports, {}).empty(), "no aircraft, no stations");
}

// **The METARs around a place are asked for by a box 200 km each way**
// (`bbox=` south, west, north, east), and read whole: aviationweather.gov's
// answer around Sydney recorded at 2100Z on 2026-11-10, five stations. A
// box at the antimeridian is cut at it.
GLIDESLOPE_TEST(the_metars_around_a_place_are_asked_for_by_a_box_200_km_each_way) {
    std::ifstream in(std::filesystem::path(GLIDESLOPE_TEST_SOURCE_DIR) /
                         "data/weather/aviationweather-around-sydney-2026-11-10T2100Z.json",
                     std::ios::binary);
    const std::string text(std::istreambuf_iterator<char>(in), {});
    std::vector<std::string> asked;
    const glideslope::world::Fetch fetch = [&](const std::string& url) {
        asked.push_back(url);
        glideslope::platform::HttpResponse r;
        r.status = 200;
        r.body.assign(text.begin(), text.end());
        return r;
    };
    const auto around = glideslope::world::fetch_metars_around(-33.93, 151.06, fetch);
    check(asked.size() == 1 &&
              asked.front().find("/api/data/metar?bbox=-35.7331,148.8969,-32.1269,153.2231"
                                 "&format=json") != std::string::npos,
          "asked for the box: " + (asked.empty() ? std::string("nothing") : asked.front()));
    check(around.size() == 5 && around.front().metar.station == "YSWS",
          "every station of the answer read: " + std::to_string(around.size()));
    asked.clear();
    (void)glideslope::world::fetch_metars_around(-17.0, 179.5, fetch);
    check(asked.size() == 1 && asked.front().find(",180.0000&") != std::string::npos,
          "a box past the antimeridian cut at it: " + asked.front());
}

// **Changes that overlap step nothing.** Three stations about 15 km apart
// and a place where each has a share. Stations are found, a station's
// report changes and a station is let go, each 10 to 20 s after the last,
// every one blending over 60 s - so up to five blends run at once, each
// from the air as it was mid-blend. Every 120th of a second for 400 s
// (counted), the wind moves by no more than five blends' even spread of
// the largest difference between any of the reports' winds there. Before
// 2026-11-11's review, a change mid-blend blended from the stations or the
// report alone, and the wind stepped.
GLIDESLOPE_TEST(changes_of_the_stations_and_their_reports_that_overlap_step_nothing) {
    using glideslope::sim::Conditions;
    constexpr double blend_s = 60.0;
    constexpr double south = -33.95;
    constexpr double west = 151.0;
    const auto report = [](const std::string& metar, double lat, double lon) {
        glideslope::world::WeatherReport r;
        r.surface.metar = glideslope::world::parse_metar(metar);
        r.surface.latitude_deg = lat;
        r.surface.longitude_deg = lon;
        r.surface.elevation_m = 5.0;
        r.air_seed = glideslope::world::air_seed_of(r.surface.metar);
        return r;
    };
    const double north = south + 15000.0 / 110950.0;
    const double east = west + 15000.0 / 92300.0;
    const std::vector<glideslope::world::WeatherReport> reports{
        report("YAAA 111200Z 27010KT 9999 20/10 Q1013", south, west),
        report("YBBB 111200Z 09025KT 9999 15/10 Q1003", north, west),
        report("YAAA 111230Z 18030KT 9999 19/10 Q1010", south, west),
        report("YCCC 111200Z 36020KT 9999 17/10 Q1008", south, east),
        report("YBBB 111230Z 27005KT 9999 16/10 Q1006", north, west)};
    const double lat = south + 6000.0 / 110950.0;
    const double lon = west + 6000.0 / 92300.0;
    constexpr double height_m = 300.0;
    double largest = 0.0;
    for (const auto& a : reports) {
        for (const auto& b : reports) {
            glideslope::world::ReportedWeather wa(a, nullptr, 0.0);
            glideslope::world::ReportedWeather wb(b, nullptr, 0.0);
            largest = std::max(largest, wind_apart(wa.at(lat, lon, height_m, 0.0),
                                                   wb.at(lat, lon, height_m, 0.0)));
        }
    }
    // When, which slot, and what: each a change of the stations but two.
    struct Change {
        double at_s;
        std::size_t slot;
        std::optional<glideslope::world::WeatherReport> report;
    };
    const std::vector<Change> changes{{100.0, 1, reports[1]},
                                      {115.0, 0, reports[2]},
                                      {130.0, 2, reports[3]},
                                      {140.0, 1, reports[4]},
                                      {150.0, 0, std::nullopt}};
    glideslope::world::StationSlots slots(nullptr);
    slots.set(0, reports[0], 0.0, blend_s, 0.0);
    std::size_t next = 0;
    std::optional<Conditions> before;
    double worst = 0.0;
    std::size_t steps = 0;
    for (int i = 0; i <= 400 * 120; ++i) {
        const double t = i / 120.0;
        while (next < changes.size() && t >= changes[next].at_s) {
            slots.set(changes[next].slot, changes[next].report, t, blend_s, t);
            ++next;
        }
        const Conditions air = slots.at(lat, lon, height_m, t);
        if (before) {
            worst = std::max(worst, wind_apart(air, *before));
        }
        before = air;
        ++steps;
    }
    const double allowed = 5.0 * largest / (blend_s * 120.0) + 1e-9;
    check(next == changes.size() && steps == 400 * 120 + 1,
          "every change made and every step flown: " + std::to_string(steps));
    check(worst <= allowed, "the wind stepped " + std::to_string(worst) + " m/s, more than " +
                                std::to_string(allowed));
    std::printf("  the worst step %.6f m/s against %.6f allowed, five changes overlapping\n",
                worst, allowed);
}

// **A place whose box answers nothing keeps the stations it had.** Three
// aircraft: the first's box answers aviationweather.gov's recorded answer
// around Sydney, the second's (over New Zealand) fails to every retry and
// the third's (over Fiji) answers 204, no content. Each of the last two keeps
// the station flown near it - NZAA and NFFN, the weather kept - and is said;
// YSSY's forecast fails, and it keeps the one it had. No place answering,
// with nothing kept, is the one failure.
GLIDESLOPE_TEST(a_place_whose_box_answers_nothing_keeps_the_stations_it_had) {
    const auto file = [](const char* name) {
        std::ifstream in(std::filesystem::path(GLIDESLOPE_TEST_SOURCE_DIR) / "data/weather" / name,
                         std::ios::binary);
        const std::string text(std::istreambuf_iterator<char>(in), {});
        return std::vector<std::uint8_t>(text.begin(), text.end());
    };
    const std::vector<std::uint8_t> around = file("aviationweather-around-sydney-2026-11-10T2100Z.json");
    const std::vector<std::uint8_t> forecast = file("open-meteo-sydney-2026-09-17.json");
    const glideslope::world::Fetch fetch = [&](const std::string& url) {
        glideslope::platform::HttpResponse r;
        if (url.find("/api/data/metar?bbox=-38") != std::string::npos) {
            r.status = 503;
        } else if (url.find("/api/data/metar?bbox=-35") != std::string::npos) {
            r.status = 200;
            r.body = around;
        } else if (url.find("/api/data/metar") != std::string::npos) {
            r.status = 204;
        } else if (url.find("latitude=-33.9460") != std::string::npos) {
            r.status = 503; // YSSY's forecast
        } else {
            r.status = 200;
            r.body = forecast;
        }
        return r;
    };
    const auto kept_report = [](const std::string& metar, double lat, double lon) {
        glideslope::world::WeatherReport r;
        r.surface.metar = glideslope::world::parse_metar(metar);
        r.surface.latitude_deg = lat;
        r.surface.longitude_deg = lon;
        return r;
    };
    std::vector<glideslope::world::WeatherReport> kept{
        kept_report("NZAA 102100Z 23012KT 9999 15/10 Q1009", -37.008, 174.792),
        kept_report("NFFN 102100Z 09008KT 9999 29/22 Q1011", -17.755, 177.443),
        kept_report("YSSY 102030Z 28006KT CAVOK 20/13 Q1015", -33.946, 151.173)};
    kept.back().aloft = glideslope::world::WindsAloft{};
    kept.back().aloft->time = "kept";
    const glideslope::world::StationsFound found = glideslope::world::fetch_stations_weather(
        {{-33.93, 151.06}, {-37.0, 174.8}, {-17.7, 177.4}}, "2026-09-17T06:00", fetch, kept,
        std::chrono::milliseconds(1));
    std::vector<std::string> names;
    for (const auto& r : found.stations) {
        names.push_back(r.surface.metar.station);
    }
    std::string said;
    for (const auto& n : names) {
        said += n + " ";
    }
    const std::vector<std::string> expected{"YSSY", "YSWS", "YSRI", "YWLM", "NZAA", "NFFN"};
    check(names == expected, "the stations found and kept: " + said);
    check(found.stations.front().aloft && found.stations.front().aloft->time == "kept",
          "YSSY's forecast kept when its own failed");
    check(found.stations[1].aloft && found.stations[1].aloft->time != "kept",
          "YSWS's forecast fetched");
    check(found.unanswered.size() == 3, "three things said unanswered: " +
                                            std::to_string(found.unanswered.size()));
    bool threw = false;
    try {
        (void)glideslope::world::fetch_stations_weather({{-37.0, 174.8}}, "2026-09-17T06:00",
                                                        fetch, {}, std::chrono::milliseconds(1));
    } catch (const glideslope::world::ServiceUnavailable&) {
        threw = true;
    }
    check(threw, "no place answering and nothing kept is the weather not had");
}


// **Each report's share of the air is what it is flown by** (ReportedWeather::
// shares, StationSlots::shares): what the sky is drawn of. Three reports of
// one station, the third arriving in the middle of the second's blend, each
// of its own sea-level pressure; and two stations 60 km apart, the second
// found at 100 s and the first let go at 400 s, each change blended over
// 60 s. Every half second from 0 to 600 s, at a place in the band between the
// stations: the shares sum to 1, and their sum of each report's own
// pressure, flown alone, is the pressure flown - so each share is the report's
// in the air, through blends in time, in place, and of the stations.
GLIDESLOPE_TEST(each_reports_share_of_the_air_is_the_share_it_is_flown_by) {
    using glideslope::world::ReportedWeather;
    using glideslope::world::ReportShare;
    using glideslope::world::WeatherReport;
    constexpr double south = -33.95;
    constexpr double north = south + 60000.0 / 110950.0;
    constexpr double longitude = 151.18;
    constexpr double height_m = 300.0;
    const auto report = [](const std::string& metar, double lat) {
        WeatherReport r;
        r.surface.metar = glideslope::world::parse_metar(metar);
        r.surface.latitude_deg = lat;
        r.surface.longitude_deg = longitude;
        r.surface.elevation_m = 5.0;
        r.air_seed = glideslope::world::air_seed_of(r.surface.metar);
        return r;
    };
    // A report's own pressure, flown alone.
    const auto alone = [&](const WeatherReport& r, double lat, double t) {
        return ReportedWeather(r, nullptr, 0.0).at(lat, longitude, height_m, t)
            .sea_level_pressure_hpa;
    };
    const auto summed = [&](const std::vector<ReportShare>& shares, double lat, double t,
                            double& total) {
        double p = 0.0;
        total = 0.0;
        for (const ReportShare& s : shares) {
            p += s.share * alone(*s.report, lat, t);
            total += s.share;
        }
        return p;
    };

    // One station's three reports.
    ReportedWeather one(report("YAAA 111200Z 27010KT 9999 FEW030 20/10 Q1000", south), nullptr,
                        60.0);
    std::size_t moments = 0;
    std::size_t three = 0;
    double worst = 0.0;
    double worst_total = 0.0;
    for (int i = 0; i <= 1200; ++i) {
        const double t = i / 2.0;
        if (i == 200) {
            one.update(report("YAAA 111230Z 27010KT 9999 FEW030 20/10 Q1010", south), t);
        }
        if (i == 260) {
            one.update(report("YAAA 111300Z 27010KT 9999 FEW030 20/10 Q1030", south), t);
        }
        double total = 0.0;
        const std::vector<ReportShare> shares = one.shares(t);
        const double p = summed(shares, south, t, total);
        worst = std::max(worst, std::abs(p - one.at(south, longitude, height_m, t)
                                                 .sea_level_pressure_hpa));
        worst_total = std::max(worst_total, std::abs(total - 1.0));
        three += shares.size() == 3 ? 1u : 0u;
        ++moments;
    }
    check(moments == 1201 && three == 60 && worst < 1e-9 && worst_total < 1e-12,
          std::to_string(moments) + " moments, " + std::to_string(three) +
              " of three reports: one station's shares fly its pressure within " +
              std::to_string(worst) + " hPa, summing to 1 within " +
              std::to_string(worst_total));

    // Two stations, found and let go.
    const auto a = report("YAAA 111200Z 27010KT 9999 FEW030 20/10 Q1013", south);
    const auto b = report("YBBB 111200Z 09020KT 9999 FEW030 15/10 Q1003", north);
    glideslope::world::StationSlots slots(nullptr);
    slots.set(0, a, 0.0, 60.0, 0.0);
    const double lat = south + 0.6 * (north - south);
    std::size_t both = 0;
    worst = 0.0;
    worst_total = 0.0;
    for (int i = 0; i <= 1200; ++i) {
        const double t = i / 2.0;
        if (i == 200) {
            slots.set(1, b, t, 60.0, t);
        }
        if (i == 800) {
            slots.set(0, std::nullopt, t, 60.0, t);
        }
        double total = 0.0;
        const std::vector<ReportShare> shares = slots.shares(lat, longitude, t);
        const double p = summed(shares, lat, t, total);
        worst = std::max(worst, std::abs(p - slots.at(lat, longitude, height_m, t)
                                                 .sea_level_pressure_hpa));
        worst_total = std::max(worst_total, std::abs(total - 1.0));
        both += shares.size() >= 2 ? 1u : 0u;
    }
    check(both == 720 && worst < 1e-9 && worst_total < 1e-12,
          std::to_string(both) + " moments of two or more: the stations' shares fly "
          "their pressure within " + std::to_string(worst) + " hPa, summing to 1 within " +
              std::to_string(worst_total));
}
