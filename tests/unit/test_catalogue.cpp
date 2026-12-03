#include "as_started.hpp"
#include "harness.hpp"

#include "frontend/held_levers.hpp"
#include "frontend/law_told.hpp"
#include "frontend/taken_over.hpp"
#include "net/inputs.hpp"
#include "net/state.hpp"
#include "sim/aircraft.hpp"
#include "sim/autopilot.hpp"
#include "sim/catalogue.hpp"
#include "sim/controller.hpp"
#include "sim/figures.hpp"
#include "sim/learnt.hpp"
#include "sim/orbit_trial.hpp"
#include "sim/plan.hpp"
#include "sim/terrain.hpp"
#include "sim/test_pilot.hpp"
#include "sim/weather.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <regex>
#include <memory>
#include <numbers>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using glideslope::sim::CatalogueEntry;
using glideslope::sim::CatalogueError;
using glideslope::test::check;

namespace {

constexpr int steps_per_second = 120;

// The data directory the programs read: the one the flight models are in.
std::filesystem::path data() {
    return std::filesystem::path(GLIDESLOPE_TEST_DATA_DIR).parent_path();
}

// Flown from its catalogue start at 3,000 ft for a minute, the autopilot
// holding it: where it ends.
struct Held {
    double altitude_ft;
    double airspeed_kts;
};
Held hold_its_start(const std::filesystem::path& from, const CatalogueEntry& e) {
    glideslope::sim::Aircraft aircraft(from / "jsbsim", e.model);
    glideslope::sim::InitialConditions ic;
    ic.latitude_deg = -33.9;
    ic.longitude_deg = 151.2;
    ic.altitude_ft = 3000.0;
    ic.airspeed_kts = e.start_airspeed_kts;
    ic.engine_running = true;
    ic.gear = 0.0;
    aircraft.initialize(ic);
    glideslope::sim::Controls controls;
    controls.throttle = e.start_throttle;
    controls.gear = 0.0;
    glideslope::sim::Autopilot autopilot(aircraft, controls);
    glideslope::sim::AutopilotModes modes = autopilot.modes();
    modes.altitude_ft = 3000.0;
    modes.airspeed_kts = e.start_airspeed_kts;
    autopilot.set(modes);
    for (int i = 0; i < 60 * steps_per_second; ++i) {
        aircraft.set_controls(autopilot.fly());
        aircraft.step();
    }
    return {aircraft.property("position/h-sl-ft"),
            aircraft.property("velocities/vc-kts")};
}

// Standing on a runway at sea level: the brakes off and the throttle opened
// over three seconds, steering by rudder and, below 60 knots, differential
// brake, as the figures' take-offs do - a tail-wheel aircraft's tail wheel
// castors, and the Mosquito swings as its Pilot's Notes warn; the stick
// neutral until, from six tenths of its catalogue airspeed - a speed well
// above any aircraft's stall and below its start's - the nose is raised to ten
// degrees. The height above the runway, in feet, after two minutes, or once
// it passes 200 ft.
//
// A seaplane takes off from open water instead, settled afloat first; its
// hull is held at a running attitude of eight degrees from the start, as a
// flying boat's is, and raised to ten.
double take_off(const std::filesystem::path& from, const CatalogueEntry& e) {
    glideslope::sim::Aircraft aircraft(from / "jsbsim", e.model);
    glideslope::sim::InitialConditions ic;
    ic.latitude_deg = -33.9;
    ic.longitude_deg = 151.2;
    ic.altitude_ft = 0.0;
    ic.terrain_elevation_ft = 0.0;
    ic.airspeed_kts = 0.0;
    ic.engine_running = true;
    ic.gear = 1.0;
    if (e.seaplane) {
        aircraft.set_terrain(std::make_shared<glideslope::sim::FunctionTerrain>(
            [](double, double) { return 0.0; }, [](double, double) { return true; }));
        ic.altitude_ft = 6.0;
    }
    aircraft.initialize(ic);
    if (e.seaplane) {
        const glideslope::sim::Controls idle = glideslope::test::controls_as_started(aircraft);
        for (int i = 0; i < 30 * steps_per_second; ++i) {
            aircraft.set_controls(idle);
            aircraft.step();
        }
    }
    glideslope::sim::TestPilot pilot(aircraft);
    std::optional<glideslope::sim::TestPilot> rotating;
    glideslope::sim::Controls c;
    c.gear = 1.0;
    const double heading = aircraft.property("attitude/psi-deg");
    const double standing = aircraft.property("position/h-agl-ft");
    double pitch = 0.0;
    for (int i = 0; i < 120 * steps_per_second; ++i) {
        const double kcas = aircraft.property("velocities/vc-kts");
        c.throttle = std::min(i / (3.0 * steps_per_second), 1.0);
        c.rudder = pilot.steer_to(heading);
        const double error = std::remainder(heading - aircraft.property("attitude/psi-deg"), 360.0);
        const double r_degps = aircraft.property("velocities/r-rad_sec") * 57.29578;
        const double turn = std::clamp(0.1 * error - 0.3 * r_degps, -1.0, 1.0);
        c.left_brake = kcas < 60.0 ? std::max(-turn, 0.0) : 0.0;
        c.right_brake = kcas < 60.0 ? std::max(turn, 0.0) : 0.0;
        if (e.seaplane && !rotating) {
            c.elevator = pilot.pitch_to(8.0);
            c.aileron = pilot.roll_to(0.0);
        }
        if (kcas >= 0.6 * e.start_airspeed_kts && !rotating) {
            rotating.emplace(aircraft);
            pitch = aircraft.property("attitude/theta-deg");
        }
        if (rotating) {
            pitch = std::min(pitch + 3.0 / steps_per_second, 10.0);
            c.elevator = rotating->pitch_to(pitch);
            c.aileron = rotating->roll_to(0.0);
        }
        aircraft.set_controls(c);
        aircraft.step();
        const double height = aircraft.property("position/h-agl-ft") - standing;
        if (height >= 200.0) {
            return height;
        }
    }
    return aircraft.property("position/h-agl-ft") - standing;
}

// Set down at idle on level ground, or on water: flown in from 30 ft at six
// tenths of its catalogue airspeed, as take_off rotates at, its gear down and
// its brakes off, the nose held two degrees up and the wings level, for one
// minute - three for a seaplane, which drifts to rest - or until it has been
// still for two seconds.
//
// A seaplane is flown in with its nose six degrees up, to alight on its step,
// and has touched when its hull is in the water; ten seconds later its engines
// are stopped, as it would be moored, and it drifts to rest.
struct Alighting {
    bool touched = false;            // a wheel took weight, it ditched or its hull met the water
    bool ditched = false;            // at the end
    bool wheels_took_weight = false; // any wheel, at any time
    double speed_kts = 0.0;          // over the surface, at the end
    double moved_ft = 0.0;           // from where it touched to where it ended
    double lowest_ft = 1e9;          // its centre of gravity above the surface, after touching
    bool finite = true;
};
Alighting alight(const std::filesystem::path& from, const CatalogueEntry& e, bool water) {
    glideslope::sim::Aircraft aircraft(from / "jsbsim", e.model);
    aircraft.set_terrain(std::make_shared<glideslope::sim::FunctionTerrain>(
        [](double, double) { return 0.0; }, [water](double, double) { return water; }));
    glideslope::sim::InitialConditions ic;
    ic.latitude_deg = -33.9;
    ic.longitude_deg = 151.2;
    ic.altitude_ft = 30.0;
    ic.airspeed_kts = 0.6 * e.start_airspeed_kts;
    ic.engine_running = true;
    ic.gear = 1.0;
    aircraft.initialize(ic);
    glideslope::sim::TestPilot pilot(aircraft);
    glideslope::sim::Controls c;
    c.gear = 1.0;
    c.throttle = 0.0;
    const int units = static_cast<int>(aircraft.property("gear/num-units"));
    const auto a_wheel_takes_weight = [&] {
        for (int i = 0; i < units; ++i) {
            try {
                if (aircraft.property("gear/unit[" + std::to_string(i) + "]/WOW") != 0.0) {
                    return true;
                }
            } catch (const std::out_of_range&) {
                // structure, which JSBSim names contact/unit[i]
            }
        }
        return false;
    };
    Alighting a;
    int still = 0;
    int since_touching = 0;
    double touched_lat = 0.0;
    double touched_lon = 0.0;
    // A boat drifts to rest more slowly than a wheel rolls to it.
    const int limit = (e.seaplane ? 180 : 60) * steps_per_second;
    for (int i = 0; i < limit && still < 2 * steps_per_second; ++i) {
        c.elevator = pilot.pitch_to(e.seaplane ? 6.0 : 2.0);
        c.aileron = pilot.roll_to(0.0);
        aircraft.set_controls(c);
        aircraft.step();
        const glideslope::sim::AircraftState state = aircraft.state();
        const bool wheels = a_wheel_takes_weight();
        a.wheels_took_weight = a.wheels_took_weight || wheels;
        const bool hull_in_water =
            e.seaplane && water && aircraft.property("hydro/active-norm") > 0.0;
        a.ditched = state.ditched;
        if (!a.touched && (wheels || state.ditched || hull_in_water)) {
            a.touched = true;
            touched_lat = state.latitude_deg;
            touched_lon = state.longitude_deg;
        }
        // Over the surface, JSBSim's ground speed lags a step behind a
        // ditching; the speed along the body's axes does not.
        const double speed_kts =
            std::hypot(state.u_fps, state.v_fps, state.w_fps) / 1.68781;
        if (!std::isfinite(speed_kts) || !std::isfinite(state.height_above_ground_ft)) {
            a.finite = false;
            break;
        }
        if (a.touched) {
            constexpr double feet_per_degree = 60.0 * 6076.12;
            a.moved_ft = std::hypot((state.latitude_deg - touched_lat) * feet_per_degree,
                                    (state.longitude_deg - touched_lon) * feet_per_degree *
                                        std::cos(touched_lat * 3.14159265358979 / 180.0));
            a.lowest_ft = std::min(a.lowest_ft, state.height_above_ground_ft);
            still = speed_kts < 0.5 ? still + 1 : 0;
            if (e.seaplane && ++since_touching == 10 * steps_per_second) {
                for (int engine = 0; engine < aircraft.figures().engines; ++engine) {
                    aircraft.fail_engine(engine, false);
                }
            }
        }
        a.speed_kts = speed_kts;
    }
    return a;
}

bool refused(const std::string& text, const std::string& says) {
    try {
        glideslope::sim::parse_catalogue_entry("test", text);
    } catch (const CatalogueError& e) {
        return std::string(e.what()).find(says) != std::string::npos;
    }
    return false;
}

} // namespace

GLIDESLOPE_TEST(every_aircraft_the_data_holds_loads_and_holds_its_start_in_the_air) {
    const std::vector<CatalogueEntry> catalogue =
        glideslope::sim::read_catalogue(data());
    check(!catalogue.empty(), "the data holds aircraft");
    for (const CatalogueEntry& e : catalogue) {
        const Held h = hold_its_start(data(), e);
        check(std::isfinite(h.altitude_ft) &&
                  std::abs(h.altitude_ft - 3000.0) < 100.0 &&
                  std::abs(h.airspeed_kts - e.start_airspeed_kts) < 5.0,
              e.id + " (" + e.name + ") held at 3,000 ft and " +
                  std::to_string(e.start_airspeed_kts) +
                  " KCAS for a minute: " + std::to_string(h.altitude_ft) + " ft, " +
                  std::to_string(h.airspeed_kts) + " KCAS");
    }
}

// **Every aircraft the data holds, started as the server starts a player's
// and left untouched, holds her height**: begun at 3,000 ft at her catalogue
// airspeed, her gear up and trimmed level, wings and all, and held thirty
// seconds on what the server holds until her player's first input
// (sim::held_until_moved), she is within 20 ft of where she began. Held at
// six tenths of her throttle with the stick neutral, as the server held her
// until 2026-10-20, an F-35B was in a dive; trimmed in pitch alone, a C172P
// rolled off on her engine's torque and lost 280 ft.
//
// **20 ft**: trimmed, the most any of the sixteen strays is 7 ft (the
// F-15C's and F-35B's climb). The C182, trimmed before her governor took
// her propeller from 2,015 rpm to 2,400, climbed 95 ft: inside 100 ft, a
// bound that rule could not be seen failing by; 20 ft is three times the
// worst trimmed and a fifth of hers.
//
// **The F-22A is trimmed in pitch alone, named**: her fly-by-wire's roll
// and yaw are rate commands through integrators, which no aileron or rudder
// moves while JSBSim trims with time stopped, so its lateral trim cannot
// succeed on her. She has no propeller's torque to hold off; that she holds
// her wings within 1 degree of level is checked with her height. Every
// other aircraft is trimmed laterally too.
//
// Every aircraft is flown and counted, and every one that fails is named
// before the test fails.
GLIDESLOPE_TEST(every_aircraft_a_player_is_given_and_leaves_untouched_holds_her_start_height) {
    const std::vector<CatalogueEntry> catalogue = glideslope::sim::read_catalogue(data());
    constexpr double bound_ft = 20.0;
    constexpr double level_deg = 1.0;
    const std::string pitch_alone = "f22";
    std::size_t held_height = 0;
    bool pitch_alone_flown = false;
    std::string failed;
    for (const CatalogueEntry& e : catalogue) {
        glideslope::sim::Aircraft aircraft(data() / "jsbsim", e.model);
        glideslope::sim::InitialConditions ic;
        ic.latitude_deg = -33.9;
        ic.longitude_deg = 151.2;
        ic.altitude_ft = 3000.0;
        ic.airspeed_kts = e.start_airspeed_kts;
        ic.engine_running = true;
        ic.gear = 0.0;
        ic.trim = true;
        ic.trim_lateral = true;
        aircraft.initialize(ic);
        const glideslope::sim::Controls held = glideslope::sim::held_until_moved(aircraft);
        double lowest_ft = 3000.0;
        double highest_ft = 3000.0;
        double most_bank_deg = 0.0;
        for (int i = 0; i < 30 * steps_per_second; ++i) {
            aircraft.set_controls(held);
            aircraft.step();
            const double ft = aircraft.property("position/h-sl-ft");
            lowest_ft = std::min(lowest_ft, ft);
            highest_ft = std::max(highest_ft, ft);
            most_bank_deg = std::max(most_bank_deg, std::abs(aircraft.property("attitude/phi-deg")));
        }
        const bool alone = e.id == pitch_alone;
        pitch_alone_flown = pitch_alone_flown || alone;
        std::printf("  %-13s %s: %.0f to %.0f ft in 30 s, banked %.2f degrees at most%s\n",
                    e.id.c_str(),
                    aircraft.trimmed_laterally() ? "trimmed"
                    : aircraft.trimmed()         ? "trimmed in pitch alone"
                                                 : "not trimmed",
                    lowest_ft, highest_ft, most_bank_deg,
                    alone ? ", named: her roll and yaw are rate commands" : "");
        const bool trimmed = alone ? aircraft.trimmed() && !aircraft.trimmed_laterally() &&
                                         most_bank_deg <= level_deg
                                   : aircraft.trimmed_laterally();
        if (trimmed && std::isfinite(lowest_ft) && std::isfinite(highest_ft) &&
            3000.0 - lowest_ft <= bound_ft && highest_ft - 3000.0 <= bound_ft) {
            ++held_height;
        } else {
            failed += " " + e.id;
        }
    }
    check(failed.empty(), "every aircraft untouched for 30 s was trimmed and held within 20 ft "
                          "of 3,000 (the F-22A in pitch alone, wings level); these did not:" +
                              failed);
    check(!catalogue.empty() && pitch_alone_flown && held_height == catalogue.size(),
          "every aircraft in the catalogue was flown, the F-22A among them: " +
              std::to_string(held_height) + " held their height, of " +
              std::to_string(catalogue.size()));
}

// **Every aircraft given no loading lies inside her published weight and
// centre-of-gravity envelope**: what a player who asks for no loading is
// given - her model's own pointmasses and tanks - weighed and balanced as
// JSBSim balances her (`inertia/cg-x-in`, set in the air, untrimmed), against
// her books' envelope (`<cg_limits>`, her figures file, each citing its
// source). The space is every aircraft in the catalogue; each is either
// checked against her envelope or named below as one whose envelope no
// public document gives, which her figures file says (`<no_cg_limits>`) -
// and every one is counted. Seen red on the Learjet 35A, empty but for full
// tanks, at 36.1% of her chord, aft of her flight manual's 30%
// (tools/make_learjet35a.py, "Her own loading"), and on the J-3 Cub carrying
// no one, 752 lb at station 8.96, forward of A-691's 10.6 (tools/make_j3cub.py,
// now flown solo from the rear seat).
GLIDESLOPE_TEST(every_aircraft_given_no_loading_lies_inside_her_published_weight_and_centre_of_gravity_envelope) {
    const std::vector<CatalogueEntry> catalogue = glideslope::sim::read_catalogue(data());
    // Envelopes no public document gives - each figures file says why.
    const std::vector<std::string> unpublished = {
        "737-300", "747-400", "787-8", "a320", "a380",   // in flight manuals not public
        "b2",      "f15c",    "f22",   "f35b",           // military, not public
        "mosquito-fb6"};                                 // her load sheets in no public copy
    std::size_t inside = 0;
    std::size_t named = 0;
    std::string failed;
    for (const CatalogueEntry& e : catalogue) {
        const glideslope::sim::PublishedFigures figures = glideslope::sim::read_published_figures(
            data() / "figures" / (e.model + ".xml"));
        const bool listed =
            std::find(unpublished.begin(), unpublished.end(), e.id) != unpublished.end();
        if (figures.cg_limits.limits.empty()) {
            std::printf("  %-13s unpublished: %s\n", e.id.c_str(),
                        figures.cg_limits.unpublished.c_str());
            if (listed) {
                ++named;
            } else {
                failed += " " + e.id + " (no envelope, and not named unpublished)";
            }
            continue;
        }
        if (listed) {
            failed += " " + e.id + " (named unpublished, and has an envelope)";
            continue;
        }
        glideslope::sim::Aircraft aircraft(data() / "jsbsim", e.model);
        glideslope::sim::InitialConditions ic;
        ic.latitude_deg = -33.9;
        ic.longitude_deg = 151.2;
        ic.altitude_ft = 5000.0;
        ic.airspeed_kts = e.start_airspeed_kts;
        ic.engine_running = true;
        ic.gear = 0.0;
        aircraft.initialize(ic);
        const double lbs = aircraft.property("inertia/weight-lbs");
        const double cg_in = aircraft.property("inertia/cg-x-in");
        const auto& l = figures.cg_limits.limits;
        std::printf("  %-13s %.0f lb at %.2f in; her envelope %.0f to %.0f lb, %.2f to %.2f in "
                    "at the lightest, %.2f to %.2f at the heaviest\n",
                    e.id.c_str(), lbs, cg_in, l.front().lbs, l.back().lbs, l.front().forward_in,
                    l.front().aft_in, l.back().forward_in, l.back().aft_in);
        if (glideslope::sim::within_cg_limits(figures.cg_limits, lbs, cg_in)) {
            ++inside;
        } else {
            char at[96];
            std::snprintf(at, sizeof at, " (%.0f lb at %.2f in)", lbs, cg_in);
            failed += " " + e.id + at;
        }
    }
    std::printf("  %zu aircraft: %zu inside their envelopes, %zu unpublished and named\n",
                catalogue.size(), inside, named);
    check(failed.empty(), "every aircraft given no loading lies inside her published envelope, "
                          "or is named as having none; these do not:" + failed);
    check(!catalogue.empty() && named == unpublished.size() &&
              inside + named == catalogue.size(),
          "every aircraft in the catalogue was checked or named: " + std::to_string(inside) +
              " inside and " + std::to_string(named) + " named unpublished, of " +
              std::to_string(catalogue.size()));
}

// **Every aircraft is trimmed as a player's is, at every loading her figures
// name, at three heights and three speeds, or says she was not** - not at
// 3,000 ft and her catalogue speed alone. A trim that fails is otherwise
// silent: `initialize` sets her again, untrimmed or in pitch alone, and the
// server holds her on that; it now says so (Aircraft::trim_fallback, which
// the server and glideslope_cli print). JSBSim's own advice on a failed trim
// is to check the initial conditions - speed, altitude, configuration,
// weight - against whether the model can fly steadily there (FGTrim.h).
//
// The space, every point walked and counted: every aircraft in the
// catalogue; her model's own loading and every loading her figures file
// names; 1,000, 5,000 and 10,000 ft; and the slowest a plan may fly her at
// that weight (sim::for_weight), her catalogue start speed, and the fastest
// a plan may fly her (`<plan_speeds>`, measured held clean). Each started
// as the server starts a player's, gear up, trimmed level, wings and all.
//
// Every point is trimmed laterally and says no fallback - but the F-22A's,
// trimmed in pitch alone (her roll and yaw are rate commands, which JSBSim's
// lateral trim cannot move with time stopped) and saying so - and but the
// points left out below, which are open in the completion plan ("Trimmed at
// every height, speed and loading a player may start at"). A point left out
// may fail, and where it does it must say so; it is counted, never passed.
// Left out, each outside her book - a correct failure - and every one said:
//   - the C172P at 110 kt at 10,000 ft (127 KTAS): figure 5-8 gives 121 KTAS
//     at 8,000 ft at 77% (assets/figures/c172p.xml);
//   - the PA-28-180 at 112 kt at 10,000 ft, and at 110 kt at her figures'
//     loading (127 KTAS and more): 75% at its optimum height, 7,000 ft, is
//     124.3 KTAS (pa28.xml). At her model's own loading, lighter, she trims
//     at 110 kt there, and is not left out;
//   - the C182 at 129 kt at 10,000 ft (150 KTAS): her greatest, 145 KTAS at
//     sea level, 140 at 80% at 6,000 ft (c182.xml);
// Excluded by derivation (docs/status, 2026-10-23: the power required and
// available at 10,000 ft from her published sea-level top speed, climb and
// ceiling, the standard lapse of power with density, and what her float
// carburettor loses there running 18% rich - FAA-H-8083-32, page 2-3): the
// J-3 Cub at 1,220 lb at 60 and 62 kt, at 1,092 lb at 60 and 62 kt, and at
// 922 lb at 62 kt there, both her solo loading and her model's own (flown
// solo since 2026-10-24) - she holds 54.3 to 55.6, 57.3 to 58.7 and 61.2 to
// 61.5 KCAS at most (the_j3_cub_flown_solo_at_10000_ft_holds_her_derived_top_speed_within_a_knot).
// Every Cub point the derivation says she holds is walked and trims: at 922
// lb, solo and her model's own, 46 and 60 kt; at 1,092 lb 50.1; at 1,220 lb
// 52.9, under the derivation's 54.3 to 55.6, and trimmed. (Until 2026-10-24
// her model's own was 752 lb, carrying no one, forward of her limit, and
// trimmed at 62 kt there: 63.5 to 63.7 KCAS.)
// Excluded by her own book: the C182 at 3,100 lb at 120 kt at 10,000 ft
// (139.6 KTAS). The 182S Information Manual's figure 5-9 at 10,000 ft tops
// out at 20 in and 2,400 rpm, 66%, 133 KTAS; its cruise tables, fitted, give
// 138.1 KTAS at 72%, her best power at full throttle there. (The 182T's
// table, cited until 2026-10-23, is another airframe: 150 kt at sea level
// against the 182S's 145.)
// The Learjet 35A at 300 kt at her model's own loading was left out until
// that loading lay inside her flight manual's limits: carrying no one, her
// tanks full, she lay at 36.1% of her chord, aft of its 30%; now a crew of
// two, her fuselage tank empty, at 28.1% (tools/make_learjet35a.py, "Her own
// loading") - three points, each left out and failing until then.
// The S.23 at her figures' loadings at 10,000 ft above her slowest was left
// out until her drag due to lift was her wing's and her airscrews' efficiency
// NACA Report 640's (tools/make_short_s23.py): seen red without them.
// Every start's mixture and propeller levers are as her book flies that
// height and speed (Aircraft::initialize): leaned for the most power above
// her handbook's height, two-pitch airscrews coarse in cruise. Started full
// rich and in fine pitch, as until 2026-10-23, the C172P at 100 kt at 2,400
// lb and the C182 at 64, 71 and 120 kt at 10,000 ft, the C182 at 129 kt at
// 5,000 ft, and the S.23 at 130 and 141 kt at 10,000 ft and 141 kt at 5,000
// ft heavy could not be trimmed - seen red so.
// The S.23 everywhere else was left out until her boost control held still
// through the trim and was settled by flying, and her alpha limits stopped at
// her greatest lift (tools/make_short_s23.py): seen red without them. The
// 737-300 and the Learjet at the plan's slowest were left out until
// their models gave JSBSim's trim their alpha limits (tools/make_737_300.py,
// tools/make_learjet35a.py): seen red without them, 21 points.
//
// Walked a height at a time, a test each: walked whole on Linux debug it took
// 435 to 771 s on CI's runners, and twice ran past its 900 (#307 and #311,
// runs 41683267179 and 41685289441).
namespace {

enum Speed { slowest, start, fastest };

// The walk's heights, a test each (below).
const std::vector<double> trim_walk_heights_ft = {1000.0, 5000.0, 10000.0};

void every_aircraft_is_trimmed_as_a_players_is_at(const double at_ft) {
    const std::vector<CatalogueEntry> catalogue = glideslope::sim::read_catalogue(data());
    const std::string pitch_alone = "f22";
    const std::vector<double> heights_ft = {at_ft};
    // Left out, each by aircraft, loading, height and speed: every one past
    // her book or her derivation (above), and every one must fail - one that
    // trims has moved in, and fails the walk until it is taken off the list.
    struct LeftOut {
        const char* id;
        const char* loading;
        double height_ft;
        Speed speed;
    };
    const std::vector<LeftOut> left_out_list = {
        {"c172p", "her model's own", 10000.0, fastest},
        {"c172p", "gross", 10000.0, fastest},
        {"pa28", "her model's own", 10000.0, fastest},
        {"pa28", "gross", 10000.0, start},
        {"pa28", "gross", 10000.0, fastest},
        {"c182", "her model's own", 10000.0, fastest},
        {"c182", "gross", 10000.0, start},
        {"c182", "gross", 10000.0, fastest},
        {"j3cub", "her model's own", 10000.0, fastest},
        {"j3cub", "solo", 10000.0, fastest},
        {"j3cub", "trainer", 10000.0, start},
        {"j3cub", "trainer", 10000.0, fastest},
        {"j3cub", "gross", 10000.0, start},
        {"j3cub", "gross", 10000.0, fastest},
    };
    // A point left out at a height no test walks would be left out by none.
    const auto left_out_walked = static_cast<std::size_t>(
        std::count_if(left_out_list.begin(), left_out_list.end(), [](const LeftOut& l) {
            return std::find(trim_walk_heights_ft.begin(), trim_walk_heights_ft.end(),
                             l.height_ft) != trim_walk_heights_ft.end();
        }));
    check(left_out_walked == left_out_list.size(),
          "every point on the list of " + std::to_string(left_out_list.size()) +
              " left out is at a height the walk flies: " + std::to_string(left_out_walked));
    const auto left_out_here = static_cast<std::size_t>(
        std::count_if(left_out_list.begin(), left_out_list.end(),
                      [&](const LeftOut& l) { return l.height_ft == at_ft; }));
    const auto left_out = [&](const std::string& id, const std::string& loading,
                              double height_ft, Speed speed) {
        return std::any_of(left_out_list.begin(), left_out_list.end(), [&](const LeftOut& l) {
            return id == l.id && loading == l.loading && height_ft == l.height_ft &&
                   speed == l.speed;
        });
    };
    std::size_t space = 0;
    std::size_t walked = 0;
    std::size_t trimmed = 0;
    std::size_t left_out_n = 0;
    std::size_t left_out_failed = 0;
    std::size_t pitch_alone_said = 0;
    std::string failed;
    for (const CatalogueEntry& e : catalogue) {
        const glideslope::sim::PublishedFigures figures = glideslope::sim::read_published_figures(
            data() / "figures" / (e.model + ".xml"));
        // Her model's own, unnamed, and then every loading by name.
        std::vector<std::pair<std::string, std::optional<glideslope::sim::Loading>>> loadings;
        loadings.emplace_back("her model's own", std::nullopt);
        for (const auto& [name, loading] : figures.loadings) {
            loadings.emplace_back(name, loading.loading);
        }
        const glideslope::sim::PlanSpeeds measured =
            glideslope::sim::plan_speeds(data(), e.model);
        space += loadings.size() * heights_ft.size() * 3;
        for (const auto& [name, loading] : loadings) {
            double weight_lbs = 0.0;
            {
                glideslope::sim::Aircraft weighed(data() / "jsbsim", e.model);
                if (loading) {
                    weighed.load(*loading);
                }
                weight_lbs = weighed.loaded_weight_lbs();
            }
            const glideslope::sim::PlanSpeeds hers =
                glideslope::sim::for_weight(measured, weight_lbs);
            const std::vector<std::pair<Speed, double>> speeds_kts = {
                {slowest, hers.slowest_kts}, {start, e.start_airspeed_kts},
                {fastest, hers.fastest_kts}};
            for (const double height_ft : heights_ft) {
                for (const auto& [kind, speed_kts] : speeds_kts) {
                    glideslope::sim::Aircraft aircraft(data() / "jsbsim", e.model);
                    if (loading) {
                        aircraft.load(*loading);
                    }
                    glideslope::sim::InitialConditions ic;
                    ic.latitude_deg = -33.9;
                    ic.longitude_deg = 151.2;
                    ic.altitude_ft = height_ft;
                    ic.airspeed_kts = speed_kts;
                    ic.engine_running = true;
                    ic.gear = 0.0;
                    ic.trim = true;
                    ic.trim_lateral = true;
                    aircraft.initialize(ic);
                    ++walked;
                    const bool alone = e.id == pitch_alone;
                    const auto why = aircraft.trim_fallback();
                    const bool lateral_said = aircraft.trimmed_laterally() && !why;
                    const bool as_hers =
                        alone ? aircraft.trimmed() && !aircraft.trimmed_laterally() && why
                              : lateral_said;
                    if (alone && why) {
                        ++pitch_alone_said;
                    }
                    char at[120];
                    std::snprintf(at, sizeof at, " (%s, %.0f ft, %.0f kt", name.c_str(),
                                  height_ft, speed_kts);
                    if (left_out(e.id, name, height_ft, kind)) {
                        ++left_out_n;
                        // Not trimmed laterally, and said, with why; one that
                        // trims has moved in.
                        if (lateral_said) {
                            failed += " " + e.id + at + ": left out, and trimmed - moved in)";
                        } else {
                            ++left_out_failed;
                            if (!why) {
                                failed += " " + e.id + at + ": not trimmed, and not said)";
                            }
                        }
                    } else if (as_hers) {
                        ++trimmed;
                    } else {
                        failed += " " + e.id + at + ": " + (why ? *why : "no fallback said") + ")";
                    }
                }
            }
        }
    }
    std::printf("  %zu points: %zu aircraft, at their loadings, at %.0f ft and three speeds; "
                "%zu trimmed as a player's (the F-22A's %zu in pitch alone, said), %zu left out "
                "and named, %zu of them not trimmed\n",
                space, catalogue.size(), at_ft, trimmed, pitch_alone_said, left_out_n,
                left_out_failed);
    check(failed.empty(), "every aircraft was trimmed at every loading, height and speed (the "
                          "F-22A in pitch alone, said), or left out and said; these were not:" +
                              failed);
    check(left_out_n == left_out_here && left_out_failed == left_out_here,
          "every point at this height on the list of " + std::to_string(left_out_here) +
              " left out was walked and failed: " + std::to_string(left_out_n) + " walked, " +
              std::to_string(left_out_failed) + " failed");
    check(!catalogue.empty() && space > 0 && walked == space &&
              trimmed + left_out_n == space && pitch_alone_said > 0,
          "every point of the space was walked, trimmed or left out by name: " +
              std::to_string(walked) + " walked, " + std::to_string(trimmed) + " trimmed and " +
              std::to_string(left_out_n) + " left out, of " + std::to_string(space));
}

} // namespace

GLIDESLOPE_TEST(every_aircraft_at_every_loading_at_three_speeds_at_1000_ft_is_trimmed_as_a_players_is) {
    every_aircraft_is_trimmed_as_a_players_is_at(trim_walk_heights_ft[0]);
}

GLIDESLOPE_TEST(every_aircraft_at_every_loading_at_three_speeds_at_5000_ft_is_trimmed_as_a_players_is) {
    every_aircraft_is_trimmed_as_a_players_is_at(trim_walk_heights_ft[1]);
}

GLIDESLOPE_TEST(every_aircraft_at_every_loading_at_three_speeds_at_10000_ft_is_trimmed_as_a_players_is) {
    every_aircraft_is_trimmed_as_a_players_is_at(trim_walk_heights_ft[2]);
}

// **The S.23 trimmed at every loading, height and speed of the walk above
// flies on as trimmed**, her boost controls where their datums put them:
// each of her 27 points (her model's own loading and her figures' two, at
// 1,000, 5,000 and 10,000 ft, at the plan's slowest for her weight, her start
// speed and the plan's fastest), trimmed as a player's and held thirty
// seconds on what the server holds her on, is trimmed laterally and stays
// within 20 ft of her start height and 2 kt of her speed, her airscrews in
// the pitch her book flies that speed in (coarse above 100 kt,
// `airscrew-coarse-above`): in fine, as every start was until 2026-10-23, she
// could not be trimmed at 130 and 141 kt at 10,000 ft or at 141 kt at
// 5,000 ft heavy - eight points, seen red so; and her mixture leaned above
// her engines' rated altitude, 4,500 ft, as the catalogue now says, without
// which she could not be trimmed at 130 and 141 kt at 10,000 ft at
// 40,500 lb - seen red so; and at 45,000 lb at 10,000 ft at 130 and 141 kt
// until her drag due to lift was her wing's and her airscrews' efficiency
// NACA Report 640's (tools/make_short_s23.py) - seen red so. Her boost control
// is an integrator in her flight controls (tools/make_short_s23.py, "The
// boost control held still while time is"): run through JSBSim's trim it
// cycled and failed at 24 of these; held still through the trim and not
// settled by flying, her valves move once she flies and she leaves her
// height (Aircraft::initialize, settle_throttle_loops). Every point counted.
GLIDESLOPE_TEST(the_s23_trimmed_at_every_loading_height_and_speed_flies_on_as_trimmed_her_boost_settled) {
    const std::vector<CatalogueEntry> catalogue = glideslope::sim::read_catalogue(data());
    const auto e = std::find_if(catalogue.begin(), catalogue.end(),
                                [](const CatalogueEntry& c) { return c.id == "short_s23"; });
    check(e != catalogue.end(), "the catalogue holds the S.23");
    if (e == catalogue.end()) {
        return;
    }
    const glideslope::sim::PublishedFigures figures =
        glideslope::sim::read_published_figures(data() / "figures" / (e->model + ".xml"));
    std::vector<std::pair<std::string, std::optional<glideslope::sim::Loading>>> loadings;
    loadings.emplace_back("her model's own", std::nullopt);
    for (const auto& [name, loading] : figures.loadings) {
        loadings.emplace_back(name, loading.loading);
    }
    const glideslope::sim::PlanSpeeds measured = glideslope::sim::plan_speeds(data(), e->model);
    const std::size_t space = loadings.size() * 3 * 3;
    std::size_t walked = 0;
    std::size_t held = 0;
    std::string failed;
    for (const auto& [name, loading] : loadings) {
        double weight_lbs = 0.0;
        {
            glideslope::sim::Aircraft weighed(data() / "jsbsim", e->model);
            if (loading) {
                weighed.load(*loading);
            }
            weight_lbs = weighed.loaded_weight_lbs();
        }
        const glideslope::sim::PlanSpeeds hers = glideslope::sim::for_weight(measured, weight_lbs);
        for (const double height_ft : {1000.0, 5000.0, 10000.0}) {
            for (const double speed_kts :
                 {hers.slowest_kts, e->start_airspeed_kts, hers.fastest_kts}) {
                glideslope::sim::Aircraft aircraft(data() / "jsbsim", e->model);
                if (loading) {
                    aircraft.load(*loading);
                }
                glideslope::sim::InitialConditions ic;
                ic.latitude_deg = -33.9;
                ic.longitude_deg = 151.2;
                ic.altitude_ft = height_ft;
                ic.airspeed_kts = speed_kts;
                ic.engine_running = true;
                ic.gear = 0.0;
                ic.trim = true;
                ic.trim_lateral = true;
                aircraft.initialize(ic);
                ++walked;
                const glideslope::sim::Controls controls =
                    glideslope::sim::held_until_moved(aircraft);
                double lowest_ft = height_ft;
                double highest_ft = height_ft;
                double most_off_kts = 0.0;
                for (int i = 0; i < 30 * steps_per_second; ++i) {
                    aircraft.set_controls(controls);
                    aircraft.step();
                    const double ft = aircraft.property("position/h-sl-ft");
                    lowest_ft = std::min(lowest_ft, ft);
                    highest_ft = std::max(highest_ft, ft);
                    most_off_kts = std::max(
                        most_off_kts, std::abs(aircraft.property("velocities/vc-kts") - speed_kts));
                }
                std::printf("  %-15s %5.0f ft %3.0f kt: %s, %.0f to %.0f ft, %.1f kt off at most\n",
                            name.c_str(), height_ft, speed_kts,
                            aircraft.trimmed_laterally() ? "trimmed" : "not trimmed", lowest_ft,
                            highest_ft, most_off_kts);
                if (aircraft.trimmed_laterally() && height_ft - lowest_ft <= 20.0 &&
                    highest_ft - height_ft <= 20.0 && most_off_kts <= 2.0) {
                    ++held;
                } else {
                    char at[120];
                    std::snprintf(at, sizeof at, " (%s, %.0f ft, %.0f kt)", name.c_str(), height_ft,
                                  speed_kts);
                    failed += at;
                }
            }
        }
    }
    check(failed.empty(), "the S.23 was trimmed and held within 20 ft and 2 kt for thirty "
                          "seconds at every point; not at:" + failed);
    std::printf("  %zu of %zu held\n", held, space);
    check(walked == space && held == space && space == 27,
          "every one of her 27 points walked and held: " + std::to_string(held) + " held, " +
              std::to_string(walked) + " walked, of " + std::to_string(space));
}

// **A player's first input is what the server held her on, every control,
// every aircraft.** Each of the catalogue's aircraft started as the server
// starts a player's (`Fleet::give`), trimmed level and held on
// held_until_moved as a 16-bit fraction each, her levers read as the server
// says them (frontend::levers_of, `WATCH`) and sent through a state update
// and read back; her client's first input begun from the windowed client's
// own airborne controls, put where those levers say (frontend::keep_held),
// and rounded as the wire rounds an input. All twenty-one controls must be the
// server's to the bit - but the gear of an aircraft whose gear does not
// retract and the speedbrake lever of one without speedbrakes, which her
// model ignores and her levers do not say. Until 2026-10-21 the levers said
// no pitch trim and the client kept its own nought: every trimmed aircraft's
// first input took away her trim. Every aircraft counted. The on-final start
// (`--players-on-final`) is not walked here: it is held the same way, on the
// same controls, with her flaps and gear as she was started, and the levers
// say both.
GLIDESLOPE_TEST(every_aircraft_a_players_first_input_sends_is_what_the_server_held_her_on) {
    const std::vector<CatalogueEntry> catalogue = glideslope::sim::read_catalogue(data());
    std::size_t alike = 0;
    std::size_t with_trim = 0;
    std::size_t with_roll_trim = 0;
    std::string failed;
    for (const CatalogueEntry& e : catalogue) {
        glideslope::sim::Aircraft aircraft(data() / "jsbsim", e.model);
        glideslope::sim::InitialConditions ic;
        ic.latitude_deg = -33.9;
        ic.longitude_deg = 151.2;
        ic.altitude_ft = 3000.0;
        ic.airspeed_kts = e.start_airspeed_kts;
        ic.engine_running = true;
        ic.gear = 0.0;
        ic.trim = true;
        ic.trim_lateral = true;
        aircraft.initialize(ic);
        const auto held = glideslope::net::as_sent(
            glideslope::sim::held_until_moved(aircraft).as_list());
        aircraft.set_controls(glideslope::sim::Controls::from_list(held));
        aircraft.step();
        glideslope::net::StatePacket packet;
        packet.watched = glideslope::frontend::levers_of(aircraft, 3);
        const auto bytes = glideslope::net::write_state(packet);
        const auto heard =
            bytes ? glideslope::net::read_state(std::span<const std::uint8_t>(*bytes))
                  : std::nullopt;
        if (!heard || !heard->watched) {
            failed += " " + e.id + " (her levers were not read back)";
            continue;
        }
        // The windowed client's own, in the air, before the levers.
        glideslope::sim::Controls first;
        first.throttle = e.start_throttle;
        first.gear = 0.0;
        glideslope::frontend::keep_held(*heard->watched, first);
        const auto sent = glideslope::net::as_sent(first.as_list());
        std::string apart;
        for (std::size_t i = 0; i < held.size(); ++i) {
            const bool ignored = (i == 10 && !aircraft.gear_retracts()) ||
                                 (i == 12 && !aircraft.speedbrakes());
            if (!ignored && sent[i] != held[i]) {
                apart += " control " + std::to_string(i) + " " + std::to_string(sent[i]) +
                         " for " + std::to_string(held[i]);
            }
        }
        const glideslope::sim::Controls h = glideslope::sim::Controls::from_list(held);
        std::printf("  %-13s pitch trim %+.4f, aileron %+.4f, rudder %+.4f held: %s\n",
                    e.id.c_str(), h.pitch_trim, h.aileron, h.rudder,
                    apart.empty() ? "sent alike" : apart.c_str());
        if (apart.empty()) {
            ++alike;
        } else {
            failed += " " + e.id + ":" + apart;
        }
        if (h.pitch_trim != 0.0) {
            ++with_trim;
        }
        if (h.roll_trim != 0.0) {
            ++with_roll_trim;
        }
    }
    check(failed.empty(), "every aircraft's first input is what she was held on; these were "
                          "not:" + failed);
    check(!catalogue.empty() && alike == catalogue.size(),
          "every aircraft in the catalogue was walked: " + std::to_string(alike) + " of " +
              std::to_string(catalogue.size()));
    // A trim of nought everywhere would make the rule trivially kept.
    check(with_trim > 0, "and some were held on a pitch trim: " + std::to_string(with_trim));
    // And on a roll trim: the levers read the pitch trim negated and the
    // roll trim as it is (frontend::levers_of), and only a trim held off
    // nought shows a sign put wrong.
    check(with_roll_trim > 0,
          "and some were held on a roll trim: " + std::to_string(with_roll_trim));
}

// **Every aircraft taken over is held on her own brakes and STOVL selector,
// and stays in her mode.** Her levers (frontend::levers_of) do not say
// either, and until 2026-12-03 the server held her on the player's - the
// aircraft left's - and the window client sent its own: a stick from an
// F-35B hovering converted a wing-borne F-35B taken over. Each of the
// catalogue's aircraft is started at 3,000 ft, trimmed, and flown by the AI
// (sim::Controller) for a second - the F-35B four times: wing-borne, in
// STOVL mode at her catalogue loading, too heavy to hover, and at her
// `vertical_landing` loading, light enough, her selector on for a second
// before the AI had her; and at that loading converting back, the AI given
// a plan of waypoints a second after her selector came on, which it flies
// wing-borne (Controller::to_ai), so that her law is asked no hover. The player's controls are the other selector and
// full brakes. Taken over (frontend::held_at_take_over, as glideslope_server
// does), she is held a second on what it gives, which must be her own
// brakes and her selector as her law says it (frontend::selector_of). Her
// law is then told as the wire carries it (frontend::law_said) - after that
// second on the pilot's side, as the server tells it after stepping her -
// and her client's first input puts its stick at her levers and its
// selector where the law told says (frontend::selector_told, as the window
// client does), which must be the selector she was held on; it is flown
// five seconds. **Her mode at every step**: in STOVL mode a law flies her
// and her controller has her selected (the take-over's hold, or the
// selector on); out of it, no law flies her or her controller has her not
// selected. **Converting back, she goes on converting**: flown on her
// client's first input until her law lets her go, three minutes at most,
// it asks no hover at any step after the take-over, lets her go, and her
// lift system's conversion (`fcs/stovl-pos-norm`) is less then than at the
// take-over - until
// 2026-12-03 the hold had her selected whatever her law was asked, and she
// was put back in the hover. **The space**: every aircraft, and the F-35B's
// four; each counted. Every aircraft has brakes; only the F-35B a selector.
GLIDESLOPE_TEST(every_aircraft_taken_over_is_held_on_her_own_brakes_and_stovl_selector_and_stays_in_her_mode) {
    using glideslope::sim::Controller;
    using glideslope::sim::Controls;
    const std::vector<CatalogueEntry> catalogue = glideslope::sim::read_catalogue(data());
    enum class Built { wing_borne, stovl_heavy, stovl_light, converting_back };
    std::size_t aircraft_walked = 0;
    std::size_t cases = 0;
    std::size_t stovl_cases = 0;
    std::size_t in_stovl_mode = 0;
    std::size_t too_heavy = 0;
    std::size_t converting_back = 0;
    std::string failed;
    for (const CatalogueEntry& e : catalogue) {
        bool walked = true;
        for (const Built built : {Built::wing_borne, Built::stovl_heavy, Built::stovl_light,
                                  Built::converting_back}) {
            glideslope::sim::Aircraft aircraft(data() / "jsbsim", e.model);
            const bool selected = built != Built::wing_borne;
            if (selected && !aircraft.has_lift_system()) {
                continue;
            }
            const std::string name =
                e.id + (built == Built::stovl_heavy      ? " in STOVL mode, too heavy to hover"
                        : built == Built::stovl_light    ? " in STOVL mode, vertical_landing"
                        : built == Built::converting_back ? " converting back, vertical_landing"
                                                          : "");
            if (built == Built::stovl_light || built == Built::converting_back) {
                const auto light =
                    glideslope::sim::named_loading(data(), e.model, "vertical_landing");
                if (!light) {
                    failed += " " + name + " (no vertical_landing loading)";
                    walked = false;
                    continue;
                }
                aircraft.load(light->loading);
            }
            glideslope::sim::InitialConditions ic;
            ic.latitude_deg = -33.9;
            ic.longitude_deg = 151.2;
            ic.altitude_ft = 3000.0;
            ic.airspeed_kts = e.start_airspeed_kts;
            ic.engine_running = true;
            ic.gear = 0.0;
            ic.trim = true;
            ic.trim_lateral = true;
            aircraft.initialize(ic);
            const Controls trimmed = Controls::from_list(glideslope::net::as_sent(
                glideslope::sim::held_until_moved(aircraft).as_list()));
            Controller controller(aircraft, trimmed);
            const auto in_mode = [&] {
                const bool selected_now = controller.flying() == Controller::Flying::ai ||
                                          controller.pilots_laws().selector_was;
                return controller.transition() != nullptr && selected_now ? 1.0 : 0.0;
            };
            bool asked_hover = false;
            const auto fly = [&](int steps, const std::optional<Controls>& pilot,
                                 std::optional<double> mode, std::string& off) {
                for (int i = 0; i < steps; ++i) {
                    if (pilot) {
                        controller.set_pilot(*pilot);
                    }
                    glideslope::sim::apply(aircraft, controller);
                    aircraft.step();
                    const double now = in_mode();
                    if (mode) {
                        const auto flown = controller.law_state();
                        asked_hover = asked_hover ||
                                      (flown && flown->law.last_asked_hover == true);
                    }
                    if (mode && now != *mode && off.empty()) {
                        off = "in STOVL mode " + std::to_string(now) + " at step " +
                              std::to_string(i) + ", taken over in " + std::to_string(*mode);
                    }
                }
            };
            std::string unused;
            if (selected) {
                Controls on = trimmed;
                on.stovl = 1.0;
                fly(120, on, std::nullopt, unused);
                // Converting back, her lift system converted first: on her
                // selector until her fan's doors are fully open (her law
                // slows her to her conversion speed before it opens them),
                // five minutes at most, so that a second's conversion back
                // leaves them part-way.
                for (int s = 0; built == Built::converting_back && s < 300 &&
                                aircraft.property("fcs/stovl-pos-norm") < 1.0;
                     ++s) {
                    fly(120, on, std::nullopt, unused);
                }
            }
            if (built == Built::converting_back) {
                // Waypoints twenty and forty miles north, at her height:
                // flown wing-borne, she is converted back for them.
                const auto waypoint = [](const char* called, double latitude_deg) {
                    char line[120];
                    std::snprintf(line, sizeof line, "waypoint %s %.6f 151.200000 3000 250\n",
                                  called, latitude_deg);
                    return std::string(line);
                };
                controller.to_ai(glideslope::sim::parse_flight_plan(
                    "aircraft " + e.model + "\n" + waypoint("ONE", -33.566) +
                    waypoint("TWO", -33.233)));
            } else {
                controller.to_ai();
            }
            fly(120, std::nullopt, std::nullopt, unused);
            const bool heavy = aircraft.has_lift_system() &&
                               aircraft.property("inertia/weight-lbs") >
                                   aircraft.property("fcs/stovl-hover-most-lbs");
            const auto law = controller.law_state();
            const double mode = glideslope::frontend::selector_of(law);
            // Converting back: a law flies her, asked no hover, her lift
            // system part-way converted.
            const auto conversion = [&] {
                return aircraft.has_lift_system() ? aircraft.property("fcs/stovl-pos-norm")
                                                  : 0.0;
            };
            const bool converting =
                law && law->law.last_asked_hover == false && conversion() > 0.0;
            if ((law.has_value() != selected) ||
                (converting != (built == Built::converting_back)) ||
                (selected && heavy != (built == Built::stovl_heavy))) {
                failed += " " + name + " (not the case built: law " +
                          std::to_string(law.has_value()) + ", conversion " +
                          std::to_string(conversion()) + ", converting " +
                          std::to_string(converting) + ", too heavy " + std::to_string(heavy) +
                          ")";
                walked = false;
                continue;
            }
            const double conversion_at_take_over = conversion();
            asked_hover = false;
            const Controls her_applied = controller.applied();
            Controls players = trimmed;
            players.stovl = 1.0 - mode;
            players.left_brake = players.right_brake = 1.0;
            if (her_applied.left_brake == 1.0 || her_applied.right_brake == 1.0) {
                failed += " " + name + " (the AI had her brakes full on: the player's are not "
                                       "told from hers)";
                walked = false;
                continue;
            }
            const glideslope::net::Watched levers = glideslope::frontend::levers_of(aircraft, 3);
            const Controls held =
                glideslope::frontend::held_at_take_over(players, levers, her_applied, law);
            std::string apart;
            if (held.stovl != mode) {
                apart += " held on selector " + std::to_string(held.stovl);
            }
            if (held.left_brake != her_applied.left_brake ||
                held.right_brake != her_applied.right_brake) {
                apart += " held on brakes " + std::to_string(held.left_brake) + " " +
                         std::to_string(held.right_brake) + " for hers " +
                         std::to_string(her_applied.left_brake) + " " +
                         std::to_string(her_applied.right_brake);
            }
            // The server's take-over, held a second.
            controller.set_pilot(held);
            controller.to_pilot();
            std::string off;
            fly(120, held, mode, off);
            // Her law as her client is told it: after the server has
            // stepped her on the pilot's side.
            std::optional<glideslope::net::LawState> told;
            if (const auto now = controller.law_state()) {
                told = glideslope::frontend::law_said(*now, 3, aircraft.state().sim_time_s, 0,
                                                      {});
            }
            // Her client's first input: its stick at her levers, its
            // selector where the law told says it, its brakes the
            // person's - off.
            Controls stick = players;
            stick.left_brake = stick.right_brake = 0.0;
            glideslope::frontend::keep_held(levers, stick);
            stick.stovl = glideslope::frontend::selector_told(told);
            // **And whether she is held selected, as told**: her client's
            // prediction takes her law from it (sim::Controller::take_law),
            // and held selected where the server's is not, it put her back
            // in the hover converting back.
            if (const auto now = controller.law_state(); now && now->selector_at_take_back) {
                const auto heard = glideslope::frontend::law_heard(*told);
                if (heard.selected_at_take_back != now->selected_at_take_back) {
                    apart += " told held selected " +
                             std::to_string(heard.selected_at_take_back) + ", held " +
                             std::to_string(now->selected_at_take_back);
                }
            }
            if (stick.stovl != held.stovl) {
                apart += " her client's selector " + std::to_string(stick.stovl) +
                         ", held on " + std::to_string(held.stovl);
            }
            const Controls first = Controls::from_list(glideslope::net::as_sent(stick.as_list()));
            fly(600, first, mode, off);
            // Converting back, flown on until her law lets her go converted
            // - she gathers speed jet-borne before her fan's doors close -
            // three minutes at most.
            int converting_s = 0;
            for (; built == Built::converting_back && controller.transition() != nullptr &&
                   converting_s < 180;
                 ++converting_s) {
                fly(120, first, mode, off);
            }
            if (!off.empty()) {
                apart += " " + off;
            }
            const double conversion_after = conversion();
            if (built == Built::converting_back) {
                const bool released = controller.transition() == nullptr;
                std::printf("  %-48s her conversion %.3f at the take-over, %.3f %d s after "
                            "her first input, %s; a hover asked since: %s\n",
                            name.c_str(), conversion_at_take_over, conversion_after,
                            5 + converting_s, released ? "her law let her go" : "still held",
                            asked_hover ? "yes" : "no");
                if (asked_hover || !released || !(conversion_after < conversion_at_take_over)) {
                    apart += " not converting on: conversion " +
                             std::to_string(conversion_at_take_over) + " to " +
                             std::to_string(conversion_after) + ", let go " +
                             std::to_string(released) + ", a hover asked " +
                             std::to_string(asked_hover);
                }
            }
            std::printf("  %-48s selector %.0f, brakes %.2f %.2f held: %s\n", name.c_str(),
                        mode, held.left_brake, held.right_brake,
                        apart.empty() ? "hers, and in her mode throughout" : apart.c_str());
            if (!apart.empty()) {
                failed += " " + name + ":" + apart;
                walked = false;
            }
            ++cases;
            if (aircraft.has_lift_system()) {
                ++stovl_cases;
            }
            if (mode == 1.0) {
                ++in_stovl_mode;
            }
            if (selected && heavy) {
                ++too_heavy;
            }
            if (built == Built::converting_back) {
                ++converting_back;
            }
        }
        if (walked) {
            ++aircraft_walked;
        }
    }
    check(failed.empty(), "every aircraft taken over is held on her own brakes and selector, "
                          "and stays in her mode; these were not:" + failed);
    check(!catalogue.empty() && aircraft_walked == catalogue.size(),
          "every aircraft in the catalogue was walked: " + std::to_string(aircraft_walked) +
              " of " + std::to_string(catalogue.size()));
    // The F-35B, the one aircraft with a selector: wing-borne, in STOVL mode
    // too heavy to hover and light enough, and converting back.
    check(stovl_cases == 4 && in_stovl_mode == 2 && too_heavy == 1 && converting_back == 1,
          "the F-35B's four cases: " + std::to_string(stovl_cases) + " with a lift system, " +
              std::to_string(in_stovl_mode) + " in STOVL mode, " + std::to_string(too_heavy) +
              " too heavy to hover, " + std::to_string(converting_back) + " converting back");
    check(cases == catalogue.size() + 3,
          std::to_string(cases) + " cases, not the catalogue's " +
              std::to_string(catalogue.size()) +
              " and the F-35B's two in STOVL mode and one converting back");
}

// **Every aircraft's roll and yaw trim is her aileron and rudder, or named.**
// What the server holds a player's aircraft on carries the aileron and rudder
// her trim found as her roll and yaw trim, the stick and pedals centred (the
// project owner, 2026-10-22), so that her stick and pedals centred after her
// first input keep her flying as trimmed. That holds only where her model
// sums each trim with its control. Each of the catalogue's aircraft, started
// as the server starts a player's, is flown two seconds with a tenth of
// aileron and then a tenth of roll trim, and the same with the rudder and
// yaw trim: a trim that turns her as its control does - her bank, or her
// heading, within a twentieth of the control's change of it - is read. Then
// she is held thirty seconds on what the server holds her on, and again on
// the same with the trims put back on the stick and pedals: she must fly the
// same, within a foot and a tenth of a degree of bank. A model that reads
// neither trim, or one, is named with what it does, and must be held on
// nought there (as the F-22A is). Every aircraft counted.
GLIDESLOPE_TEST(every_aircraft_held_on_her_roll_and_yaw_trim_flies_as_on_the_aileron_and_rudder_her_trim_found) {
    const std::vector<CatalogueEntry> catalogue = glideslope::sim::read_catalogue(data());
    const auto started = [&](const CatalogueEntry& e) {
        auto a = std::make_unique<glideslope::sim::Aircraft>(data() / "jsbsim", e.model);
        glideslope::sim::InitialConditions ic;
        ic.latitude_deg = -33.9;
        ic.longitude_deg = 151.2;
        ic.altitude_ft = 3000.0;
        ic.airspeed_kts = e.start_airspeed_kts;
        ic.engine_running = true;
        ic.gear = 0.0;
        ic.trim = true;
        ic.trim_lateral = true;
        a->initialize(ic);
        return a;
    };
    // How far she turns in two seconds on `c`: bank and heading, degrees.
    const auto turned = [&](const CatalogueEntry& e, const glideslope::sim::Controls& c) {
        auto a = started(e);
        const auto was = a->state();
        for (int i = 0; i < 2 * steps_per_second; ++i) {
            a->set_controls(c);
            a->step();
        }
        const auto now = a->state();
        double heading = now.heading_deg - was.heading_deg;
        heading -= 360.0 * std::round(heading / 360.0);
        return std::pair{now.roll_deg - was.roll_deg, heading};
    };
    std::size_t walked = 0;
    std::size_t reads_both = 0;
    std::string named;
    std::string failed;
    for (const CatalogueEntry& e : catalogue) {
        const glideslope::sim::Controls held =
            glideslope::sim::held_until_moved(*started(e));
        glideslope::sim::Controls base = held;
        base.roll_trim = base.yaw_trim = 0.0;
        glideslope::sim::Controls by_stick = base;
        by_stick.aileron += 0.1;
        glideslope::sim::Controls by_roll_trim = base;
        by_roll_trim.roll_trim = 0.1;
        glideslope::sim::Controls by_pedal = base;
        by_pedal.rudder += 0.1;
        glideslope::sim::Controls by_yaw_trim = base;
        by_yaw_trim.yaw_trim = 0.1;
        const auto none = turned(e, base);
        const auto stick = turned(e, by_stick);
        const auto roll_trim = turned(e, by_roll_trim);
        const auto pedal = turned(e, by_pedal);
        const auto yaw_trim = turned(e, by_yaw_trim);
        const double stick_bank = stick.first - none.first;
        const double pedal_heading = pedal.second - none.second;
        const bool reads_roll =
            std::abs(stick_bank) > 0.1 &&
            std::abs((roll_trim.first - none.first) - stick_bank) <= 0.05 * std::abs(stick_bank);
        const bool reads_yaw =
            std::abs(pedal_heading) > 0.1 &&
            std::abs((yaw_trim.second - none.second) - pedal_heading) <=
                0.05 * std::abs(pedal_heading);

        // Thirty seconds on what she is held on, and on the same with the
        // trims put back on the stick and pedals.
        glideslope::sim::Controls on_stick = held;
        on_stick.aileron = held.roll_trim;
        on_stick.rudder = held.yaw_trim;
        on_stick.roll_trim = on_stick.yaw_trim = 0.0;
        double apart_ft = 0.0;
        double apart_bank = 0.0;
        {
            auto a = started(e);
            auto b = started(e);
            for (int i = 0; i < 30 * steps_per_second; ++i) {
                a->set_controls(held);
                a->step();
                b->set_controls(on_stick);
                b->step();
            }
            apart_ft = std::abs(a->state().altitude_ft - b->state().altitude_ft);
            apart_bank = std::abs(a->state().roll_deg - b->state().roll_deg);
        }
        std::printf("  %-13s roll trim %+.4f (%s), yaw trim %+.4f (%s); 30 s apart %.3f ft, "
                    "%.3f deg of bank\n",
                    e.id.c_str(), held.roll_trim,
                    reads_roll ? "read as the aileron" : "not read", held.yaw_trim,
                    reads_yaw ? "read as the rudder" : "not read", apart_ft, apart_bank);
        ++walked;
        if (reads_roll && reads_yaw) {
            ++reads_both;
        } else {
            named += " " + e.id + (reads_roll ? "" : " (no roll trim)") +
                     (reads_yaw ? "" : " (no yaw trim)");
        }
        if ((!reads_roll && held.roll_trim != 0.0) || (!reads_yaw && held.yaw_trim != 0.0)) {
            failed += " " + e.id + " (held on a trim her model does not read)";
        }
        if (apart_ft > 1.0 || apart_bank > 0.1) {
            failed += " " + e.id + " (flew apart from the stick her trim found)";
        }
    }
    std::printf("  named, reading not both trims:%s\n", named.empty() ? " none" : named.c_str());
    // **Named, and why**: the F-22A's model reads no fcs/yaw-trim-cmd-norm,
    // and her roll trim commands a roll rate, as her stick does. She is
    // trimmed in pitch alone, held on nought there: she flies on the stick
    // and pedals alone. (The Mosquito read neither trim until 2026-10-22;
    // trimmed laterally since, her model sums each with its control.)
    check(named == " f22 (no yaw trim)",
          "the aircraft not reading both trims is the one named:" + named);
    check(failed.empty(), "every aircraft is held on trims her model reads, and flies as on "
                          "the stick and pedals; these did not:" + failed);
    check(!catalogue.empty() && walked == catalogue.size() && reads_both > 0,
          "every aircraft in the catalogue was walked: " + std::to_string(walked) + " of " +
              std::to_string(catalogue.size()) + ", " + std::to_string(reads_both) +
              " reading both trims");
}

// **The F-22A's two pitch trims** (tools/make_f22.py, "The held trim"): her
// pilot's trim commands a pitch rate, as her fly-by-wire was written, and
// the trim the server holds her at until her player's first input is a
// deflection after the pitch loop. Trimmed level at 300 KCAS and held one
// step with each, a pilot's trim of a fifth commands a pitch rate and does
// not reach the held trim, and the held trim stays what the trim found.
GLIDESLOPE_TEST(the_f22as_pilots_pitch_trim_commands_a_pitch_rate_and_the_server_holds_her_on_its_own_trim) {
    const auto rate_cmd_after = [&](double pitch_trim, double& held_trim) {
        glideslope::sim::Aircraft aircraft(data() / "jsbsim", "f22");
        glideslope::sim::InitialConditions ic;
        ic.latitude_deg = -33.9;
        ic.longitude_deg = 151.2;
        ic.altitude_ft = 3000.0;
        ic.airspeed_kts = 300.0;
        ic.engine_running = true;
        ic.gear = 0.0;
        ic.trim = true;
        aircraft.initialize(ic);
        check(aircraft.trimmed(), "the F-22A trims level at 300 KCAS");
        glideslope::sim::Controls c = glideslope::sim::held_until_moved(aircraft);
        c.pitch_trim = pitch_trim;
        aircraft.set_controls(c);
        aircraft.step();
        held_trim = aircraft.property("fcs/pitch-trim-held-norm");
        return aircraft.property("fcs/pitch-rate-cmd");
    };
    double held_untouched = 0.0;
    double held_trimmed = 0.0;
    const double untouched = rate_cmd_after(0.0, held_untouched);
    const double trimmed = rate_cmd_after(0.2, held_trimmed);
    std::printf("  pitch rate commanded: %.4f rad/s untouched, %.4f with a trim of 0.2; "
                "held trim %.4f and %.4f\n",
                untouched, trimmed, held_untouched, held_trimmed);
    check(std::abs(untouched) < 1e-6, "untouched, she is commanded no pitch rate");
    check(trimmed > 0.01, "a pilot's nose-up trim commands her a nose-up pitch rate");
    check(held_untouched != 0.0 && held_trimmed == held_untouched,
          "the held trim is what the trim found, and the pilot's trim does not move it");
}

// An aircraft at a named loading trimmed level at 10,000 ft and `kcas`, as a
// player's is started there - her levers as her book flies that height.
std::unique_ptr<glideslope::sim::Aircraft> trimmed_at_10000_ft(const std::string& model,
                                                               const std::string& loading,
                                                               double kcas) {
    auto aircraft = std::make_unique<glideslope::sim::Aircraft>(data() / "jsbsim", model);
    aircraft->load(glideslope::sim::read_published_figures(data() / "figures" / (model + ".xml"))
                       .loadings.at(loading)
                       .loading);
    glideslope::sim::InitialConditions ic;
    ic.latitude_deg = -33.9;
    ic.longitude_deg = 151.2;
    ic.altitude_ft = 10000.0;
    ic.airspeed_kts = kcas;
    ic.engine_running = true;
    ic.gear = 0.0;
    ic.trim = true;
    aircraft->initialize(ic);
    return aircraft;
}

// **The J-3 Cub flown solo at 10,000 ft holds her derived top speed, within a
// knot.** No Cub figure gives a speed at height; it is derived (docs/status,
// 2026-10-23) from her published sea-level top speed, 87 mph, and climb, 450
// ft/min at 1,220 lb, the ceiling coming out as the published 11,500 ft: at
// 10,000 ft and 922 lb, 61.2 to 61.5 KCAS for Oswald efficiencies of 0.6 to
// 0.8 - her power by Gagg and Ferrar's lapse, less what her float carburettor
// loses there running 18% richer than at sea level (she has no mixture lever;
// FAA-H-8083-32, page 2-3: carburettors "run richer at altitude"), 94% of her
// power at the same throttle. Flat out, as JSBSim's trim finds her throttle,
// she trims a knot below the derivation's lowest and not a knot above its
// highest.
GLIDESLOPE_TEST(the_j3_cub_flown_solo_at_10000_ft_holds_her_derived_top_speed_within_a_knot) {
    const double derived_low_kcas = 61.2;
    const double derived_high_kcas = 61.5;
    const auto below = trimmed_at_10000_ft("j3cub", "solo", derived_low_kcas - 1.0);
    const auto above = trimmed_at_10000_ft("j3cub", "solo", derived_high_kcas + 1.0);
    std::printf("  at %.1f KCAS trimmed %d, throttle %.3f, %.1f hp; at %.1f KCAS trimmed %d\n",
                derived_low_kcas - 1.0, below->trimmed(),
                below->property("fcs/throttle-pos-norm"),
                below->property("propulsion/engine[0]/power-hp"), derived_high_kcas + 1.0,
                above->trimmed());
    check(below->trimmed(), "solo at 10,000 ft she holds a knot below her derived top speed");
    check(!above->trimmed(), "and not a knot above it");
}

// **The Cessna 182S at 10,000 ft needs her book's power for her book's cruise
// speed, within 5%.** Her Information Manual's figure 5-9 at 10,000 ft,
// 3,100 lb, standard temperature: 2,400 rpm and 20 in, 66% of 230 hp, 133
// KTAS (114.4 KCAS). Trimmed level there at that speed she needs 66% within
// 5% - a little over the book's rounding (66% to the percent, 133 KTAS to
// the knot, about 1.5% of power together), as the 3 kt her other cruise
// figures allow is about 6% of power. Measured: the model needs 3 to 5% more
// than her book at every height from 4,000 to 10,000 ft (docs/status,
// 2026-10-23); what is pinned is that it does not grow with height.
GLIDESLOPE_TEST(the_cessna_182s_at_10000_ft_needs_her_books_power_for_her_books_cruise_speed) {
    const double book_hp = 0.66 * 230.0;
    const auto aircraft = trimmed_at_10000_ft("c182", "gross", 114.4);
    const double hp = aircraft->property("propulsion/engine[0]/power-hp");
    const double ktas = aircraft->property("velocities/vtrue-kts");
    std::printf("  trimmed %d at %.1f KTAS: %.1f hp, the book's %.1f (%+.1f%%)\n",
                aircraft->trimmed(), ktas, hp, book_hp, 100.0 * (hp / book_hp - 1.0));
    check(aircraft->trimmed() && std::abs(ktas - 133.0) < 0.5,
          "she trims at her book's 133 KTAS at 10,000 ft");
    check(std::abs(hp / book_hp - 1.0) <= 0.05, "and needs her book's 66% there within 5%");
}

// **A ground start at a high airfield is not leaned; an airborne start there
// is** (the owner, 2026-10-23: an airborne start sets its levers as the book
// flies that height). The C182, whose handbook leans above 3,000 ft, started
// standing with her engine running at Courchevel's 6,588 ft keeps her mixture
// full rich, as her pilot leaves it; started in the air 3,000 ft above it at
// 100 kt she is leaned. Seen red with the leaning on every start: leaned on
// the ground too, which moved the test of a C182 set down at Courchevel.
GLIDESLOPE_TEST(a_ground_start_at_a_high_airfield_is_not_leaned_and_an_airborne_start_there_is) {
    const double airfield_ft = 6588.0;
    const auto mixture_after = [&](double altitude_ft, double kcas) {
        glideslope::sim::Aircraft aircraft(data() / "jsbsim", "c182");
        glideslope::sim::InitialConditions ic;
        ic.latitude_deg = 45.39772;
        ic.longitude_deg = 6.63538;
        ic.terrain_elevation_ft = airfield_ft;
        ic.altitude_ft = altitude_ft;
        ic.airspeed_kts = kcas;
        ic.engine_running = true;
        ic.trim = kcas > 0.0;
        aircraft.initialize(ic);
        return aircraft.property("fcs/mixture-cmd-norm[0]");
    };
    const double standing = mixture_after(airfield_ft, 0.0);
    const double flying = mixture_after(airfield_ft + 3000.0, 100.0);
    std::printf("  mixture lever standing %.3f, flying %.3f\n", standing, flying);
    check(standing == 1.0, "standing at Courchevel her mixture is full rich");
    check(flying < 0.95, "flying 3,000 ft above it she is leaned");
}

// **A start burns no fuel**, however long her engines take to settle: the
// S.23 at 10,000 ft at 130 kt (leaned, her boost loops flown to rest) and the
// C182 there at 110 kt (leaned, her governor settled) weigh what they were
// loaded to, to a thousandth of a pound. Seen red with her fuel not frozen
// through the start: the S.23 settled 1.5 lb light on CI's Windows, and the
// approach test that weighs her (test_lesson.cpp) failed there.
GLIDESLOPE_TEST(a_start_burns_no_fuel_however_long_her_engines_take_to_settle) {
    for (const auto& [model, loading, kcas] :
         {std::tuple<std::string, std::string, double>{"short_s23", "standard", 130.0},
          std::tuple<std::string, std::string, double>{"c182", "gross", 110.0}}) {
        glideslope::sim::Aircraft weighed(data() / "jsbsim", model);
        weighed.load(glideslope::sim::read_published_figures(data() / "figures" / (model + ".xml"))
                         .loadings.at(loading)
                         .loading);
        const double loaded = weighed.loaded_weight_lbs();
        const auto started = trimmed_at_10000_ft(model, loading, kcas);
        const double after = started->property("inertia/weight-lbs");
        std::printf("  %s: loaded %.4f lb, started %.4f lb\n", model.c_str(), loaded, after);
        check(started->trimmed() && std::abs(after - loaded) < 0.001,
              model + " is started trimmed weighing what she was loaded to");
    }
}

// **The S.23's airscrews are as efficient as NACA Report 640's at their blade
// angles.** Hartman and Biermann's figure 12 (1938), a three-blade Clark Y
// propeller of the period: the efficiency against advance ratio peaks at
// about 0.81 at 15 degrees at 0.75R, 0.845 at 20, 0.855 at 25 and 0.86 at
// 30; a blade angle is placed between them by the advance ratio its thrust
// falls to nothing at (0.80, 1.03, 1.30 and 1.55). Her fine pitch's thrust
// falls to nothing at 0.88, between 15 and 20 degrees, so its best is 0.81
// to 0.845; her coarse's at 1.25, between 20 and 25, so 0.845 to 0.855 -
// each within 0.01 for reading the chart. Read from her airscrew's tables,
// efficiency J CT / CP at every row. The pinned tables made the fine pitch
// 0.857 (its thrust times 1.25 and power times 1.1 for her take-off thrust)
// and the coarse 0.810: seen red so.
GLIDESLOPE_TEST(the_s23s_airscrews_are_as_efficient_as_naca_report_640s_at_their_blade_angles) {
    std::ifstream in(data() / "jsbsim" / "engine" / "prop_deHavilland5000.xml");
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const auto table = [&](const std::string& name) {
        std::vector<std::vector<double>> rows;
        const std::size_t at = text.find("<table name=\"" + name + "\"");
        const std::size_t from = text.find("28.0", at) + 4;
        const std::size_t to = text.find("</tableData>", from);
        std::istringstream body(text.substr(from, to - from));
        double j = 0.0, fine = 0.0, coarse = 0.0;
        while (body >> j >> fine >> coarse) {
            rows.push_back({j, fine, coarse});
        }
        return rows;
    };
    const auto ct = table("C_THRUST");
    const auto cp = table("C_POWER");
    check(ct.size() == 31 && cp.size() == 31, "her airscrew's tables have their 31 rows each");
    double best[2] = {0.0, 0.0};
    for (std::size_t i = 0; i < std::min(ct.size(), cp.size()); ++i) {
        for (std::size_t p = 0; p < 2; ++p) {
            if (cp[i][p + 1] > 0.0 && ct[i][p + 1] > 0.0) {
                best[p] = std::max(best[p], ct[i][0] * ct[i][p + 1] / cp[i][p + 1]);
            }
        }
    }
    std::printf("  best efficiency: fine %.3f, coarse %.3f\n", best[0], best[1]);
    check(best[0] >= 0.80 && best[0] <= 0.855,
          "her fine pitch is at best as efficient as NACA's 15 to 20 degrees, 0.81 to 0.845");
    check(best[1] >= 0.835 && best[1] <= 0.865,
          "her coarse pitch is at best as efficient as NACA's 20 to 25 degrees, 0.845 to 0.855");
}

// **The S.23's drag due to lift is her wing's.** Trimmed level at 10,000 ft
// at 40,500 lb at 110 and 141 KCAS, her basic drag coefficient's rise
// between the two over the rise in her lift coefficient squared is 1 / (pi e
// A) within 10%: A her aspect ratio, 114 ft squared over 1,500 sq ft, and e
// Raymer's estimate for a straight wing of it (Aircraft Design: A Conceptual
// Approach, eq. 12.48), 0.79. Her DATCOM drag times 1.9 made it an Oswald
// efficiency of 0.33: seen red so.
GLIDESLOPE_TEST(the_s23s_drag_due_to_lift_is_her_wings_span_efficiency) {
    const double aspect = 114.0 * 114.0 / 1500.0;
    const double oswald = 1.78 * (1.0 - 0.045 * std::pow(aspect, 0.68)) - 0.64;
    const auto at = [&](double kcas, double& cd, double& cl2) {
        const auto aircraft = trimmed_at_10000_ft("short_s23", "standard", kcas);
        check(aircraft->trimmed(), "the S.23 trims at 10,000 ft at " + std::to_string(kcas));
        cd = aircraft->property("aero/coefficient/CD") /
             (aircraft->property("aero/qbarUW-psf") * aircraft->property("metrics/Sw-sqft"));
        cl2 = aircraft->property("aero/cl-squared");
    };
    double cd_slow = 0.0, cl2_slow = 0.0, cd_fast = 0.0, cl2_fast = 0.0;
    at(110.0, cd_slow, cl2_slow);
    at(141.0, cd_fast, cl2_fast);
    const double k = (cd_slow - cd_fast) / (cl2_slow - cl2_fast);
    const double wing = 1.0 / (std::numbers::pi * oswald * aspect);
    std::printf("  CD %.4f at CL^2 %.4f, %.4f at %.4f: k %.4f, an Oswald efficiency of %.2f; "
                "her wing's %.4f (e %.2f)\n",
                cd_slow, cl2_slow, cd_fast, cl2_fast, k, 1.0 / (std::numbers::pi * k * aspect),
                wing, oswald);
    check(std::abs(k / wing - 1.0) <= 0.10, "her drag due to lift is her wing's within 10%");
}

// **Every aircraft's flap lever is found where her flaps answer one**
// (Aircraft::flap_lever, which the autopilot's clean configuration reads):
// flown 30 s at 3,000 ft and her start speed on the autopilot, once with the
// flap control at 0 and once at 1, her flaps move by more than half a degree
// between the two exactly where her model is found to read the lever. The
// F-22A's flaps are scheduled on her speed - up at her start speed, out by 15
// degrees at her climb speed - and read none: she is the case the lever is
// found for, and is checked by name. Every aircraft is flown, counted.
GLIDESLOPE_TEST(every_aircraft_has_a_flap_lever_exactly_where_her_flaps_answer_one) {
    const std::vector<CatalogueEntry> catalogue = glideslope::sim::read_catalogue(data());
    const auto flaps_after = [&](const CatalogueEntry& e, double lever) {
        glideslope::sim::Aircraft aircraft(data() / "jsbsim", e.model);
        glideslope::sim::InitialConditions ic;
        ic.latitude_deg = -33.9;
        ic.longitude_deg = 151.2;
        ic.altitude_ft = 3000.0;
        ic.airspeed_kts = e.start_airspeed_kts;
        ic.engine_running = true;
        ic.gear = 0.0;
        aircraft.initialize(ic);
        glideslope::sim::Controls controls;
        controls.throttle = e.start_throttle;
        controls.gear = 0.0;
        controls.flaps = lever;
        glideslope::sim::Autopilot autopilot(aircraft, controls);
        glideslope::sim::AutopilotModes modes = autopilot.modes();
        modes.altitude_ft = 3000.0;
        modes.airspeed_kts = e.start_airspeed_kts;
        autopilot.set(modes);
        for (int i = 0; i < 30 * steps_per_second; ++i) {
            aircraft.set_controls(autopilot.fly());
            aircraft.step();
        }
        return std::pair{aircraft.has_property("fcs/flap-pos-deg")
                             ? aircraft.property("fcs/flap-pos-deg")
                             : 0.0,
                         aircraft.flap_lever()};
    };
    std::size_t with_lever = 0;
    std::size_t without = 0;
    bool f22_flown = false;
    for (const CatalogueEntry& e : catalogue) {
        const auto [up_deg, lever] = flaps_after(e, 0.0);
        const auto [down_deg, lever_again] = flaps_after(e, 1.0);
        const bool answers = down_deg - up_deg > 0.5;
        std::printf("  %-13s flaps %5.1f with the lever up, %5.1f down; lever found: %s\n",
                    e.id.c_str(), up_deg, down_deg, lever ? "yes" : "no");
        check(lever == lever_again && lever == answers,
              e.id + "'s flaps " + (answers ? "answer" : "do not answer") +
                  " the lever, and her model is found " + (lever ? "to read" : "not to read") +
                  " one");
        (lever ? with_lever : without) += 1;
        f22_flown = f22_flown || (e.id == "f22" && !lever);
    }
    check(with_lever + without == catalogue.size(),
          "every aircraft flown: " + std::to_string(with_lever) + " with a lever and " +
              std::to_string(without) + " without, of " + std::to_string(catalogue.size()));
    check(f22_flown, "the F-22A, whose flaps are her own, was flown and has no lever");
}

// Every aircraft the data holds, chosen to fly, takes off: from a runway at
// full throttle - a seaplane from water - rotated at six tenths of its
// catalogue airspeed, it climbs through 200 ft within two minutes.
GLIDESLOPE_TEST(every_aircraft_the_data_holds_takes_off_from_a_runway) {
    for (const CatalogueEntry& e : glideslope::sim::read_catalogue(data())) {
        const double height = take_off(data(), e);
        std::printf("%s: %.0f ft above the %s\n", e.id.c_str(), height,
                    e.seaplane ? "water" : "runway");
        check(height >= 200.0, e.id + " (" + e.name + ") took off and climbed through 200 ft: " +
                                   std::to_string(height) + " ft");
    }
}

// A landplane that alights on water does not roll out on it: set down on
// water as on land, no wheel of any aircraft the data holds takes its weight;
// it ditches - brought to rest where it met the water, no deeper than it was
// then - where on land it rolls on.
GLIDESLOPE_TEST(every_aircraft_the_data_holds_that_alights_on_water_does_not_roll_out_on_it) {
    // Every aircraft is flown, and every one that fails named, before the test fails.
    std::string failures;
    const auto expect = [&](bool condition, const std::string& what) {
        if (!condition) {
            failures += "\n  " + what;
        }
    };
    for (const CatalogueEntry& e : glideslope::sim::read_catalogue(data())) {
        if (e.seaplane) {
            // Not a landplane: it alights on water, and comes to rest afloat.
            const Alighting water = alight(data(), e, true);
            std::printf("%s: on water, %s, at %.1f kt at the end, its centre of gravity at "
                        "least %.1f ft above the water\n",
                        e.id.c_str(), water.ditched ? "ditched" : "afloat", water.speed_kts,
                        water.lowest_ft);
            expect(water.touched && water.finite && !water.ditched && water.lowest_ft > 0.0 &&
                       water.speed_kts < 0.5,
                   e.id + " alit on water and came to rest afloat: " +
                       (water.ditched ? "ditched" : "not ditched") + ", " +
                       std::to_string(water.speed_kts) + " kt, " +
                       std::to_string(water.lowest_ft) + " ft");
            continue;
        }
        const Alighting land = alight(data(), e, false);
        const Alighting water = alight(data(), e, true);
        std::printf("%s: on land, rolled %.0f ft and was at %.1f kt; on water, %s and moved "
                    "%.1f ft, its centre of gravity %.1f ft above the water\n",
                    e.id.c_str(), land.moved_ft, land.speed_kts,
                    water.touched ? "ditched" : "did not ditch", water.moved_ft,
                    water.lowest_ft);
        expect(land.touched && land.wheels_took_weight && land.moved_ft > 500.0,
               e.id + " landed on its wheels on land and rolled on, as a control: " +
                   std::to_string(land.moved_ft) + " ft");
        expect(water.touched && water.finite && !water.wheels_took_weight,
               e.id + " ditched on the water, no wheel taking its weight");
        expect(water.speed_kts < 0.01 && water.moved_ft < 0.01,
               e.id + " was brought to rest where it met the water: it moved " +
                   std::to_string(water.moved_ft) + " ft");
        expect(water.lowest_ft > 0.0, e.id + " stays with its centre of gravity above the water: " +
                                          std::to_string(water.lowest_ft) + " ft");
    }
    check(failures.empty(), "every aircraft that alit on water ditched and did not roll out:" +
                                failures);
}

// No flight model opens a network socket. JSBSim's 737 opened a telnet port
// and a UDP port whenever it was loaded, for other programs to drive it;
// glideslope's aircraft talk to nothing but glideslope. Every model file the
// data holds, its comments set aside, has no <input port> and no socket
// output.
GLIDESLOPE_TEST(no_flight_model_opens_a_network_socket) {
    int files = 0;
    for (const auto& entry :
         std::filesystem::recursive_directory_iterator(data() / "jsbsim" / "aircraft")) {
        if (entry.path().extension() != ".xml") {
            continue;
        }
        std::ifstream in(entry.path());
        std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        for (std::size_t open = text.find("<!--"); open != std::string::npos;
             open = text.find("<!--", open)) {
            const std::size_t close = text.find("-->", open);
            text.erase(open, close == std::string::npos ? std::string::npos : close + 3 - open);
        }
        ++files;
        check(text.find("<input port") == std::string::npos &&
                  text.find("type=\"SOCKET\"") == std::string::npos,
              entry.path().string() + " opens no network socket");
    }
    check(files > 0, "the data holds flight models");
}

GLIDESLOPE_TEST(an_aircraft_is_added_by_its_file_alone_and_refused_where_it_is_wrong) {
    // A copy of the data, and one file more: another aircraft on the Cessna's
    // model, started slower. No code knows of it.
    const std::filesystem::path copy =
        std::filesystem::temp_directory_path() /
        ("glideslope-catalogue-test-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::remove_all(copy);
    std::filesystem::create_directories(copy);
    std::filesystem::copy(data() / "aircraft", copy / "aircraft",
                          std::filesystem::copy_options::recursive);
    std::filesystem::copy(data() / "jsbsim", copy / "jsbsim",
                          std::filesystem::copy_options::recursive);
    // The models' published figures too: a light aeroplane's climb speed,
    // which its autopilot's floor is, is read from them as it loads. They are
    // the model's, so the new aircraft on the Cessna's model shares them.
    std::filesystem::copy(data() / "figures", copy / "figures",
                          std::filesystem::copy_options::recursive);
    {
        std::ofstream out(copy / "aircraft" / "trainer.aircraft", std::ios::binary);
        out << "# A trainer, for the test.\nname Slow Trainer\nmodel c172p\nclass "
               "light-aircraft\nstart 80 0.55\nbrakes 29 none\n";
    }
    const std::vector<CatalogueEntry> catalogue = glideslope::sim::read_catalogue(copy);
    check(catalogue.size() == glideslope::sim::read_catalogue(data()).size() + 1,
          "the new file is one aircraft more");
    const CatalogueEntry trainer = glideslope::sim::find_aircraft(copy, "trainer");
    check(trainer.name == "Slow Trainer" && trainer.model == "c172p" &&
              trainer.start_airspeed_kts == 80.0 && trainer.start_throttle == 0.55,
          "the trainer is as its file says");
    const Held h = hold_its_start(copy, trainer);
    check(std::abs(h.altitude_ft - 3000.0) < 100.0 &&
              std::abs(h.airspeed_kts - 80.0) < 5.0,
          "and flies, held at its start: " + std::to_string(h.altitude_ft) + " ft, " +
              std::to_string(h.airspeed_kts) + " KCAS");

    // A model the data does not hold is refused.
    {
        std::ofstream out(copy / "aircraft" / "ghost.aircraft", std::ios::binary);
        out << "name Ghost\nmodel no_such_model\nclass light-aircraft\nstart 100 "
               "0.7\nbrakes 29 none\n";
    }
    bool refused_model = false;
    try {
        glideslope::sim::read_catalogue(copy);
    } catch (const CatalogueError& e) {
        refused_model =
            std::string(e.what()).find("no_such_model") != std::string::npos;
    }
    check(refused_model, "an aircraft whose model is not in the data is refused");
    std::filesystem::remove_all(copy);

    check(refused("name A\nmodel c172p\nclass light-aircraft\nstart 100 0.7\nwings 2\n",
                  "line 5: no command \"wings\""),
          "a command it does not know, by its line");
    check(refused("name A\nmodel c172p\nclass light-aircraft\nstart 100 1.5\n",
                  "line 4: the throttle"),
          "a throttle past full");
    check(refused("name A\nmodel c172p\nclass light-aircraft\n",
                  "must give the aircraft's name, model, start and class"),
          "an aircraft with no start");
    // **An aircraft that does not say which class it is, is refused.** A
    // lesson is found by the class its aeroplane declares, so an aeroplane
    // without one can be taught nothing - and until now nothing said so.
    check(refused("name A\nmodel c172p\nstart 100 0.7\n",
                  "must give the aircraft's name, model, start and class"),
          "an aircraft with no class");
    check(refused("name A\nmodel c172p\nclass biplane\nstart 100 0.7\n", "biplane"),
          "an aircraft whose class is not one of the seven");
    check(refused("name A\nmodel c172p\nclass light-aircraft\nstart 100 0.7\nseaplane yes\n",
                  "line 5: seaplane, alone"),
          "a seaplane line with more on it");
    check(glideslope::sim::parse_catalogue_entry(
              "x", "name A\nmodel m\nclass seaplane\nstart 90 0.6\nseaplane\n")
                  .seaplane &&
              !glideslope::sim::parse_catalogue_entry(
                   "x", "name A\nmodel m\nclass light-aircraft\nstart 90 0.6\nbrakes 29 none\n")
                   .seaplane,
          "an aircraft is a seaplane only if its file says so");
    // The autopilot's rudder gains: both numbers, each 0 to 1, or the
    // defaults where the file says nothing.
    const std::string gains = "name A\nmodel m\nclass bomber\nstart 90 0.6\nbrakes 200 fully-modulating\n";
    const CatalogueEntry given = glideslope::sim::parse_catalogue_entry(
        "x", gains + "yaw-damper 0.07 0.01\n");
    const CatalogueEntry not_given = glideslope::sim::parse_catalogue_entry("x", gains);
    check(given.yaw_damper_per_degps == 0.07 && given.rudder_integral_rate == 0.01 &&
              not_given.yaw_damper_per_degps == 0.05 && not_given.rudder_integral_rate == 0.05,
          "a yaw-damper line gives both gains, and none gives 0.05 and 0.05");
    check(refused(gains + "yaw-damper 0.05\n", "line 6: yaw-damper PER_DEGPS INTEGRAL_RATE"),
          "a yaw-damper line with one number");
    check(refused(gains + "yaw-damper 0.05 2\n", "rudder integral"),
          "a yaw-damper line whose integral rate is past 1");
    check(glideslope::sim::parse_catalogue_entry("x",
                                                 "name Two  Words # a comment\nmodel "
                                                 "m\nclass light-aircraft\nstart 90 0.6\nbrakes 29 none\n")
                  .name == "Two Words",
          "a name of words, a comment after it");
    // **A landplane's brakes**: her tyres' pressure and her anti-skid, each
    // of the four kinds; a landplane without them is refused, a seaplane not.
    const std::string plane = "name A\nmodel m\nclass light-aircraft\nstart 90 0.6\n";
    using glideslope::sim::AntiSkid;
    std::size_t kinds = 0;
    for (const auto& [word, kind] :
         std::vector<std::pair<std::string, AntiSkid>>{
             {"fully-modulating", AntiSkid::fully_modulating},
             {"quasi-modulating", AntiSkid::quasi_modulating},
             {"on-off", AntiSkid::on_off},
             {"none", AntiSkid::none}}) {
        const auto b =
            glideslope::sim::parse_catalogue_entry("x", plane + "brakes 42.5 " + word + "\n")
                .brakes;
        check(b && b->tyre_pressure_psi == 42.5 && b->anti_skid == kind,
              "brakes 42.5 " + word + " read as it says");
        ++kinds;
    }
    check(kinds == 4, "all four anti-skids read: " + std::to_string(kinds));
    check(refused(plane, "must give its brakes"), "a landplane without brakes");
    check(refused(plane + "brakes 42 abs\n", "line 5: no anti-skid \"abs\""),
          "an anti-skid that is not one of the four");
    check(refused(plane + "brakes 42\n", "line 5: brakes TYRE_PSI ANTI_SKID"),
          "a brakes line without its anti-skid");
    check(refused(plane + "brakes 0 none\n", "line 5: the tyre pressure"),
          "a tyre with no pressure");
    bool none = false;
    try {
        glideslope::sim::find_aircraft(data(), "no_such_aircraft");
    } catch (const CatalogueError&) {
        none = true;
    }
    check(none, "an aircraft the data does not hold is not found");
}

// **A flap limit speed, VFE, is read for each setting, and a flap is held to
// the limit of the least setting at or past it** (`flap-limit`, sim::
// flap_limit_kts): between two settings, the one with more flap; past her
// last, its limit; with her flap in, none. Lines in any order are sorted,
// and a second line for one setting, or a line short of its speed, refused.
GLIDESLOPE_TEST(a_flap_limit_speed_is_read_for_each_setting_and_a_flap_between_two_is_held_to_the_lower) {
    const std::string plane =
        "name A\nmodel m\nclass airliner\nstart 250 0.5\nbrakes 200 fully-modulating\n";
    const CatalogueEntry e = glideslope::sim::parse_catalogue_entry(
        "x", plane + "flap-limit 15 200\nflap-limit 5 250\nflap-limit 40 162\n");
    check(e.flap_limits_kts ==
              std::vector<std::pair<double, double>>{{5.0, 250.0}, {15.0, 200.0}, {40.0, 162.0}},
          "three settings read, least flap first");
    check(glideslope::sim::parse_catalogue_entry("x", plane).flap_limits_kts.empty(),
          "a file with none gives none");
    const auto limit = [&](double deg) {
        return glideslope::sim::flap_limit_kts(e.flap_limits_kts, deg);
    };
    check(!limit(0.0) && !limit(0.5), "flap in, within half a degree, has no limit");
    check(limit(0.6) == 250.0 && limit(5.0) == 250.0 && limit(5.4) == 250.0,
          "up to 5 degrees and half a degree past, flaps 5's 250 kt");
    check(limit(5.6) == 200.0 && limit(15.0) == 200.0,
          "running between 5 and 15, flaps 15's 200 kt");
    check(limit(15.6) == 162.0 && limit(45.0) == 162.0, "past 15, and past her last, 162 kt");
    check(refused(plane + "flap-limit 5 250\nflap-limit 5 240\n",
                  "line 7: a second flap-limit for 5 degrees"),
          "a second limit for one setting");
    check(refused(plane + "flap-limit 5\n", "line 6: flap-limit DEG KCAS"),
          "a flap-limit line without its speed");
    check(refused(plane + "flap-limit 0 250\n", "line 6: the flap"), "a limit for flap in");
}

// **Every aircraft says what kind of flying it is for, and the roster agrees
// with `REQUIREMENTS.md`'s own table.** A lesson is written against a class -
// a circuit in a Cub and a circuit in a 747 are not the same lesson - so the
// class has to be data rather than prose, and the prose has to go on
// agreeing with it.
GLIDESLOPE_TEST(every_aircraft_says_which_class_it_is_and_the_requirements_agree) {
    const std::filesystem::path data = GLIDESLOPE_TEST_DATA_DIR;
    const auto roster = glideslope::sim::read_catalogue(data.parent_path());
    check(roster.size() == 16, "sixteen aircraft, not " + std::to_string(roster.size()));

    // The seven names, and nothing else, round-trip through the pair that
    // reads and writes them. All 7 walked and counted.
    const std::vector<std::string> seven = {
        "light-aircraft", "seaplane", "second-world-war", "business-jet",
        "airliner",       "fighter",  "bomber"};
    check(seven.size() == glideslope::sim::aircraft_class_count,
          "seven classes, and the header says " +
              std::to_string(glideslope::sim::aircraft_class_count));
    std::size_t walked = 0;
    for (const std::string& name : seven) {
        const auto of = glideslope::sim::class_from_name(name);
        check(of.has_value(), name + " is a class");
        check(glideslope::sim::name_of(*of) == name, name + " reads back as itself");
        ++walked;
    }
    check(walked == 7, "every class was walked");
    check(!glideslope::sim::class_from_name("glider").has_value(),
          "and a name that is not one of the seven is refused");
    check(!glideslope::sim::class_from_name("").has_value(), "as is nothing");

    // **The table in REQUIREMENTS.md, read and compared.** It names each
    // class against the aircraft in it; every aircraft in the roster must
    // appear in the row its own file claims.
    const std::filesystem::path doc =
        std::filesystem::path(GLIDESLOPE_TEST_PROJECT_DIR) / "docs" / "REQUIREMENTS.md";
    std::ifstream in(doc);
    check(in.good(), "docs/REQUIREMENTS.md is there");
    const std::string text((std::istreambuf_iterator<char>(in)),
                           std::istreambuf_iterator<char>());

    // What the document calls each class, against what a file calls it.
    const std::vector<std::pair<std::string, std::string>> rows = {
        {"light-aircraft", "| Light aircraft |"},
        {"seaplane", "| Seaplane |"},
        {"second-world-war", "| Second World War |"},
        {"business-jet", "| Business jet |"},
        {"airliner", "| Airliners |"},
        {"fighter", "| Fighter"},
        {"bomber", "| Bomber |"},
    };
    std::size_t said = 0;
    for (const auto& [name, heading] : rows) {
        check(text.find(heading) != std::string::npos,
              "REQUIREMENTS.md still has a row for " + name);
        ++said;
    }
    check(said == 7, "a row was looked for for every class");

    // Each aircraft named in the document's table, in the row its file
    // claims. The names are the document's, which are not the file ids.
    const std::vector<std::pair<std::string, std::string>> named = {
        {"j3cub", "Piper J-3 Cub"},      {"c172p", "Cessna 172P"},
        {"pa28", "Piper PA-28"},         {"c182", "Cessna 182"},
        {"short_s23", "Short S.23"},     {"mosquito-fb6", "Mosquito"},
        {"learjet35a", "Learjet 35A"},   {"a320", "Airbus A320"},
        {"737-300", "Boeing 737"},       {"747-400", "747"},
        {"787-8", "787-8"},              {"a380", "Airbus A380"},
        {"f15c", "F-15 Eagle"},          {"f22", "F-22 Raptor"},
        {"f35b", "F-35B Lightning II"},  {"b2", "B-2 Spirit"},
    };
    check(named.size() == 16, "every aircraft has a name in the table");
    std::size_t checked = 0;
    for (const auto& [id, in_doc] : named) {
        const auto it = std::find_if(roster.begin(), roster.end(),
                                     [&](const auto& e) { return e.id == id; });
        check(it != roster.end(), id + " is in the roster");
        check(text.find(in_doc) != std::string::npos,
              "REQUIREMENTS.md still names " + in_doc);
        // The row it is named in must be the row its file claims. Find the
        // line holding the aircraft, and check it begins with that class.
        const std::size_t at = text.find(in_doc);
        const std::size_t line_from = text.rfind('\n', at) + 1;
        const std::string line = text.substr(line_from, text.find('\n', at) - line_from);
        const std::string want =
            std::string(glideslope::sim::name_of(it->aircraft_class));
        bool right = false;
        for (const auto& [name, heading] : rows) {
            if (line.rfind(heading, 0) == 0) {
                right = name == want;
                break;
            }
        }
        check(right, id + " says it is a " + want +
                         ", and REQUIREMENTS.md names it on the line: " + line);
        ++checked;
    }
    check(checked == 16, "all sixteen were held to the table");
}

// **An id from the wire names an aircraft in the catalogue, or none.** A
// server's `AIRCRAFT` message gives the id a client loads a model by, and an
// id joined to a path as it stood would open whatever it was told to. Every
// aircraft's own id is known; ids that climb out of the data, or name nothing,
// are not - each case counted.
GLIDESLOPE_TEST(an_aircraft_named_from_the_wire_is_one_in_the_catalogue_or_none) {
    const auto roster = glideslope::sim::read_catalogue(data());
    std::size_t known = 0;
    for (const auto& e : roster) {
        const auto found = glideslope::sim::known_aircraft(data(), e.id);
        check(found.has_value() && found->id == e.id && found->model == e.model,
              e.id + " is known, with its own model");
        ++known;
    }
    check(known == roster.size() && known == 16, "all sixteen are known");
    const std::vector<std::string> strangers = {
        "", "../../../etc/passwd", "../jsbsim/aircraft/c172p/c172p", "c172p/../f15c",
        "/etc/passwd", "C172P", "c172p ", "no-such-aircraft"};
    for (const std::string& id : strangers) {
        check(!glideslope::sim::known_aircraft(data(), id).has_value(),
              "\"" + id + "\" names no aircraft");
    }
    check(strangers.size() == 8, "eight strangers tried");
}

// **An aircraft says its gear retracts where its model has retracting gear,
// and nowhere else** - every one in the catalogue, against its model's own
// file. JSBSim has a gear command for fixed gear too, and a HUD that asked
// for that showed a Cessna's gear as down and able to come up.
GLIDESLOPE_TEST(an_aircraft_says_its_gear_retracts_only_where_its_model_has_it) {
    const auto roster = glideslope::sim::read_catalogue(data());
    std::size_t retracting = 0;
    std::size_t fixed = 0;
    for (const auto& e : roster) {
        std::ifstream in(data() / "jsbsim" / "aircraft" / e.model / (e.model + ".xml"),
                         std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)),
                               std::istreambuf_iterator<char>());
        // Written `<retractable>1</retractable>`, or with spaces inside.
        static const std::regex retractable(R"(<retractable>\s*1\s*</retractable>)");
        const bool in_its_file = std::regex_search(text, retractable);
        const glideslope::sim::Aircraft aircraft(data() / "jsbsim", e.model);
        check(aircraft.gear_retracts() == in_its_file,
              e.id + (in_its_file ? " has retracting gear" : " has fixed gear"));
        if (in_its_file) {
            ++retracting;
        } else {
            ++fixed;
        }
    }
    check(retracting + fixed == roster.size() && roster.size() == 16,
          "all sixteen were asked: " + std::to_string(retracting) + " retracting and " +
              std::to_string(fixed) + " fixed");
}

// **Every aircraft with speedbrakes slows on its lever, and every other
// ignores it** - every one in the catalogue, against its flight model. Each
// is flown twice for ten seconds from its catalogue start at 5,000 ft, its
// gear up, held level by a test pilot (sim/test_pilot.hpp) on the throttle it
// starts with: once with the lever stowed and once fully out, which every
// model's surfaces reach in two seconds. Held level, because an airliner's
// spoilers dump lift as well as adding drag: left alone she sinks and gathers
// speed, and the Learjet, whose spoilers take 0.15 of lift and add only 80% of
// her zero-lift drag, gained energy so. One whose catalogue says
// `speedbrakes` must then be at least 2 knots slower with them out - the
// 747-400 is the least, at 3.1, and the B-2A the most, at 30 - and one whose
// catalogue says nothing must fly exactly the same flight both times, to the
// last bit of its state. So the catalogue, which the HUD and a state update
// read to show the lever only where there is one, is held to the flight
// model in both directions.
GLIDESLOPE_TEST(every_aircraft_with_speedbrakes_slows_on_its_lever_held_level_and_every_other_ignores_it) {
    const auto roster = glideslope::sim::read_catalogue(data());
    struct Flown {
        glideslope::sim::AircraftState state;
        bool told = false; // the aircraft says what the catalogue says
    };
    const auto fly = [&](const CatalogueEntry& e, double lever) {
        glideslope::sim::Aircraft aircraft(data() / "jsbsim", e.model);
        glideslope::sim::InitialConditions ic;
        ic.latitude_deg = -33.9;
        ic.longitude_deg = 151.2;
        ic.altitude_ft = 5000.0;
        ic.airspeed_kts = e.start_airspeed_kts;
        ic.engine_running = true;
        ic.gear = 0.0;
        aircraft.initialize(ic);
        glideslope::sim::TestPilot pilot(aircraft);
        glideslope::sim::Controls c;
        c.throttle = e.start_throttle;
        c.gear = 0.0;
        c.speedbrake = lever;
        for (int i = 0; i < 10 * steps_per_second; ++i) {
            c.elevator = pilot.pitch_to(pilot.pitch_for_altitude(5000.0));
            c.aileron = pilot.roll_to(0.0);
            c.rudder = pilot.coordinate();
            aircraft.set_controls(c);
            aircraft.step();
        }
        return Flown{aircraft.state(), aircraft.speedbrakes() == e.speedbrakes};
    };
    std::size_t with = 0;
    std::size_t without = 0;
    std::vector<std::string> wrong;
    for (const CatalogueEntry& e : roster) {
        const Flown stowed = fly(e, 0.0);
        const Flown out = fly(e, 1.0);
        const double slower_kts = stowed.state.airspeed_kts - out.state.airspeed_kts;
        std::printf("  %-13s %-11s %6.1f kt stowed, %6.1f out: %+6.2f kt; %+5.0f ft\n",
                    e.id.c_str(), e.speedbrakes ? "speedbrakes" : "none",
                    stowed.state.airspeed_kts, out.state.airspeed_kts, -slower_kts,
                    out.state.altitude_ft - stowed.state.altitude_ft);
        if (!stowed.told || !out.told) {
            wrong.push_back(e.id + ": the aircraft does not say what its catalogue says");
        }
        if (e.speedbrakes) {
            if (!(slower_kts >= 2.0)) {
                wrong.push_back(e.id + " has speedbrakes, and with them out is " +
                                std::to_string(slower_kts) +
                                " kt slower after ten seconds, not 2 or more");
            }
            ++with;
        } else {
            if (!(stowed.state == out.state)) {
                wrong.push_back(e.id + " has no speedbrakes, and the lever changed its flight");
            }
            ++without;
        }
    }
    for (const std::string& w : wrong) {
        std::printf("  %s\n", w.c_str());
    }
    check(wrong.empty(), std::to_string(wrong.size()) + " aircraft are not as the catalogue says");
    check(with + without == roster.size() && roster.size() == 16,
          "all sixteen were flown: " + std::to_string(with) + " with speedbrakes and " +
              std::to_string(without) + " without");
}

// **The F-15C's speedbrake does not deploy past 15 degrees of alpha**, as the
// 1988 F-15 aerobase has it (AFIT/GAE/ENY/90D-16, page 81; tools/make_f15c.py).
// She is flown at 300 knots at 5,000 ft by a test pilot, the lever fully out
// throughout: held level for five seconds, under the limit, the surface runs
// out; then pulled with the stick fully back until she has been past the
// limit for three seconds - longer than the surface's two to run in - it is
// in, with the lever still out. Both sides of the limit are built, and the
// alpha each is flown at checked.
GLIDESLOPE_TEST(the_f15cs_speedbrake_stays_in_past_fifteen_degrees_of_alpha_with_the_lever_out) {
    const CatalogueEntry e = glideslope::sim::find_aircraft(data(), "f15c");
    const auto fly = [&](bool pulled) {
        glideslope::sim::Aircraft aircraft(data() / "jsbsim", e.model);
        glideslope::sim::InitialConditions ic;
        ic.latitude_deg = -33.9;
        ic.longitude_deg = 151.2;
        ic.altitude_ft = 5000.0;
        ic.airspeed_kts = 300.0;
        ic.engine_running = true;
        ic.gear = 0.0;
        aircraft.initialize(ic);
        glideslope::sim::TestPilot pilot(aircraft);
        glideslope::sim::Controls c;
        c.throttle = e.start_throttle;
        c.gear = 0.0;
        c.speedbrake = 1.0;
        for (int i = 0; i < 5 * steps_per_second; ++i) {
            c.elevator = pilot.pitch_to(pilot.pitch_for_altitude(5000.0));
            c.aileron = pilot.roll_to(0.0);
            c.rudder = pilot.coordinate();
            aircraft.set_controls(c);
            aircraft.step();
        }
        // Past the limit for three seconds on end, or ten seconds pulling.
        int past = 0;
        for (int i = 0; pulled && past < 3 * steps_per_second && i < 10 * steps_per_second;
             ++i) {
            c.elevator = 1.0;
            c.aileron = pilot.roll_to(0.0);
            c.rudder = pilot.coordinate();
            aircraft.set_controls(c);
            aircraft.step();
            past = aircraft.property("aero/alpha-deg") > 15.0 ? past + 1 : 0;
        }
        const double alpha = aircraft.property("aero/alpha-deg");
        const double out = aircraft.property("fcs/speedbrake-pos-norm");
        std::printf("  %s: alpha %.1f, speedbrake %.2f out with the lever at %.2f\n",
                    pulled ? "pulled" : "level", alpha, out,
                    aircraft.property("fcs/speedbrake-cmd-norm"));
        return std::pair{alpha, out};
    };
    const auto [level_alpha, level_out] = fly(false);
    check(level_alpha < 15.0, "level at 300 kt she flies under 15 degrees of alpha");
    check(level_out > 0.99, "and her speedbrake is out");
    const auto [pulled_alpha, pulled_out] = fly(true);
    check(pulled_alpha > 15.0, "pulled, she has been past 15 degrees of alpha three seconds");
    check(pulled_out < 0.01, "and her speedbrake is in, the lever still out");
}

// **Every aircraft knows the angles of attack and sideslip its aerodynamics'
// tables hold** (Aircraft::alpha_range_rad, beta_range_rad), read from its
// model: finite, and holding level flight's - 0 to 10 degrees of alpha and
// either side of no sideslip - for all sixteen. A trial stops a flight past
// them (sim/orbit_trial.hpp). A model with no table keyed on sideslip has no
// bound on it, and is named.
GLIDESLOPE_TEST(every_aircraft_knows_the_alpha_and_sideslip_its_tables_hold) {
    const std::vector<std::string> no_sideslip_table = {
        "a380", "b2", "f15c", "f35b", "learjet35a", "mosquito-fb6", "pa28", "short_s23"};
    const auto roster = glideslope::sim::read_catalogue(data());
    std::size_t read = 0;
    std::size_t unbounded = 0;
    std::string failures;
    constexpr double deg = 180.0 / std::numbers::pi;
    for (const CatalogueEntry& e : roster) {
        const glideslope::sim::Aircraft aircraft(data() / "jsbsim", e.model);
        const auto [alpha_low, alpha_high] = aircraft.alpha_range_rad();
        const auto [beta_low, beta_high] = aircraft.beta_range_rad();
        std::printf("  %-13s alpha %7.1f to %6.1f, sideslip %7.1f to %6.1f degrees\n",
                    e.id.c_str(), alpha_low * deg, alpha_high * deg, beta_low * deg,
                    beta_high * deg);
        if (!(std::isfinite(alpha_low) && std::isfinite(alpha_high) && alpha_low <= 0.0 &&
              alpha_high >= 10.0 / deg)) {
            failures += "\n  " + e.id + "'s alpha tables do not hold 0 to 10 degrees";
        }
        if (std::find(no_sideslip_table.begin(), no_sideslip_table.end(), e.id) !=
            no_sideslip_table.end()) {
            if (!(std::isinf(beta_low) && std::isinf(beta_high))) {
                failures += "\n  " + e.id + " is named without a sideslip table and has one";
            }
            ++unbounded;
        } else {
            if (!(std::isfinite(beta_low) && std::isfinite(beta_high) && beta_low < 0.0 &&
                  beta_high > 0.0)) {
                failures += "\n  " + e.id + "'s sideslip tables do not hold either side of none";
            }
        }
        ++read;
    }
    check(failures.empty(), "each as stated:" + failures);
    check(read == roster.size() && read == 16 && unbounded == no_sideslip_table.size(),
          "all sixteen read, and each named without a sideslip table is one");
}

// **A trial stops a flight that leaves its tables, and judges it not held**:
// the S.23 at 65 kt in calm air, at 3,000 ft on the autopilot, below her
// stall, departs, her alpha past the -16 to 90 degrees her tables hold (her
// sideslip, which no table bounds, reaching 43). Until 2026-11-04 it was the F-22A at 120 kt with her gear
// down; since her alpha limit with her gear down (tools/make_f22.py) she
// holds every speed from 100 kt up, gear up or down, and no longer leaves
// them. Of every aircraft at half, 0.7 and 0.85 of her start speed, gear
// down, only the S.23 at 65 and the A320 at 125 left their tables; the
// S.23's is a stall, the A320's an edge. Flown on, MSVC's debug JSBSim
// asserted in a table lookup (CI run 37609045925); stopped there, nothing is
// looked up past them, and the test sees the flight end short of its two
// minutes. (Until 2026-11-04 it checked her sideslip at most 90 degrees,
// which JSBSim's sideslip never passes.)
GLIDESLOPE_TEST(a_trial_stops_a_flight_whose_alpha_or_sideslip_leaves_its_tables_and_judges_it_not_held) {
    const CatalogueEntry e = glideslope::sim::find_aircraft(data(), "short_s23");
    const glideslope::sim::CrosswindFlown f =
        glideslope::sim::fly_heading_in_crosswind(data(), e, 65.0, false, 30.0);
    std::printf("  short_s23 at 65 kt in calm air: left its tables %s after %.2f s of 120, "
                "sideslip at most %.1f\n",
                f.left_tables ? "yes" : "no", f.flown_s, f.most_sideslip_ever_deg);
    check(f.left_tables, "she left her tables");
    check(f.flown_s > 0.0 && f.flown_s < 120.0,
          "and the flight was stopped there, no step flown past them");
    check(!f.held(), "and it is not held");
}

// **The F-22A held at 130 kt on the autopilot, her gear down, keeps inside
// her tables**, sideslip 0.0 (2026-11-04). **Her alpha limit decides this
// now, not the autopilot**: past 17 degrees with her gear down her flight
// controls push her nose down (tools/make_f22.py), and at 130 kt that holds
// her whatever the autopilot asks. So this test no longer catches an
// autopilot regression at slow speed, which it was written for; it pins the
// limit holding her there. **Until 2026-11-04 it pinned the autopilot's
// edge** (named `..._departs`): without the limit, gear down, she left her
// tables at 125, 127, 129 and 130 kt and held at 131, 133 and 135 (2026-10-10
// and 2026-10-13, PROJECT_STATUS). **Seen to turn**: without the limit, as
// main flew her before 2026-11-04, she left them and the old check passed;
// with the limit the old check failed, "she left her tables at 130 kt".
GLIDESLOPE_TEST(the_f22a_held_at_130_kt_on_the_autopilot_with_her_gear_down_keeps_inside_her_tables) {
    const CatalogueEntry e = glideslope::sim::find_aircraft(data(), "f22");
    const glideslope::sim::CrosswindFlown f =
        glideslope::sim::fly_heading_in_crosswind(data(), e, 130.0, false, 30.0,
                                                  glideslope::sim::TrialConfiguration::gear_down());
    std::printf("  f22 at 130 kt in calm air, gear down: left its tables %s, sideslip at most %.1f\n",
                f.left_tables ? "yes" : "no", f.most_sideslip_ever_deg);
    check(!f.left_tables, "she kept inside her tables at 130 kt");
}

// **Every aircraft trimmed in a calm METAR away from the standard atmosphere
// holds her heading and track as in no weather**: started in the air,
// trimmed wings and all, and held on what her trim found
// (sim::held_until_moved) for twenty seconds - once in no weather, once in
// still air of 30 degrees and 1030 hPa (sim::SteadyWeather) - her heading
// and track move alike, within half a degree. And in that air with 15 kt
// across her, she starts at the airspeed she was given, within half a
// knot, and her heading moves as in no weather, within half a degree: the
// wind carries her, it does not turn her. Until 2026-11-12 the weather
// reached her only on her first step, after her trim in JSBSim's standard
// air: a C182 left alone on final in a calm METAR of 20 degrees and 1015
// hPa was 6 degrees off her heading thirty seconds on. The S.23 is left
// out: she is started on the water here in no other case.
GLIDESLOPE_TEST(every_aircraft_trimmed_in_a_calm_metar_away_from_the_standard_atmosphere_holds_her_heading_and_track_as_in_no_weather) {
    const std::vector<CatalogueEntry> catalogue = glideslope::sim::read_catalogue(data());
    glideslope::sim::Conditions warm;
    warm.temperature_offset_c = 15.0;
    warm.sea_level_pressure_hpa = 1030.0;
    const auto weather = std::make_shared<glideslope::sim::SteadyWeather>(warm);
    // 15 kt from her right, as she heads north: the air moving west.
    glideslope::sim::Conditions windy = warm;
    windy.wind_east_mps = -15.0 * 0.514444;
    const auto wind = std::make_shared<glideslope::sim::SteadyWeather>(windy);
    double started_kts = 0.0;
    // Heading and track moved in twenty seconds, degrees.
    const auto flown = [&](const CatalogueEntry& e,
                           const std::shared_ptr<glideslope::sim::SteadyWeather>& in) {
        auto a = std::make_unique<glideslope::sim::Aircraft>(data() / "jsbsim", e.model);
        if (in) {
            a->set_weather(in);
        }
        glideslope::sim::InitialConditions ic;
        ic.latitude_deg = -33.9;
        ic.longitude_deg = 151.2;
        ic.altitude_ft = 3000.0;
        ic.airspeed_kts = e.start_airspeed_kts;
        ic.engine_running = true;
        ic.gear = 0.0;
        ic.trim = true;
        ic.trim_lateral = true;
        a->initialize(ic);
        const glideslope::sim::Controls held = glideslope::sim::held_until_moved(*a);
        const auto was = a->state();
        a->set_controls(held);
        a->step();
        started_kts = a->state().airspeed_kts;
        for (int i = 1; i < 20 * steps_per_second; ++i) {
            a->set_controls(held);
            a->step();
        }
        const auto now = a->state();
        double heading = now.heading_deg - was.heading_deg;
        heading -= 360.0 * std::round(heading / 360.0);
        const double north = now.latitude_deg - was.latitude_deg;
        const double east = (now.longitude_deg - was.longitude_deg) *
                            std::cos(was.latitude_deg * std::numbers::pi / 180.0);
        double track = std::atan2(east, north) * 180.0 / std::numbers::pi - was.heading_deg;
        track -= 360.0 * std::round(track / 360.0);
        return std::pair{heading, track};
    };
    std::size_t walked = 0;
    std::string failed;
    double worst = 0.0;
    for (const CatalogueEntry& e : catalogue) {
        if (e.seaplane) {
            continue;
        }
        const auto [h0, t0] = flown(e, nullptr);
        const auto [h1, t1] = flown(e, weather);
        const auto [h2, t2] = flown(e, wind);
        const double windy_kts = started_kts;
        const double off = std::max({std::abs(h1 - h0), std::abs(t1 - t0), std::abs(h2 - h0)});
        worst = std::max(worst, off);
        std::printf("  %-14s heading %+6.2f and track %+6.2f in no weather, %+6.2f and %+6.2f "
                    "in 30 degrees, 1030 hPa; in 15 kt across heading %+6.2f, started at %.1f "
                    "of %.1f kt\n",
                    e.id.c_str(), h0, t0, h1, t1, h2, windy_kts, e.start_airspeed_kts);
        if (off > 0.5 || std::abs(windy_kts - e.start_airspeed_kts) > 0.5) {
            failed += " " + e.id;
        }
        ++walked;
    }
    std::printf("  %zu aircraft walked of %zu (the S.23 left out); the most apart %.2f degrees\n",
                walked, catalogue.size(), worst);
    check(walked + 1 == catalogue.size(), "every landplane walked: " + std::to_string(walked));
    check(failed.empty(), "heading and track as in no weather, within half a degree, and her "
                          "airspeed in wind as she was given it, within half a knot:" + failed);
}

// **Weather given after a start in the air is refused her next step**: she
// is trimmed in her weather and started moving with its wind
// (sim::Aircraft::initialize), so weather given her after that and before
// her first step would have her fly a trim made in standard still air. Her
// step refuses it, unless she was started again in it; weather given after
// her first step, or after a start on the ground, is taken. Each of the
// five cases is built here, not hoped for.
GLIDESLOPE_TEST(an_aircraft_given_her_weather_after_she_is_started_in_the_air_is_refused_her_next_step) {
    glideslope::sim::Conditions windy;
    windy.wind_east_mps = 5.0;
    windy.temperature_offset_c = 10.0;
    const auto weather = std::make_shared<glideslope::sim::SteadyWeather>(windy);
    glideslope::sim::InitialConditions in_the_air;
    in_the_air.latitude_deg = -33.9;
    in_the_air.longitude_deg = 151.2;
    in_the_air.altitude_ft = 3000.0;
    in_the_air.airspeed_kts = 100.0;
    in_the_air.engine_running = true;
    // Whether her first step is refused, given the weather as `order` says.
    const auto refused = [&](const std::string& order) {
        glideslope::sim::Aircraft a(data() / "jsbsim", "c172p");
        glideslope::sim::InitialConditions ic = in_the_air;
        if (order == "on the ground, then weather") {
            ic.altitude_ft = 0.0;
            ic.airspeed_kts = 0.0;
            ic.gear = 1.0;
        }
        if (order == "weather, then start") {
            a.set_weather(weather);
        }
        a.initialize(ic);
        if (order == "start, then weather" || order == "on the ground, then weather") {
            a.set_weather(weather);
        }
        if (order == "start, weather, start again") {
            a.set_weather(weather);
            a.initialize(ic);
        }
        if (order == "start, a step, then weather") {
            a.step();
            a.set_weather(weather);
        }
        try {
            a.step();
        } catch (const std::logic_error& e) {
            std::printf("  %-28s refused: %s\n", order.c_str(), e.what());
            return true;
        }
        std::printf("  %-28s taken\n", order.c_str());
        return false;
    };
    check(refused("start, then weather"), "weather after a start in the air is refused");
    check(!refused("weather, then start"), "weather before her start is taken");
    check(!refused("start, weather, start again"), "started again in it, it is taken");
    check(!refused("start, a step, then weather"), "after her first step it is a change of air");
    check(!refused("on the ground, then weather"), "after a start at rest on the ground it is taken");
}

// **Every aircraft whose gear retracts keeps it down while a wheel bears her
// weight, whatever her lever says** (`squat-switch`): each stood on flat
// ground, engine running, her lever put up and held up for five seconds -
// her gear stays fully down and nothing but her wheels touches; and then in
// the air at her catalogue start, the same lever brings it up. Every one
// whose model's gear retracts must say `squat-switch`; the space is the
// catalogue's retracting aircraft, eleven, and every one is flown.
GLIDESLOPE_TEST(every_aircraft_whose_gear_retracts_keeps_it_down_on_the_ground_with_its_lever_up) {
    const auto roster = glideslope::sim::read_catalogue(data());
    std::size_t retracting = 0;
    std::size_t held = 0;
    for (const auto& e : roster) {
        glideslope::sim::Aircraft probe(data() / "jsbsim", e.model);
        if (!probe.gear_retracts()) {
            continue;
        }
        ++retracting;
        check(e.squat_switch, e.id + " has retracting gear and says no squat-switch");
        const auto flat = std::make_shared<glideslope::sim::FunctionTerrain>(
            [](double, double) { return 0.0; });
        glideslope::sim::Aircraft standing(data() / "jsbsim", e.model);
        standing.set_terrain(flat);
        glideslope::sim::InitialConditions ic;
        ic.latitude_deg = -33.9461;
        ic.longitude_deg = 151.1772;
        ic.altitude_ft = e.seaplane ? 6.0 : 0.0;
        ic.terrain_elevation_ft = 0.0;
        ic.heading_deg = 70.0;
        ic.airspeed_kts = 0.0;
        ic.engine_running = true;
        ic.gear = 1.0;
        standing.initialize(ic);
        glideslope::sim::Controls lever_up;
        lever_up.gear = 0.0;
        lever_up.left_brake = 1.0;
        lever_up.right_brake = 1.0;
        double least = 1.0;
        for (int i = 0; i < 5 * 120; ++i) {
            standing.set_controls(lever_up);
            standing.step();
            least = std::min(least, standing.property("gear/gear-pos-norm"));
        }
        std::printf("  %-14s on the ground, lever up 5 s: gear at least %.3f\n", e.id.c_str(),
                    least);
        check(least > 0.999, e.id + ": her gear came up on the ground, to " +
                                 std::to_string(least));
        held += least > 0.999 ? 1U : 0U;

        glideslope::sim::Aircraft flying(data() / "jsbsim", e.model);
        flying.set_terrain(flat);
        ic.altitude_ft = 5000.0;
        ic.airspeed_kts = e.start_airspeed_kts;
        flying.initialize(ic);
        glideslope::sim::Controls up;
        up.gear = 0.0;
        up.throttle = e.start_throttle;
        for (int i = 0; i < 20 * 120; ++i) {
            flying.set_controls(up);
            flying.step();
        }
        check(flying.property("gear/gear-pos-norm") < 0.01,
              e.id + ": in the air her lever brings her gear up");
    }
    std::printf("  %zu retracting, %zu held down on the ground\n", retracting, held);
    check(retracting == 11 && held == retracting,
          "every one of the eleven whose gear retracts was stood with its lever up: " +
              std::to_string(held) + " of " + std::to_string(retracting));
}
