#include "harness.hpp"

#include "sim/aircraft.hpp"
#include "sim/catalogue.hpp"
#include "sim/terrain.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <vector>

using glideslope::test::check;

namespace {

constexpr int steps_per_second = 120;
constexpr double seconds_flown = 180.0;

// **The friction an airframe scraping a runway is held by**, as stated in
// tools/ground.py and written into every airframe contact. It is what decides
// how far a wheels-up landing slides, so the distance is checked against it
// rather than against a number picked to fit.
constexpr double scrape_friction = 0.4;
constexpr double gravity_fps2 = 32.174;
constexpr double feet_per_metre = 3.280839895013123;
constexpr double fps_per_knot = 1.6878098571011957;

std::filesystem::path data() {
    return std::filesystem::path(GLIDESLOPE_TEST_DATA_DIR).parent_path();
}

struct Slide {
    bool retracts = false;  // the wheels can be raised at all
    bool stopped = false;
    double lowest_ft = 0.0; // the lowest the centre of gravity got, above ground
    double slid_m = 0.0;
    double seconds = 0.0;
    double from_kts = 0.0;
    bool broke = false;     // the state stopped being a number
};

// **Put down on a runway with the wheels up.** Started just above the ground
// below its approach speed with the gear commanded up and the engines shut
// down, and flown until it stops or until it is plainly through the runway.
//
// **Shut down, not idling**, because a belly landing is made with the engines
// off and because at idle this was not a test of the airframe at all. An F-22
// with its engines idling and nobody at the stick settled on its tail with its
// nose thirteen degrees up, where its wing carried enough of its weight that
// idle thrust matched the friction; it trundled on at 79 knots for as long as
// it was flown, and a start a tenth of a knot different decided whether it
// stopped or not. On Windows the same situation lifted it off again and it
// came down 2,045 ft through the runway. With the engines off, all ten
// aeroplanes that retract come to rest from thirteen starts spread across two
// knots - 130 of 130 - where idling, three of the F-22's did not.
Slide put_down(const glideslope::sim::CatalogueEntry& entry) {
    glideslope::sim::Aircraft aircraft(data() / "jsbsim", entry.model);
    aircraft.set_terrain(std::make_shared<glideslope::sim::FunctionTerrain>(
        [](double, double) { return 0.0; }, [](double, double) { return false; }));

    glideslope::sim::InitialConditions ic;
    ic.latitude_deg = -33.9;
    ic.longitude_deg = 151.2;
    ic.terrain_elevation_ft = 0.0;
    ic.altitude_ft = 8.0;
    ic.heading_deg = 0.0;
    ic.airspeed_kts = 0.6 * entry.start_airspeed_kts;
    ic.engine_running = false;
    ic.gear = 0.0; // up, and this is what the whole test is about
    aircraft.initialize(ic);

    Slide out;
    out.from_kts = ic.airspeed_kts;
    // An aeroplane whose wheels do not retract keeps them wherever they were
    // put: this is the loaded model itself saying so (any contact of it
    // retractable, however its XML spaces the flag), not a list or a text
    // match kept in the test.
    out.retracts = aircraft.gear_retracts();

    const double from_lat = aircraft.state().latitude_deg;
    out.lowest_ft = aircraft.property("position/h-agl-ft");
    glideslope::sim::Controls c;
    c.throttle = 0.0;
    c.gear = 0.0;
    c.mixture = 1.0;
    const int steps = static_cast<int>(seconds_flown * steps_per_second);
    constexpr int still_steps = 2 * steps_per_second;
    int still_for = 0; // steps on end she has been still on the ground
    for (int tick = 0; tick < steps; ++tick) {
        aircraft.set_controls(c);
        aircraft.step();
        // **A NaN ends the run, loudly.** std::min against a NaN keeps the
        // other value, so a state that had stopped being a number was stepped
        // on for the rest of three minutes, looking like an aeroplane still
        // sliding - and JSBSim asserts when it looks a NaN up in a table,
        // which under MSVC's debug runtime waits on a dialog for ever.
        const double agl = aircraft.property("position/h-agl-ft");
        if (!std::isfinite(agl)) {
            out.broke = true;
            break;
        }
        out.lowest_ft = std::min(out.lowest_ft, agl);
        if (out.lowest_ft < -20.0) {
            break; // through the runway, not resting on it
        }
        // **At rest is still, and staying so**: under a foot a second along
        // the ground and up or down, on her airframe or her wheels, for two
        // seconds on end. One moment under a foot a second along the ground
        // was once taken for rest, and the F-35B passed on it as she rolled
        // on to a wing tip, on her way to being thrown 150 ft up.
        const auto touching = aircraft.contact();
        const bool still = std::abs(aircraft.property("velocities/vg-fps")) < 1.0 &&
                           std::abs(aircraft.property("velocities/h-dot-fps")) < 1.0 &&
                           (touching.wheels || touching.airframe);
        still_for = still ? still_for + 1 : 0;
        if (still_for >= still_steps) {
            out.stopped = true;
            out.seconds = static_cast<double>(tick - still_steps) / steps_per_second;
            break;
        }
    }
    out.slid_m = std::abs(aircraft.state().latitude_deg - from_lat) * 111132.0;
    return out;
}

// How far a slide at `scrape_friction` takes to stop from `knots`, in metres.
double stated_distance_m(double knots) {
    const double fps = knots * fps_per_knot;
    return fps * fps / (2.0 * scrape_friction * gravity_fps2) / feet_per_metre;
}

} // namespace

// **Every aircraft landed on a runway with its wheels up comes to rest on its
// airframe, its centre of gravity above the ground, in a distance the stated
// friction gives.** JSBSim gives a retracted wheel no force, so an aeroplane
// whose only contacts are its undercarriage falls straight through the
// runway; what it should come down on is its belly, measured from its own
// visual mesh by tools/ground.py.
//
// **Every aircraft in the catalogue is flown.** Two kinds are held to
// different things, and both are named here rather than left out:
//
//   - The eleven whose wheels retract must rest on their airframe and stop.
//   - The four whose wheels do not retract - the Cessna 172P and 182, the
//     Cub and the Cherokee - have no wheels to raise, so they land on them
//     and free-roll. Nothing brakes them, so they are not asked to stop;
//     they are asked not to go through the runway. (The Mosquito's contacts
//     retract, written `<retractable> 1 </retractable>` with spaces, and a
//     text match once counted her here; the loaded model is asked instead.)
//
// **The flying boat is the one aircraft left out**: the Short S.23 has no
// undercarriage at all, so it has no wheels to put up and a runway is not
// where it lands.
GLIDESLOPE_TEST(every_aircraft_put_down_with_its_wheels_up_rests_on_its_airframe) {
    // **Every aeroplane now has an airframe to rest on.** The F-35A was the
    // last without one - no F-35A flight model carrying the points exists,
    // and FGAddon has no F-35A to measure a mesh from - and it has since
    // become the F-35B, which FGAddon does have. This list is empty so that
    // an aeroplane losing its airframe again cannot pass unnoticed.
    const std::vector<std::string> awaiting_a_model{};

    const auto roster = glideslope::sim::read_catalogue(data());
    check(roster.size() == 16, "the roster is sixteen aircraft, not " +
                                   std::to_string(roster.size()));

    std::size_t retracting = 0, fixed = 0, afloat = 0;
    std::vector<std::string> fell_through, never_stopped, slid_too_far;
    for (const auto& entry : roster) {
        if (entry.seaplane) {
            ++afloat;
            continue;
        }
        const Slide s = put_down(entry);
        const bool through = s.lowest_ft < -5.0;
        const double stated = stated_distance_m(s.from_kts);
        std::printf("  %-14s %-4s %-24s lowest %7.2f ft, slid %6.0f m "
                    "(%.0f m at %.1f friction from %.0f kt)%s\n",
                    entry.id.c_str(), s.retracts ? "up" : "down",
                    through      ? "went through the runway"
                    : s.stopped  ? "came to rest"
                                 : "still moving at 180 s",
                    s.lowest_ft, s.slid_m, stated, scrape_friction, s.from_kts,
                    s.retracts ? "" : "  [wheels do not retract]");
        std::fflush(stdout);

        if (s.broke) {
            fell_through.push_back(entry.id + "'s state stopped being a number");
            ++(s.retracts ? retracting : fixed); // still counted as walked
            continue;
        }
        const bool excused = std::find(awaiting_a_model.begin(), awaiting_a_model.end(),
                                       entry.id) != awaiting_a_model.end();
        if (s.retracts) {
            ++retracting;
            if (through != excused) {
                fell_through.push_back(entry.id + (through ? " goes through the runway"
                                                           : " no longer does, so the"
                                                             " list above is stale"));
            }
            if (!through && !s.stopped) {
                never_stopped.push_back(entry.id);
            }
            // The slide is the stated friction's, within a factor of three:
            // lift carries some of the weight at first, and drag takes some
            // of the speed, so it is not asked to be the textbook figure.
            if (s.stopped && s.slid_m > 3.0 * stated) {
                slid_too_far.push_back(entry.id + " slid " + std::to_string(s.slid_m) +
                                       " m where the stated friction gives " +
                                       std::to_string(stated));
            }
        } else {
            ++fixed;
            if (through) {
                fell_through.push_back(entry.id + " has fixed wheels and still went"
                                                  " through the runway");
            }
        }
    }

    auto report = [](const std::vector<std::string>& bad, const std::string& what) {
        if (!bad.empty()) {
            std::string all;
            for (const std::string& one : bad) {
                all += "\n  " + one;
            }
            glideslope::test::fail(what + ":" + all);
        }
    };
    report(fell_through, "the airframe is not where this test expects it");
    report(never_stopped, "these rest on their airframe but never come to rest");
    report(slid_too_far, "these slid further than the stated friction allows");

    // **The space this walked, stated.** Sixteen aircraft: eleven that retract,
    // four that cannot, and one flying boat.
    check(retracting == 11, "eleven aircraft raise their wheels, not " + std::to_string(retracting));
    check(fixed == 4, "four cannot, not " + std::to_string(fixed));
    check(afloat == 1, "one is a flying boat and was left out, not " + std::to_string(afloat));
    check(retracting + fixed + afloat == roster.size(), "every aircraft was accounted for");
}

namespace {

// **What her gear lever, put down while she rests on her belly, did.**
struct LeverDown {
    bool stopped = false;         // she came to rest on her airframe first
    bool broke = false;           // her state stopped being a number
    double rest_ft = 0.0;         // her centre of gravity's height at rest
    double highest_ft = 0.0;      // and the highest it got with the lever down
    double gear_from = 0.0;       // her gear's position at rest, 0 up
    double gear_most = 0.0;       // and the furthest it came down
    bool left_the_ground = false; // a step with nothing of her touching
    double fastest_kts = 0.0;     // her ground speed with the lever down
    double tilt_deg = 0.0;        // her steepest roll or pitch, at rest and after
    // **And then lifted clear**: her gear's position once she was off the
    // ground, lever still down, and the furthest it came down after.
    double lifted_from = 0.0;
    double lifted_most = 0.0;
};

constexpr double lever_down_seconds = 60.0;

// **Landed gear-up and stopped, and her lever put down.** Built, not slid
// into: a slide from her approach speed is a different flight in every
// aeroplane and on every machine - the F-35B, put down at 8 ft and 108 kt,
// flew off again and tumbled - so she is set down instead, at rest, level,
// her gear up and her engines off, her lowest airframe point half a foot
// above the runway, and left to settle on to her belly. Once she has been
// still on her airframe for two seconds her lever is put down, and she is
// flown a minute with it there - several times the slowest gear's travel. One
// that never comes to rest on her airframe fails.
LeverDown lever_down_on_her_belly(const glideslope::sim::CatalogueEntry& entry) {
    glideslope::sim::Aircraft aircraft(data() / "jsbsim", entry.model);
    aircraft.set_terrain(std::make_shared<glideslope::sim::FunctionTerrain>(
        [](double, double) { return 0.0; }, [](double, double) { return false; }));
    glideslope::sim::InitialConditions ic;
    ic.latitude_deg = -33.9;
    ic.longitude_deg = 151.2;
    ic.airspeed_kts = 0.0;
    ic.engine_running = false;
    ic.gear = 0.0;
    // Hung in the air first, where her centre of gravity can be read: before
    // a start it reads 0.
    ic.altitude_ft = 500.0;
    aircraft.initialize(ic);
    double lowest_in = std::numeric_limits<double>::infinity();
    for (const auto& point : aircraft.contact_points()) {
        if (!point.wheel) {
            lowest_in = std::min(lowest_in, point.z_in);
        }
    }
    ic.altitude_ft = (aircraft.property("inertia/cg-z-in") - lowest_in) / 12.0 + 0.5;
    aircraft.initialize(ic);

    LeverDown out;
    glideslope::sim::Controls c;
    c.throttle = 0.0;
    c.gear = 0.0;
    const auto finite = [&aircraft] {
        const auto s = aircraft.state();
        for (const double v : {s.altitude_ft, s.latitude_deg, s.longitude_deg, s.roll_deg,
                               s.pitch_deg, s.heading_deg, s.u_fps, s.v_fps, s.w_fps,
                               s.p_radps, s.q_radps, s.r_radps,
                               aircraft.property("position/h-agl-ft"),
                               aircraft.property("gear/gear-pos-norm")}) {
            if (!std::isfinite(v)) {
                return false;
            }
        }
        return true;
    };
    constexpr int settle_steps = 30 * steps_per_second;
    // Still: under half a foot a second along the ground and up or down - her
    // airframe contacts are springs, and some rock slowly on them for a while.
    int still_for = 0; // steps she has been still on her airframe
    for (int tick = 0; tick < settle_steps && still_for < 2 * steps_per_second; ++tick) {
        aircraft.set_controls(c);
        aircraft.step();
        if (!finite()) {
            out.broke = true;
            return out;
        }
        const bool still = std::abs(aircraft.property("velocities/vg-fps")) < 0.5 &&
                           std::abs(aircraft.property("velocities/h-dot-fps")) < 0.5 &&
                           aircraft.contact().airframe;
        still_for = still ? still_for + 1 : 0;
    }
    if (still_for < 2 * steps_per_second) {
        return out; // never came to rest on her belly
    }
    out.stopped = true;
    out.rest_ft = aircraft.property("position/h-agl-ft");
    out.highest_ft = out.rest_ft;
    out.gear_from = aircraft.property("gear/gear-pos-norm");
    out.gear_most = out.gear_from;
    const auto tilt = [&aircraft] {
        const auto s = aircraft.state();
        return std::max(std::abs(s.roll_deg), std::abs(s.pitch_deg));
    };
    out.tilt_deg = tilt();

    c.gear = 1.0; // the lever put down
    const int steps = static_cast<int>(lever_down_seconds * steps_per_second);
    for (int tick = 0; tick < steps; ++tick) {
        aircraft.set_controls(c);
        aircraft.step();
        if (!finite()) {
            out.broke = true;
            return out;
        }
        out.highest_ft = std::max(out.highest_ft, aircraft.property("position/h-agl-ft"));
        out.gear_most = std::max(out.gear_most, aircraft.property("gear/gear-pos-norm"));
        out.tilt_deg = std::max(out.tilt_deg, tilt());
        const auto touching = aircraft.contact();
        out.left_the_ground = out.left_the_ground || !(touching.wheels || touching.airframe);
        out.fastest_kts = std::max(
            out.fastest_kts, std::abs(aircraft.property("velocities/vg-fps")) / fps_per_knot);
    }

    // **Lifted clear, her gear follows her lever again.** The jacks a real
    // one is lifted on are stood in for by starting her again 3,000 ft up at
    // her catalogue airspeed, her gear where her belly left it - a test's
    // placing, not anything the product does. Her lever still down, the gear
    // must come all the way down within the minute: a hold that outlived
    // her belly's touch would leave it up for good.
    ic.altitude_ft = 3000.0;
    ic.airspeed_kts = entry.start_airspeed_kts;
    ic.gear = aircraft.property("gear/gear-pos-norm");
    aircraft.initialize(ic);
    out.lifted_from = aircraft.property("gear/gear-pos-norm");
    out.lifted_most = out.lifted_from;
    for (int tick = 0; tick < steps && out.lifted_most < 1.0; ++tick) {
        aircraft.set_controls(c);
        aircraft.step();
        if (!finite()) {
            out.broke = true;
            return out;
        }
        out.lifted_most = std::max(out.lifted_most, aircraft.property("gear/gear-pos-norm"));
    }
    return out;
}

} // namespace

// **Every aeroplane whose gear retracts, at rest on her belly, keeps her gear
// up with her lever down and stays on the ground; lifted clear, her gear comes
// down.** What it was seen red for is her gear coming down and lifting her
// (2 to 33 ft), not a NaN: on flat ground, standing still, none went to NaN.
// That her state stays finite is checked too, on the side. A real gear cannot come down through the ground, and its actuator cannot
// lift the aeroplane on to it: one landed on her belly is lifted on jacks or
// air bags before her gear is lowered. JSBSim counts a retractable wheel only
// once it is out (FGLGear: position above 0.99), and then at full length -
// feet below the runway, with its spring's whole force. The Learjet's
// put-back was thrown to NaN that way (docs/status/2026-11-29-the-put-back-s-
// table-assertion-was-a-gear-let-down-into-the-ground.md). The squat switch
// holds a gear down; this is the gear held up while she rests on her airframe.
//
// **Every aircraft in the catalogue is walked**: those whose model's gear
// retracts are put down and held to it; those whose does not - fixed wheels,
// or the flying boat's none - have no gear to lower, and are counted.
GLIDESLOPE_TEST(every_retracting_aeroplane_resting_on_her_belly_keeps_her_gear_up_with_the_lever_down_and_lowers_it_once_lifted_clear) {
    const auto roster = glideslope::sim::read_catalogue(data());
    check(roster.size() == 16, "the roster is sixteen aircraft, not " +
                                   std::to_string(roster.size()));
    // **Left out, by name: those that cannot rest on their bellies at all**,
    // lever or no lever - their models' airframe contacts, not their gear.
    // Each is its own plan item; this list must go empty with them, and a
    // name on it that rests is reported as stale.
    const std::map<std::string, std::string> cannot_rest{};
    std::size_t retracting = 0, held = 0, left_out = 0;
    std::vector<std::string> fixed, wrong;
    for (const auto& entry : roster) {
        if (!glideslope::sim::Aircraft(data() / "jsbsim", entry.model).gear_retracts()) {
            fixed.push_back(entry.id);
            continue;
        }
        ++retracting;
        const LeverDown d = lever_down_on_her_belly(entry);
        std::printf("  %-14s %-7s rest %6.2f ft, highest %6.2f ft, gear %.3f to %.3f, "
                    "fastest %.2f kt, tilt %.1f deg, lifted %.3f to %.3f%s\n",
                    entry.id.c_str(),
                    d.broke     ? "NaN"
                    : d.stopped ? "stopped"
                                : "moving",
                    d.rest_ft, d.highest_ft, d.gear_from, d.gear_most, d.fastest_kts, d.tilt_deg,
                    d.lifted_from, d.lifted_most, d.left_the_ground ? ", left the ground" : "");
        std::fflush(stdout);
        std::vector<std::string> faults;
        if (d.broke) {
            faults.push_back("went to NaN");
        } else if (!d.stopped) {
            faults.push_back("never came to rest on her belly");
        } else {
            if (d.left_the_ground || d.highest_ft > d.rest_ft + 0.5) {
                faults.push_back("rose " + std::to_string(d.highest_ft - d.rest_ft) +
                                 " ft off her belly");
            }
            if (d.gear_most > d.gear_from + 0.01) {
                faults.push_back("her gear came down through the ground, to " +
                                 std::to_string(d.gear_most));
            }
            // Upright: a belly is under her, not a side or her back.
            if (d.tilt_deg > 30.0) {
                faults.push_back("rolled or pitched " + std::to_string(d.tilt_deg) +
                                 " degrees: not upright on her belly");
            }
            if (d.fastest_kts > 1.0) {
                faults.push_back("moved at " + std::to_string(d.fastest_kts) + " kt");
            }
            if (d.lifted_most < 1.0) {
                faults.push_back("lifted clear, her gear came only to " +
                                 std::to_string(d.lifted_most) + " from " +
                                 std::to_string(d.lifted_from));
            }
        }
        const auto excuse = cannot_rest.find(entry.id);
        if (excuse != cannot_rest.end()) {
            ++left_out;
            std::printf("  %-14s left out: %s\n", entry.id.c_str(), excuse->second.c_str());
            if (faults.empty()) {
                wrong.push_back(entry.id + " now rests on her belly: take her off the list");
            }
            continue;
        }
        // Held: she came to rest on her airframe, counted from what she did.
        if (d.stopped && !d.broke) {
            ++held;
        }
        for (const std::string& fault : faults) {
            wrong.push_back(entry.id + " " + fault);
        }
    }
    std::string all;
    for (const std::string& one : wrong) {
        all += "\n  " + one;
    }
    // **The space walked, stated.** Sixteen aircraft: eleven whose gear
    // retracts - each held to it or left out by name above - and five with
    // none to lower - the C172P, C182, Cub and
    // Cherokee on fixed wheels, and the S.23 flying boat on none.
    std::string named;
    for (const std::string& id : fixed) {
        named += " " + id;
    }
    check(retracting == 11, "eleven aeroplanes' gear retracts, not " +
                                std::to_string(retracting));
    check(fixed.size() == 5, "five have no gear to lower, not:" + named);
    check(left_out == cannot_rest.size() && held == retracting - left_out,
          "every one left out by name and the rest came to rest, not " + std::to_string(held) +
              " at rest and " + std::to_string(left_out) + " left out of " +
              std::to_string(retracting) + ":" + all);
    check(retracting + fixed.size() == roster.size(), "every aircraft was accounted for");
    check(wrong.empty(), "lowered on her belly:" + all);
}

namespace {

// **What she did, set down leaning on one wing tip.**
struct OnATip {
    std::string tip;       // the contact she was leaned on
    double roll_deg = 0.0; // the bank she was set down at
    bool touched = false;  // that tip took her weight at some step
    bool settled = false;  // still, and staying so
    bool broke = false;    // her state stopped being a number
    double rose_ft = 0.0;  // the most her centre of gravity rose above where she started
    double seconds = 0.0;  // until she settled
};

constexpr double tip_seconds = 60.0;

// **Set down leaning on a wing tip.** Built, not flown into: she is started
// still, her gear up if it retracts, her engines off, banked until the
// outermost airframe contact on one side - her wing tip - is level with the
// lowest of everything else she has out, that tip half a foot above the
// runway, and let go. Her weight comes on to the tip first. Each airframe
// contact is a spring and a damper, and at JSBSim's fixed 120 Hz step a
// damping whose c dt / m passes 2 - m the mass a push at that point moves,
// at a wing tip a small part of her, mostly rolling her - reverses the
// point's speed each step instead of taking it off. The F-35B, damped for her
// whole mass at her tips, was thrown 150 ft up from one and went to NaN.
OnATip leaned_on_a_tip(const glideslope::sim::CatalogueEntry& entry, double side) {
    glideslope::sim::Aircraft aircraft(data() / "jsbsim", entry.model);
    aircraft.set_terrain(std::make_shared<glideslope::sim::FunctionTerrain>(
        [](double, double) { return 0.0; }, [](double, double) { return false; }));
    glideslope::sim::InitialConditions ic;
    ic.latitude_deg = -33.9;
    ic.longitude_deg = 151.2;
    ic.airspeed_kts = 0.0;
    ic.engine_running = false;
    ic.gear = 0.0;
    ic.altitude_ft = 500.0; // where her centre of gravity can be read
    aircraft.initialize(ic);
    const double cg_y = aircraft.property("inertia/cg-y-in");
    const double cg_z = aircraft.property("inertia/cg-z-in");
    const bool retracts = aircraft.gear_retracts();

    // What she has out: everything, less her wheels if they are up; y and z
    // from her centre of gravity, inches.
    struct Out {
        double y, z;
        std::size_t unit;
    };
    std::vector<Out> out_points;
    OnATip on;
    const auto points = aircraft.contact_points();
    std::size_t tip = points.size();
    for (std::size_t i = 0; i < points.size(); ++i) {
        const auto& p = points[i];
        if (retracts && p.wheel) {
            continue;
        }
        out_points.push_back({p.y_in - cg_y, p.z_in - cg_z, i});
        if (!p.wheel && (tip == points.size() || p.y_in * side > points[tip].y_in * side)) {
            tip = i;
        }
    }
    if (tip == points.size()) {
        return on;
    }
    on.tip = points[tip].name;
    // Banked, right wing down positive, a point (y, z) is (z cos - y sin)
    // above her centre of gravity. The bank that brings the tip level with
    // the lowest of the rest is the steepest any one of them asks.
    const double ty = points[tip].y_in - cg_y;
    const double tz = points[tip].z_in - cg_z;
    double roll = 0.0;
    for (const Out& p : out_points) {
        if (p.unit != tip && (ty - p.y) * side > 1.0) {
            const double asks = std::atan((tz - p.z) / (ty - p.y));
            roll = side > 0 ? std::max(roll, asks) : std::min(roll, asks);
        }
    }
    on.roll_deg = roll * 180.0 / 3.14159265358979323846;
    double lowest_ft = std::numeric_limits<double>::infinity();
    for (const Out& p : out_points) {
        lowest_ft = std::min(lowest_ft, (p.z * std::cos(roll) - p.y * std::sin(roll)) / 12.0);
    }
    ic.roll_deg = on.roll_deg;
    ic.altitude_ft = 0.5 - lowest_ft;
    aircraft.initialize(ic);
    const double from_ft = aircraft.property("position/h-agl-ft");
    // JSBSim names a BOGEY's properties gear/unit[i] and a STRUCTURE
    // contact's contact/unit[i], i its place among all of them (FGLGear::bind).
    const std::string wow = std::string(points[tip].bogey ? "gear" : "contact") + "/unit[" +
                            std::to_string(tip) + "]/WOW";

    glideslope::sim::Controls c;
    c.throttle = 0.0;
    c.gear = 0.0;
    const int steps = static_cast<int>(tip_seconds * steps_per_second);
    int still_for = 0;
    for (int tick = 0; tick < steps; ++tick) {
        aircraft.set_controls(c);
        aircraft.step();
        const auto s = aircraft.state();
        const double agl = aircraft.property("position/h-agl-ft");
        if (!std::isfinite(agl) || !std::isfinite(s.roll_deg) || !std::isfinite(s.p_radps) ||
            !std::isfinite(s.q_radps) || !std::isfinite(s.r_radps)) {
            on.broke = true;
            return on;
        }
        on.rose_ft = std::max(on.rose_ft, agl - from_ft);
        on.touched = on.touched || aircraft.property(wow) > 0.5;
        // Still: under half a foot a second along the ground and up or down,
        // turning under a degree a second about every axis, and touching.
        const auto touching = aircraft.contact();
        const bool still = std::abs(aircraft.property("velocities/vg-fps")) < 0.5 &&
                           std::abs(aircraft.property("velocities/h-dot-fps")) < 0.5 &&
                           std::abs(s.p_radps) < 0.0175 && std::abs(s.q_radps) < 0.0175 &&
                           std::abs(s.r_radps) < 0.0175 && (touching.wheels || touching.airframe);
        still_for = still ? still_for + 1 : 0;
        if (still_for >= 2 * steps_per_second) {
            on.settled = true;
            on.seconds = static_cast<double>(tick + 1 - still_for) / steps_per_second;
            return on;
        }
    }
    return on;
}

} // namespace

// **Every aircraft set down leaning on either wing tip settles, and is not
// thrown off it.** What it was seen red for is the damping of the airframe
// contacts: sized for her whole mass, at a tip that moves a small part of
// her, it passed what JSBSim's 120 Hz step holds, and she was thrown up or
// her state went to NaN (tools/ground.py, damped_for_the_mass_moved()).
//
// **Every aircraft in the catalogue is walked, on both tips**: sixteen
// aircraft, thirty-two starts - the flying boat among them, on a runway,
// since her tip float on concrete is the same spring and damper.
GLIDESLOPE_TEST(every_aircraft_set_down_leaning_on_either_wing_tip_settles_without_being_thrown_off_it) {
    const auto roster = glideslope::sim::read_catalogue(data());
    check(roster.size() == 16, "the roster is sixteen aircraft, not " +
                                   std::to_string(roster.size()));
    std::size_t walked = 0, settled = 0;
    std::vector<std::string> wrong;
    for (const auto& entry : roster) {
        for (const double side : {-1.0, 1.0}) {
            ++walked;
            const OnATip t = leaned_on_a_tip(entry, side);
            std::printf("  %-14s %-20s bank %6.1f deg  %-8s %-15s rose %6.2f ft, in %5.1f s\n",
                        entry.id.c_str(), t.tip.c_str(), t.roll_deg,
                        t.broke     ? "NaN"
                        : t.settled ? "settled"
                                    : "moving",
                        t.touched ? "touched," : "never touched,", t.rose_ft, t.seconds);
            std::fflush(stdout);
            const std::string who = entry.id + " on " + (t.tip.empty() ? "no tip" : t.tip);
            if (t.tip.empty()) {
                wrong.push_back(entry.id + " has no airframe contact to lean on");
            } else if (t.broke) {
                wrong.push_back(who + ": her state stopped being a number");
            } else {
                if (!t.touched) {
                    wrong.push_back(who + ": the tip never touched, so this tested nothing");
                }
                if (!t.settled) {
                    wrong.push_back(who + ": never settled in " +
                                    std::to_string(static_cast<int>(tip_seconds)) + " s");
                }
                // Thrown: her centre of gravity rising, where settling on a
                // tip only ever lets her down.
                if (t.rose_ft > 1.0) {
                    wrong.push_back(who + ": thrown " + std::to_string(t.rose_ft) + " ft up");
                }
            }
            if (t.settled && !t.broke) {
                ++settled;
            }
        }
    }
    std::string all;
    for (const std::string& one : wrong) {
        all += "\n  " + one;
    }
    // **The space walked, stated**: every aircraft, on both tips.
    check(walked == 2 * roster.size(), "both tips of every aircraft, not " + std::to_string(walked));
    check(settled == walked, std::to_string(settled) + " of " + std::to_string(walked) +
                                 " settled:" + all);
    check(wrong.empty(), "leaning on a tip:" + all);
}
