#include "copilot/copilot.hpp"

#include "copilot/planner.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace glideslope::copilot {

namespace {

std::string fixed(double d, int places) {
    char text[48];
    std::snprintf(text, sizeof text, "%.*f", places, d);
    return text;
}

std::string whole(double d) {
    return fixed(d, 0);
}

// A waypoint as a plan's line.
std::string waypoint_line(const sim::Waypoint& w) {
    std::string out = (w.orbit ? "orbit " : "waypoint ") + w.name + " " + fixed(w.latitude_deg, 4) +
                      " " + fixed(w.longitude_deg, 4) + " ";
    if (w.orbit) {
        out += whole(w.orbit->radius_m) + " ";
    }
    out += whole(w.altitude_ft) + " " + whole(w.airspeed_kts);
    if (w.orbit) {
        out += " " + std::to_string(w.orbit->turns) + (w.orbit->right ? " right" : " left");
    } else if (w.fly_over) {
        out += " flyover";
    }
    return out;
}

// A name a route may carry: letters, digits and underscores, and at most so
// many of them.
bool a_route_word(const std::string& name) {
    return !name.empty() && name.size() <= most_waypoint_name_bytes &&
           std::all_of(name.begin(), name.end(), [](char c) {
               return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                      (c >= '0' && c <= '9') || c == '_';
           });
}

constexpr double least_height_ft = 500.0;
constexpr double farthest_m = 200000.0;

std::string trimmed(const std::string& line) {
    const auto first = line.find_first_not_of(" \t\r");
    if (first == std::string::npos) {
        return {};
    }
    const auto last = line.find_last_not_of(" \t\r");
    return line.substr(first, last - first + 1);
}

// **What a landing on `field` needs**, as landing_refusal judges it: the
// runway condition code - reported, or 5 within the weather's wet radius,
// the more slippery of the two, else 6 - the length it has to land on, and
// the length needed: none where the code closes it (0, nil braking), and 0
// where the aircraft has no figure.
struct Need {
    int code = 6;
    std::optional<int> reported;
    double length_m = 0.0;
    std::optional<double> need_m;
};

Need need_on(double dry_need_m, double wet_need_m, double landing_distance_m,
             bool reverse_thrust, const std::optional<world::WetRunways>& wet_runways,
             const world::RunwayEnd& field) {
    Need out;
    out.length_m = world::landing_length_m(field);
    // **Its condition as reported**, where a runway-state group names it,
    // and wet within the weather's radius: the more slippery of the two.
    out.reported = wet_runways ? world::reported_condition(wet_runways->contaminated, field)
                               : std::nullopt;
    const bool wet_by_weather =
        wet_runways && wet_runways->radius_m > 0.0 &&
        sim::distance_m(field.latitude_deg, field.longitude_deg, wet_runways->latitude_deg,
                        wet_runways->longitude_deg) <= wet_runways->radius_m;
    out.code = std::min(out.reported.value_or(6), wet_by_weather ? 5 : 6);
    const std::optional<double> factor =
        world::landing_distance_factor(out.code, reverse_thrust);
    if (!factor) {
        return out;
    }
    double need_m = out.code == 6 ? dry_need_m : wet_need_m;
    if (out.code <= 4) {
        need_m = std::max(need_m, landing_distance_m * *factor);
    }
    out.need_m = need_m;
    return out;
}

// Whole metres, a length down and a need up, so that a runway said to be
// long enough is.
std::string metres_down(double m) {
    return std::to_string(static_cast<long>(std::floor(m)));
}
std::string metres_up(double m) {
    return std::to_string(static_cast<long>(std::ceil(m)));
}

} // namespace

std::string copilot_instructions() {
    return "You are the copilot of an aircraft in a flight simulator, in command of its "
           "autopilot. You never fly the aircraft yourself: an autopilot flies the route you "
           "give it. You are told how the flight is going now and then, and whenever something "
           "happens, and you answer with what the autopilot is to fly from now on.\n"
           "\n"
           "Answer with nothing but one of these, one command a line, no comments, no "
           "Markdown. Either\n"
           "\n"
           "  keep\n"
           "\n"
           "alone, to go on flying the route as it is; or a whole new route, flown from where "
           "the aircraft is now and replacing the old one:\n"
           "\n"
           "  glide AIRSPEED_KT\n"
           "  waypoint NAME LATITUDE LONGITUDE ALTITUDE_FT AIRSPEED_KT [flyover]\n"
           "  orbit NAME LATITUDE LONGITUDE RADIUS_M ALTITUDE_FT AIRSPEED_KT TURNS left|right\n"
           "  land NAME LATITUDE LONGITUDE ELEVATION_FT HEADING_DEG LENGTH_M\n"
           "\n"
           "- Waypoints are flown in order. A waypoint is flown to and passed. Unmarked, it is "
           "flown by: the turn to the next begins short of it and cuts the corner, passing it as "
           "far off as the turn is wide. Marked `flyover`, it is flown over and turned from "
           "after: mark so a place the pilot asked to fly over or to turn at. An orbit "
           "is flown to and then round, TURNS times (whole; 0 means round and round until told "
           "otherwise), turning left or right, at RADIUS_M metres from its centre - no tighter "
           "than the aircraft can turn at its airspeed, as given.\n"
           "- To follow something on the ground - a coast, a river, a road - put waypoints along "
           "it, every 2 to 5 km, close enough that the straight legs between them stay on it.\n"
           "- `glide`, first, only when the engine has stopped, and then always: the aircraft "
           "cannot hold its height, and the autopilot holds AIRSPEED_KT with the elevator while "
           "the route steers it down. Glide to a runway nearby that it can reach - a light "
           "aircraft glides about 1.5 km for each 1,000 ft it is above the ground - and orbit "
           "over it to lose the height left. A glide's waypoints' altitudes and airspeeds are "
           "not flown: give each the field's elevation and the glide's airspeed, and an orbit "
           "a radius wide enough for the glide's airspeed. A glide never ends in `land`.\n"
           "- Latitudes and longitudes are WGS84 decimal degrees, south and west negative. Use "
           "what you know of where places are.\n"
           "- Altitudes are feet above mean sea level; airspeeds are knots, calibrated, within "
           "the aircraft's speeds as given.\n"
           "- `land`, last, only with the engine running, to land on one of the runways nearby "
           "as given: copy its runway line, with `land` for `runway`. After the last waypoint "
           "the autopilot flies to the final approach - from a point 6 nm (11 km) out on the "
           "runway's extended centreline, straight in along it - and lands: so end the route "
           "short of that point and on the side of it the aircraft is coming from, not over the "
           "airport, and no orbit before it may go "
           "round for ever.\n"
           "- Names are one word each, letters, digits and underscores.\n"
           "\n"
           "An example of a new route, for a different flight:\n"
           "\n"
           "waypoint WARRAGAMBA -33.8889 150.5936 3500 105\n"
           "orbit KATOOMBA -33.7120 150.3120 1500 4500 100 1 right\n";
}

std::string situation_text(const Brief& b, const Situation& now) {
    const double slowest = slowest_routed_kts(b);
    // **An aircraft with no approach speed is told none**, and its climb
    // speed is the slowest it climbs away at, measured (sim::departure_speeds).
    const GlideSpeeds glide = glide_speeds(b);
    std::string out =
        "The aircraft: " + b.aircraft + ", a " + b.aircraft_name + ". Its speeds: " +
        (b.approach_kts > 0.0 ? whole(b.approach_kts) + " kt on the approach, " +
                                    whole(b.climb_kts) + " kt best climb, "
                              : whole(b.climb_kts) + " kt climbing away, ") +
        whole(b.cruise_kts) + " kt cruise. Every airspeed from " + whole(slowest) + " to " +
        whole(fastest_routed_kts(b)) + " kt";
    // **Said why, where the floor is above the approach**, as the planner
    // says it (planner.cpp).
    if (b.approach_kts > 0.0 && slowest > b.approach_kts) {
        out += ", never slower than " + whole(slowest) +
               ": a route is flown clean, and the approach speed is for flaps down";
    }
    out += "; a glide from " + whole(glide.slowest_kts) + " to " +
        whole(glide.fastest_kts) + " kt. An orbit's radius must be at least " +
        whole(std::ceil(sim::least_orbit_radius_m(slowest))) + " m at " +
        whole(slowest) + " kt and " +
        whole(std::ceil(sim::least_orbit_radius_m(b.cruise_kts))) + " m at " +
        whole(b.cruise_kts) + " kt: the least grows with the square of the airspeed.\n\n";
    out += "The pilot asked: " + b.task + "\n\n";
    out += "Now, " + whole(now.seconds) + " s since you were engaged, you are asked because " +
           now.event + ".\n";
    out += "  At " + fixed(now.latitude_deg, 4) + " " + fixed(now.longitude_deg, 4) + ", " +
           whole(now.altitude_ft) + " ft above sea level, the ground beneath at " +
           whole(now.ground_ft) + " ft.\n";
    // The vertical speed signed, not "climbing" or "descending": a word that
    // turned on a number's sign would make a flight played back on another
    // machine, level to within a foot a minute, ask in other words.
    out += "  Heading " + whole(now.heading_deg) + " true at " + whole(now.airspeed_kts) +
           " kt, vertical speed " + whole(now.vertical_speed_fpm) +
           " ft a minute (negative descending).\n";
    out += std::string("  The engine is ") + (now.engine_running ? "running" : "stopped") + ".\n";
    if (now.gliding_kts) {
        out += "  Gliding at " + whole(*now.gliding_kts) + " kt.\n";
    }
    if (now.route.empty()) {
        out += "\nNo route is flown: the autopilot holds what the aircraft is doing.\n";
    } else {
        out += "\nThe route being flown, from the waypoint it is flying to now:\n\n";
        for (const sim::Waypoint& w : now.route) {
            out += waypoint_line(w) + "\n";
        }
    }
    if (!now.fields.empty()) {
        out += "\nRunways nearby, nearest first: the airport, and a runway line - the landing "
               "threshold, its elevation in feet, heading and length in metres - then how far "
               "away it is, and after a semicolon its condition, the metres it has to land on "
               "and what the aircraft needs there:\n\n";
        for (const world::RunwayEnd& end : now.fields) {
            const double d = sim::distance_m(now.latitude_deg, now.longitude_deg, end.latitude_deg,
                                             end.longitude_deg);
            const double bearing = sim::bearing_deg(now.latitude_deg, now.longitude_deg,
                                                    end.latitude_deg, end.longitude_deg);
            out += end.airport + " " + runway_line(end) + ", " + fixed(d / 1000.0, 1) +
                   " km away on a bearing of " + whole(bearing) +
                   runway_told(b.approach_kts, b.landing_need_m, b.wet_landing_need_m,
                               b.landing_distance_m, b.reverse_thrust, now.wet_runways, end) +
                   "\n";
        }
    }
    // **A vertical landing, told only an aircraft that hovers**, as the
    // planner tells it (planner.cpp): one with no lift system is told
    // nothing of it, so that what every other aircraft is asked is as it was.
    if (b.hover_most_lbs > 0.0) {
        if (now.weight_lbs && *now.weight_lbs <= b.hover_most_lbs) {
            out += "\nIt can land vertically now, on a point rather than a runway: it weighs " +
                   whole(*now.weight_lbs) + " lb, and hovers at up to " + whole(b.hover_most_lbs) +
                   " lb. To end the route landing vertically, only when the pilot asks for it, "
                   "its last line is\n\n"
                   "  land_vertically NAME LATITUDE LONGITUDE HOVER_S\n\n"
                   "instead of `land`: the point to land on, where the pilot asked. After the "
                   "last waypoint the autopilot flies on to it, slows to a hover over it, hovers "
                   "there HOVER_S seconds, from 0 to 600, and lets down onto it - only with the "
                   "engine running, so no orbit before it may go round for ever, and no "
                   "waypoint is put on the point itself.\n";
        } else if (now.weight_lbs) {
            out += "\nIt cannot land vertically now: it weighs " + whole(*now.weight_lbs) +
                   " lb, and hovers at no more than " + whole(b.hover_most_lbs) + " lb.\n";
        } else {
            out += "\nIt is not landed vertically: what it weighs is not known here.\n";
        }
    }
    return out;
}

Change read_change(const Brief& b, const Situation& now, const std::string& answer) {
    Change out;
    out.text = unfenced(answer);
    std::istringstream in(out.text);
    std::vector<std::string> lines;
    for (std::string line; std::getline(in, line);) {
        if (std::string t = trimmed(line); !t.empty()) {
            lines.push_back(t);
        }
    }
    if (lines.size() == 1 && lines[0] == "keep") {
        return out;
    }
    if (lines.empty()) {
        throw sim::FlightPlanError("the answer is empty: `keep`, or a route");
    }
    out.keep = false;
    std::string route;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        std::istringstream words(lines[i]);
        std::string word;
        words >> word;
        if (word == "glide") {
            double kts = 0.0;
            std::string more;
            if (i != 0 || !(words >> kts) || (words >> more)) {
                throw sim::FlightPlanError("`glide AIRSPEED_KT` is the first line of a route, "
                                           "and alone on it: `" + lines[i] + "`");
            }
            out.glide_kts = kts;
        } else if (word == "waypoint" || word == "orbit") {
            route += lines[i] + "\n";
        } else if (word == "land" || word == "land_vertically") {
            if (i + 1 != lines.size()) {
                throw sim::FlightPlanError("`" + word + "` is the last line of a route: `" +
                                           lines[i] + "`");
            }
            route += lines[i] + "\n";
        } else if (word == "keep") {
            throw sim::FlightPlanError("`keep` is an answer alone, not part of a route");
        } else {
            // land_vertically is named only to an aircraft told of it, so what
            // every other aircraft is told back - and its recordings - stay as
            // they were.
            throw sim::FlightPlanError(
                "`" + lines[i] + "` is none of keep, glide, waypoint, orbit" +
                (b.hover_most_lbs > 0.0 ? ", land or land_vertically" : " or land"));
        }
    }
    // The route as a plan flown from where the aircraft is: the plan's own
    // reading checks each line, and refuses an orbit too tight for its speed.
    const std::string plan = "aircraft " + b.aircraft + "\nstart " + fixed(now.latitude_deg, 6) +
                             " " + fixed(now.longitude_deg, 6) + " " + whole(now.altitude_ft) +
                             " " + whole(now.heading_deg) + " " +
                             whole(std::max(now.airspeed_kts, 1.0)) + "\n" + route;
    out.plan = sim::parse_flight_plan(plan);
    if (out.plan.waypoints.size() > most_route_waypoints) {
        throw sim::FlightPlanError("a route of " + std::to_string(out.plan.waypoints.size()) +
                                   " waypoints: at most " +
                                   std::to_string(most_route_waypoints));
    }
    for (const sim::Waypoint& w : out.plan.waypoints) {
        if (!a_route_word(w.name)) {
            throw sim::FlightPlanError("the name `" + w.name + "` is not " +
                                       std::to_string(most_waypoint_name_bytes) +
                                       " letters, digits and underscores or fewer");
        }
        if (w.orbit && w.orbit->turns > most_orbit_turns) {
            throw sim::FlightPlanError(w.name + " is flown round " +
                                       std::to_string(w.orbit->turns) + " times: at most " +
                                       std::to_string(most_orbit_turns) + ", or 0 for ever");
        }
    }
    if (out.plan.landing && !a_route_word(out.plan.landing->name)) {
        throw sim::FlightPlanError("the name `" + out.plan.landing->name + "` is not " +
                                   std::to_string(most_waypoint_name_bytes) +
                                   " letters, digits and underscores or fewer");
    }
    if (out.plan.vertical_landing && !a_route_word(out.plan.vertical_landing->name)) {
        throw sim::FlightPlanError("the name `" + out.plan.vertical_landing->name + "` is not " +
                                   std::to_string(most_waypoint_name_bytes) +
                                   " letters, digits and underscores or fewer");
    }
    return out;
}

const world::RunwayEnd* landing_field(const Situation& now, const sim::Runway& landing) {
    return landing_field(now.fields, landing);
}

const world::RunwayEnd* landing_field(const std::vector<world::RunwayEnd>& fields,
                                      const sim::Runway& landing) {
    const world::RunwayEnd* found = nullptr;
    double nearest = landing_within_m;
    for (const world::RunwayEnd& end : fields) {
        const double d = sim::distance_m(landing.threshold_lat_deg, landing.threshold_lon_deg,
                                         end.latitude_deg, end.longitude_deg);
        const double off = std::abs(std::remainder(landing.heading_deg - end.heading_deg, 360.0));
        if (d <= nearest && off <= landing_within_deg) {
            nearest = d;
            found = &end;
        }
    }
    return found;
}

std::string change_refusal(const Brief& b, const Situation& now, const Change& change) {
    if (change.keep) {
        if (!now.engine_running && !now.gliding_kts) {
            return "the engine has stopped and nothing glides: the route must glide";
        }
        return {};
    }
    if (change.glide_kts) {
        if (now.engine_running) {
            return "the engine is running: a glide is only for an engine that has stopped";
        }
        const GlideSpeeds glide = glide_speeds(b);
        if (*change.glide_kts < glide.slowest_kts - 0.5 ||
            *change.glide_kts > glide.fastest_kts + 0.5) {
            return "a glide at " + whole(*change.glide_kts) + " kt, outside " +
                   whole(glide.slowest_kts) + " to " + whole(glide.fastest_kts) + " kt";
        }
    } else if (!now.engine_running) {
        return "the engine has stopped: the route must begin with `glide AIRSPEED_KT`";
    }
    const double least_ft = std::max(0.0, now.ground_ft) + least_height_ft;
    const double slowest = slowest_routed_kts(b);
    const double fastest = fastest_routed_kts(b);
    for (const sim::Waypoint& w : change.plan.waypoints) {
        // **A glide flies neither a waypoint's height nor its airspeed**, so
        // neither is held to anything - a glide ends low, over its field -
        // but an orbit is flown at the glide's airspeed, and must be wide
        // enough for it.
        if (change.glide_kts) {
            if (w.orbit && w.orbit->radius_m < sim::least_orbit_radius_m(*change.glide_kts)) {
                return "the orbit " + w.name + ", " + whole(w.orbit->radius_m) +
                       " m, is too tight to glide round at " + whole(*change.glide_kts) +
                       " kt: at least " +
                       whole(std::ceil(sim::least_orbit_radius_m(*change.glide_kts))) + " m";
            }
        } else if (w.altitude_ft < least_ft) {
            return w.name + " is at " + whole(w.altitude_ft) + " ft, below " + whole(least_ft) +
                   " ft, 500 ft above the sea and the ground beneath the aircraft";
        }
        if (!change.glide_kts && !sim::within_plan_speeds({slowest, fastest}, w.airspeed_kts)) {
            return w.name + " is flown at " + whole(w.airspeed_kts) + " kt, outside " +
                   whole(slowest) + " to " + whole(fastest) + " kt";
        }
        const double away =
            sim::distance_m(now.latitude_deg, now.longitude_deg, w.latitude_deg, w.longitude_deg);
        if (away > farthest_m) {
            return w.name + " is " + whole(away / 1000.0) + " km from the aircraft, more than " +
                   whole(farthest_m / 1000.0);
        }
    }
    // **A landing is on a runway it was told of**, flown under power, by an
    // aircraft with an approach speed to fly it at, and reached: no orbit
    // before it goes round for ever.
    if (change.plan.vertical_landing) {
        if (change.glide_kts) {
            return "a glide does not land vertically: it ends over its field";
        }
        return vertical_landing_refusal(b.hover_most_lbs, now.weight_lbs, change.plan,
                                        now.latitude_deg, now.longitude_deg);
    }
    if (change.plan.landing) {
        if (change.glide_kts) {
            return "a glide does not land: it ends over its field";
        }
        return landing_refusal(b.approach_kts, b.landing_need_m, b.wet_landing_need_m,
                               b.landing_distance_m, b.reverse_thrust, now.wet_runways,
                               change.plan, now.fields);
    }
    return {};
}

std::string vertical_landing_refusal(double hover_most_lbs, std::optional<double> weight_lbs,
                                     const sim::FlightPlan& plan, double from_lat_deg,
                                     double from_lon_deg) {
    const auto& pad = plan.vertical_landing;
    if (!pad) {
        return {};
    }
    if (hover_most_lbs <= 0.0) {
        return "the aircraft has no lift system, and cannot land vertically";
    }
    if (!weight_lbs) {
        return "what she weighs is not known, so a vertical landing cannot be checked for her";
    }
    if (*weight_lbs > hover_most_lbs) {
        return "she weighs " + whole(*weight_lbs) + " lb, more than the " +
               whole(hover_most_lbs) + " lb she hovers at, so she cannot land vertically";
    }
    for (const sim::Waypoint& w : plan.waypoints) {
        if (w.orbit && w.orbit->turns == 0) {
            return "the orbit " + w.name + " goes round for ever, so the vertical landing "
                   "after it is never flown";
        }
    }
    const double away =
        sim::distance_m(from_lat_deg, from_lon_deg, pad->latitude_deg, pad->longitude_deg);
    if (away > vertical_landing_farthest_m) {
        return "the vertical landing " + pad->name + " is " + whole(away / 1000.0) +
               " km away, more than " + whole(vertical_landing_farthest_m / 1000.0);
    }
    return {};
}

std::string landing_refusal(double approach_kts, double dry_need_m, double wet_need_m,
                            double landing_distance_m, bool reverse_thrust,
                            const std::optional<world::WetRunways>& wet_runways,
                            const sim::FlightPlan& plan,
                            const std::vector<world::RunwayEnd>& fields) {
    const auto& landing = plan.landing;
    if (!landing) {
        return {};
    }
    if (approach_kts <= 0.0) {
        return "the aircraft has no approach speed to land at";
    }
    for (const sim::Waypoint& w : plan.waypoints) {
        if (w.orbit && w.orbit->turns == 0) {
            return "the orbit " + w.name + " goes round for ever, so the landing after it "
                   "is never flown";
        }
    }
    const world::RunwayEnd* field = landing_field(fields, *landing);
    if (field == nullptr) {
        return "the landing " + landing->name + " is on none of the runways nearby: copy "
               "one's runway line, with `land` for `runway`";
    }
    // **Long enough for it**, as the runway data has it, not as the line was
    // written: its length less any displaced threshold.
    const Need n = need_on(dry_need_m, wet_need_m, landing_distance_m, reverse_thrust,
                           wet_runways, *field);
    const std::string runway = "the runway " + field->airport + " " + field->ident;
    // **Nil braking closes a runway** (AC 91-79B 4.8.1.4): refused at any
    // length, to every aircraft.
    if (!n.need_m) {
        return runway + " is reported at runway condition code " +
               std::to_string(n.code) + ", nil braking, and is closed: choose another";
    }
    if (*n.need_m > 0.0 && n.length_m < *n.need_m) {
        const std::string on = n.code == 6 ? std::string()
                               : n.code == 5
                                   ? std::string(" on a wet runway")
                                   : " on a runway reported at runway condition code " +
                                         std::to_string(n.code);
        return runway + " has " + metres_down(n.length_m) +
               " m to land on, and the aircraft needs " + metres_up(*n.need_m) + " m" + on +
               ": choose a longer one";
    }
    return {};
}

std::string runway_told(double approach_kts, double dry_need_m, double wet_need_m,
                        double landing_distance_m, bool reverse_thrust,
                        const std::optional<world::WetRunways>& wet_runways,
                        const world::RunwayEnd& field) {
    // The FAA's braking action for each code, 0 to 5 (AC 91-79B, the Runway
    // Condition Assessment Matrix).
    static const char* const braking[] = {"nil",    "poor",           "medium to poor",
                                          "medium", "good to medium", "good"};
    const Need n = need_on(dry_need_m, wet_need_m, landing_distance_m, reverse_thrust,
                           wet_runways, field);
    std::string out = "; ";
    if (n.reported && *n.reported == n.code && n.code >= 0 && n.code <= 5) {
        out += "reported at runway condition code " + std::to_string(n.code) +
               ", braking action " + braking[n.code];
    } else {
        out += n.code == 5 ? "wet" : "dry";
    }
    if (!n.need_m) {
        return out + ": closed";
    }
    out += ", " + metres_down(n.length_m) + " m to land on";
    if (approach_kts <= 0.0) {
        return out + ", and the aircraft does not land";
    }
    if (*n.need_m > 0.0) {
        out += ", the aircraft needs " + metres_up(*n.need_m) + " m";
        if (n.length_m < *n.need_m) {
            out += ": too short";
        }
    }
    return out;
}

Change decide(Provider& provider, const Brief& brief, const Situation& now,
              const std::atomic<bool>* given_up) {
    const std::string instructions = copilot_instructions();
    std::vector<Turn> conversation{{"user", situation_text(brief, now)}};
    std::vector<std::string> refused;
    for (int attempt = 1; attempt <= most_attempts; ++attempt) {
        if (given_up != nullptr && given_up->load()) {
            throw ProviderError("the question was given up");
        }
        const std::string answer = provider.answer(instructions, conversation);
        std::string why;
        Change change;
        try {
            change = read_change(brief, now, answer);
            why = change_refusal(brief, now, change);
        } catch (const sim::FlightPlanError& e) {
            why = e.what();
        }
        if (why.empty()) {
            change.attempts = attempt;
            change.refused = std::move(refused);
            return change;
        }
        refused.push_back(why);
        conversation.push_back({"assistant", answer});
        conversation.push_back(
            {"user", "That cannot be flown: " + why + ". Answer again, whole."});
    }
    std::string all;
    for (const std::string& why : refused) {
        all += "\n  " + why;
    }
    throw ProviderError(provider.name() + "'s " + std::to_string(most_attempts) +
                        " answers were each refused:" + all);
}

Copilot::Copilot(std::unique_ptr<Provider> provider, Brief brief)
    : provider_(std::move(provider)), brief_(std::move(brief)) {
    provider_->abandon_on(&given_up_);
}

Copilot::~Copilot() {
    given_up_ = true;
    if (pending_.valid()) {
        pending_.wait();
    }
}

bool Copilot::ask(Situation now) {
    if (pending_.valid()) {
        return false;
    }
    pending_ = std::async(std::launch::async, [this, now = std::move(now)] {
        return decide(*provider_, brief_, now, &given_up_);
    });
    return true;
}

bool Copilot::ask(std::function<Situation()> told) {
    if (pending_.valid()) {
        return false;
    }
    pending_ = std::async(std::launch::async, [this, told = std::move(told)] {
        return decide(*provider_, brief_, told(), &given_up_);
    });
    return true;
}

std::optional<Change> Copilot::answered() {
    if (!pending_.valid() ||
        pending_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
        return std::nullopt;
    }
    return pending_.get();
}

} // namespace glideslope::copilot
