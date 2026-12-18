#include "sim/figures.hpp"

#include "sim/autopilot.hpp"
#include "sim/catalogue.hpp"
#include "sim/crash.hpp"
#include "sim/fixed_step.hpp"
#include "sim/hover.hpp"
#include "sim/learnt.hpp"
#include "sim/transition.hpp"
#include "sim/terrain.hpp"
#include "sim/weather.hpp"
#include "sim/test_pilot.hpp"

#include <input_output/FGXMLElement.h>
#include <input_output/FGXMLFileRead.h>
#include <simgear/misc/sg_path.hxx>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace glideslope::sim {

namespace {

constexpr double dt = 1.0 / static_cast<double>(steps_per_second);
constexpr double g_fps2 = 32.174;
constexpr double knots_per_mph = 1.0 / 1.150779;

int steps(double seconds) {
    return static_cast<int>(
        std::lround(seconds * static_cast<double>(steps_per_second)));
}

double condition(const FigureSpec& spec, const std::string& key) {
    const auto it = spec.conditions.find(key);
    if (it == spec.conditions.end()) {
        throw std::runtime_error("figure " + spec.name + " needs a " + key +
                                 " attribute");
    }
    return it->second;
}

double condition_or(const FigureSpec& spec, const std::string& key, double otherwise) {
    const auto it = spec.conditions.find(key);
    return it == spec.conditions.end() ? otherwise : it->second;
}

// An aircraft loaded as the figures file says for the figure, and put
// somewhere - on JSBSim's own level ground, or on `terrain` - its gear held
// where the start put it.
struct Flight {
    Aircraft aircraft;
    TestPilot pilot;
    double gear;

    Flight(const std::filesystem::path& root, const PublishedFigures& figures,
           const FigureSpec& spec, const InitialConditions& ic,
           std::shared_ptr<Terrain> terrain = nullptr)
        : aircraft(root, figures.model), pilot(aircraft), gear(ic.gear) {
        const auto it = figures.loadings.find(spec.loading);
        if (it == figures.loadings.end()) {
            throw std::runtime_error("figure " + spec.name + " names no loading " +
                                     spec.loading);
        }
        aircraft.load(it->second.loading);
        if (terrain) {
            aircraft.set_terrain(std::move(terrain));
        }
        aircraft.initialize(ic);
        // A figure measured at a weight, whatever the engines burn.
        aircraft.freeze_fuel(condition_or(spec, "fuel_frozen", 0.0) > 0.0);
        const double weight = aircraft.property("inertia/weight-lbs");
        if (std::abs(weight - it->second.total_lbs) > 1.0) {
            std::ostringstream m;
            m << figures.model << " loaded as its figures file's loading "
              << spec.loading << " says weighs " << weight << " lb, not the "
              << it->second.total_lbs << " lb the file states";
            throw std::runtime_error(m.str());
        }
    }

    void fly(Controls c) {
        c.gear = gear;
        aircraft.set_controls(c);
        aircraft.step();
    }

    double engine(int i, const std::string& what) const {
        return aircraft.property("propulsion/engine[" + std::to_string(i) + "]/" + what);
    }

    double heading_error(double heading_deg) const {
        return std::remainder(heading_deg - aircraft.property("attitude/psi-deg"), 360.0);
    }
};

InitialConditions on_the_runway() {
    InitialConditions ic;
    ic.latitude_deg = -33.9461;
    ic.longitude_deg = 151.1772;
    ic.heading_deg = 70.0;
    return ic;
}

// Open water at the ellipsoid's height - sea level, to JSBSim - everywhere:
// where a flying boat's figures are flown.
std::shared_ptr<Terrain> open_water() {
    return std::make_shared<FunctionTerrain>([](double, double) { return 0.0; },
                                             [](double, double) { return true; });
}

// On open water off Rose Bay, the Empire boats' base at Sydney, its centre of
// gravity six feet above the water, to settle afloat; heading into no wind.
InitialConditions afloat() {
    InitialConditions ic;
    ic.latitude_deg = -33.869;
    ic.longitude_deg = 151.265;
    ic.heading_deg = 0.0;
    ic.altitude_ft = 6.0;
    ic.engine_running = true;
    return ic;
}

// Airborne, over terrain far enough below that it plays no part, with any
// retractable gear up.
InitialConditions airborne(double altitude_ft, double kcas, bool engine_running) {
    InitialConditions ic = on_the_runway();
    ic.altitude_ft = altitude_ft;
    ic.terrain_elevation_ft = std::min(0.0, altitude_ft) - 3000.0;
    ic.airspeed_kts = kcas;
    ic.engine_running = engine_running;
    ic.gear = 0.0;
    return ic;
}

double flaps_command(const PublishedFigures& figures, double flaps_deg) {
    if (flaps_deg == 0.0) {
        return 0.0;
    }
    if (figures.flaps_full_deg <= 0.0) {
        throw std::runtime_error("the figure asks for " + std::to_string(flaps_deg) +
                                 " degrees of flap, and the aircraft has none");
    }
    return flaps_deg / figures.flaps_full_deg;
}

// The standard atmosphere's density ratio at a pressure altitude.
double density_ratio(double altitude_ft) {
    return std::pow(1.0 - 6.8756e-6 * altitude_ft, 4.2559);
}

// The boost gauge: lb/sq in above the standard atmosphere at sea level.
double boost_psi(const Flight& f, int engine) {
    return f.engine(engine, "map-inhg") * 0.4911541 - 14.6959;
}

// A pilot setting power: the throttles to a boost read on one engine's gauge,
// and the propeller lever to an rpm, each by a slow integral, as a hand on the
// levers watching the gauges would. A boost the engine cannot give - above its
// rated boost, or above its full-throttle height - leaves the throttles open.
class Power {
public:
    Power(double boost, double rpm, int engine)
        : boost_(boost), rpm_(rpm), engine_(engine) {}

    void set(const Flight& f, Controls& c) {
        const double boost = boost_psi(f, engine_);
        throttle_ = std::clamp(throttle_ + 0.03 * (boost_ - boost) * dt, 0.0, 1.0);
        if (!lever_held_) {
            lever_ = std::clamp(
                lever_ + 0.001 * (rpm_ - f.engine(engine_, "engine-rpm")) * dt, 0.0, 1.0);
        }
        c.throttle = throttle_;
        c.propeller = lever_;
        if (gear_change_drop_ > 0.0) {
            high_gear_ = high_gear_ || (throttle_ >= 0.999 && boost < boost_ - gear_change_drop_);
            c.supercharger = high_gear_ ? 1.0 : 0.0;
        }
    }

    void aim(double boost) {
        boost_ = boost;
    }

    // The propeller lever held where it is put, not moved to an rpm: a
    // two-pitch airscrew's, fine or coarse, has no rpm to hold.
    void hold_lever(double lever) {
        lever_ = lever;
        lever_held_ = true;
    }

    // A two-speed supercharger climbed in low gear until, the throttles open,
    // the boost has fallen `drop` below what is wanted; then automatic - the
    // Mosquito's Pilot's Notes' "when the maximum obtainable boost has fallen
    // to +7 lb./sq. in., change to AUTO", climbing at +9.
    void change_gear_when_boost_falls(double drop) {
        gear_change_drop_ = drop;
    }

private:
    double boost_;
    double rpm_;
    int engine_;
    double throttle_ = 0.8;
    double lever_ = 1.0;
    bool lever_held_ = false;
    double gear_change_drop_ = 0.0;
    bool high_gear_ = false;
};

// The power a figure names: its boost, and its propeller either at the rpm it
// gives or, for a two-pitch airscrew, its lever where `propeller_lever` puts
// it - 1 fine pitch, 0 coarse.
Power figure_power(const FigureSpec& spec, double boost, int engine) {
    const bool held = spec.conditions.count("propeller_lever") != 0;
    Power power(boost, held ? 0.0 : condition_or(spec, "rpm", 0.0), engine);
    if (held) {
        power.hold_lever(condition(spec, "propeller_lever"));
    }
    return power;
}

// ---------------------------------------------------------------------------
// The flights, one per kind of figure.
// ---------------------------------------------------------------------------

// A flying boat's hull and floats in the water, from JSBSim's hydrodynamics,
// which is 0 once they are clear of it; refused for a model without them.
double in_the_water(const Flight& f) {
    try {
        return f.aircraft.property("hydro/active-norm");
    } catch (const std::out_of_range&) {
        throw std::runtime_error(f.aircraft.figures().model +
                                 " has no hydrodynamics to take off from water with");
    }
}

// Afloat on open water, the flaps set and twenty seconds to settle - it
// floats within four - then the
// throttles opened over the three and a quarter seconds Short's Arthur Gouge
// gives the hydraulic engine controls to reach full throttle, the airscrews in
// fine pitch and the mixture through the gate to take-off boost. The hull is
// held at its running attitude, `running_pitch_deg`, and from `rotate_kcas`
// three degrees higher, until hull and floats are clear of the water. The
// seconds from full throttle, as Gouge times a take-off, if the figure's unit is
// s; the yards run over the water from the throttles' opening, if yd.
double water_takeoff(const std::filesystem::path& root, const PublishedFigures& figures,
                     const FigureSpec& spec) {
    Flight f(root, figures, spec, afloat(), open_water());
    Controls c;
    c.throttle = 0.0;
    c.propeller = 1.0;
    c.mixture = 1.0;
    c.flaps = flaps_command(figures, condition_or(spec, "flaps_deg", 0.0));
    for (int i = 0; i < steps(20); ++i) {
        f.fly(c);
    }
    const double flaps_deg = f.aircraft.property("fcs/flap-pos-deg");
    if (std::abs(flaps_deg - condition_or(spec, "flaps_deg", 0.0)) > 0.5) {
        throw std::runtime_error("the flaps reached " + std::to_string(flaps_deg) +
                                 " degrees");
    }
    const double running = condition(spec, "running_pitch_deg");
    const double rotate = condition(spec, "rotate_kcas");
    constexpr double opening_s = 3.25;
    double yards = 0.0;
    for (int i = 0; i < steps(120); ++i) {
        const double t = i * dt;
        c.throttle = std::min(t / opening_s, 1.0);
        const double kcas = f.aircraft.property("velocities/vc-kts");
        c.elevator = f.pilot.pitch_to(kcas >= rotate ? running + 3.0 : running);
        c.aileron = f.pilot.roll_to(0.0);
        f.fly(c);
        yards += f.aircraft.property("velocities/vg-fps") * dt / 3.0;
        if (t > opening_s && in_the_water(f) <= 0.0) {
            return spec.unit == "yd" ? yards : t - opening_s;
        }
    }
    throw std::runtime_error("still on the water after two minutes");
}

// Afloat on open water, its engines stopped, for twenty seconds; the depth below the
// water of its keel at the main step, `keel_aft_ft` aft of and `keel_below_ft`
// below the hydrodynamic reference point whose height JSBSim's hydrodynamics
// gives, at the attitude it floats at.
double draught(const std::filesystem::path& root, const PublishedFigures& figures,
               const FigureSpec& spec) {
    Flight f(root, figures, spec, afloat(), open_water());
    in_the_water(f);
    for (int e = 0; e < f.aircraft.figures().engines; ++e) {
        f.aircraft.fail_engine(e, false);
    }
    Controls c;
    c.throttle = 0.0;
    for (int i = 0; i < steps(20); ++i) {
        f.fly(c);
    }
    const double pitch = f.aircraft.property("attitude/theta-rad");
    const double roll = f.aircraft.property("attitude/phi-rad");
    const double reference_ft = f.aircraft.property("hydro/height-agl-ft");
    const double keel_ft = reference_ft - condition(spec, "keel_aft_ft") * std::sin(pitch) -
                           condition(spec, "keel_below_ft") * std::cos(pitch) * std::cos(roll);
    return -keel_ft;
}

// **The engine's power at its rated rpm**: full throttle, full rich, flaps up,
// the propeller held at the `rpm` - a constant-speed one by its lever, a fixed
// one by the airspeed, which is moved until the propeller turns at it - and
// the power the engine reports, in horsepower, averaged over the last twenty
// seconds of ninety. Holding a speed, not a height, the aeroplane climbs or
// descends, so the flight is flown again started that much lower or higher,
// until the twenty seconds are about the altitude; the rpm or the height not
// held to within 10 rpm and 300 ft over them is an error, not a figure.
double rated_power(const std::filesystem::path& root, const PublishedFigures& figures,
                   const FigureSpec& spec) {
    const double rpm = condition(spec, "rpm");
    const double altitude = condition_or(spec, "altitude_ft", 0.0);
    double start_ft = altitude;
    double hp = 0.0;
    double turned = 0.0;
    double height = 0.0;
    for (int tries = 0; tries < 4; ++tries) {
        double kcas = condition(spec, "speed_kcas");
        Flight f(root, figures, spec, airborne(start_ft, kcas, true));
        // A boost no engine reaches, so that the throttle is opened fully.
        Power power(100.0, rpm, 0);
        Controls c;
        c.mixture = 1.0;
        const int total = steps(90);
        const int measured = steps(20);
        hp = turned = height = 0.0;
        for (int i = 0; i < total; ++i) {
            power.set(f, c);
            // A fixed propeller turns faster as the aeroplane goes faster.
            kcas = std::clamp(kcas + 0.02 * (rpm - f.engine(0, "engine-rpm")) * dt, 30.0, 250.0);
            c.elevator = f.pilot.pitch_to(f.pilot.pitch_for_speed(kcas));
            c.aileron = f.pilot.roll_to(0.0);
            c.rudder = f.pilot.coordinate();
            f.fly(c);
            if (i >= total - measured) {
                hp += f.engine(0, "power-hp");
                turned += f.engine(0, "engine-rpm");
                height += f.aircraft.property("position/h-sl-ft");
            }
        }
        hp /= measured;
        turned /= measured;
        height /= measured;
        if (std::abs(height - altitude) <= 100.0) {
            break;
        }
        start_ft += altitude - height;
    }
    if (std::abs(turned - rpm) > 10.0 || std::abs(height - altitude) > 300.0) {
        throw std::runtime_error("could not hold " + std::to_string(rpm) + " rpm at " +
                                 std::to_string(altitude) + " ft: " + std::to_string(turned) +
                                 " rpm at " + std::to_string(height) + " ft");
    }
    return hp;
}

// Brakes on, full throttle, mixture leaned in steps of 0.05; the highest RPM any
// mixture reaches after fifteen seconds.
double static_rpm(const std::filesystem::path& root, const PublishedFigures& figures,
                  const FigureSpec& spec) {
    Flight f(root, figures, spec, on_the_runway());
    double best = 0.0;
    for (int m = 20; m >= 11; --m) {
        Controls c;
        c.throttle = 1.0;
        c.mixture = m * 0.05;
        c.left_brake = c.right_brake = 1.0;
        for (int i = 0; i < steps(15); ++i) {
            f.fly(c);
        }
        best = std::max(best, f.aircraft.property("propulsion/engine[0]/engine-rpm"));
    }
    return best;
}

// Flaps set and full throttle against the brakes, then released; the ground
// distance covered until no wheel is on the ground, rotating at the lift-off
// speed.
double takeoff_ground_roll(const std::filesystem::path& root,
                           const PublishedFigures& figures, const FigureSpec& spec) {
    Flight f(root, figures, spec, on_the_runway());
    Controls c;
    c.throttle = 1.0;
    c.flaps = flaps_command(figures, condition(spec, "flaps_deg"));
    c.left_brake = c.right_brake = 1.0;
    for (int i = 0; i < steps(8); ++i) {
        f.fly(c);
    }
    const double flaps_deg = f.aircraft.property("fcs/flap-pos-deg");
    if (std::abs(flaps_deg - condition(spec, "flaps_deg")) > 0.5) {
        throw std::runtime_error("the flaps reached " + std::to_string(flaps_deg) +
                                 " degrees");
    }

    c.left_brake = c.right_brake = 0.0;
    const double lift_off = condition(spec, "lift_off_kcas");
    double ground_ft = 0.0;
    for (int i = 0; i < steps(60); ++i) {
        c.elevator = f.aircraft.property("velocities/vc-kts") >= lift_off ? 0.6 : 0.0;
        f.fly(c);
        ground_ft += f.aircraft.property("velocities/vg-fps") * dt;
        if (f.aircraft.property("gear/wow") < 0.5) {
            return ground_ft;
        }
    }
    throw std::runtime_error("still on the ground after a minute");
}

// Flaps set on the brakes; then the brakes off and the throttles opened to the
// boost over three seconds, steering by rudder and, below 60 knots,
// differential brake - the tail wheel castors, and does not steer. The tail is
// raised from 60 knots to a take-off attitude of a degree nose up, and at the
// lift-off speed the aircraft is rotated to 12 degrees - its attitude sitting
// on its tail - and held there as it climbs away. The ground distance covered
// until it is 50 ft higher than it stood.
double takeoff_distance(const std::filesystem::path& root,
                        const PublishedFigures& figures, const FigureSpec& spec) {
    Flight f(root, figures, spec, on_the_runway());
    const double heading = on_the_runway().heading_deg;
    const double lift_off = condition(spec, "lift_off_kcas");
    const double boost = condition(spec, "boost_psi");
    Power power(0.0, condition(spec, "rpm"), 0);
    Controls c;
    c.flaps = flaps_command(figures, condition(spec, "flaps_deg"));
    c.left_brake = c.right_brake = 1.0;
    for (int i = 0; i < steps(12); ++i) {
        f.fly(c);
    }
    const double standing_ft = f.aircraft.property("position/h-agl-ft");
    double ground_ft = 0.0;
    // On the ground the stick holds an attitude by itself, with no integral
    // to wind up against the wheels; once the aircraft flies, a fresh pilot.
    std::optional<TestPilot> airborne_pilot;
    for (int i = 0; i < steps(90); ++i) {
        power.aim(std::min(i * dt / 3.0, 1.0) * boost);
        power.set(f, c);
        const double kcas = f.aircraft.property("velocities/vc-kts");
        const double theta = f.aircraft.property("attitude/theta-deg");
        const double q_degps = f.aircraft.property("velocities/q-rad_sec") * 57.29578;
        c.rudder = f.pilot.steer_to(heading);
        const double r_degps = f.aircraft.property("velocities/r-rad_sec") * 57.29578;
        const double turn =
            std::clamp(0.1 * f.heading_error(heading) - 0.3 * r_degps, -1.0, 1.0);
        c.left_brake = kcas < 60.0 ? std::max(-turn, 0.0) : 0.0;
        c.right_brake = kcas < 60.0 ? std::max(turn, 0.0) : 0.0;
        if (kcas >= lift_off && !airborne_pilot) {
            airborne_pilot.emplace(f.aircraft);
        }
        if (airborne_pilot) {
            c.elevator = airborne_pilot->pitch_to(12.0);
            c.aileron = airborne_pilot->roll_to(0.0);
        } else {
            const double attitude = kcas >= 60.0 ? 1.0 : theta;
            c.elevator = std::clamp(0.1 * (attitude - theta) - 0.05 * q_degps, -1.0, 1.0);
        }
        f.fly(c);
        ground_ft += f.aircraft.property("velocities/vg-fps") * dt;
        if (f.aircraft.property("position/h-agl-ft") - standing_ft >= 50.0) {
            return ground_ft;
        }
    }
    throw std::runtime_error("not 50 ft up after a minute and a half");
}

// The tendency to swing on the take-off run, as the pilot meets it opening the
// throttles: on the brakes, tail down, the port engine held at the boost and
// the starboard one `lead` below it, and the yawing moment the propellers and
// the air put on the aircraft about the vertical once both have settled.
double swing_moment(const std::filesystem::path& root, const PublishedFigures& figures,
                    const FigureSpec& spec, double lead) {
    Flight f(root, figures, spec, on_the_runway());
    const double boost = condition(spec, "boost_psi");
    Power port(boost, condition(spec, "rpm"), 0);
    Power starboard(boost - lead, condition(spec, "rpm"), 1);
    Controls c;
    c.left_brake = c.right_brake = 1.0;
    for (int i = 0; i < steps(20); ++i) {
        Controls p;
        Controls s;
        port.set(f, p);
        starboard.set(f, s);
        c.throttle = 0.0;
        c.throttle_offset = {p.throttle, s.throttle};
        c.propeller = p.propeller;
        f.fly(c);
    }
    // The body's roll and yaw moments, the nose up at its angle on the ground:
    // about the vertical, positive turning the nose to starboard.
    const double theta = f.aircraft.property("attitude/theta-rad");
    const double roll = f.aircraft.property("moments/l-aero-lbsft") +
                        f.aircraft.property("moments/l-prop-lbsft");
    const double yaw = f.aircraft.property("moments/n-aero-lbsft") +
                       f.aircraft.property("moments/n-prop-lbsft");
    return yaw * std::cos(theta) - roll * std::sin(theta);
}

// How far ahead of the starboard throttle the port one must be, in lb/sq in
// of boost, for the aircraft to have no tendency to swing at the stated boost:
// positive for a swing to port that the port throttle checks. The moment is
// linear in the lead, so two leads find it.
double takeoff_swing(const std::filesystem::path& root, const PublishedFigures& figures,
                     const FigureSpec& spec) {
    constexpr double trial = 2.0;
    const double level = swing_moment(root, figures, spec, 0.0);
    const double led = swing_moment(root, figures, spec, trial);
    if (std::abs(led - level) < 1.0) {
        throw std::runtime_error("the lead made no difference to the swing");
    }
    return -level * trial / (led - level);
}

// Full throttle, holding the climb speed; the average climb rate over
// forty seconds that pass through the altitude - sea level if none is given -
// after thirty to settle. The flaps up and the gear up, unless `flaps_deg`
// and `gear` say otherwise. The engines at the stated boost and rpm, if any; a
// two-speed supercharger held in low gear up to `fs_gear_above_ft`, if stated,
// and automatic above it; the radiator shutters open if `radiators_open`.
double climb_rate(const std::filesystem::path& root, const PublishedFigures& figures,
                  const FigureSpec& spec) {
    const double kcas = condition(spec, "speed_kcas");
    const bool at_altitude = spec.conditions.count("altitude_ft") != 0;
    const double altitude = condition_or(spec, "altitude_ft", 0.0);
    // Started so that, at the published rate, the measurement is centred on
    // the altitude; the Cessna's from 600 ft below sea level.
    const double start =
        at_altitude ? altitude - spec.published * (30.0 + 20.0) / 60.0 : -600.0;
    InitialConditions ic = airborne(start, kcas, true);
    ic.gear = condition_or(spec, "gear", 0.0);
    Flight f(root, figures, spec, ic);
    const bool powered = spec.conditions.count("boost_psi") != 0;
    Power power = figure_power(spec, condition_or(spec, "boost_psi", 0.0), 0);
    const double fs_above = condition_or(spec, "fs_gear_above_ft", 0.0);
    Controls c;
    c.throttle = 1.0;
    c.flaps = flaps_command(figures, condition_or(spec, "flaps_deg", 0.0));
    c.cooling_flaps.fill(condition_or(spec, "radiators_open", 0.0));
    const auto hold = [&] {
        if (powered) {
            power.set(f, c);
        }
        c.supercharger = f.aircraft.property("position/h-sl-ft") > fs_above ? 1.0 : 0.0;
        c.elevator = f.pilot.pitch_to(f.pilot.pitch_for_speed(kcas));
        c.aileron = f.pilot.roll_to(0.0);
        c.rudder = f.pilot.coordinate();
        f.fly(c);
    };
    for (int i = 0; i < steps(30); ++i) {
        hold();
    }
    const double start_ft = f.aircraft.property("position/h-sl-ft");
    for (int i = 0; i < steps(40); ++i) {
        hold();
    }
    return (f.aircraft.property("position/h-sl-ft") - start_ft) / 40.0 * 60.0;
}

// From sea level at the climb speed, climbing as climb_rate does, a two-speed
// supercharger changing gear when its boost has fallen `gear_change_boost_drop`
// below the climbing boost; the minutes taken to reach the altitude.
double time_to_altitude(const std::filesystem::path& root,
                        const PublishedFigures& figures, const FigureSpec& spec) {
    const double kcas = condition(spec, "speed_kcas");
    const double altitude = condition(spec, "altitude_ft");
    Flight f(root, figures, spec, airborne(0.0, kcas, true));
    Power power(condition(spec, "boost_psi"), condition(spec, "rpm"), 0);
    power.change_gear_when_boost_falls(condition(spec, "gear_change_boost_drop"));
    Controls c;
    c.cooling_flaps.fill(condition_or(spec, "radiators_open", 0.0));
    for (int i = 0; i < steps(3600); ++i) {
        power.set(f, c);
        c.elevator = f.pilot.pitch_to(f.pilot.pitch_for_speed(kcas));
        c.aileron = f.pilot.roll_to(0.0);
        c.rudder = f.pilot.coordinate();
        f.fly(c);
        if (f.aircraft.property("position/h-sl-ft") >= altitude) {
            return i * dt / 60.0;
        }
    }
    throw std::runtime_error("not at the altitude after an hour");
}

// The power a figure wants from its engines, as a boost gauge's lb/sq in: its
// boost, or its manifold pressure in inches of mercury, or - given neither -
// full throttle.
double wanted_boost(const FigureSpec& spec) {
    if (spec.conditions.count("boost_psi") != 0) {
        return condition(spec, "boost_psi");
    }
    if (spec.conditions.count("manifold_inhg") != 0) {
        return condition(spec, "manifold_inhg") * 0.4911541 - 14.6959;
    }
    return std::numeric_limits<double>::infinity();
}

// Leans the mixture in steps of 0.05, flying `fly` for eight seconds at each,
// until the power has fallen past its peak, and leaves it at the richest that
// made within half a percent of the most power - best power, as a pilot leans
// by the gauges, and never so lean that the engine stops.
template <class Fly>
void lean_for_best_power(const Flight& f, Controls& c, const Fly& fly) {
    std::vector<std::pair<double, double>> tried;
    double most = 0.0;
    for (int m = 20; m >= 8; --m) {
        c.mixture = m * 0.05;
        for (int i = 0; i < steps(8); ++i) {
            fly();
        }
        double hp = 0.0;
        for (int e = 0; e < f.aircraft.figures().engines; ++e) {
            hp += f.engine(e, "power-hp");
        }
        tried.emplace_back(c.mixture, hp);
        most = std::max(most, hp);
        if (hp < 0.97 * most) {
            break;
        }
    }
    double best = 0.0;
    for (const auto& [mixture, hp] : tried) {
        best = std::max(best, hp);
    }
    for (const auto& [mixture, hp] : tried) {
        if (hp >= 0.995 * best) {
            c.mixture = mixture;
            return;
        }
    }
}

// Level at the altitude, the engines at the figure's power - a boost, a
// manifold pressure or full throttle - and rpm, gear and flaps up, the mixture
// first leaned for best power if `lean` is given; the average true airspeed
// over the last minute of four, in knots if the figure's unit is KTAS and in
// mph, as the Mosquito's trials give it, otherwise.
double level_speed(const std::filesystem::path& root, const PublishedFigures& figures,
                   const FigureSpec& spec) {
    const double altitude = condition(spec, "altitude_ft");
    const bool knots = spec.unit.rfind("KTAS", 0) == 0;
    // Started at the published speed, to settle sooner.
    const double published_kts = knots ? spec.published : spec.published * knots_per_mph;
    Flight f(root, figures, spec,
             airborne(altitude, published_kts * std::sqrt(density_ratio(altitude)), true));
    if (spec.conditions.count("propeller_lever") == 0) {
        condition(spec, "rpm"); // one or the other
    }
    Power power = figure_power(spec, wanted_boost(spec), 0);
    Controls c;
    const auto level = [&] {
        power.set(f, c);
        c.elevator = f.pilot.pitch_to(f.pilot.pitch_for_altitude(altitude));
        c.aileron = f.pilot.roll_to(0.0);
        c.rudder = f.pilot.coordinate();
        f.fly(c);
    };
    if (condition_or(spec, "lean", 0.0) > 0.0) {
        lean_for_best_power(f, c, level);
    }
    double kts_sum = 0.0;
    const int total = steps(240);
    const int measured = steps(60);
    for (int i = 0; i < total; ++i) {
        level();
        if (i >= total - measured) {
            kts_sum += f.aircraft.property("velocities/vtrue-kts");
        }
    }
    const double kts = kts_sum / measured;
    return knots ? kts : kts / knots_per_mph;
}

// Level at the cruise altitude: first full throttle with the mixture leaned in
// steps to find the richest setting giving the most RPM - leaning no further
// once the RPM has fallen 3% below the most, which an engine already at its
// best when full rich, as the Cub's is, does not survive - then the throttle
// holding the cruise RPM; the average true airspeed over the last fifty
// seconds of three minutes at that RPM.
double cruise_speed(const std::filesystem::path& root, const PublishedFigures& figures,
                    const FigureSpec& spec) {
    const double altitude = condition(spec, "altitude_ft");
    const double rpm_target = condition(spec, "rpm");
    Flight f(root, figures, spec, airborne(altitude, 110.0, true));
    Controls c;
    const auto level = [&] {
        c.elevator = f.pilot.pitch_to(f.pilot.pitch_for_altitude(altitude));
        c.aileron = f.pilot.roll_to(0.0);
        c.rudder = f.pilot.coordinate();
        f.fly(c);
    };

    c.throttle = 1.0;
    double best_rpm = 0.0;
    double best_mixture = 1.0;
    for (int m = 20; m >= 10; --m) {
        c.mixture = m * 0.05;
        for (int i = 0; i < steps(8); ++i) {
            level();
        }
        const double rpm = f.aircraft.property("propulsion/engine[0]/engine-rpm");
        if (rpm > best_rpm + 1.0) {
            best_rpm = rpm;
            best_mixture = c.mixture;
        } else if (rpm < 0.97 * best_rpm) {
            break;
        }
    }
    c.mixture = best_mixture;

    double integral = 0.0;
    double ktas_sum = 0.0;
    const int total = steps(180);
    const int measured = steps(50);
    for (int i = 0; i < total; ++i) {
        const double error =
            rpm_target - f.aircraft.property("propulsion/engine[0]/engine-rpm");
        integral = std::clamp(integral + error * dt, -5000.0, 5000.0);
        c.throttle = std::clamp(0.5 + 0.0005 * error + 0.0002 * integral, 0.0, 1.0);
        level();
        if (i >= total - measured) {
            ktas_sum += f.aircraft.property("velocities/vtrue-kts");
        }
    }
    const double rpm = f.aircraft.property("propulsion/engine[0]/engine-rpm");
    if (std::abs(rpm - rpm_target) > 10.0) {
        throw std::runtime_error("could not hold " + std::to_string(rpm_target) +
                                 " RPM; the engine turned " + std::to_string(rpm));
    }
    return ktas_sum / measured;
}

// Engine stopped (mixture cut off, propeller windmilling), flaps up, holding
// the glide speed; ground distance over height lost across three minutes,
// after one to settle.
double glide_ratio(const std::filesystem::path& root, const PublishedFigures& figures,
                   const FigureSpec& spec) {
    const double kcas = condition(spec, "speed_kcas");
    Flight f(root, figures, spec, airborne(6500.0, kcas, false));
    Controls c;
    c.throttle = 0.0;
    c.mixture = 0.0;
    double ground_ft = 0.0;
    double start_ft = 0.0;
    for (int i = 0; i < steps(240); ++i) {
        if (i == steps(60)) {
            start_ft = f.aircraft.property("position/h-sl-ft");
            ground_ft = 0.0;
        }
        c.elevator = f.pilot.pitch_to(f.pilot.pitch_for_speed(kcas));
        c.aileron = f.pilot.roll_to(0.0);
        c.rudder = f.pilot.coordinate();
        f.fly(c);
        ground_ft += f.aircraft.property("velocities/vg-fps") * dt;
    }
    return ground_ft / (start_ft - f.aircraft.property("position/h-sl-ft"));
}

// Power off, wings level, flaps and any retractable gear set; from the entry
// speed - 70 KCAS unless the figure gives one - the target speed falls at one
// knot a second, the handbook's rate for a stall, and the pilot raises the
// nose to follow it until the elevator can raise it no further. The lowest
// calibrated airspeed reached before the stalled aircraft gathers speed again
// - 3 knots above its lowest - so that a dive and zoom after the stall, with
// the stick still held back, are not counted.
//
// **An aeroplane whose lift never breaks** - `clmax="1"` - is measured as 14
// CFR 25.103(b) has it: the calibrated airspeed when the lift coefficient
// is first a maximum in the same deceleration - the lift itself, which is
// what the regulation's load-factor-corrected n W / q S stands for. The F-15C at full aft stick goes on raising its nose and
// sinking, as its manual says, and never gathers speed to mark a lowest.
//
// **An aeroplane whose test pilot cannot fly that deceleration** -
// `steady="1"` - is measured as 14 CFR 1.2 defines VS0, "the stalling speed
// or the minimum steady flight speed in the landing configuration": the
// slowest calibrated airspeed, to a tenth of a knot, at which her trim holds
// her level at 1 g at 5,000 ft, gear and flaps set, at the power that needs.
// From the entry speed down in whole knots, each trimmed afresh, so what one
// speed finds does not hang on the speed before it; then halved to the
// tenth between the last that trimmed and the first that did not. The
// F-22A's: at idle her test pilot's speed loop, against her rate-command
// stick, dives her and swings her speed three knots before her wing is near
// its limit, and the deceleration ends wherever the swing does - by its
// entry speed alone, 128 to 149 knots when first tried (2026-09-23,
// tests/unit/test_lander.cpp) and 131 to 149 from 160 to 280 KCAS on
// 2026-11-02 (docs/status/2026-11-02-the-f22a-s-slowest-steady-flight-measured.md).
double steady_flight_speed(const std::filesystem::path& root, const PublishedFigures& figures,
                           const FigureSpec& spec, double entry) {
    const auto trims_at = [&](double kcas) {
        InitialConditions ic = airborne(5000.0, kcas, true);
        ic.gear = condition_or(spec, "gear", 0.0);
        ic.flaps = flaps_command(figures, condition(spec, "flaps_deg"));
        ic.trim = true;
        Flight f(root, figures, spec, ic);
        return f.aircraft.trimmed();
    };
    if (!trims_at(entry)) {
        throw std::runtime_error("she cannot be trimmed level at her entry speed, " +
                                 std::to_string(entry) + " KCAS");
    }
    double held = entry;
    double fails = 0.0;
    for (double kcas = entry - 1.0; kcas > 0.0; kcas -= 1.0) {
        if (!trims_at(kcas)) {
            fails = kcas;
            break;
        }
        held = kcas;
    }
    if (!(fails > 0.0)) {
        throw std::runtime_error("she was trimmed level at every speed down to nothing");
    }
    while (held - fails > 0.1 + 1e-9) {
        const double mid = 0.5 * (held + fails);
        (trims_at(mid) ? held : fails) = mid;
    }
    return held;
}

// **An aeroplane whose flight controls limit her alpha** - `alpha_limited="1"`
// - is measured as 14 CFR 25.103(a) has a stall speed: VCLmax over the root
// of the load factor normal to the flight path there. Throttles closed, gear
// and flaps set, at the figure's `altitude_ft` (5,000 unless given), her
// autopilot holds her height and asks for no speed, as a stall lesson enters
// it (fly_the_stall_entry), until she is slowest and gathering speed again 3
// knots above it. The figure is the calibrated airspeed at her greatest lift
// coefficient in that flight (the lift, normal to the flight path, over the
// dynamic pressure and the wing), divided by the root of her lift over her
// weight there: at her limit she sinks, at 0.72 to 0.89 g (the F-22A,
// 2026-11-04). **Her stick is checked at its aft stop there**, and the
// measurement throws if it is not: 14 CFR 25.201(d)(3)'s stall, the pitch
// control at its stop and the nose rising no further, her limit holding it
// (the F-22A's at 1.000 in all four entries, 2026-11-04). **Should she pitch
// up of her own accord** - her nose rising faster than the autopilot ever
// raises it, 3 degrees a second, while it pushes, for a quarter of a second -
// it throws too: her limit did not hold her. **Her slowing is not 25.103(c)'s
// 1 knot a second**: it is drag's, at idle, about 5 knots a second as her
// entry ends and 2.5 to 4 near her stall, down to none at her slowest (the
// F-22A from 160 KCAS, 2026-11-04). Asked to trade height for a slower rate,
// her autopilot's height loop on her rate-command stick swung her pitch 4 to
// 5 degrees a second (2026-11-03), so that rate is not flown. The F-22A's limit is
// her flight controls' with her gear down (tools/make_f22.py,
// ALPHA_LIMIT_ONSET_DEG). Until 2026-11-04 her stall was where she pitched
// up of her own accord without it (`departure="1"`, since removed;
// docs/status/2026-11-03-the-f22a-s-stall-figure-tests-investigated.md).
double limited_stall_speed(const std::filesystem::path& root, const PublishedFigures& figures,
                           const FigureSpec& spec, double entry) {
    InitialConditions ic = airborne(condition_or(spec, "altitude_ft", 5000.0), entry, true);
    ic.gear = condition_or(spec, "gear", 0.0);
    ic.flaps = flaps_command(figures, condition(spec, "flaps_deg"));
    Flight f(root, figures, spec, ic);
    Controls c;
    c.throttle = 0.0;
    c.flaps = ic.flaps;
    c.gear = f.gear;
    Autopilot autopilot(f.aircraft, c);
    AutopilotModes modes = autopilot.modes();
    modes.heading_deg = on_the_runway().heading_deg;
    modes.altitude_ft = f.aircraft.property("position/h-sl-ft");
    modes.airspeed_kts = 0.0;
    modes.hold_height_to_the_stall = true;
    autopilot.set(modes);
    constexpr double settle_s = 10.0;
    constexpr double autopilot_pitch_degps = 3.0;
    constexpr double degrees_per_radian = 57.29577951308232;
    constexpr double gathering_kts = 3.0;
    int pitching_up = 0;
    double slowest = 1e9;
    double most_cl = 0.0;
    double at_most_cl = 0.0;
    double stick_at_most_cl = 0.0;
    // The stick fully back, as near as the autopilot's own clamp to 1 leaves
    // it.
    constexpr double aft_stop = 0.99;
    for (int i = 0; i < steps(600.0); ++i) {
        Controls flown = autopilot.fly();
        flown.throttle = 0.0;
        f.fly(flown);
        if (i * dt < settle_s) {
            continue;
        }
        const double q_degps =
            f.aircraft.property("velocities/q-aero-rad_sec") * degrees_per_radian;
        const double kcas = f.aircraft.property("velocities/vc-kts");
        pitching_up = flown.elevator < 0.0 && q_degps > autopilot_pitch_degps ? pitching_up + 1 : 0;
        if (pitching_up >= steps(0.25)) {
            throw std::runtime_error("she pitched up past her alpha limit, at " +
                                     std::to_string(kcas) + " KCAS");
        }
        const double lift = f.aircraft.property("forces/fwz-aero-lbs");
        const double cl = lift / (f.aircraft.property("aero/qbar-psf") *
                                  f.aircraft.property("metrics/Sw-sqft"));
        if (cl > most_cl && lift > 0.0) {
            most_cl = cl;
            at_most_cl = kcas / std::sqrt(lift / f.aircraft.property("inertia/weight-lbs"));
            stick_at_most_cl = flown.elevator;
        }
        slowest = std::min(slowest, kcas);
        if (kcas > slowest + gathering_kts) {
            if (stick_at_most_cl < aft_stop) {
                throw std::runtime_error("her stick was at " + std::to_string(stick_at_most_cl) +
                                         " at her greatest lift, not at its aft stop: her "
                                         "limit is not what stalled her");
            }
            return at_most_cl;
        }
    }
    throw std::runtime_error("she never gathered speed again from her slowest");
}

double stall_speed(const std::filesystem::path& root, const PublishedFigures& figures,
                   const FigureSpec& spec) {
    const bool clmax = condition_or(spec, "clmax", 0.0) != 0.0;
    double most_cl = 0.0;
    double at_most_cl = 0.0;
    const double entry = condition_or(spec, "entry_kcas", 70.0);
    if (condition_or(spec, "alpha_limited", 0.0) != 0.0) {
        return limited_stall_speed(root, figures, spec, entry);
    }
    if (condition_or(spec, "steady", 0.0) != 0.0) {
        return steady_flight_speed(root, figures, spec, entry);
    }
    InitialConditions ic = airborne(5000.0, entry, true);
    ic.gear = condition_or(spec, "gear", 0.0);
    Flight f(root, figures, spec, ic);
    Controls c;
    c.throttle = 0.0;
    c.flaps = flaps_command(figures, condition(spec, "flaps_deg"));
    double slowest = 1e9;
    // Long enough for the target to fall from any entry speed to nothing.
    for (int i = 0; i < steps(10.0 + entry); ++i) {
        const double t = i * dt;
        const double target = t < 10.0 ? entry : entry - (t - 10.0);
        c.elevator = f.pilot.pitch_to(f.pilot.pitch_for_speed(target));
        c.aileron = f.pilot.roll_to(0.0);
        c.rudder = f.pilot.coordinate();
        f.fly(c);
        if (t >= 10.0) {
            const double kcas = f.aircraft.property("velocities/vc-kts");
            slowest = std::min(slowest, kcas);
            if (clmax) {
                // The lift, normal to the flight path: the body's normal
                // force at sixty degrees of alpha is half drag.
                const double cl =
                    f.aircraft.property("forces/fwz-aero-lbs") /
                    (f.aircraft.property("aero/qbar-psf") * f.aircraft.property("metrics/Sw-sqft"));
                if (cl > most_cl) {
                    most_cl = cl;
                    at_most_cl = kcas;
                } else if (cl < most_cl - 0.05) {
                    // Past the first maximum, clearly: not a ripple on it.
                    return at_most_cl;
                }
            }
            if (kcas > slowest + 3.0) {
                break;
            }
        }
    }
    if (clmax) {
        throw std::runtime_error("the lift coefficient never passed a maximum");
    }
    return slowest;
}

// A level turn at the stated bank; the measured turn rate as a percentage of
// g tan(bank) / true airspeed, both averaged over thirty seconds after a minute
// to settle.
double turn_rate(const std::filesystem::path& root, const PublishedFigures& figures,
                 const FigureSpec& spec) {
    const double altitude = condition(spec, "altitude_ft");
    const double bank = condition(spec, "bank_deg");
    Flight f(root, figures, spec, airborne(altitude, 100.0, true));
    Controls c;
    c.throttle = 0.85;
    double rate_sum = 0.0;
    double expected_sum = 0.0;
    for (int i = 0; i < steps(90); ++i) {
        c.elevator = f.pilot.pitch_to(f.pilot.pitch_for_altitude(altitude));
        c.aileron = f.pilot.roll_to(bank);
        c.rudder = f.pilot.coordinate();
        f.fly(c);
        if (i >= steps(60)) {
            const double phi = f.aircraft.property("attitude/phi-rad");
            rate_sum += f.aircraft.property("velocities/psidot-rad_sec");
            expected_sum +=
                g_fps2 * std::tan(phi) / f.aircraft.property("velocities/vtrue-fps");
        }
    }
    return rate_sum / expected_sum * 100.0;
}

// Both engines at the boost and rpm, level at 1,000 ft and 200 knots; then the
// port engine fails and windmills. The live engine keeps the boost; the rudder
// holds the heading and the ailerons 5 degrees of bank toward the live engine,
// each with an integral; the nose follows a target speed falling a knot a
// second from ten seconds after the failure. The safety speed - the lowest at
// which the aircraft can be held straight - is where holding the heading first
// takes the rudder's full travel for a second together.
double safety_speed(const std::filesystem::path& root, const PublishedFigures& figures,
                    const FigureSpec& spec) {
    constexpr double entry = 200.0;
    constexpr double fail_at = 20.0;
    Flight f(root, figures, spec, airborne(1000.0, entry, true));
    const double heading = on_the_runway().heading_deg;
    Power power(condition(spec, "boost_psi"), condition(spec, "rpm"), 1);
    Controls c;
    double rudder_integral = 0.0;
    double aileron_integral = 0.0;
    int at_full_rudder = 0;
    for (int i = 0; i < steps(fail_at + 130.0); ++i) {
        const double t = i * dt;
        if (i == steps(fail_at)) {
            f.aircraft.fail_engine(0, false);
        }
        power.set(f, c);
        const double target = t < fail_at + 10.0 ? entry : entry - (t - fail_at - 10.0);
        c.elevator = f.pilot.pitch_to(f.pilot.pitch_for_speed(target));
        const double bank = t < fail_at ? 0.0 : 5.0;
        const double bank_error = bank - f.aircraft.property("attitude/phi-deg");
        const double p_degps = f.aircraft.property("velocities/p-rad_sec") * 57.29578;
        aileron_integral = std::clamp(aileron_integral + 0.02 * bank_error * dt, -1.0, 1.0);
        c.aileron =
            std::clamp(0.04 * bank_error - 0.02 * p_degps + aileron_integral, -1.0, 1.0);
        // The model's rudder yaws the nose left for positive values.
        const double error = f.heading_error(heading);
        const double r_degps = f.aircraft.property("velocities/r-rad_sec") * 57.29578;
        rudder_integral = std::clamp(rudder_integral - 0.05 * error * dt, -1.0, 1.0);
        c.rudder =
            std::clamp(-(0.1 * error - 0.2 * r_degps) + rudder_integral, -1.0, 1.0);
        f.fly(c);
        const bool full = std::abs(c.rudder) >= 0.999;
        at_full_rudder = t > fail_at + 10.0 && full ? at_full_rudder + 1 : 0;
        if (at_full_rudder >= steps(1.0)) {
            return f.aircraft.property("velocities/vc-kts");
        }
    }
    throw std::runtime_error("the heading was still held without full rudder at " +
                             std::to_string(entry - 120.0) + " knots");
}

// The port propeller feathered and its radiator shut, the other engine at the
// boost and rpm with its radiator open and its supercharger changing gear as
// time_to_altitude's does, gear and flaps up, the ball in the middle and the
// heading held with bank, at the speed: the rate of climb at heights 2,000 ft
// apart, and the height at which it falls to nothing, between the two that
// bracket it.
double single_engine_ceiling(const std::filesystem::path& root,
                             const PublishedFigures& figures, const FigureSpec& spec) {
    const double kcas = condition(spec, "speed_kcas");
    const double heading = on_the_runway().heading_deg;
    const auto climb_at = [&](double altitude) {
        Flight f(root, figures, spec, airborne(altitude - 500.0, kcas, true));
        f.aircraft.fail_engine(0, true);
        Power power(condition(spec, "boost_psi"), condition(spec, "rpm"), 1);
        power.change_gear_when_boost_falls(condition(spec, "gear_change_boost_drop"));
        Controls c;
        c.cooling_flaps = {0.0, 1.0};
        double start_ft = 0.0;
        for (int i = 0; i < steps(100); ++i) {
            if (i == steps(40)) {
                start_ft = f.aircraft.property("position/h-sl-ft");
            }
            power.set(f, c);
            c.elevator = f.pilot.pitch_to(f.pilot.pitch_for_speed(kcas));
            c.aileron = f.pilot.roll_to(std::clamp(f.heading_error(heading), -10.0, 10.0));
            c.rudder = f.pilot.coordinate();
            f.fly(c);
        }
        return f.aircraft.property("position/h-sl-ft") - start_ft;
    };
    double below = 0.0;
    double below_rate = climb_at(below);
    if (below_rate <= 0.0) {
        return 0.0;
    }
    for (double above = 2000.0; above <= 30000.0; above += 2000.0) {
        const double rate = climb_at(above);
        if (rate <= 0.0) {
            return below + (above - below) * below_rate / (below_rate - rate);
        }
        below = above;
        below_rate = rate;
    }
    throw std::runtime_error("still climbing on one engine at 30,000 ft");
}

// ---------------------------------------------------------------------------
// Jets: the figures an airliner's airport-planning document and type
// certificate give - the take-off field length FAR 25 defines, the climb its
// certification basis demands with an engine out, and its speed and ceiling
// at altitude.

// A pitot tube's impact pressure over the static pressure at a Mach number:
// isentropic below Mach 1, and past it behind the normal shock the tube
// stands in, by Rayleigh's pitot formula.
double impact_over_static(double mach) {
    if (mach <= 1.0) {
        return std::pow(1.0 + 0.2 * mach * mach, 3.5) - 1.0;
    }
    const double m2 = mach * mach;
    return std::pow(1.2 * m2, 3.5) * std::pow(6.0 / (7.0 * m2 - 1.0), 2.5) - 1.0;
}

// The calibrated airspeed of a Mach number at a pressure altitude, in the
// standard atmosphere: the sea-level speed whose impact pressure is the same.
double kcas_for_mach(double mach, double altitude_ft) {
    const double delta =
        altitude_ft < 36089.0 ? std::pow(1.0 - 6.8756e-6 * altitude_ft, 5.2559)
                              : 0.22336 * std::exp(-4.80634e-5 * (altitude_ft - 36089.0));
    const double impact_over_sea_level = impact_over_static(mach) * delta;
    double low = 0.0;
    double high = 5.0;
    for (int i = 0; i < 60; ++i) {
        const double middle = (low + high) / 2.0;
        (impact_over_static(middle) < impact_over_sea_level ? low : high) = middle;
    }
    constexpr double sea_level_sound_kts = 661.4786;
    return sea_level_sound_kts * (low + high) / 2.0;
}

// FAR 25.121(b)'s second-segment climb at a V2: at the take-off flap, gear
// up, one engine failed and the rest at take-off thrust, out of ground
// effect; the gradient, in percent, over thirty seconds after forty to settle
// - the time the flaps take to run out.
double climb_gradient_at(const std::filesystem::path& root, const PublishedFigures& figures,
                         const FigureSpec& spec, double v2) {
    Flight f(root, figures, spec, airborne(1000.0, v2, true));
    f.aircraft.fail_engine(0, false);
    Controls c;
    c.throttle = 1.0;
    c.flaps = flaps_command(figures, condition(spec, "flaps_deg"));
    double start_ft = 0.0;
    double ground_ft = 0.0;
    for (int i = 0; i < steps(70); ++i) {
        if (i == steps(40)) {
            start_ft = f.aircraft.property("position/h-sl-ft");
            ground_ft = 0.0;
        }
        c.elevator = f.pilot.pitch_to(f.pilot.pitch_for_speed(v2));
        c.aileron = f.pilot.roll_to(0.0);
        c.rudder = f.pilot.coordinate();
        f.fly(c);
        ground_ft += f.aircraft.property("velocities/vg-fps") * dt;
    }
    return (f.aircraft.property("position/h-sl-ft") - start_ft) / ground_ft * 100.0;
}

// The second-segment gradient FAR 25.121(b) demands: 2.4% of a twin, 2.7% of
// a three-engined aircraft and 3.0% of a four-engined one.
double required_gradient(int engines) {
    return engines <= 2 ? 2.4 : engines == 3 ? 2.7 : 3.0;
}

// The take-off speeds, from the aircraft's own stall at the take-off flap and
// weight, gear up, as stall_speed flies it. V2 is 1.2 times it, the margin
// these types were certificated to (FAR 25.107(b) before amendment 25-94),
// unless the aircraft cannot climb at FAR 25.121(b)'s gradient with an engine
// out there: then, as a flight manual's "improved climb" does, V2 rises in
// steps of 2% of the stall speed until it can, as far as 1.4 times it. VR is
// 5% below V2, as these types' take-off speeds put it. `gradient` is the
// climb at the V2 chosen - or, if none up to 1.4 times the stall climbs as
// FAR 25 demands, the best of them.
struct TakeoffSpeeds {
    double vs = 0.0;
    double vr = 0.0;
    double v2 = 0.0;
    double gradient = 0.0;
};

TakeoffSpeeds takeoff_speeds(const std::filesystem::path& root,
                             const PublishedFigures& figures, const FigureSpec& spec) {
    TakeoffSpeeds v;
    v.vs = stall_speed(root, figures, spec);
    const double required =
        required_gradient(Aircraft(root, figures.model).figures().engines);
    v.gradient = -std::numeric_limits<double>::infinity();
    for (double factor = 1.2; factor <= 1.4001; factor += 0.02) {
        const double v2 = factor * v.vs;
        const double gradient = climb_gradient_at(root, figures, spec, v2);
        if (gradient > v.gradient) {
            v.gradient = gradient;
            v.v2 = v2;
        }
        if (gradient >= required) {
            break;
        }
    }
    v.vr = 0.95 * v.v2;
    return v;
}

// One take-off from brake release: take-off thrust set on the brakes with the
// flaps out, then the brakes off, the runway held with rudder and nosewheel.
// If `failure_kcas` is reached, engine 0 - an outboard one - fails there.
// Going on, the aircraft is rotated at VR at 3 degrees a second to the
// take-off attitude, `takeoff_pitch_deg` (15 unless the figure says), or 3
// degrees less with an engine out, and held there; the ground distance to 35
// ft above where it stood. Stopping, a second after the failure - V1 - the
// brakes go on, a second later the throttles close and a second after that
// the speedbrakes go out, the allowances FAR 25.109 has made between the
// pilot's actions since amendment 25-42; the ground distance to a stop.
double takeoff_run(const std::filesystem::path& root, const PublishedFigures& figures,
                   const FigureSpec& spec, const TakeoffSpeeds& v, double failure_kcas,
                   bool stop) {
    Flight f(root, figures, spec, on_the_runway());
    const double heading = on_the_runway().heading_deg;
    const double pitch_limit = condition_or(spec, "takeoff_pitch_deg", 15.0);
    Controls c;
    c.flaps = flaps_command(figures, condition(spec, "flaps_deg"));
    c.throttle = 1.0;
    c.left_brake = c.right_brake = 1.0;
    for (int i = 0; i < steps(20); ++i) {
        c.rudder = f.pilot.steer_to(heading);
        f.fly(c);
    }
    const double standing_ft = f.aircraft.property("position/h-agl-ft");
    c.left_brake = c.right_brake = 0.0;
    double ground_ft = 0.0;
    std::optional<double> failed_at;
    bool stopping = false;
    bool rotating = false;
    double pitch_target = f.aircraft.property("attitude/theta-deg");
    double steering_integral = 0.0;
    for (int i = 0; i < steps(240); ++i) {
        const double t = i * dt;
        const double kcas = f.aircraft.property("velocities/vc-kts");
        if (!failed_at && kcas >= failure_kcas) {
            f.aircraft.fail_engine(0, false);
            failed_at = t;
        }
        if (stop && failed_at && t >= *failed_at + 1.0) {
            stopping = true;
        }
        if (stopping) {
            c.left_brake = c.right_brake = 1.0;
            if (t >= *failed_at + 2.0) {
                c.throttle = 0.0;
            }
            if (t >= *failed_at + 3.0) {
                c.speedbrake = 1.0;
            }
            c.elevator = 0.0;
        } else {
            if (kcas >= v.vr) {
                rotating = true;
            }
            if (rotating) {
                const double attitude = failed_at ? pitch_limit - 3.0 : pitch_limit;
                pitch_target = std::min(pitch_target + 3.0 * dt, attitude);
                const double theta = f.aircraft.property("attitude/theta-deg");
                const double q_degps =
                    f.aircraft.property("velocities/q-rad_sec") * 57.29578;
                c.elevator = std::clamp(0.2 * (pitch_target - theta) - 0.1 * q_degps,
                                        -1.0, 1.0);
            }
            c.aileron = f.pilot.roll_to(0.0);
        }
        // The runway, and in the air the heading, held with rudder; its
        // integral carries a failed engine's yaw.
        const double error = f.heading_error(heading);
        const double r_degps = f.aircraft.property("velocities/r-rad_sec") * 57.29578;
        steering_integral = std::clamp(steering_integral - 0.05 * error * dt, -1.0, 1.0);
        c.rudder = std::clamp(-(0.1 * error - 0.1 * r_degps) + steering_integral, -1.0, 1.0);
        f.fly(c);
        ground_ft += f.aircraft.property("velocities/vg-fps") * dt;
        if (stopping && f.aircraft.property("velocities/vg-fps") < 1.0) {
            return ground_ft;
        }
        if (!stopping && f.aircraft.property("position/h-agl-ft") - standing_ft >= 35.0) {
            return ground_ft;
        }
    }
    throw std::runtime_error(stop ? "not stopped after four minutes"
                                  : "not 35 ft up after four minutes");
}

// FAR 25's take-off field length, which an airport-planning document's
// take-off runway length is: the longer of 115% of the distance to 35 ft with
// every engine, and the balanced field - the distance at which, with an
// engine failing a second before V1, going on to 35 ft and stopping take the
// same ground. The failure speed is found by halving the interval between
// 60% of VR and VR; if going on after a failure at VR still takes longer than
// stopping, that distance governs.
double takeoff_field_length(const std::filesystem::path& root,
                            const PublishedFigures& figures, const FigureSpec& spec) {
    const TakeoffSpeeds v = takeoff_speeds(root, figures, spec);
    constexpr double never = std::numeric_limits<double>::infinity();
    const double every_engine = takeoff_run(root, figures, spec, v, never, false);
    const auto go = [&](double failure) {
        return takeoff_run(root, figures, spec, v, failure, false);
    };
    const auto stop = [&](double failure) {
        return takeoff_run(root, figures, spec, v, failure, true);
    };
    double low = 0.6 * v.vr;
    double high = v.vr;
    double balanced = 0.0;
    const double go_high = go(high);
    if (go_high >= stop(high)) {
        balanced = go_high;
    } else {
        for (int i = 0; i < 10; ++i) {
            const double middle = (low + high) / 2.0;
            const double going = go(middle);
            const double stopping = stop(middle);
            balanced = (going + stopping) / 2.0;
            (going > stopping ? low : high) = middle;
        }
    }
    return std::max(1.15 * every_engine, balanced);
}

// FAR 25.121(b)'s second-segment climb, in percent, at the V2 the take-off
// is flown at - raised, if need be, as takeoff_speeds says.
double climb_gradient_one_engine(const std::filesystem::path& root,
                                 const PublishedFigures& figures,
                                 const FigureSpec& spec) {
    return takeoff_speeds(root, figures, spec).gradient;
}

// Level at an altitude at full throttle - or the `throttle` given, 0.99
// being military power in an aircraft whose afterburner lights above it -
// flaps and gear up, from the Mach given; the Mach it settles at, averaged
// over the last minute of five. Ten minutes gave the same Mach to a
// hundredth and cost twice as much: the F-22's supercruise, eleven altitudes
// of it, took thirteen minutes of a sanitized debug build's CI job.
double level_mach_at(const std::filesystem::path& root, const PublishedFigures& figures,
                     const FigureSpec& spec, double altitude) {
    Flight f(root, figures, spec,
             airborne(altitude, kcas_for_mach(condition(spec, "mach"), altitude), true));
    Controls c;
    c.throttle = condition_or(spec, "throttle", 1.0);
    double mach_sum = 0.0;
    const int total = steps(300);
    const int measured = steps(60);
    for (int i = 0; i < total; ++i) {
        c.elevator = f.pilot.pitch_to(f.pilot.pitch_for_altitude(altitude));
        c.aileron = f.pilot.roll_to(0.0);
        c.rudder = f.pilot.coordinate();
        f.fly(c);
        if (i >= total - measured) {
            mach_sum += f.aircraft.property("velocities/mach");
        }
    }
    return mach_sum / measured;
}

double level_mach(const std::filesystem::path& root, const PublishedFigures& figures,
                  const FigureSpec& spec) {
    return level_mach_at(root, figures, spec, condition(spec, "altitude_ft"));
}

// The level Mach at the best altitude: level_mach at every 2,000 ft from
// `altitude_ft` to `altitude_to_ft`, the greatest.
double best_level_mach(const std::filesystem::path& root, const PublishedFigures& figures,
                       const FigureSpec& spec) {
    double best = 0.0;
    for (double altitude = condition(spec, "altitude_ft");
         altitude <= condition(spec, "altitude_to_ft"); altitude += 2000.0) {
        best = std::max(best, level_mach_at(root, figures, spec, altitude));
    }
    return best;
}

// Climbing at full throttle and the Mach given, flaps and gear up, from 1,000
// ft below the altitude; the rate of climb, in ft/min, over the forty seconds
// after thirty to settle.
double climb_at_altitude(const std::filesystem::path& root,
                         const PublishedFigures& figures, const FigureSpec& spec) {
    const double altitude = condition(spec, "altitude_ft");
    const double mach = condition(spec, "mach");
    Flight f(root, figures, spec,
             airborne(altitude - 1000.0, kcas_for_mach(mach, altitude - 1000.0), true));
    Controls c;
    c.throttle = 1.0;
    double start_ft = 0.0;
    for (int i = 0; i < steps(70); ++i) {
        if (i == steps(30)) {
            start_ft = f.aircraft.property("position/h-sl-ft");
        }
        const double here = f.aircraft.property("position/h-sl-ft");
        c.elevator = f.pilot.pitch_to(f.pilot.pitch_for_speed(kcas_for_mach(mach, here)));
        c.aileron = f.pilot.roll_to(0.0);
        c.rudder = f.pilot.coordinate();
        f.fly(c);
    }
    return (f.aircraft.property("position/h-sl-ft") - start_ft) / 40.0 * 60.0;
}

// The energy rate, in ft/min, at a load factor: at the altitude and Mach
// given and the `throttle` (full unless given), flaps and gear up, the
// elevator holding the load factor, with an integral, and the bank the one at
// which the lift's upright part holds the altitude; the energy height gained,
// kinetic and potential, over six seconds after six to settle. If the load
// factor is not reached - the wing or the elevator has no more - there is no
// such turn, and it is minus infinity.
double energy_rate_at_load_factor(const std::filesystem::path& root,
                                  const PublishedFigures& figures, const FigureSpec& spec,
                                  double load_factor) {
    const double altitude = condition(spec, "altitude_ft");
    Flight f(root, figures, spec,
             airborne(altitude, kcas_for_mach(condition(spec, "mach"), altitude), true));
    Controls c;
    c.throttle = condition_or(spec, "throttle", 1.0);
    constexpr double radians = 3.14159265358979323846 / 180.0;
    double elevator_integral = 0.0;
    double start_ft = 0.0;
    double nz_sum = 0.0;
    const auto energy_height = [&] {
        const double v = f.aircraft.property("velocities/vtrue-fps");
        return f.aircraft.property("position/h-sl-ft") + v * v / (2.0 * g_fps2);
    };
    const int settle = steps(6);
    const int measured = steps(6);
    for (int i = 0; i < settle + measured; ++i) {
        const double theta = f.aircraft.property("attitude/theta-rad");
        const double error_ft = altitude - f.aircraft.property("position/h-sl-ft");
        const double climb_fps = f.aircraft.property("velocities/h-dot-fps");
        const double level =
            std::acos(std::clamp(std::cos(theta) / load_factor, -1.0, 1.0)) / radians;
        const double bank = std::clamp(level - 0.02 * error_ft + 0.2 * climb_fps, 0.0, 88.0);
        const double nz_error = load_factor - f.aircraft.property("accelerations/Nz");
        elevator_integral = std::clamp(elevator_integral + 0.1 * nz_error * dt, -1.0, 1.0);
        const double q_degps = f.aircraft.property("velocities/q-rad_sec") / radians;
        c.elevator =
            std::clamp(elevator_integral + 0.05 * nz_error - 0.02 * q_degps, -1.0, 1.0);
        c.aileron = f.pilot.roll_to(bank);
        c.rudder = f.pilot.coordinate();
        f.fly(c);
        if (i == settle - 1) {
            start_ft = energy_height();
        }
        if (i >= settle) {
            nz_sum += f.aircraft.property("accelerations/Nz");
        }
    }
    if (nz_sum / measured < load_factor - 0.1) {
        return -std::numeric_limits<double>::infinity();
    }
    return (energy_height() - start_ft) / (measured * dt) * 60.0;
}

// The sustained turn: the greatest load factor at which, level at the
// altitude and Mach given, the aircraft neither gains energy nor loses it -
// the load factor a manoeuvrability chart plots - found by halving between 1
// and 9 g; the turn rate that load factor gives, in degrees a second, g times
// the root of n squared less one over the true airspeed.
double sustained_turn_rate(const std::filesystem::path& root,
                           const PublishedFigures& figures, const FigureSpec& spec) {
    double low = 1.0;
    double high = 9.0;
    if (energy_rate_at_load_factor(root, figures, spec, low) < 0.0) {
        throw std::runtime_error("not holding the Mach level, let alone turning");
    }
    for (int i = 0; i < 10; ++i) {
        const double middle = (low + high) / 2.0;
        (energy_rate_at_load_factor(root, figures, spec, middle) >= 0.0 ? low : high) = middle;
    }
    const double n = (low + high) / 2.0;
    // The true airspeed of the Mach in the standard atmosphere.
    const double altitude = condition(spec, "altitude_ft");
    const double theta = altitude < 36089.0 ? 1.0 - 6.8756e-6 * altitude : 0.75189;
    constexpr double sea_level_sound_fps = 1116.45;
    const double v = condition(spec, "mach") * sea_level_sound_fps * std::sqrt(theta);
    return g_fps2 * std::sqrt(n * n - 1.0) / v / 3.14159265358979323846 * 180.0;
}

// A level acceleration at the altitude - the flight test's way to measure
// energy: held level at the `throttle` (full unless given) from `from` knots,
// calibrated, until `to` or the aircraft stops gaining speed, the specific
// excess power at each speed, V dV/dt / g, over a second at a time; each is
// the rate at which the aircraft could climb at that speed. The greatest, in
// ft/min, once the engines have spooled up, five seconds, and the aircraft is
// level at 1 g: it starts at no incidence, and until its wing carries its
// weight its drag is less than in level flight.
double best_excess_power(const std::filesystem::path& root, const PublishedFigures& figures,
                         const FigureSpec& spec, double altitude, double from, double to,
                         double throttle) {
    Flight f(root, figures, spec, airborne(altitude, from, true));
    Controls c;
    c.throttle = throttle;
    double best = -std::numeric_limits<double>::infinity();
    double last_v = f.aircraft.property("velocities/vtrue-fps");
    double last_h = f.aircraft.property("position/h-sl-ft");
    const int window = steps(1.0);
    for (int i = 1; i <= steps(600); ++i) {
        c.elevator = f.pilot.pitch_to(f.pilot.pitch_for_altitude(altitude));
        c.aileron = f.pilot.roll_to(0.0);
        c.rudder = f.pilot.coordinate();
        f.fly(c);
        if (i % window != 0) {
            continue;
        }
        const double v = f.aircraft.property("velocities/vtrue-fps");
        const double h = f.aircraft.property("position/h-sl-ft");
        // The energy height gained, kinetic and potential, in the second.
        const double ps = (v * (v - last_v) / g_fps2 + (h - last_h)) * 60.0;
        if (i >= steps(5.0) && std::abs(f.aircraft.property("accelerations/Nz") - 1.0) < 0.05) {
            best = std::max(best, ps);
            if (v <= last_v || f.aircraft.property("velocities/vc-kts") >= to) {
                break;
            }
        }
        last_v = v;
        last_h = h;
    }
    return best;
}

// The greatest rate of climb at the altitude (sea level unless given): the
// best specific excess power of a level acceleration from `from_kcas` to
// `to_kcas` at the `throttle`, in ft/min.
double max_climb_rate(const std::filesystem::path& root, const PublishedFigures& figures,
                      const FigureSpec& spec) {
    return best_excess_power(root, figures, spec, condition_or(spec, "altitude_ft", 0.0),
                             condition(spec, "from_kcas"), condition(spec, "to_kcas"),
                             condition_or(spec, "throttle", 1.0));
}

// The altitude at which the greatest rate of climb, as max_climb_rate finds
// it, falls to `rate_fpm` - 100 ft/min for a service ceiling, 500 for a
// combat ceiling - found by halving between 20,000 and 80,000 ft; the level
// accelerations run from Mach `mach` to 2.5.
double service_ceiling(const std::filesystem::path& root, const PublishedFigures& figures,
                       const FigureSpec& spec) {
    const double rate = condition(spec, "rate_fpm");
    const double throttle = condition_or(spec, "throttle", 1.0);
    const double mach = condition(spec, "mach");
    const auto climb = [&](double altitude) {
        return best_excess_power(root, figures, spec, altitude, kcas_for_mach(mach, altitude),
                                 kcas_for_mach(2.5, altitude), throttle);
    };
    double low = 20000.0;
    double high = 80000.0;
    if (climb(low) < rate) {
        throw std::runtime_error("not climbing at " + std::to_string(rate) + " ft/min at " +
                                 std::to_string(low) + " ft");
    }
    for (int i = 0; i < 10; ++i) {
        const double middle = (low + high) / 2.0;
        (climb(middle) >= rate ? low : high) = middle;
    }
    return (low + high) / 2.0;
}

// **The service ceiling as the AI climbs to it**: the height at which the
// best rate of climb has fallen to `rate_fpm` - 100 ft/min for a normally
// aspirated aeroplane's service ceiling (the FAA's Pilot's Handbook of
// Aeronautical Knowledge, FAA-H-8083-25, chapter 11).
//
// Flown by the autopilot as the AI flies it, not by the test pilot: handed
// the aeroplane at `altitude_ft` at its best-climb speed `speed_kcas`, full
// throttle and the mixture full rich, and asked for a height far above the
// published ceiling at that speed, it climbs as far as it can, the throttle
// at its stop and the mixture as the autopilot leans it (sim/leaner.hpp).
// The climb is timed a minute at a time; the ceiling is the height between
// the middles of the last two minutes at which the rate, drawn straight
// between them, is `rate_fpm`. The first two minutes are the autopilot
// settling into the climb, and are not counted.
//
// **A best-climb speed that falls with height**, where the handbook gives
// one (`speed_falls_kt_per_1000_ft`: both Cessnas' maximum rate of climb
// tables, whose speed falls about half a knot a thousand feet): `speed_kcas`
// is then the speed at sea level, and the autopilot is asked, every step,
// for the speed the handbook gives at the height it is at - as a pilot
// climbing by the table flies it.
double ceiling_on_the_autopilot(const std::filesystem::path& root,
                                const PublishedFigures& figures, const FigureSpec& spec) {
    const double sea_level_kcas = condition(spec, "speed_kcas");
    const double falls = condition_or(spec, "speed_falls_kt_per_1000_ft", 0.0);
    const auto kcas_at = [&](double h_ft) { return sea_level_kcas - falls * h_ft / 1000.0; };
    const double rate = condition(spec, "rate_fpm");
    const double from_ft = condition(spec, "altitude_ft");
    const double kcas = kcas_at(from_ft);
    Flight f(root, figures, spec, airborne(from_ft, kcas, true));
    Controls c;
    c.throttle = 1.0;
    c.mixture = 1.0;
    c.gear = f.gear;
    Autopilot autopilot(f.aircraft, c);
    AutopilotModes modes = autopilot.modes();
    modes.heading_deg = on_the_runway().heading_deg;
    modes.altitude_ft = spec.published + 10000.0;
    // More than any light aeroplane climbs, so that the climb is the most it
    // has at the speed.
    modes.vertical_speed_fpm = 2000.0;
    modes.airspeed_kts = kcas;
    autopilot.set(modes);
    const int minute = steps(60.0);
    const int engines = f.aircraft.figures().engines;
    double start_ft = f.aircraft.property("position/h-sl-ft");
    double last_rate = 0.0;
    double last_middle_ft = 0.0;
    // Two hours is far longer than any of these takes; reaching it says the
    // climb never slowed, which is a flight model fault and not a ceiling.
    for (int i = 1; i <= 120 * minute; ++i) {
        if (falls != 0.0) {
            modes.airspeed_kts = kcas_at(f.aircraft.property("position/h-sl-ft"));
            autopilot.set(modes);
        }
        f.fly(autopilot.fly());
        if (i % minute == 0) {
            for (int e = 0; e < engines; ++e) {
                if (f.engine(e, "set-running") <= 0.0) {
                    throw std::runtime_error(
                        "an engine stopped at " +
                        std::to_string(f.aircraft.property("position/h-sl-ft")) + " ft");
                }
            }
            const double now_ft = f.aircraft.property("position/h-sl-ft");
            const double climbed = now_ft - start_ft;
            const double middle_ft = (now_ft + start_ft) / 2.0;
            if (i > 2 * minute && climbed <= rate) {
                if (i == 3 * minute) {
                    throw std::runtime_error("already climbing less than " +
                                             std::to_string(rate) + " ft/min at " +
                                             std::to_string(from_ft) + " ft");
                }
                return last_middle_ft + (middle_ft - last_middle_ft) * (last_rate - rate) /
                                            (last_rate - climbed);
            }
            last_rate = climbed;
            last_middle_ft = middle_ft;
            start_ft = now_ft;
        }
    }
    throw std::runtime_error("still climbing after two hours at full throttle");
}

// Level at the altitude at full throttle, from Mach `mach` to Mach `mach_to`:
// the seconds it takes.
double acceleration_time(const std::filesystem::path& root, const PublishedFigures& figures,
                         const FigureSpec& spec) {
    const double altitude = condition(spec, "altitude_ft");
    const double to = condition(spec, "mach_to");
    Flight f(root, figures, spec,
             airborne(altitude, kcas_for_mach(condition(spec, "mach"), altitude), true));
    Controls c;
    c.throttle = condition_or(spec, "throttle", 1.0);
    for (int i = 0; i < steps(600); ++i) {
        c.elevator = f.pilot.pitch_to(f.pilot.pitch_for_altitude(altitude));
        c.aileron = f.pilot.roll_to(0.0);
        c.rudder = f.pilot.coordinate();
        f.fly(c);
        if (f.aircraft.property("velocities/mach") >= to) {
            return i * dt;
        }
    }
    throw std::runtime_error("not at Mach " + std::to_string(to) + " after ten minutes");
}

// Nautical miles flown per pound of fuel, level at the altitude and Mach
// given, the throttle holding the Mach, with the figure's loading's tanks at
// `fraction` of what it gives them: over two minutes after one to settle, the
// ground covered over the fuel burned - little enough that the weight hardly
// changes.
double specific_range(const std::filesystem::path& root, const PublishedFigures& figures,
                      const FigureSpec& spec, double fraction) {
    PublishedFigures lighter = figures;
    FigureLoading& loading = lighter.loadings.at(spec.loading);
    for (auto& [tank, lbs] : loading.loading.tank_lbs) {
        loading.total_lbs -= lbs * (1.0 - fraction);
        lbs *= fraction;
    }
    const double altitude = condition(spec, "altitude_ft");
    const double mach = condition(spec, "mach");
    Flight f(root, lighter, spec, airborne(altitude, kcas_for_mach(mach, altitude), true));
    Controls c;
    c.throttle = 0.7;
    double start_lbs = 0.0;
    double ground_ft = 0.0;
    for (int i = 0; i < steps(180); ++i) {
        c.throttle = std::clamp(
            c.throttle + 2.0 * (mach - f.aircraft.property("velocities/mach")) * dt, 0.0, 0.99);
        c.elevator = f.pilot.pitch_to(f.pilot.pitch_for_altitude(altitude));
        c.aileron = f.pilot.roll_to(0.0);
        c.rudder = f.pilot.coordinate();
        f.fly(c);
        if (i == steps(60)) {
            start_lbs = f.aircraft.property("propulsion/total-fuel-lbs");
        }
        if (i >= steps(60)) {
            ground_ft += f.aircraft.property("velocities/vg-fps") * dt;
        }
    }
    const double burned = start_lbs - f.aircraft.property("propulsion/total-fuel-lbs");
    if (burned <= 0.0) {
        throw std::runtime_error("no fuel burned in the cruise");
    }
    return ground_ft / 6076.12 / burned;
}

// The range, in nautical miles, on the fuel in the figure's loading, level
// at the altitude and Mach given: the specific range at full, half and nearly
// empty tanks - a twentieth - integrated over the fuel by Simpson's rule, the
// last twentieth counted at the nearly empty tanks' rate. As the fuel burns the
// aircraft lightens and flies further on each pound. No fuel is kept back.
double cruise_range(const std::filesystem::path& root, const PublishedFigures& figures,
                    const FigureSpec& spec) {
    const FigureLoading& loading = figures.loadings.at(spec.loading);
    double fuel = 0.0;
    for (const auto& [tank, lbs] : loading.loading.tank_lbs) {
        fuel += lbs;
    }
    const double full = specific_range(root, figures, spec, 1.0);
    const double half = specific_range(root, figures, spec, 0.525);
    const double empty = specific_range(root, figures, spec, 0.05);
    return 0.95 * fuel / 6.0 * (full + 4.0 * half + empty) + 0.05 * fuel * empty;
}

// **The lift system's thrust**: converted on the ground, the nozzle down and
// the throttle at the top STOVL mode allows, against the brakes, loaded heavy
// enough to stay there; once the engine has spooled, the lift fan's, both
// roll posts' and the nozzle's upward part, added.
double hover_thrust(const std::filesystem::path& root, const PublishedFigures& figures,
                    const FigureSpec& spec) {
    Flight f(root, figures, spec, on_the_runway());
    LiftSystem lift;
    lift.stovl = 1.0;
    lift.nozzle_deg = 90.0;
    Controls c;
    c.left_brake = c.right_brake = 1.0;
    for (int i = 0; i < steps(30); ++i) {
        f.aircraft.set_lift_system(lift);
        c.throttle = f.aircraft.property("fcs/stovl-pos-norm") >= 1.0 ? 1.0 : 0.0;
        f.fly(c);
    }
    if (f.aircraft.property("gear/wow") < 0.5) {
        throw std::runtime_error("the lift system lifted it off the ground: load it heavier");
    }
    const auto& a = f.aircraft;
    return a.property("external_reactions/lift-fan/magnitude") +
           a.property("external_reactions/left-roll-post/magnitude") +
           a.property("external_reactions/right-roll-post/magnitude") +
           a.property("propulsion/engine/thrust-lbs") *
               std::sin(a.property("propulsion/engine/pitch-angle-rad"));
}

// Converted on the ground and lifted vertically to `altitude_ft` above it by
// the hover control law (sim/hover.hpp), and held there a minute to settle.
// Throws if it is not there within three minutes.
void lift_to_hover(Flight& f, Hover& hover, double height_ft) {
    const Hover::Target target{height_ft, false, 0.0, 0.0, 0.0};
    int settled = 0;
    for (int i = 0; i < steps(180); ++i) {
        const Hover::Command c = hover.step(target);
        f.aircraft.set_lift_system(c.lift);
        f.fly(c.controls);
        settled = std::abs(hover.height_ft() - height_ft) < 2.0 ? settled + 1 : 0;
        if (settled == steps(60)) {
            return;
        }
    }
    throw std::runtime_error("not hovering at " + std::to_string(height_ft) + " ft after three minutes: at " +
                             std::to_string(hover.height_ft()) + " ft");
}

void within_its_drift(const FigureSpec& spec, const Hover& hover) {
    if (hover.drift_ft() > condition(spec, "most_drift_ft")) {
        throw std::runtime_error("drifted " + std::to_string(hover.drift_ft()) + " ft from where it rose");
    }
}

// **A hover held**: lifted to `altitude_ft` and settled there (lift_to_hover),
// then `seconds` more; the most its height strays from `altitude_ft` in them.
// Throws if it drifts more than `most_drift_ft` from where it rose.
double hover_height_held(const std::filesystem::path& root, const PublishedFigures& figures,
                         const FigureSpec& spec) {
    Flight f(root, figures, spec, on_the_runway());
    Hover hover(f.aircraft);
    const double height_ft = condition(spec, "altitude_ft");
    lift_to_hover(f, hover, height_ft);
    // A wind across it from the left, rising over ten seconds: every loop
    // flown, the aeroplane pushed sideways and turned into the wind.
    const double wind_mps = condition_or(spec, "crosswind_kt", 0.0) * 0.514444;
    const double across_rad = (on_the_runway().heading_deg + 90.0) * 3.14159265358979323846 / 180.0;
    double worst = 0.0;
    for (int i = 0; i < steps(condition(spec, "seconds")); ++i) {
        if (wind_mps > 0.0 && i <= steps(10)) {
            Conditions air;
            const double share = static_cast<double>(i) / static_cast<double>(steps(10));
            air.wind_north_mps = share * wind_mps * std::cos(across_rad);
            air.wind_east_mps = share * wind_mps * std::sin(across_rad);
            f.aircraft.set_weather(std::make_shared<SteadyWeather>(air));
        }
        const Hover::Command c = hover.step({height_ft, false, 0.0, 0.0, 0.0});
        f.aircraft.set_lift_system(c.lift);
        f.fly(c.controls);
        worst = std::max(worst, std::abs(hover.height_ft() - height_ft));
        within_its_drift(spec, hover);
    }
    return worst;
}

// **How long she hovers on her fuel**: lifted to `altitude_ft` and settled
// (lift_to_hover), her fuel burning, then held until she can no longer hold
// her height within 10 ft of it; the minutes from settling. Her engine burns
// as JSBSim's turbine does, its specific consumption on the core's thrust
// before the fan's shaft takes its share - so in STOVL mode her fuel follows
// the engine's thrust, not the lift system's.
double hover_endurance(const std::filesystem::path& root, const PublishedFigures& figures,
                       const FigureSpec& spec) {
    Flight f(root, figures, spec, on_the_runway());
    Hover hover(f.aircraft);
    const double height_ft = condition(spec, "altitude_ft");
    lift_to_hover(f, hover, height_ft);
    for (int i = 0; i < steps(3600); ++i) {
        const Hover::Command c = hover.step({height_ft, false, 0.0, 0.0, 0.0});
        f.aircraft.set_lift_system(c.lift);
        f.fly(c.controls);
        within_its_drift(spec, hover);
        if (std::abs(hover.height_ft() - height_ft) > 10.0) {
            return static_cast<double>(i) * dt / 60.0;
        }
    }
    throw std::runtime_error("still hovering an hour on");
}

// **A vertical landing**: lifted to `altitude_ft` and settled (lift_to_hover),
// then let down; the sink, ft/min, as its wheels first touch. Throws if it
// drifts more than `most_drift_ft` from where it rose, or has not touched in
// three minutes.
double vertical_landing(const std::filesystem::path& root, const PublishedFigures& figures,
                        const FigureSpec& spec) {
    Flight f(root, figures, spec, on_the_runway());
    Hover hover(f.aircraft);
    const double height_ft = condition(spec, "altitude_ft");
    lift_to_hover(f, hover, height_ft);
    for (int i = 0; i < steps(180); ++i) {
        const Hover::Command c = hover.step({height_ft, true, 0.0, 0.0, 0.0});
        f.aircraft.set_lift_system(c.lift);
        f.fly(c.controls);
        within_its_drift(spec, hover);
        if (f.aircraft.property("gear/wow") > 0.5) {
            return -f.aircraft.state().climb_rate_fpm;
        }
    }
    throw std::runtime_error("not down three minutes after letting down from the hover");
}

// **What a transition is held to**: her attitude within `most_pitch_deg`
// nose up or down and `most_bank_deg` either way, her wheels off the
// ground, and her height no more than `most_rise_ft` above `altitude_ft`,
// every step; and the most she has sunk below `altitude_ft`.
struct TransitionWatch {
    double height_ft;
    double most_pitch_deg;
    double most_bank_deg;
    double most_rise_ft;
    double most_lost_ft = 0.0;

    void see(const Aircraft& a, const Transition& t) {
        const AircraftState s = a.state();
        most_lost_ft = std::max(most_lost_ft, height_ft - s.height_above_ground_ft);
        std::string what;
        if (std::abs(s.pitch_deg) > most_pitch_deg) {
            what = "her pitch reached " + std::to_string(s.pitch_deg) + " degrees";
        } else if (std::abs(s.roll_deg) > most_bank_deg) {
            what = "her bank reached " + std::to_string(s.roll_deg) + " degrees";
        } else if (a.property("gear/wow") > 0.5) {
            what = "she touched the ground";
        } else if (s.height_above_ground_ft - height_ft > most_rise_ft) {
            what = "she rose " + std::to_string(s.height_above_ground_ft - height_ft) +
                   " ft";
        }
        if (!what.empty()) {
            throw std::runtime_error(
                what + " at " + std::to_string(s.airspeed_kts) + " KCAS, " +
                std::to_string(s.height_above_ground_ft) + " ft, stage " +
                std::to_string(static_cast<int>(t.stage())));
        }
    }
};

// **From wing-borne flight to a hover** (sim/transition.hpp): begun level
// at `altitude_ft` above flat ground at `speed_kcas`, trimmed, and asked for a
// hover at the same height; once the hover law has her, held `seconds`
// more. The most she sinks below `altitude_ft` on the way, ft; throws if
// her attitude passes `most_pitch_deg` or `most_bank_deg`, if she touches
// the ground, if she is not hovering in ten minutes, or if she drifts more
// than `most_drift_ft` from the point the hover law took her over.
double transition_to_hover(const std::filesystem::path& root,
                           const PublishedFigures& figures, const FigureSpec& spec) {
    const double height_ft = condition(spec, "altitude_ft");
    InitialConditions ic = on_the_runway();
    ic.altitude_ft = height_ft;
    ic.terrain_elevation_ft = 0.0;
    ic.airspeed_kts = condition(spec, "speed_kcas");
    ic.gear = 0.0;
    ic.trim = true;
    Flight f(root, figures, spec, ic);
    Hover::Command flying;
    flying.controls = trimmed_controls(f.aircraft);
    Transition transition(f.aircraft, flying);
    TransitionWatch watch{height_ft, condition(spec, "most_pitch_deg"),
                          condition(spec, "most_bank_deg"),
                          condition(spec, "most_rise_ft")};
    const Transition::Target target{true, height_ft, condition(spec, "speed_kcas"), false, {}, {}};
    for (int i = 0; i < steps(600); ++i) {
        const Hover::Command c = transition.step(target);
        f.aircraft.set_lift_system(c.lift);
        f.fly(c.controls);
        watch.see(f.aircraft, transition);
        if (transition.stage() == Transition::Stage::hovering) {
            for (int j = 0; j < steps(condition(spec, "seconds")); ++j) {
                const Hover::Command h = transition.step(target);
                f.aircraft.set_lift_system(h.lift);
                f.fly(h.controls);
                watch.see(f.aircraft, transition);
                within_its_drift(spec, *transition.hover());
            }
            return watch.most_lost_ft;
        }
    }
    throw std::runtime_error("not hovering ten minutes after a hover was asked");
}

// **From a hover to wing-borne flight** (sim/transition.hpp): converted on
// flat ground and lifted to `altitude_ft` by the transition law's hover,
// settled a minute, then asked for wing-borne flight at `speed_kcas` at the same
// height. The most she sinks below `altitude_ft` from then until she is
// converted back and within 5 knots of `speed_kcas` for ten seconds, ft; throws as
// transition_to_hover does, or if that is not done in five minutes.
double transition_from_hover(const std::filesystem::path& root,
                             const PublishedFigures& figures, const FigureSpec& spec) {
    const double height_ft = condition(spec, "altitude_ft");
    const double kcas = condition(spec, "speed_kcas");
    Flight f(root, figures, spec, on_the_runway());
    Transition transition(f.aircraft, Hover::Command{});
    int settled = 0;
    for (int i = 0; settled < steps(60); ++i) {
        if (i == steps(180)) {
            throw std::runtime_error("not hovering three minutes after lifting");
        }
        const Hover::Command c = transition.step({true, height_ft, kcas, false, {}, {}});
        f.aircraft.set_lift_system(c.lift);
        f.fly(c.controls);
        settled = std::abs(f.aircraft.state().height_above_ground_ft - height_ft) < 2.0
                      ? settled + 1
                      : 0;
    }
    TransitionWatch watch{height_ft, condition(spec, "most_pitch_deg"),
                          condition(spec, "most_bank_deg"),
                          condition(spec, "most_rise_ft")};
    const Transition::Target target{false, height_ft, kcas, false, {}, {}};
    int there = 0;
    for (int i = 0; i < steps(300); ++i) {
        const Hover::Command c = transition.step(target);
        f.aircraft.set_lift_system(c.lift);
        f.fly(c.controls);
        watch.see(f.aircraft, transition);
        const bool done =
            transition.stage() == Transition::Stage::wing_borne &&
            f.aircraft.property("fcs/stovl-pos-norm") <= 0.0 &&
            std::abs(f.aircraft.property("velocities/vc-kts") - kcas) < 5.0;
        there = done ? there + 1 : 0;
        if (there == steps(10)) {
            return watch.most_lost_ft;
        }
    }
    throw std::runtime_error("not wing-borne at " + std::to_string(kcas) +
                             " KCAS five minutes after leaving the hover");
}

// **A short take-off**, as the F-35B's requirement states it: in air
// `temperature_offset_c` warmer than standard, into `headwind_kt`. Converted
// on the brakes, the nozzle and the fan's thrust at `roll_deg` from straight
// aft, at full STOVL power; the brakes off, and at `rotate_kcas` the nozzle
// and the fan swung to `lift_deg` and the nose raised to `strike_margin_deg`
// under the attitude her tail strikes at (Aircraft::stance, as the departure
// and the lander keep from it), on the stabilator and on the thrust split
// (`rotate_pitch_gain` a degree short, `rotate_rate_gain` a radian a second).
// The ground covered from the brakes' release to the wheels leaving it;
// throws if her tail would strike, or if she does not climb on to 50 ft
// above where she stood without touching again.
double short_takeoff(const std::filesystem::path& root, const PublishedFigures& figures,
                     const FigureSpec& spec) {
    const InitialConditions ic = on_the_runway();
    Flight f(root, figures, spec, ic);
    Conditions air;
    air.temperature_offset_c = condition(spec, "temperature_offset_c");
    const double wind_mps = condition(spec, "headwind_kt") * 0.514444;
    const double heading_rad = ic.heading_deg * 3.14159265358979323846 / 180.0;
    air.wind_north_mps = -wind_mps * std::cos(heading_rad);
    air.wind_east_mps = -wind_mps * std::sin(heading_rad);
    f.aircraft.set_weather(std::make_shared<SteadyWeather>(air));

    LiftSystem lift;
    lift.stovl = 1.0;
    lift.fan_deg = condition(spec, "roll_deg");
    lift.nozzle_deg = lift.fan_deg;
    Controls c;
    c.left_brake = c.right_brake = 1.0;
    // Converted at idle on the brakes; then the brakes off and the throttle
    // open together, so that the engine's spooling is in the distance.
    for (int i = 0; i < steps(10); ++i) {
        f.aircraft.set_lift_system(lift);
        c.rudder = f.pilot.steer_to(ic.heading_deg);
        f.fly(c);
    }
    if (f.aircraft.property("fcs/stovl-pos-norm") < 1.0 ||
        f.aircraft.property("velocities/vg-fps") > 0.1) {
        throw std::runtime_error("not converted and standing after ten seconds on the brakes");
    }
    c.left_brake = c.right_brake = 0.0;
    c.throttle = 1.0;
    const Aircraft::Stance stance = f.aircraft.stance();
    if (!stance.found || stance.tail_wheel || stance.strike_pitch_deg >= 90.0) {
        throw std::runtime_error("her airframe gives no attitude her tail strikes at");
    }
    const double pitch_deg = stance.strike_pitch_deg - condition(spec, "strike_margin_deg");
    const double standing_ft = f.aircraft.property("position/h-agl-ft");
    const double rotate = condition(spec, "rotate_kcas");
    std::optional<double> lift_off_ft;
    double ground_ft = 0.0;
    bool rotated = false;
    for (int i = 0; i < steps(60); ++i) {
        rotated = rotated || f.aircraft.property("velocities/vc-kts") >= rotate;
        if (rotated) {
            // Rotated on the stabilator and the thrust split together: the
            // split sends the nozzle's thrust to the fan, ahead of her
            // centre of gravity, the total unchanged.
            lift.nozzle_deg = lift.fan_deg = condition(spec, "lift_deg");
            c.elevator = f.pilot.pitch_to(pitch_deg);
            lift.split = std::clamp(
                condition(spec, "rotate_pitch_gain") * (pitch_deg - f.aircraft.property("attitude/theta-deg")) -
                    condition(spec, "rotate_rate_gain") * f.aircraft.property("velocities/q-rad_sec"),
                -1.0, 1.0);
        }
        const bool down = f.aircraft.property("gear/wow") > 0.5;
        if (down && f.aircraft.property("attitude/theta-deg") >= stance.strike_pitch_deg) {
            throw std::runtime_error("her tail struck the runway at " +
                                     std::to_string(f.aircraft.property("attitude/theta-deg")) + " degrees");
        }
        c.rudder = down ? f.pilot.steer_to(ic.heading_deg) : f.pilot.coordinate();
        c.aileron = down ? 0.0 : f.pilot.roll_to(0.0);
        f.aircraft.set_lift_system(lift);
        f.fly(c);
        if (!lift_off_ft) {
            ground_ft += f.aircraft.property("velocities/vg-fps") * dt;
            if (f.aircraft.property("gear/wow") < 0.5) {
                lift_off_ft = ground_ft;
            }
        } else if (f.aircraft.property("gear/wow") > 0.5) {
            throw std::runtime_error("she touched the runway again after leaving it");
        }
        if (lift_off_ft && f.aircraft.property("position/h-agl-ft") > standing_ft + 50.0) {
            return *lift_off_ft;
        }
    }
    throw std::runtime_error(lift_off_ft ? "not 50 ft up a minute after the brakes came off"
                                         : "still on the ground a minute after the brakes came off");
}

using FlightFn = std::function<double(const std::filesystem::path&,
                                      const PublishedFigures&, const FigureSpec&)>;

const std::vector<std::pair<std::string, FlightFn>>& flights() {
    static const std::vector<std::pair<std::string, FlightFn>> all = {
        {"static_rpm", static_rpm},
        {"rated_power", rated_power},
        {"takeoff_ground_roll", takeoff_ground_roll},
        {"takeoff_distance", takeoff_distance},
        {"takeoff_swing", takeoff_swing},
        {"climb_rate", climb_rate},
        {"time_to_altitude", time_to_altitude},
        {"level_speed", level_speed},
        {"cruise_speed", cruise_speed},
        {"glide_ratio", glide_ratio},
        {"stall_speed", stall_speed},
        {"turn_rate", turn_rate},
        {"safety_speed", safety_speed},
        {"single_engine_ceiling", single_engine_ceiling},
        {"takeoff_field_length", takeoff_field_length},
        {"climb_gradient_one_engine", climb_gradient_one_engine},
        {"level_mach", level_mach},
        {"best_level_mach", best_level_mach},
        {"climb_at_altitude", climb_at_altitude},
        {"sustained_turn_rate", sustained_turn_rate},
        {"max_climb_rate", max_climb_rate},
        {"service_ceiling", service_ceiling},
        {"ceiling_on_the_autopilot", ceiling_on_the_autopilot},
        {"acceleration_time", acceleration_time},
        {"cruise_range", cruise_range},
        {"water_takeoff", water_takeoff},
        {"draught", draught},
        {"hover_thrust", hover_thrust},
        {"hover_height_held", hover_height_held},
        {"vertical_landing", vertical_landing},
        {"short_takeoff", short_takeoff},
        {"hover_endurance", hover_endurance},
        {"transition_to_hover", transition_to_hover},
        {"transition_from_hover", transition_from_hover},
    };
    return all;
}

const FlightFn* flight_for(const std::string& name) {
    for (const auto& [n, fn] : flights()) {
        if (n == name) {
            return &fn;
        }
    }
    return nullptr;
}

std::string collapse_whitespace(const std::string& text) {
    std::istringstream in(text);
    std::string word;
    std::string out;
    while (in >> word) {
        out += (out.empty() ? "" : " ") + word;
    }
    return out;
}

FigureLoading read_loading(JSBSim::Element* loading) {
    FigureLoading out;
    out.total_lbs = loading->GetAttributeValueAsNumber("total_lbs");
    for (JSBSim::Element* e = loading->FindElement("pointmass"); e != nullptr;
         e = loading->FindNextElement("pointmass")) {
        out.loading
            .pointmass_lbs[static_cast<int>(e->GetAttributeValueAsNumber("index"))] =
            e->GetAttributeValueAsNumber("lbs");
    }
    for (JSBSim::Element* e = loading->FindElement("tank"); e != nullptr;
         e = loading->FindNextElement("tank")) {
        out.loading.tank_lbs[static_cast<int>(e->GetAttributeValueAsNumber("index"))] =
            e->GetAttributeValueAsNumber("lbs");
    }
    return out;
}

} // namespace

std::vector<std::string> known_figures() {
    std::vector<std::string> names;
    for (const auto& [name, fn] : flights()) {
        names.push_back(name);
    }
    return names;
}

namespace {

PublishedFigures read_figures_file(const std::filesystem::path& file);
thread_local std::uint64_t parsed_here = 0;

} // namespace

std::uint64_t figures_files_parsed_on_this_thread() {
    return parsed_here;
}

PublishedFigures read_published_figures(const std::filesystem::path& file) {
    // Kept by its contents, byte for byte: a file written again with other
    // figures of the same size within the clock's resolution - as a test
    // rewrites one - is read again, which its size and time written did
    // not see (Windows CI, review of #565). The read is cheap; the parse
    // is what is kept.
    struct Kept {
        std::string bytes;
        PublishedFigures figures;
    };
    static std::mutex lock;
    static std::map<std::string, Kept> kept;
    std::string bytes;
    {
        std::ifstream in(file, std::ios::binary);
        if (!in) {
            return read_figures_file(file); // and so throws as it cannot be read
        }
        bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    const std::lock_guard<std::mutex> held(lock);
    const std::string key = file.string();
    if (const auto it = kept.find(key); it != kept.end() && it->second.bytes == bytes) {
        return it->second.figures;
    }
    PublishedFigures figures = read_figures_file(file);
    kept[key] = Kept{std::move(bytes), figures};
    return figures;
}

namespace {

PublishedFigures read_figures_file(const std::filesystem::path& file) {
    ++parsed_here;
    JSBSim::FGXMLFileRead reader;
    const std::u8string utf8 = file.u8string();
    JSBSim::Element* root = reader.LoadXMLDocument(
        SGPath::fromUtf8(std::string(utf8.begin(), utf8.end())), false);
    if (root == nullptr || root->GetName() != "published_figures") {
        throw std::runtime_error("no <published_figures> in " + file.string());
    }

    PublishedFigures out;
    out.model = root->GetAttributeValue("aircraft");
    if (!root->HasAttribute("flaps_full_deg")) {
        throw std::runtime_error(file.string() +
                                 " does not give flaps_full_deg, the flaps' travel");
    }
    out.flaps_full_deg = root->GetAttributeValueAsNumber("flaps_full_deg");
    if (root->HasAttribute("go_around_flaps_deg")) {
        out.go_around_flaps_deg = root->GetAttributeValueAsNumber("go_around_flaps_deg");
        if (!(*out.go_around_flaps_deg >= 0.0 &&
              *out.go_around_flaps_deg < out.flaps_full_deg)) {
            throw std::runtime_error(file.string() +
                                     " gives a go_around_flaps_deg that is not between 0 and "
                                     "its full flap");
        }
    }
    if (root->HasAttribute("throttle_lag_s")) {
        // JSBSim refuses a word that is not a number, NaN among them, in its
        // own words; this names the attribute.
        try {
            out.throttle_lag_s = root->GetAttributeValueAsNumber("throttle_lag_s");
        } catch (const std::runtime_error& e) {
            throw std::runtime_error(file.string() +
                                     " gives a throttle_lag_s that is not a number: " +
                                     e.what());
        }
        if (!(out.throttle_lag_s > 0.0 && out.throttle_lag_s <= 5.0)) {
            throw std::runtime_error(
                file.string() + " gives a throttle_lag_s that is not over 0 and at most 5");
        }
    }
    // **No more than 20 knots**: twice the one published warning found, the
    // Mosquito's 10 (A.P. 2019E, 1950, para. 43 (ii)), and four times the
    // rule's least (14 CFR 25.207(c)). A margin past it is more likely a
    // stall speed written where a margin belongs than a warning: refused.
    if (root->HasAttribute("stall_warning_kts")) {
        out.stall_warning_kts = root->GetAttributeValueAsNumber("stall_warning_kts");
        if (!(out.stall_warning_kts > 0.0 && out.stall_warning_kts <= 20.0)) {
            throw std::runtime_error(file.string() +
                                     " gives a stall_warning_kts that is not above 0 and at "
                                     "most 20");
        }
    }
    if (root->HasAttribute("approach_speedbrake")) {
        out.approach_speedbrake = root->GetAttributeValueAsNumber("approach_speedbrake");
        if (!(out.approach_speedbrake >= 0.0 && out.approach_speedbrake <= 1.0)) {
            throw std::runtime_error(file.string() +
                                     " gives an approach_speedbrake outside 0 to 1");
        }
    }
    // **A touchdown the gear cannot take is refused**, not flown: past
    // what the server judges the gear to take (sim/crash.hpp), the flare
    // would aim to wreck her.
    if (root->HasAttribute("touchdown_fpm")) {
        out.touchdown_fpm = root->GetAttributeValueAsNumber("touchdown_fpm");
        if (!(out.touchdown_fpm > 0.0 && out.touchdown_fpm < gear_takes_fps * 60.0)) {
            throw std::runtime_error(file.string() +
                                     " gives a touchdown_fpm that is not above 0 and under "
                                     "the 600 ft/min the gear takes");
        }
    }
    // **A rotation rate that is no rotation, or a snatch, is refused.**
    // Airline and certification practice is two to four degrees a second;
    // ten is past anything a pilot would fly.
    if (root->HasAttribute("rotation_degps")) {
        out.rotation_degps = root->GetAttributeValueAsNumber("rotation_degps");
        if (!(out.rotation_degps > 0.0 && out.rotation_degps <= 10.0)) {
            throw std::runtime_error(file.string() +
                                     " gives a rotation_degps that is not above 0 and at "
                                     "most 10");
        }
    }
    // **A rate-loop gain that is none, or more than the whole stick for a
    // degree a second, is refused.**
    if (root->HasAttribute("rotation_stick_per_degps")) {
        out.rotation_stick_per_degps =
            root->GetAttributeValueAsNumber("rotation_stick_per_degps");
        if (!(out.rotation_stick_per_degps > 0.0 && out.rotation_stick_per_degps <= 1.0)) {
            throw std::runtime_error(file.string() +
                                     " gives a rotation_stick_per_degps that is not above 0 "
                                     "and at most 1");
        }
    }
    // **An elevator that moves nothing, or a coefficient past any
    // aeroplane's, is refused.**
    if (root->HasAttribute("elevator_full_cm")) {
        out.elevator_full_cm = root->GetAttributeValueAsNumber("elevator_full_cm");
        if (!(out.elevator_full_cm > 0.0 && out.elevator_full_cm <= 2.0)) {
            throw std::runtime_error(file.string() +
                                     " gives an elevator_full_cm that is not above 0 and at "
                                     "most 2");
        }
    }
    // **A stick that comes back at or below half her reference speed, where
    // it is already fully back, or above it, is refused.**
    if (root->HasAttribute("stick_back_from_vref")) {
        out.stick_back_from_vref = root->GetAttributeValueAsNumber("stick_back_from_vref");
        if (!(out.stick_back_from_vref > 0.5 && out.stick_back_from_vref <= 1.0)) {
            throw std::runtime_error(file.string() +
                                     " gives a stick_back_from_vref that is not above 0.5 and "
                                     "at most 1");
        }
    }
    // **A gust additive that adds nothing, or more than the whole gust, is
    // refused**, and so is a most that is none or past Boeing's 20 kt.
    if (root->HasAttribute("gust_additive_share")) {
        out.gust_additive_share = root->GetAttributeValueAsNumber("gust_additive_share");
        if (!(out.gust_additive_share > 0.0 && out.gust_additive_share <= 1.0)) {
            throw std::runtime_error(file.string() +
                                     " gives a gust_additive_share that is not above 0 and "
                                     "at most 1");
        }
    }
    if (root->HasAttribute("most_gust_additive_kts")) {
        out.most_gust_additive_kts = root->GetAttributeValueAsNumber("most_gust_additive_kts");
        if (!(out.most_gust_additive_kts > 0.0 && out.most_gust_additive_kts <= 20.0)) {
            throw std::runtime_error(file.string() +
                                     " gives a most_gust_additive_kts that is not above 0 "
                                     "and at most 20");
        }
    }
    // **An aileron gain that is none, or past the whole aileron for a degree
    // of bank, is refused**; and a nose rate that is none, or past the six
    // degrees a second the flare's attitude itself is let move at.
    if (root->HasAttribute("gusty_aileron_per_deg")) {
        out.gusty_aileron_per_deg = root->GetAttributeValueAsNumber("gusty_aileron_per_deg");
        if (!(out.gusty_aileron_per_deg > 0.0 && out.gusty_aileron_per_deg <= 1.0)) {
            throw std::runtime_error(file.string() +
                                     " gives a gusty_aileron_per_deg that is not above 0 and "
                                     "at most 1");
        }
    }
    if (root->HasAttribute("gusty_closing_nose_degps")) {
        out.gusty_closing_nose_degps = root->GetAttributeValueAsNumber("gusty_closing_nose_degps");
        if (!(out.gusty_closing_nose_degps > 0.0 && out.gusty_closing_nose_degps <= 6.0)) {
            throw std::runtime_error(file.string() +
                                     " gives a gusty_closing_nose_degps that is not above 0 "
                                     "and at most 6");
        }
    }
    // **A retard height that is none, or above the 50 ft a flare begins
    // under, is refused**; and a nose let down that is none, or past ten
    // degrees.
    if (root->HasAttribute("gusty_retard_ft")) {
        out.gusty_retard_ft = root->GetAttributeValueAsNumber("gusty_retard_ft");
        if (!(out.gusty_retard_ft > 0.0 && out.gusty_retard_ft <= 50.0)) {
            throw std::runtime_error(file.string() +
                                     " gives a gusty_retard_ft that is not above 0 and at "
                                     "most 50");
        }
    }
    if (root->HasAttribute("gusty_most_nose_down_deg")) {
        out.gusty_most_nose_down_deg = root->GetAttributeValueAsNumber("gusty_most_nose_down_deg");
        if (!(out.gusty_most_nose_down_deg > 0.0 && out.gusty_most_nose_down_deg <= 10.0)) {
            throw std::runtime_error(file.string() +
                                     " gives a gusty_most_nose_down_deg that is not above 0 "
                                     "and at most 10");
        }
    }
    // **A pitch gains' speed that is none, or past 300 knots, is refused**;
    // and a flare's lead that is none, or past a second.
    if (root->HasAttribute("pitch_gains_kcas")) {
        out.pitch_gains_kcas = root->GetAttributeValueAsNumber("pitch_gains_kcas");
        if (!(out.pitch_gains_kcas > 0.0 && out.pitch_gains_kcas <= 300.0)) {
            throw std::runtime_error(file.string() +
                                     " gives a pitch_gains_kcas that is not above 0 and at "
                                     "most 300");
        }
    }
    if (root->HasAttribute("flare_lead_s")) {
        out.flare_lead_s = root->GetAttributeValueAsNumber("flare_lead_s");
        if (!(out.flare_lead_s > 0.0 && out.flare_lead_s <= 1.0)) {
            throw std::runtime_error(file.string() +
                                     " gives a flare_lead_s that is not above 0 and at most 1");
        }
    }
    // **A yaw rate pedal gain that is not above 0, or past a full pedal for
    // a degree a second, is refused.**
    if (root->HasAttribute("yaw_rate_pedal_per_degps")) {
        out.yaw_rate_pedal_per_degps = root->GetAttributeValueAsNumber("yaw_rate_pedal_per_degps");
        if (!(out.yaw_rate_pedal_per_degps > 0.0 && out.yaw_rate_pedal_per_degps <= 1.0)) {
            throw std::runtime_error(file.string() +
                                     " gives a yaw_rate_pedal_per_degps that is not above 0 and "
                                     "at most 1");
        }
    }
    // **A roll-out stick gain that is not above 0, or past a full stick for a
    // degree a second, is refused.**
    if (root->HasAttribute("roll_out_stick_per_degps")) {
        out.roll_out_stick_per_degps = root->GetAttributeValueAsNumber("roll_out_stick_per_degps");
        if (!(out.roll_out_stick_per_degps > 0.0 && out.roll_out_stick_per_degps <= 1.0)) {
            throw std::runtime_error(file.string() +
                                     " gives a roll_out_stick_per_degps that is not above 0 and "
                                     "at most 1");
        }
    }
    // **A roll-out track rudder that is not above 0, or past a full rudder
    // for half a degree, is refused; so is a share of the roll-out's yaw
    // damping that is not above 0 or is more than all of it.**
    if (root->HasAttribute("roll_out_track_rudder_per_deg")) {
        out.roll_out_track_rudder_per_deg =
            root->GetAttributeValueAsNumber("roll_out_track_rudder_per_deg");
        if (!(out.roll_out_track_rudder_per_deg > 0.0 &&
              out.roll_out_track_rudder_per_deg <= 2.0)) {
            throw std::runtime_error(file.string() +
                                     " gives a roll_out_track_rudder_per_deg that is not above "
                                     "0 and at most 2");
        }
    }
    if (root->HasAttribute("roll_out_yaw_damping_share")) {
        out.roll_out_yaw_damping_share =
            root->GetAttributeValueAsNumber("roll_out_yaw_damping_share");
        if (!(out.roll_out_yaw_damping_share > 0.0 && out.roll_out_yaw_damping_share <= 1.0)) {
            throw std::runtime_error(file.string() +
                                     " gives a roll_out_yaw_damping_share that is not above 0 "
                                     "and at most 1");
        }
    }
    // **A landing that is neither three-point nor on her wheels is refused.**
    if (root->HasAttribute("lands")) {
        const std::string lands = root->GetAttributeValue("lands");
        if (lands != "three_point" && lands != "wheels") {
            throw std::runtime_error(file.string() + " gives lands=\"" + lands +
                                     "\", which is neither three_point nor wheels");
        }
        out.three_point = lands == "three_point";
    }
    if (root->HasAttribute("demonstrated_crosswind_kts")) {
        out.demonstrated_crosswind_kts =
            root->GetAttributeValueAsNumber("demonstrated_crosswind_kts");
        if (!(out.demonstrated_crosswind_kts > 0.0 && out.demonstrated_crosswind_kts <= 60.0)) {
            throw std::runtime_error(file.string() +
                                     " gives a demonstrated_crosswind_kts that is not above 0 "
                                     "and at most 60");
        }
    }
    for (const auto& [name, field] :
         {std::pair<const char*, double*>{"on_final_headwind_kts", &out.on_final_headwind_kts},
          std::pair<const char*, double*>{"on_final_tailwind_kts", &out.on_final_tailwind_kts},
          std::pair<const char*, double*>{"on_final_crosswind_kts",
                                          &out.on_final_crosswind_kts}}) {
        if (root->HasAttribute(name)) {
            *field = root->GetAttributeValueAsNumber(name);
            if (!(*field >= 0.0 && *field <= 60.0)) {
                throw std::runtime_error(file.string() + " gives an " + name +
                                         " that is not from 0 to 60");
            }
        }
    }
    if (JSBSim::Element* source = root->FindElement("source")) {
        out.source = collapse_whitespace(source->GetDataLine());
    }

    std::string first_loading;
    for (JSBSim::Element* e = root->FindElement("loading"); e != nullptr;
         e = root->FindNextElement("loading")) {
        const std::string name = e->GetAttributeValue("name");
        if (out.loadings.count(name) != 0) {
            throw std::runtime_error(file.string() + " has two loadings named '" +
                                     name + "'");
        }
        out.loadings[name] = read_loading(e);
        if (out.loadings.size() == 1) {
            first_loading = name;
            out.first_loading = name;
            out.total_lbs = out.loadings[name].total_lbs;
            out.loading = out.loadings[name].loading;
        }
    }
    if (out.loadings.empty()) {
        throw std::runtime_error(file.string() + " has no <loading>");
    }

    for (JSBSim::Element* e = root->FindElement("figure"); e != nullptr;
         e = root->FindNextElement("figure")) {
        FigureSpec spec;
        spec.name = e->GetAttributeValue("name");
        spec.flight = e->HasAttribute("flight") ? e->GetAttributeValue("flight") : spec.name;
        spec.loading =
            e->HasAttribute("loading") ? e->GetAttributeValue("loading") : first_loading;
        spec.unit = e->GetAttributeValue("unit");
        if (e->HasAttribute("from")) {
            const std::string from = e->GetAttributeValue("from");
            if (from == "measured") {
                spec.measured = true;
            } else if (from != "published") {
                throw std::runtime_error(file.string() + " says figure '" + spec.name +
                                         "' is from '" + from +
                                         "', and a figure is from 'published' or "
                                         "'measured'");
            }
        }
        if (flight_for(spec.flight) == nullptr) {
            throw std::runtime_error(file.string() + " measures figure '" + spec.name +
                                     "' by flight '" + spec.flight +
                                     "', which does not exist");
        }
        if (out.loadings.count(spec.loading) == 0) {
            throw std::runtime_error(file.string() + " flies figure '" + spec.name +
                                     "' at loading '" + spec.loading +
                                     "', which it does not have");
        }
        std::string text;
        for (unsigned i = 0; i < e->GetNumDataLines(); ++i) {
            text += e->GetDataLine(i) + " ";
        }
        spec.source = collapse_whitespace(text);

        if (e->HasAttribute("min") && e->HasAttribute("max")) {
            spec.low = e->GetAttributeValueAsNumber("min");
            spec.high = e->GetAttributeValueAsNumber("max");
            spec.published = (spec.low + spec.high) / 2.0;
        } else if (e->HasAttribute("value") && e->HasAttribute("tolerance_percent")) {
            spec.published = e->GetAttributeValueAsNumber("value");
            const double t = std::abs(spec.published) *
                             e->GetAttributeValueAsNumber("tolerance_percent") / 100.0;
            spec.low = spec.published - t;
            spec.high = spec.published + t;
        } else if (e->HasAttribute("value") && e->HasAttribute("tolerance")) {
            spec.published = e->GetAttributeValueAsNumber("value");
            spec.low = spec.published - e->GetAttributeValueAsNumber("tolerance");
            spec.high = spec.published + e->GetAttributeValueAsNumber("tolerance");
        } else {
            throw std::runtime_error(
                "figure " + spec.name + " in " + file.string() +
                " gives neither min and max nor a value and a tolerance");
        }

        for (const char* key : {"flaps_deg",
                                "lift_off_kcas",
                                "speed_kcas",
                                "altitude_ft",
                                "rpm",
                                "bank_deg",
                                "boost_psi",
                                "gear",
                                "entry_kcas",
                                "fs_gear_above_ft",
                                "radiators_open",
                                "gear_change_boost_drop",
                                "manifold_inhg",
                                "lean",
                                "takeoff_pitch_deg",
                                "mach",
                                "throttle",
                                "from_kcas",
                                "to_kcas",
                                "rate_fpm",
                                "mach_to",
                                "fuel_frozen",
                                "altitude_to_ft",
                                "propeller_lever",
                                "running_pitch_deg",
                                "rotate_kcas",
                                "keel_aft_ft",
                                "keel_below_ft",
                                "clmax",
                                "steady",
                                "alpha_limited",
                                "speed_falls_kt_per_1000_ft",
                                "seconds",
                                "most_drift_ft",
                                "crosswind_kt",
                                "temperature_offset_c",
                                "headwind_kt",
                                "roll_deg",
                                "lift_deg",
                                "strike_margin_deg",
                                "rotate_pitch_gain",
                                "rotate_rate_gain",
                                "most_pitch_deg",
                                "most_bank_deg",
                                "most_rise_ft"}) {
            if (e->HasAttribute(key)) {
                spec.conditions[key] = e->GetAttributeValueAsNumber(key);
            }
        }
        out.figures.push_back(std::move(spec));
    }

    // A speed the flight manual gives outright, at a loading: `<approach>`,
    // `<takeoff>`. At most one of each.
    const auto speed_at = [&](const char* tag, double& kcas, std::string& loading) {
        JSBSim::Element* e = root->FindElement(tag);
        if (e == nullptr) {
            return;
        }
        const std::string what = std::string("<") + tag + ">";
        if (!e->HasAttribute("kcas") || !e->HasAttribute("loading")) {
            throw std::runtime_error(file.string() + " gives an " + what +
                                     " without its kcas and loading");
        }
        kcas = e->GetAttributeValueAsNumber("kcas");
        loading = e->GetAttributeValue("loading");
        if (!(kcas > 0.0)) {
            throw std::runtime_error(file.string() + " gives an " + what +
                                     " speed not above 0");
        }
        if (out.loadings.count(loading) == 0) {
            throw std::runtime_error(file.string() + " gives its " + what +
                                     " speed at loading '" + loading +
                                     "', which it does not have");
        }
        if (root->FindNextElement(tag) != nullptr) {
            throw std::runtime_error(file.string() + " gives two " + what + " speeds");
        }
    };
    speed_at("approach", out.approach_kcas, out.approach_loading);
    if (JSBSim::Element* e = root->FindElement("approach");
        e != nullptr && e->HasAttribute("flaps_deg")) {
        out.approach_flaps_deg = e->GetAttributeValueAsNumber("flaps_deg");
        if (!(out.approach_flaps_deg >= 0.0)) {
            throw std::runtime_error(file.string() +
                                     " gives an <approach> flap below 0 degrees");
        }
    }
    if (JSBSim::Element* schedule = root->FindElement("flap_manoeuvre_speeds")) {
        // **Over her approach speed**: the `<approach>` the file gives, or
        // the one worked from her landing stall (sim::approach_speeds) - the
        // A380's, whose flight manual is not public.
        const bool stalls = std::any_of(out.figures.begin(), out.figures.end(),
                                        [](const FigureSpec& spec) {
                                            return spec.flight == "stall_speed";
                                        });
        if (out.approach_kcas <= 0.0 && !stalls) {
            throw std::runtime_error(file.string() + " gives flap manoeuvre speeds over an "
                                     "approach speed it neither gives nor has a stall to "
                                     "work from");
        }
        for (JSBSim::Element* flap = schedule->FindElement("flap"); flap != nullptr;
             flap = schedule->FindNextElement("flap")) {
            const double deg = flap->GetAttributeValueAsNumber("deg");
            const double over = flap->GetAttributeValueAsNumber("over_approach_kts");
            if (!(deg >= 0.0) || !(over >= 0.0)) {
                throw std::runtime_error(file.string() + " gives a flap manoeuvre speed "
                                         "without a flap or a margin at or above 0");
            }
            out.flap_manoeuvre_over_approach_kts.emplace_back(deg, over);
        }
        std::sort(out.flap_manoeuvre_over_approach_kts.begin(),
                  out.flap_manoeuvre_over_approach_kts.end());
    }
    speed_at("takeoff", out.takeoff_kcas, out.takeoff_loading);
    // **Every file gives the speeds a plan may fly it at**, once: an
    // aircraft without them could be planned at a speed it cannot hold.
    JSBSim::Element* speeds = root->FindElement("plan_speeds");
    if (speeds == nullptr || !speeds->HasAttribute("slowest_kcas") ||
        !speeds->HasAttribute("fastest_kcas") || !speeds->HasAttribute("weight_lbs")) {
        throw std::runtime_error(file.string() +
                                 " gives no <plan_speeds slowest_kcas=\"...\" "
                                 "fastest_kcas=\"...\" weight_lbs=\"...\">, the speeds a plan "
                                 "may fly it at and the weight they were measured at");
    }
    out.plan_slowest_kcas = speeds->GetAttributeValueAsNumber("slowest_kcas");
    out.plan_fastest_kcas = speeds->GetAttributeValueAsNumber("fastest_kcas");
    out.plan_weight_lbs = speeds->GetAttributeValueAsNumber("weight_lbs");
    if (!(out.plan_slowest_kcas > 0.0 && out.plan_fastest_kcas > out.plan_slowest_kcas &&
          out.plan_weight_lbs > 0.0)) {
        throw std::runtime_error(file.string() +
                                 " gives <plan_speeds> that are not above 0, the fastest above "
                                 "the slowest");
    }
    if (root->FindNextElement("plan_speeds") != nullptr) {
        throw std::runtime_error(file.string() + " gives <plan_speeds> twice");
    }
    // **And the slowest a glide may be flown at**, once, measured
    // (`glideslope_cli glide-speeds`): a copilot's glide slower stalls.
    JSBSim::Element* glide = root->FindElement("glide_speeds");
    if (glide == nullptr || !glide->HasAttribute("slowest_kcas")) {
        throw std::runtime_error(file.string() +
                                 " gives no <glide_speeds slowest_kcas=\"...\">, the slowest "
                                 "a glide may fly it at");
    }
    out.glide_slowest_kcas = glide->GetAttributeValueAsNumber("slowest_kcas");
    if (!(out.glide_slowest_kcas > 0.0)) {
        throw std::runtime_error(file.string() + " gives a <glide_speeds> not above 0");
    }
    if (root->FindNextElement("glide_speeds") != nullptr) {
        throw std::runtime_error(file.string() + " gives <glide_speeds> twice");
    }
    // **Take-off speeds measured from the model**, where nothing published
    // gives any (`glideslope_cli takeoff-speeds`): at most once, each above 0.
    if (JSBSim::Element* t = root->FindElement("takeoff_speeds"); t != nullptr) {
        for (const char* key : {"rotate_kcas", "climb_kcas", "flaps_deg", "weight_lbs"}) {
            if (!t->HasAttribute(key)) {
                throw std::runtime_error(file.string() + " gives <takeoff_speeds> without " +
                                         key);
            }
        }
        out.measured_rotate_kcas = t->GetAttributeValueAsNumber("rotate_kcas");
        out.measured_climb_kcas = t->GetAttributeValueAsNumber("climb_kcas");
        out.measured_takeoff_flaps_deg = t->GetAttributeValueAsNumber("flaps_deg");
        out.measured_takeoff_lbs = t->GetAttributeValueAsNumber("weight_lbs");
        if (!(out.measured_rotate_kcas > 0.0 &&
              out.measured_climb_kcas > out.measured_rotate_kcas &&
              out.measured_takeoff_flaps_deg >= 0.0 && out.measured_takeoff_lbs > 0.0)) {
            throw std::runtime_error(file.string() +
                                     " gives <takeoff_speeds> that are not above 0, its climb "
                                     "above its rotation");
        }
        if (root->FindNextElement("takeoff_speeds") != nullptr) {
            throw std::runtime_error(file.string() + " gives <takeoff_speeds> twice");
        }
    }
    // **The runway it needs to land, or why nothing says**: exactly one of
    // `<landing_distance>` and `<no_landing_distance>`, so that no aircraft
    // is left out of the landing's length check without its file saying so.
    JSBSim::Element* landing = root->FindElement("landing_distance");
    JSBSim::Element* no_landing = root->FindElement("no_landing_distance");
    if (root->GetNumElements("landing_distance") + root->GetNumElements("no_landing_distance") !=
        1) {
        throw std::runtime_error(file.string() +
                                 " must give one of <landing_distance ft=\"...\" basis=\"...\" "
                                 "factor=\"...\"> and <no_landing_distance>, the reason");
    }
    if (landing != nullptr) {
        for (const char* key : {"ft", "basis", "factor"}) {
            if (!landing->HasAttribute(key)) {
                throw std::runtime_error(file.string() + " gives <landing_distance> without " +
                                         key);
            }
        }
        const double ft = landing->GetAttributeValueAsNumber("ft");
        const double factor = landing->GetAttributeValueAsNumber("factor");
        out.landing_basis = landing->GetAttributeValue("basis");
        if (out.landing_basis != "over_50_ft_obstacle" && out.landing_basis != "field_length" &&
            out.landing_basis != "measured") {
            throw std::runtime_error(file.string() + " gives a <landing_distance> basis '" +
                                     out.landing_basis +
                                     "', not over_50_ft_obstacle, field_length or measured");
        }
        if (!(ft > 0.0 && factor >= 1.0)) {
            throw std::runtime_error(file.string() +
                                     " gives a <landing_distance> not above 0, or a factor "
                                     "below 1");
        }
        out.landing_need_m = ft * 0.3048 * factor;
        // A landing field length is the demonstrated distance over 0.6
        // (14 CFR 121.195(b)); the others are the distance itself.
        out.landing_distance_m =
            ft * 0.3048 * (out.landing_basis == "field_length" ? 0.6 : 1.0);
    }
    // **And a wet one, where her manual gives its own**: at most once, read as
    // the dry one is, and only beside a dry one.
    if (root->GetNumElements("wet_landing_distance") > 1) {
        throw std::runtime_error(file.string() + " gives <wet_landing_distance> twice");
    }
    if (JSBSim::Element* wet = root->FindElement("wet_landing_distance")) {
        for (const char* key : {"ft", "basis", "factor"}) {
            if (!wet->HasAttribute(key)) {
                throw std::runtime_error(file.string() + " gives <wet_landing_distance> without " +
                                         key);
            }
        }
        const double ft = wet->GetAttributeValueAsNumber("ft");
        const double factor = wet->GetAttributeValueAsNumber("factor");
        if (wet->GetAttributeValue("basis") != "over_50_ft_obstacle" || !(ft > 0.0 && factor >= 1.0) ||
            landing == nullptr) {
            throw std::runtime_error(file.string() +
                                     " gives a <wet_landing_distance> that is not over a 50 ft "
                                     "obstacle, not above 0, factored below 1, or without a dry "
                                     "<landing_distance>");
        }
        out.own_wet_landing_need_m = ft * 0.3048 * factor;
    }
    if (no_landing != nullptr && no_landing->GetNumDataLines() == 0) {
        throw std::runtime_error(file.string() + " gives <no_landing_distance> without its reason");
    }
    // **Her weight and centre-of-gravity envelope, or why none is
    // published**: one of `<cg_limits>` and `<no_cg_limits>`, once, so that no
    // aircraft is left unchecked by forgetting.
    if (root->GetNumElements("cg_limits") + root->GetNumElements("no_cg_limits") != 1) {
        throw std::runtime_error(file.string() +
                                 " must give one of <cg_limits unit=\"...\"> and "
                                 "<no_cg_limits>, the reason");
    }
    if (JSBSim::Element* none = root->FindElement("no_cg_limits")) {
        if (none->GetNumDataLines() == 0) {
            throw std::runtime_error(file.string() + " gives <no_cg_limits> without its reason");
        }
        for (unsigned i = 0; i < none->GetNumDataLines(); ++i) {
            out.cg_limits.unpublished += (i == 0 ? "" : " ") + none->GetDataLine(i);
        }
        out.cg_limits.unpublished = collapse_whitespace(out.cg_limits.unpublished);
    }
    if (JSBSim::Element* cg = root->FindElement("cg_limits")) {
        const std::string unit = cg->GetAttributeValue("unit");
        const bool inches = unit == "in" && cg->HasAttribute("offset_in");
        const bool chord = unit == "percent_mac" && cg->HasAttribute("lemac_in") &&
                           cg->HasAttribute("mac_in") && cg->GetAttributeValueAsNumber("mac_in") > 0.0;
        if (!inches && !chord) {
            throw std::runtime_error(file.string() +
                                     " gives <cg_limits> neither unit=\"in\" with offset_in nor "
                                     "unit=\"percent_mac\" with lemac_in and mac_in");
        }
        const auto on_model = [&](double published) {
            return inches ? published + cg->GetAttributeValueAsNumber("offset_in")
                          : cg->GetAttributeValueAsNumber("lemac_in") +
                                published / 100.0 * cg->GetAttributeValueAsNumber("mac_in");
        };
        for (unsigned i = 0; i < cg->GetNumDataLines(); ++i) {
            out.cg_limits.source += (i == 0 ? "" : " ") + cg->GetDataLine(i);
        }
        out.cg_limits.source = collapse_whitespace(out.cg_limits.source);
        for (JSBSim::Element* e = cg->FindElement("limit"); e != nullptr;
             e = cg->FindNextElement("limit")) {
            if (!e->HasAttribute("lbs") || !e->HasAttribute("forward") || !e->HasAttribute("aft")) {
                throw std::runtime_error(file.string() +
                                         " gives a <cg_limits> <limit> without lbs, forward and aft");
            }
            const CgLimit limit{e->GetAttributeValueAsNumber("lbs"),
                                on_model(e->GetAttributeValueAsNumber("forward")),
                                on_model(e->GetAttributeValueAsNumber("aft"))};
            if (!(limit.forward_in < limit.aft_in) ||
                (!out.cg_limits.limits.empty() && !(limit.lbs > out.cg_limits.limits.back().lbs))) {
                throw std::runtime_error(file.string() +
                                         " gives <cg_limits> whose limits are not lightest first, "
                                         "or a forward limit not ahead of its aft");
            }
            out.cg_limits.limits.push_back(limit);
        }
        if (out.cg_limits.limits.size() < 2 || out.cg_limits.source.empty()) {
            throw std::runtime_error(file.string() +
                                     " gives <cg_limits> without two limits or without its source");
        }
    }
    return out;
}

} // namespace

bool within_cg_limits(const CgLimits& limits, double lbs, double cg_in) {
    const std::vector<CgLimit>& l = limits.limits;
    if (l.size() < 2 || lbs < l.front().lbs || lbs > l.back().lbs) {
        return false;
    }
    for (std::size_t i = 1; i < l.size(); ++i) {
        if (lbs <= l[i].lbs) {
            const double f = (lbs - l[i - 1].lbs) / (l[i].lbs - l[i - 1].lbs);
            const double forward = l[i - 1].forward_in + f * (l[i].forward_in - l[i - 1].forward_in);
            const double aft = l[i - 1].aft_in + f * (l[i].aft_in - l[i - 1].aft_in);
            return cg_in >= forward && cg_in <= aft;
        }
    }
    return false;
}

double landing_need_m(const std::filesystem::path& data, const std::string& model) {
    return read_published_figures(data / "figures" / (model + ".xml")).landing_need_m;
}

double wet_landing_need_m(const std::filesystem::path& data, const std::string& model) {
    const PublishedFigures f = read_published_figures(data / "figures" / (model + ".xml"));
    return f.own_wet_landing_need_m > 0.0 ? f.own_wet_landing_need_m
                                          : f.landing_need_m * wet_landing_factor;
}

double landing_distance_m(const std::filesystem::path& data, const std::string& model) {
    return read_published_figures(data / "figures" / (model + ".xml"))
        .landing_distance_m;
}

PlanSpeeds plan_speeds(const std::filesystem::path& data, const std::string& model) {
    const PublishedFigures f = read_published_figures(data / "figures" / (model + ".xml"));
    return {f.plan_slowest_kcas, f.plan_fastest_kcas, f.plan_weight_lbs};
}

std::optional<FigureLoading> named_loading(const std::filesystem::path& data,
                                           const std::string& model, const std::string& name) {
    const std::filesystem::path file = data / "figures" / (model + ".xml");
    if (name.empty() || !std::filesystem::exists(file)) {
        return std::nullopt;
    }
    const PublishedFigures f = read_published_figures(file);
    const auto found = f.loadings.find(name);
    if (found == f.loadings.end()) {
        return std::nullopt;
    }
    return found->second;
}

std::optional<double> hover_most_lbs(const std::filesystem::path& data, const std::string& model) {
    const std::filesystem::path file =
        data / "jsbsim" / "aircraft" / model / (model + ".xml");
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        throw std::runtime_error("cannot read " + file.string());
    }
    const std::string text{std::istreambuf_iterator<char>(in), {}};
    // `<property value="39837">fcs/stovl-hover-most-lbs</property>`, as
    // the model's script writes it, and nothing else.
    static const std::regex property(
        R"re(<property\s+value\s*=\s*"([-+0-9.eE]+)"\s*>\s*fcs/stovl-hover-most-lbs\s*</property>)re");
    std::smatch m;
    if (!std::regex_search(text, m, property)) {
        return std::nullopt;
    }
    return std::stod(m[1].str());
}

std::vector<std::pair<std::string, double>> hover_loadings(const std::filesystem::path& data,
                                                           const std::string& model) {
    std::vector<std::pair<std::string, double>> out;
    const std::optional<double> most = hover_most_lbs(data, model);
    const std::filesystem::path file = data / "figures" / (model + ".xml");
    if (!most || !std::filesystem::exists(file)) {
        return out;
    }
    for (const auto& [name, loading] : read_published_figures(file).loadings) {
        if (!name.empty() && loading.total_lbs <= *most) {
            out.emplace_back(name, loading.total_lbs);
        }
    }
    std::sort(out.begin(), out.end(),
              [](const auto& a, const auto& b) { return a.second < b.second; });
    return out;
}

double glide_slowest_kts(const std::filesystem::path& data, const std::string& model) {
    return read_published_figures(data / "figures" / (model + ".xml")).glide_slowest_kcas;
}

void refuse_what_it_cannot_fly(const std::filesystem::path& data, const FlightPlan& plan,
                               const std::string& flown) {
    if (plan.aircraft != flown) {
        throw FlightPlanError("the plan is for the " + plan.aircraft + ", and the aircraft "
                              "flown is the " + flown);
    }
    const CatalogueEntry entry = find_aircraft(data, plan.aircraft);
    // **Her loading, by name, one her figures name** - refused by name
    // otherwise, with the ones they do, rather than flown at another
    // weight than the plan says.
    if (!plan.loading.empty() && !named_loading(data, entry.model, plan.loading)) {
        std::string names;
        const std::filesystem::path file = data / "figures" / (entry.model + ".xml");
        if (std::filesystem::exists(file)) {
            for (const auto& [name, loading] : read_published_figures(file).loadings) {
                if (!name.empty()) {
                    names += (names.empty() ? "" : ", ") + name;
                }
            }
        }
        throw FlightPlanError("the plan's loading " + plan.loading + " is not one the " +
                              entry.id + "'s figures name" +
                              (names.empty() ? std::string(": they name none")
                                             : ": they name " + names));
    }
    const PlanSpeeds speeds = plan_speeds(data, entry.model);
    const auto outside = [&](const std::string& what, double kts) {
        char said[128];
        std::snprintf(said, sizeof said, "%.0f kt, outside %.0f to %.0f kt", kts,
                      speeds.slowest_kts, speeds.fastest_kts);
        return FlightPlanError(what + said + ": the " + entry.id +
                               " is flown clean on a plan, and cannot hold its height and "
                               "speed round a turn outside them");
    };
    // **The start too**: the aircraft is put in the air at it, and the
    // autopilot holds it until the first waypoint's.
    if (plan.start && !within_plan_speeds(speeds, plan.start->airspeed_kts)) {
        throw outside("the start is at ", plan.start->airspeed_kts);
    }
    for (const Waypoint& w : plan.waypoints) {
        if (!within_plan_speeds(speeds, w.airspeed_kts)) {
            throw outside(w.name + " is flown at ", w.airspeed_kts);
        }
    }
}

FigureResult fly_figure(const std::filesystem::path& jsbsim_root,
                        const PublishedFigures& figures, const FigureSpec& spec) {
    const FlightFn* fn = flight_for(spec.flight);
    if (fn == nullptr) {
        throw std::runtime_error("no flight exists for figure " + spec.name);
    }
    FigureResult result;
    result.spec = &spec;
    result.measured = (*fn)(jsbsim_root, figures, spec);
    return result;
}

} // namespace glideslope::sim
