#include "sim/plan.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <numbers>
#include <sstream>

namespace glideslope::sim {

namespace {

constexpr double earth_radius_m = 6371000.0;
constexpr double radians = std::numbers::pi / 180.0;

double number(const std::string& word, int line, const char* what, double low,
              double high) {
    char* end = nullptr;
    const double v = std::strtod(word.c_str(), &end);
    if (word.empty() || *end != '\0' || !(v >= low && v <= high)) {
        throw FlightPlanError("line " + std::to_string(line) + ": " + what +
                              " must be a number from " + std::to_string(low) + " to " +
                              std::to_string(high) + ", not \"" + word + "\"");
    }
    return v;
}

double normalised(double degrees) {
    const double d = std::fmod(degrees, 360.0);
    return d < 0.0 ? d + 360.0 : d;
}

} // namespace

double metres_per_degree_latitude(double latitude_deg) {
    const double lat = latitude_deg / (180.0 / std::numbers::pi);
    return 111132.92 - 559.82 * std::cos(2.0 * lat) + 1.175 * std::cos(4.0 * lat) -
           0.0023 * std::cos(6.0 * lat);
}

double metres_per_degree_longitude(double latitude_deg) {
    const double lat = latitude_deg / (180.0 / std::numbers::pi);
    return 111412.84 * std::cos(lat) - 93.5 * std::cos(3.0 * lat) +
           0.118 * std::cos(5.0 * lat);
}

FlightPlan parse_flight_plan(std::string_view text) {
    FlightPlan plan;
    std::optional<Runway> runway;
    std::optional<double> takeoff_to_ft;
    std::istringstream in{std::string(text)};
    int line_number = 0;
    for (std::string line; std::getline(in, line);) {
        ++line_number;
        if (const auto hash = line.find('#'); hash != std::string::npos) {
            line.erase(hash);
        }
        std::istringstream words(line);
        std::vector<std::string> w;
        for (std::string word; words >> word;) {
            w.push_back(word);
        }
        if (w.empty()) {
            continue;
        }
        const auto wrong = [&](const std::string& why) {
            return FlightPlanError("line " + std::to_string(line_number) + ": " + why);
        };
        // **Each of these once**: a second would quietly replace the first.
        if ((w[0] == "aircraft" && !plan.aircraft.empty()) || (w[0] == "start" && plan.start) ||
            (w[0] == "loading" && !plan.loading.empty()) ||
            (w[0] == "runway" && runway) || (w[0] == "takeoff" && takeoff_to_ft) ||
            (w[0] == "land" && plan.landing) ||
            (w[0] == "land_vertically" && plan.vertical_landing)) {
            throw wrong("a second " + w[0] + " line");
        }
        // **`land` is the last line**: anything after it would be read and
        // never flown, the landing being flown after the last waypoint. So
        // is `land_vertically`, and a plan lands one way or the other.
        if (plan.landing || plan.vertical_landing) {
            const std::string last = plan.landing ? "land" : "land_vertically";
            throw wrong("`" + last + "` is the last line of a plan, and `" + w[0] +
                        "` follows it");
        }
        if (w[0] == "aircraft") {
            if (w.size() != 2) {
                throw wrong("aircraft NAME");
            }
            plan.aircraft = w[1];
        } else if (w[0] == "loading") {
            if (w.size() != 2) {
                throw wrong("loading NAME");
            }
            plan.loading = w[1];
        } else if (w[0] == "start") {
            if (w.size() != 6) {
                throw wrong(
                    "start LATITUDE LONGITUDE ALTITUDE_FT HEADING_DEG AIRSPEED_KT");
            }
            FlightPlan::Start s;
            s.latitude_deg = number(w[1], line_number, "the latitude", -90.0, 90.0);
            s.longitude_deg = number(w[2], line_number, "the longitude", -180.0, 180.0);
            s.altitude_ft =
                number(w[3], line_number, "the altitude", -1500.0, 100000.0);
            s.heading_deg = number(w[4], line_number, "the heading", 0.0, 360.0);
            s.airspeed_kts = number(w[5], line_number, "the airspeed", 1.0, 1000.0);
            plan.start = s;
        } else if (w[0] == "waypoint") {
            if ((w.size() != 6 && w.size() != 7) || (w.size() == 7 && w[6] != "flyover")) {
                throw wrong("waypoint NAME LATITUDE LONGITUDE ALTITUDE_FT AIRSPEED_KT [flyover]");
            }
            Waypoint p;
            p.name = w[1];
            p.latitude_deg = number(w[2], line_number, "the latitude", -90.0, 90.0);
            p.longitude_deg = number(w[3], line_number, "the longitude", -180.0, 180.0);
            p.altitude_ft =
                number(w[4], line_number, "the altitude", -1500.0, 100000.0);
            p.airspeed_kts = number(w[5], line_number, "the airspeed", 1.0, 1000.0);
            p.fly_over = w.size() == 7;
            plan.waypoints.push_back(p);
        } else if (w[0] == "orbit") {
            if (w.size() != 9 || (w[8] != "left" && w[8] != "right")) {
                throw wrong("orbit NAME LATITUDE LONGITUDE RADIUS_M ALTITUDE_FT AIRSPEED_KT "
                            "TURNS left|right");
            }
            Waypoint p;
            p.name = w[1];
            p.latitude_deg = number(w[2], line_number, "the latitude", -90.0, 90.0);
            p.longitude_deg = number(w[3], line_number, "the longitude", -180.0, 180.0);
            Waypoint::Orbit o;
            o.radius_m = number(w[4], line_number, "the radius", 200.0, 50000.0);
            p.altitude_ft =
                number(w[5], line_number, "the altitude", -1500.0, 100000.0);
            p.airspeed_kts = number(w[6], line_number, "the airspeed", 1.0, 1000.0);
            const double turns = number(w[7], line_number, "the turns", 0.0, 1000.0);
            if (turns != std::floor(turns)) {
                throw wrong("the turns must be whole, not \"" + w[7] + "\"");
            }
            o.turns = static_cast<int>(turns);
            o.right = w[8] == "right";
            if (o.radius_m < least_orbit_radius_m(p.airspeed_kts)) {
                throw wrong("the orbit's radius, " + w[4] + " m, is too tight to fly at " + w[6] +
                            " kt: at least " +
                            std::to_string(static_cast<int>(
                                std::ceil(least_orbit_radius_m(p.airspeed_kts)))) +
                            " m");
            }
            p.orbit = o;
            plan.waypoints.push_back(p);
        } else if (w[0] == "runway") {
            if (w.size() != 7) {
                throw wrong("runway NAME LATITUDE LONGITUDE ELEVATION_FT HEADING_DEG LENGTH_M");
            }
            Runway r;
            r.name = w[1];
            r.threshold_lat_deg = number(w[2], line_number, "the latitude", -90.0, 90.0);
            r.threshold_lon_deg = number(w[3], line_number, "the longitude", -180.0, 180.0);
            r.elevation_ft = number(w[4], line_number, "the elevation", -1500.0, 20000.0);
            r.heading_deg = number(w[5], line_number, "the heading", 0.0, 360.0);
            r.length_m = number(w[6], line_number, "the length", 100.0, 10000.0);
            runway = r;
        } else if (w[0] == "land") {
            if (w.size() != 7) {
                throw wrong("land NAME LATITUDE LONGITUDE ELEVATION_FT HEADING_DEG LENGTH_M");
            }
            Runway r;
            r.name = w[1];
            r.threshold_lat_deg = number(w[2], line_number, "the latitude", -90.0, 90.0);
            r.threshold_lon_deg = number(w[3], line_number, "the longitude", -180.0, 180.0);
            r.elevation_ft = number(w[4], line_number, "the elevation", -1500.0, 20000.0);
            r.heading_deg = number(w[5], line_number, "the heading", 0.0, 360.0);
            r.length_m = number(w[6], line_number, "the length", 100.0, 10000.0);
            plan.landing = r;
        } else if (w[0] == "land_vertically") {
            if (w.size() != 5) {
                throw wrong("land_vertically NAME LATITUDE LONGITUDE HOVER_S");
            }
            FlightPlan::VerticalLanding v;
            v.name = w[1];
            v.latitude_deg = number(w[2], line_number, "the latitude", -90.0, 90.0);
            v.longitude_deg = number(w[3], line_number, "the longitude", -180.0, 180.0);
            v.hover_s = number(w[4], line_number, "the hover's seconds", 0.0, 600.0);
            plan.vertical_landing = v;
        } else if (w[0] == "takeoff") {
            if (w.size() != 2) {
                throw wrong("takeoff HEIGHT_FT");
            }
            takeoff_to_ft = number(w[1], line_number, "the height",
                                   FlightPlan::TakeOff::lowest_ft, 10000.0);
        } else {
            throw wrong("no command \"" + w[0] + "\"");
        }
    }
    if (plan.aircraft.empty()) {
        throw FlightPlanError("the plan names no aircraft");
    }
    // **A landing alone is a plan, from a start in the air**: on final, the
    // right answer to "land" is the landing and nothing before it
    // (2026-12-11). A plan with no start begins at its first waypoint, so it
    // needs one.
    if (plan.waypoints.empty() && !(plan.start && plan.landing)) {
        throw FlightPlanError("the plan has no waypoints");
    }
    if (runway.has_value() != takeoff_to_ft.has_value()) {
        throw FlightPlanError(runway ? "the plan has a runway and no take-off from it"
                                     : "the plan takes off with no runway to take off from");
    }
    if (runway) {
        if (plan.start) {
            throw FlightPlanError("the plan both starts in the air and takes off");
        }
        plan.takeoff = FlightPlan::TakeOff{*runway, *takeoff_to_ft};
    }
    return plan;
}

FlightPlan parse_plan_file(std::string_view text) {
    FlightPlan plan = parse_flight_plan(text);
    if (plan.waypoints.empty()) {
        throw FlightPlanError("the plan has no waypoints: a landing alone is a copilot's route, "
                              "not a plan file");
    }
    return plan;
}

double least_orbit_radius_m(double airspeed_kts) {
    const double v = airspeed_kts * 1852.0 / 3600.0;
    return 2.5 * v * v / (9.80665 * std::tan(most_bank_deg * radians));
}

PlanSpeeds for_weight(const PlanSpeeds& speeds, double weight_lbs) {
    if (!(speeds.weight_lbs > 0.0) || !(weight_lbs > speeds.weight_lbs + 1.0)) {
        return speeds;
    }
    PlanSpeeds out = speeds;
    out.slowest_kts *= std::sqrt(weight_lbs / speeds.weight_lbs);
    out.weight_lbs = weight_lbs;
    return out;
}

bool within_plan_speeds(const PlanSpeeds& speeds, double kts) {
    return kts >= speeds.slowest_kts - 0.5 && kts <= speeds.fastest_kts + 0.5;
}

double distance_m(double latitude_1, double longitude_1, double latitude_2,
                  double longitude_2) {
    const double p1 = latitude_1 * radians;
    const double p2 = latitude_2 * radians;
    const double dp = p2 - p1;
    const double dl = (longitude_2 - longitude_1) * radians;
    const double h = std::sin(dp / 2) * std::sin(dp / 2) +
                     std::cos(p1) * std::cos(p2) * std::sin(dl / 2) * std::sin(dl / 2);
    return 2.0 * earth_radius_m * std::asin(std::min(1.0, std::sqrt(h)));
}

double bearing_deg(double latitude_1, double longitude_1, double latitude_2,
                   double longitude_2) {
    const double p1 = latitude_1 * radians;
    const double p2 = latitude_2 * radians;
    const double dl = (longitude_2 - longitude_1) * radians;
    const double y = std::sin(dl) * std::cos(p2);
    const double x =
        std::cos(p1) * std::sin(p2) - std::sin(p1) * std::cos(p2) * std::cos(dl);
    return normalised(std::atan2(y, x) / radians);
}

} // namespace glideslope::sim
