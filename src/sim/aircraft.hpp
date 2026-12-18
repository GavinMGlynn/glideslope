#pragma once

#include "sim/property_nodes.hpp"
#include "sim/runway_condition.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace JSBSim {
class FGFDMExec;
}
class SGPropertyNode;

namespace glideslope::sim {

class Terrain;
class Weather;

// What an aircraft's model files say about it, as JSBSim read them.
struct AircraftFigures {
    std::string model;       // the model's name, as asked for: "c172p"
    std::string description; // the model's own name for itself
    double wing_area_sqft = 0.0;
    double wingspan_ft = 0.0;
    double chord_ft = 0.0;
    double empty_weight_lbs = 0.0;
    int engines = 0;
    // Every engine a jet - a turbojet or a turbofan, not a propeller: what
    // the FAA's Airplane Flying Handbook (FAA-H-8083-3C) teaches in its own
    // chapter 16, and lands differently (sim/lander.cpp).
    bool jet = false;
};

// Where and how an aircraft starts.
struct InitialConditions {
    double latitude_deg = 0.0; // geodetic, WGS84
    double longitude_deg = 0.0;
    double altitude_ft = 0.0;          // above sea level
    double terrain_elevation_ft = 0.0; // the ground beneath, above sea level
    double heading_deg = 0.0;
    double airspeed_kts = 0.0; // calibrated; 0 on the ground
    bool engine_running = true;
    // Retractable gear starts where this puts it, 1 down and 0 up, rather
    // than retracting in the first seconds of a flight begun in the air.
    double gear = 1.0;
    // **The flaps start where this puts them**, 0 up and 1 fully down, rather
    // than running out at their own rate from the first step. A flight begun
    // on an approach is begun at a speed that belongs to the landing flap,
    // and an A380 started clean at its landing reference speed of 136 knots
    // stalled before its flaps were a third of the way out: it fell from 688
    // feet to the runway in ten seconds at 31 degrees of alpha. 0, the
    // default, leaves the flaps up and every other start exactly as it was.
    double flaps = 0.0;
    // **And the speedbrakes likewise**, 0 in and 1 fully out: a B-2A begun
    // on its approach is begun with the drag rudders it lands with already
    // open, which is the drag its trim on the glidepath needs. 0, the
    // default, leaves every other start exactly as it was.
    double speedbrake = 0.0;
    // **The flight path starts at this angle**, degrees, negative descending.
    // A flight begun on an approach is begun on the glidepath, and one
    // started level at the glidepath's height has to be pitched over into
    // the descent first: the approach autopilot did it in the first few
    // seconds and overshot, the A320 reaching 30 ft/s of sink three seconds
    // in, which is a capture and not an approach. 0, the default, starts
    // level, as every other start does.
    double flight_path_deg = 0.0;
    // **Trimmed for that flight path**: JSBSim's longitudinal trim finds the
    // angle of attack, elevator and power that hold the speed on it. Without
    // it the aeroplane starts with its nose on the path and no angle of
    // attack at all, so no lift: an F-15C started on a three-degree approach
    // dropped at 41 ft/s and ran from 196 knots to 208 in the first two
    // seconds, before the autopilot's elevator had caught it. False, the
    // default, leaves every other start exactly as it was.
    bool trim = false;
    // **And laterally** (with `trim`): JSBSim's full trim, which finds the
    // aileron and rudder that hold her wings level against her engine's
    // torque as well - longitudinal alone where it cannot. Trimmed only
    // longitudinally, a C172P left alone rolled off to 30 degrees of bank and
    // lost 280 ft in thirty seconds. False, the default, leaves every other
    // start exactly as it was.
    bool trim_lateral = false;
    // **The attitude it starts at**, degrees: the nose above the horizon and
    // the right wing down. 0 and 0, the defaults, start it level, as every
    // start did before these were given (a test's, to shoot a frame at a
    // stated attitude).
    double pitch_deg = 0.0;
    double roll_deg = 0.0;
    // **The angle of attack it starts at**, degrees, its flight path kept
    // and its pitch made to suit - where given. What sim::lift_peak reads
    // her lift at; nothing else gives it.
    std::optional<double> alpha_deg;
};

// **A STOVL aeroplane's lift system** - the F-35B's lift fan, roll posts and
// swivelling nozzle (tools/make_f35b.py) - as its flight controls take it.
// Not part of Controls, and so not sent by a client: as in the aeroplane,
// her pilot has no nozzle lever. The pilot's STOVL mode selector
// (Controls::stovl) hands it to her flight-control laws, the hover and
// transition laws (sim/hover.hpp, sim/transition.hpp), which set it
// (sim::Controller).
// Its positions are flight-control properties, and so are in a replay's
// state like every other.
struct LiftSystem {
    double stovl = 0.0;      // 1 converts to STOVL mode, 0 back
    double nozzle_deg = 0.0; // the nozzle swivelled down, 0 to 95
    double fan_deg = 90.0;   // the fan's thrust from straight aft, 41.75 to 104: 90 straight down
    double fan = 0.0;        // -1..1, the fan's thrust either side of its share: 1 nose up
    double roll_post = 0.0;  // -1..1, the posts' air sent to one side: 1 right wing down
    double nozzle_yaw = 0.0; // -1..1, the nozzle swivelled sideways: 1 nose right
    // -1..1, the thrust split: the engine's thrust shared between the nozzle
    // and the fan, the total unchanged; 1 the most forward, nose up.
    double split = 0.0;
};

// What the pilot is doing, each in JSBSim's normalised command range.
struct Controls {
    double elevator = 0.0; // -1 (nose down) .. 1 (nose up)
    double aileron = 0.0;  // -1 .. 1
    double rudder = 0.0;   // -1 .. 1
    double throttle = 0.0; //  0 .. 1
    double mixture = 1.0;  //  0 .. 1
    double flaps = 0.0;    //  0 .. 1
    double left_brake = 0.0;
    double right_brake = 0.0;
    double pitch_trim = 0.0; // -1 (nose down) .. 1 (nose up)
    // The rpm lever of a constant-speed propeller: 0 its lowest rpm, 1 its
    // highest. A fixed-pitch propeller has none, and ignores it.
    double propeller = 1.0;
    // The landing gear: 1 down, 0 up. Fixed gear ignores it.
    double gear = 1.0;
    // A two-speed supercharger's gear change switch: 1 automatic, the
    // aircraft's aneroid choosing high gear with height; 0 held in low gear.
    // An engine without one ignores it.
    double supercharger = 1.0;
    // A twin's throttles set apart: each engine's is `throttle` plus its offset
    // here, the port engine's first. Every engine has `throttle`, `mixture` and
    // `propeller`.
    std::array<double, 2> throttle_offset{};
    // Each engine's radiator shutters or cowl flaps, the port engine's first:
    // 0 closed, 1 open. An engine without them ignores it.
    std::array<double, 2> cooling_flaps{};
    // The speedbrake lever: 0 stowed, 1 fully out - the flight spoilers, and
    // on the ground the ground spoilers too. An aircraft without them
    // ignores it.
    double speedbrake = 0.0;
    // The thrust reverse levers, all the engines' together: 0 stowed; any
    // more deploys the reversers, with the weight on the wheels; 0.1 is the
    // idle reverse detent (`reverse_idle`), and 1 maximum reverse. While it is
    // out of stowed the reversing engines' forward throttles are held at idle.
    // An aircraft without reversers ignores it (tools/airliner.py).
    double reverse = 0.0;
    static constexpr double reverse_idle = 0.1;
    // **The STOVL mode selector**: 1 asks her flight controls for STOVL
    // mode, 0 for conventional flight. An aeroplane without a lift system
    // ignores it. As the F-35B's own pilot has it (sim/controller.hpp,
    // "unified control"), there is no nozzle or fan lever: in STOVL mode
    // her flight-control laws command the lift system, and the stick asks
    // them for height.
    double stovl = 0.0;
    // **The roll and yaw trim** (since protocol 0F), -1..1, each added to the
    // aileron and the rudder as her model sums them (JSBSim's
    // fcs/roll-trim-cmd-norm and fcs/yaw-trim-cmd-norm): +1 as the aileron
    // and rudder at +1. What the server holds a player's aircraft on until
    // her first input carries her trim's aileron and rudder here (sim::
    // held_until_moved), so that her stick and pedals centred after it keep
    // her flying as trimmed. A model that sums neither ignores them.
    double roll_trim = 0.0;
    double yaw_trim = 0.0;

    // **Every control as a flat list, and back again.** The wire sends a
    // client's inputs to the server (net/inputs.hpp), and the network knows
    // nothing about this structure: it is handed these numbers and hands
    // them back. **The list is one table, `control_fields`** (below): each
    // control's name and where it lives, in the wire's order. `as_list`
    // and `from_list` walk it, and the layout's fingerprint a client says
    // as it joins (`control_layout`) is made from it, so the order cannot
    // be written down twice. `sizeof(Controls)` is held by a test, so a new
    // field that is not put in the table is caught rather than quietly left
    // out of every flight.
    static constexpr std::size_t control_count = 21;
    std::array<double, control_count> as_list() const;
    static Controls from_list(const std::array<double, control_count>& v);
    bool operator==(const Controls&) const = default;
};

// **The controls, in the wire's order**: each one's name and where it is in
// `Controls`. The one definition of the order, which `as_list`, `from_list`
// and `control_layout` all read.
struct ControlField {
    std::string_view name;
    double& (*of)(Controls&);
};
inline constexpr std::array<ControlField, Controls::control_count> control_fields = {{
    {"elevator", [](Controls& c) -> double& { return c.elevator; }},
    {"aileron", [](Controls& c) -> double& { return c.aileron; }},
    {"rudder", [](Controls& c) -> double& { return c.rudder; }},
    {"throttle", [](Controls& c) -> double& { return c.throttle; }},
    {"mixture", [](Controls& c) -> double& { return c.mixture; }},
    {"flaps", [](Controls& c) -> double& { return c.flaps; }},
    {"left brake", [](Controls& c) -> double& { return c.left_brake; }},
    {"right brake", [](Controls& c) -> double& { return c.right_brake; }},
    {"pitch trim", [](Controls& c) -> double& { return c.pitch_trim; }},
    {"propeller", [](Controls& c) -> double& { return c.propeller; }},
    {"gear", [](Controls& c) -> double& { return c.gear; }},
    {"supercharger", [](Controls& c) -> double& { return c.supercharger; }},
    {"speedbrake", [](Controls& c) -> double& { return c.speedbrake; }},
    {"throttle offset 0", [](Controls& c) -> double& { return c.throttle_offset[0]; }},
    {"throttle offset 1", [](Controls& c) -> double& { return c.throttle_offset[1]; }},
    {"cooling flaps 0", [](Controls& c) -> double& { return c.cooling_flaps[0]; }},
    {"cooling flaps 1", [](Controls& c) -> double& { return c.cooling_flaps[1]; }},
    {"reverse", [](Controls& c) -> double& { return c.reverse; }},
    {"stovl", [](Controls& c) -> double& { return c.stovl; }},
    {"roll trim", [](Controls& c) -> double& { return c.roll_trim; }},
    {"yaw trim", [](Controls& c) -> double& { return c.yaw_trim; }},
}};

inline std::array<double, Controls::control_count> Controls::as_list() const {
    std::array<double, control_count> v{};
    Controls copy = *this;
    for (std::size_t i = 0; i < control_count; ++i) {
        v[i] = control_fields[i].of(copy);
    }
    return v;
}

inline Controls Controls::from_list(const std::array<double, control_count>& v) {
    Controls c;
    for (std::size_t i = 0; i < control_count; ++i) {
        control_fields[i].of(c) = v[i];
    }
    return c;
}

// **A control layout's fingerprint**: 32-bit FNV-1a (offset basis
// 811C9DC5, prime 01000193) over, for each control in order, its name, then
// `:i16` - how it goes on the wire - then a newline. A client says it as it
// joins (net::write_joining), and a server whose layout is another refuses
// it `WRONG_LAYOUT`: another count, another order, a control renamed or
// replaced. `names` is any list, so that a test can make a layout that is
// not this one.
template <typename Names>
constexpr std::uint32_t layout_of(const Names& names) {
    std::uint32_t h = 0x811C9DC5u;
    const auto mix = [&h](char ch) {
        h ^= static_cast<std::uint8_t>(ch);
        h *= 0x01000193u;
    };
    for (const std::string_view name : names) {
        for (const char ch : name) {
            mix(ch);
        }
        for (const char ch : std::string_view(":i16\n")) {
            mix(ch);
        }
    }
    return h;
}

// The names in `control_fields`, in order.
constexpr std::array<std::string_view, Controls::control_count> control_names() {
    std::array<std::string_view, Controls::control_count> out{};
    for (std::size_t i = 0; i < out.size(); ++i) {
        out[i] = control_fields[i].name;
    }
    return out;
}

// This build's layout's fingerprint.
inline constexpr std::uint32_t control_layout = layout_of(control_names());

// What is on board, by JSBSim's index for each point mass (seats, baggage) and
// each fuel tank. Anything not named keeps the model's own value.
struct Loading {
    std::map<int, double> pointmass_lbs;
    std::map<int, double> tank_lbs;
};

// Enough of an aircraft's state to compare two flights and to report one.
struct AircraftState {
    double sim_time_s = 0.0;
    double latitude_deg = 0.0;
    double longitude_deg = 0.0;
    double altitude_ft = 0.0; // above sea level
    double height_above_ground_ft = 0.0;
    double terrain_elevation_ft = 0.0; // the ground beneath
    bool on_water = false;             // and whether it is water
    bool ditched = false;              // come down on water, and at rest there
    double roll_deg = 0.0;
    double pitch_deg = 0.0;
    double heading_deg = 0.0;
    double u_fps = 0.0; // body-axis velocity
    double v_fps = 0.0;
    double w_fps = 0.0;
    double p_radps = 0.0; // body-axis rates
    double q_radps = 0.0;
    double r_radps = 0.0;
    double airspeed_kts = 0.0; // calibrated
    double climb_rate_fpm = 0.0;
    double engine_rpm = 0.0;

    bool operator==(const AircraftState&) const = default;
};

// Everything needed to put another instance of the same model into the state an
// aircraft was captured in, and have it fly on from there. Read only by
// Aircraft::restore(); its fields are public so that it can be copied, stored and
// sent, not so that anything else interprets them.
struct AircraftSnapshot {
    std::string model;
    double sim_time_s = 0.0;
    // Where it was, as a person would say it - used only to start a fresh
    // instance somewhere sensible before the exact state is applied.
    double latitude_deg = 0.0;
    double longitude_deg = 0.0;
    double altitude_ft = 0.0;
    double terrain_elevation_ft = 0.0;
    std::array<double, 3> location_ecef_ft{}; // Earth-centred, Earth-fixed
    std::array<double, 4>
        attitude_local{};              // quaternion, body relative to north-east-down
    std::array<double, 3> uvw_fps{};   // body-axis velocity relative to the Earth
    std::array<double, 3> pqr_radps{}; // body-axis rates relative to the Earth
    std::vector<bool> engines_running;
    std::vector<double> thruster_rpm;
    std::vector<std::pair<std::string, double>>
        properties; // every property that is both
                    // readable and writable
};

// **An aircraft's motion alone**: where it is, which way it points, how fast it
// goes and turns - what a client's prediction is put right by, many times a
// second. Not a snapshot: nothing of the engines, the actuators or the fuel,
// which a client flying the same inputs already has, and which a restore
// settles for two simulated seconds to write back - far too slow to do at
// the rate state updates arrive. (What a replay would otherwise fly on from
// where the newest step left it, a prediction keeps for itself: ReplayState.)
struct Motion {
    std::array<double, 3> location_ecef_m{}; // Earth-centred, Earth-fixed
    // A quaternion, north-east-down to the body (JSBSim's qAttitudeLocal).
    std::array<double, 4> attitude_local{};
    std::array<double, 3> uvw_mps{};         // body-axis velocity relative to the Earth
    std::array<double, 3> pqr_radps{};       // body-axis rates relative to the Earth
};

// **What a replay must start from besides the motion**: the state that is
// integrated step by step rather than set by the controls. A prediction
// flying the same steps again from the server's word flies them from this
// as it was at that step, not as the newest step left it: an engine winding
// down was otherwise wound down again by every replay, and a speedbrake
// moving moved on again (sim::Prediction).
//
// **Kept**: each engine's propeller or rotor rpm; a turbine's N1 and N2, and
// a turbine's or turboprop's phase (off, starting, running...); a piston's
// manifold pressure before its boost, which JSBSim lags; and every
// readable and writable value of the flight controls (`fcs/`, but for the
// commands, which the controls set) and the gear's position - which holds
// each kinematic actuator's position (flaps, speedbrakes, gear), read back by
// JSBSim from its output at every step. **And every integrator of them**
// (the S.23's four boost controls and her flaps' motor; the F-22A's roll, yaw
// and pitch rates), which JSBSim does not read back from its output: its sum
// and its last input are kept beside it. **And every filter's last input and
// output, and every actuator's lag, rate limit and hysteresis**, with their
// outputs: all of her flight controls at one step, or the parts disagree and
// her prediction swings (find_replay_nodes). **Not those outside `fcs/`**, all
// the S.23's: her battery's drain, her hull's angle to the waves and her
// autopilots' <pid>s.
// **Not kept**, as JSBSim holds them in members with no setter: a turbine's
// fuel flow, EGT, oil temperature and EPR, and a piston's temperatures (none of which her power is figured from). None moves the
// flight more than a step's worth between the server and a client flying the
// same inputs.
// **And the fuel in each tank**: not kept, every replay burned again the
// fuel the steps it flew again had burned already - an F-35B at full power,
// her prediction put right 25 times a second, burned it twice as fast as
// the server's and was 250 lb lighter two minutes on, her transition law's
// autopilot flying a lighter aeroplane than the server's (PROJECT_STATUS.md,
// 2026-10-14). JSBSim weighs her from the tanks at the start of the next
// step, so the step flown again first has the newest step's weight
// (`inertia/weight-lbs`) to read, a step's fuel lighter.
struct ReplayState {
    std::vector<double> thruster_rpm;
    // N1 and N2 in percent; NaN for an engine without that spool.
    std::vector<double> n1;
    std::vector<double> n2;
    // A turbine's or turboprop's phase as JSBSim numbers it; -1 for another.
    std::vector<int> phase;
    // **A piston's manifold pressure before its boost**, pascals, which
    // JSBSim lags behind the throttle; NaN for another engine. A C172P
    // taken over without it began at the manifold pressure of the aircraft
    // left's throttle (docs/status, 2026-12-05).
    std::vector<double> manifold_pa;
    // The flight controls' values, in Aircraft::replay_properties' order.
    std::vector<double> controls;
    // Each tank's contents, pounds.
    std::vector<double> tank_lbs;
};

// What an aircraft keeps from the catalogue, read once when its model loads.
struct CatalogueFacts {
    std::optional<double> climb_floor_kts;
    bool mixture_lever = false;
    double full_rich_below_ft = 0.0;
    std::optional<double> coarse_above_kcas;
    bool speedbrakes = false;
    std::optional<double> reverse_idle_kts;
    double yaw_damper_per_degps = 0.05;
    double rudder_integral_rate = 0.05;
    std::optional<double> go_around_flaps;
    double throttle_lag_s = 0.0;
    std::optional<WheelBrakes> brakes;
    // Her gear held down while any wheel bears weight (`squat-switch`).
    bool squat_switch = false;
    // What of her flight controls every state update tells (`told`).
    std::vector<std::string> told;
};

// One aircraft: a JSBSim instance loaded from model files.
//
// JSBSim's headers stay behind this class, so nothing that includes it compiles
// JSBSim's headers or is affected by them.
//
// **An Aircraft is read and written from one thread only**: even its const
// accessors fill a cache of JSBSim's property nodes (`nodes_`), so a const
// Aircraft& used from a second thread is a data race.
// **How many steps any aircraft has flown on the calling thread**, for a
// test that asks what a thread spent its time on: a server's step loop, say,
// beginning a lesson without flying her lesson's settling in one step.
std::uint64_t steps_on_this_thread();

class Aircraft {
public:
    // Loads `model` from `jsbsim_root`, which holds aircraft/, engine/ and
    // systems/ in JSBSim's layout. Throws std::runtime_error if the model cannot
    // be loaded.
    Aircraft(const std::filesystem::path& jsbsim_root, const std::string& model);
    ~Aircraft();

    Aircraft(const Aircraft&) = delete;
    Aircraft& operator=(const Aircraft&) = delete;

    AircraftFigures figures() const;

    // **The least speed the autopilot's altitude hold flies at, clean**: a
    // light aeroplane's published best-climb speed, in knots calibrated, read
    // once when the model loads from the catalogue and figures beside the
    // JSBSim root (sim/autopilot.cpp says why). None for every other class,
    // and none for a model loaded where there is no catalogue. Loading a light
    // aeroplane that publishes no climb speed throws, rather than leave it
    // without the floor unnoticed.
    std::optional<double> climb_floor_kts() const {
        return climb_floor_kts_;
    }

    // **Whether its engines have a mixture lever for the autopilot to lean**
    // for best power (sim/leaner.hpp): the catalogue's `mixture-lever`, read
    // once when the model loads. False for a model loaded where there is no
    // catalogue.
    bool mixture_lever() const {
        return mixture_lever_;
    }

    // The pressure altitude below which its handbook has the mixture full
    // rich, and the autopilot does not lean it: the catalogue's
    // `mixture-lever FULL_RICH_BELOW_FT`.
    double full_rich_below_ft() const {
        return full_rich_below_ft_;
    }

    // **Whether the speedbrake lever does anything**: the catalogue's
    // `speedbrakes`, held to the flight model by a test that flies every
    // aircraft with the lever in and out. What the HUD and a state update
    // read to show the lever only where there is one. False for a model
    // loaded where there is no catalogue.
    bool speedbrakes() const {
        return speedbrakes_;
    }

    // **Whether the reverse lever does anything**: her flight model's
    // reversers (tools/airliner.py), which the catalogue's `reversers` line
    // is held to by a test; and the speed, knots, her type's training manual
    // has the reverse brought to idle at, from that line - none for a model
    // loaded where there is no catalogue.
    bool has_reversers() const;
    std::optional<double> reverse_idle_kts() const {
        return reverse_idle_kts_;
    }

    // **The autopilot's rudder gains**: its yaw damper's travel per degree a
    // second of yaw rate, and its sideslip integral's rate - the catalogue's
    // `yaw-damper PER_DEGPS INTEGRAL_RATE`, 0.05 and 0.05 where it says none
    // (sim/autopilot.cpp says why).
    double yaw_damper_per_degps() const {
        return yaw_damper_per_degps_;
    }
    double rudder_integral_rate() const {
        return rudder_integral_rate_;
    }

    // **The flap lever the stall recovery raises the flaps to**, 0 to 1,
    // where its published figures give one (`go_around_flaps_deg`,
    // sim/figures.hpp). None for an
    // aircraft whose figures give none, or a model loaded where there is no
    // catalogue.
    std::optional<double> go_around_flaps() const {
        return go_around_flaps_;
    }
    // **How long her throttles take to reach her engines**, seconds, where
    // her published figures give it (`throttle_lag_s`); 0 otherwise.
    double throttle_lag_s() const {
        return throttle_lag_s_;
    }

    // **The flap lever's notches**, 0 to 1 and in order, 0 and 1 among
    // them: the settings of the kinematic its model's flap command drives,
    // each as the lever position that asks for it (aircraft.cpp). The
    // Cherokee's 0, 10, 25 and 40 degrees are 0, 0.25, 0.625 and 1. Empty
    // where the model has no such kinematic.
    const std::vector<double>& flap_notches() const {
        return flap_notches_;
    }
    // **Whether a flap lever moves her flaps**: her model, or a system file
    // it names, reads the flap command. False for an aeroplane whose flaps
    // are her own, scheduled on her speed - the F-22A's - and for one with
    // none.
    bool flap_lever() const {
        return flap_lever_;
    }

    // Stands the aircraft on `terrain` instead of JSBSim's level ground at one
    // elevation, from now on. Heights, InitialConditions' altitude included,
    // are then above the WGS84 ellipsoid, which is JSBSim's sea level; the
    // terrain elevation in InitialConditions is ignored. Before every step,
    // the ground is made water or land as the terrain says it is where the
    // aircraft is.
    //
    // **A landplane that comes down on water ditches.** Its wheels roll on
    // nothing there, and no flight model here says how an airframe meets water,
    // so the step any of its contact points - a wheel, lowered or not, or a
    // point of its structure - reaches the water, it is brought to rest where it
    // is and held there, as JSBSim holds a vehicle down, until it is started
    // again.
    //
    // **A flying boat floats.** A model with JSBSim's hydrodynamics - the
    // Short S.23's hull and floats - meets the water through them, and does
    // not ditch: before every step its water is put where the terrain's is,
    // and out of its reach over land. The aircraft keeps the terrain alive.
    void set_terrain(std::shared_ptr<Terrain> terrain);
    // The terrain she stands on, or none before one is set.
    const std::shared_ptr<Terrain>& terrain() const { return terrain_; }

    // Flies the aircraft in `weather` from now on: before every step, JSBSim's
    // wind, temperature, pressure and turbulence are set from the conditions
    // where the aircraft is. Without it, JSBSim's still standard atmosphere.
    // Turbulence is seeded the same every time, so a flight in it repeats:
    // with `turbulence_seed`, 1 unless a test asks for other gusts in the
    // same air (the gust landing's seeds).
    //
    // **Before initialize, for a start in the air**: she is trimmed in her
    // weather's temperature and pressure and started moving with its wind
    // (initialize), so weather given her after a start in the air and
    // before her first step would leave her trimmed in standard still air.
    // Her next step refuses it, with std::logic_error, unless she has been
    // initialized again in it first. After her first step it is a change of
    // weather, and taken; set_motion, which puts her where she is said to
    // be, counts as one.
    void set_weather(std::shared_ptr<Weather> weather, int turbulence_seed = 1);
    // Started in the air by initialize and neither stepped nor moved since:
    // weather given her now must be followed by initialize again.
    bool started_unstepped() const { return started_moving_unstepped_; }
    // **The runway condition code she last rolled on** (sim/runway_condition.hpp),
    // as her weather gave it before her last step: 6, dry, without weather.
    // Her braked wheels grip as it says.
    int runway_condition() const { return runway_condition_; }
    // **Her main tyres and her brakes' anti-skid**, from her catalogue file:
    // what a runway that is not dry gives her braked wheels is read for them
    // (sim/runway_condition.hpp). None for a seaplane, or a model loaded
    // where there is no catalogue - which a wet runway then refuses.
    const std::optional<WheelBrakes>& wheel_brakes() const { return wheel_brakes_; }
    // Fits her with other tyres or brakes than her file's, from the next step.
    void set_wheel_brakes(const WheelBrakes& brakes) { wheel_brakes_ = brakes; }
    // **The share of her pedals her brakes are given**, as her last step
    // gave it: 1 on a dry runway, and on another the share that makes her
    // braked wheels grip as that runway does for her tyres and anti-skid.
    double brake_share() const { return brake_share_; }
    // **What the runway gave her braked wheels** at her last step, the
    // wheel braking coefficient read for her tyres and anti-skid; NaN on a
    // dry runway, where her flight model's own friction is what they grip.
    double runway_braking_coefficient() const { return runway_braking_coefficient_; }
    // **The share of her dry grip sideways her wheels were given** at her
    // last step: 1 on a dry runway, and on another her tyres' cornering
    // there over the dry (side_grip_share, sim/runway_condition.hpp).
    double side_grip() const { return side_grip_; }
    // **What her pedals were multiplied by** at her last step, so that her
    // wheels, their static friction scaled by her side grip, brake as the
    // runway gives them: 1 where the side grip is whole.
    double brake_scale() const { return brake_scale_; }
    // **Holds her side grip share at `share` on a runway that is not dry**,
    // whatever the runway gives, her brakes still braking as the runway's
    // code says: the wet runway's braking with the dry runway's grip
    // sideways, to measure what the side grip alone does. For tests;
    // nothing else holds it. nullopt lets the runway give it again.
    void hold_side_grip(std::optional<double> share) { held_side_grip_ = share; }
    // **The gust factor of the air she flies in**, knots, as her weather gave
    // it before her last step (Conditions::gust_factor_kt): 0 without weather.
    double gust_factor_kt() const { return gust_factor_kt_; }

    // Sets what is on board. Call before initialize(); the weight is what JSBSim
    // computes from it once the aircraft is initialised.
    void load(const Loading& loading);
    // What each of its fuel tanks holds full, pounds, by JSBSim's index.
    std::vector<double> tank_capacities_lbs() const;
    // **What she weighs as loaded**, pounds - empty, what is on board and
    // her fuel - as JSBSim adds them up, and known before initialize(),
    // where `inertia/weight-lbs` is not yet: for a start's speed that
    // depends on it (sim::for_weight).
    double loaded_weight_lbs() const;

    // Puts the aircraft at `ic`, at rest in the sense that no time has passed,
    // with the engine running if asked. Throws std::runtime_error if JSBSim
    // refuses.
    void initialize(const InitialConditions& ic);
    // **Whether the hull is in the water**, as JSBSim's hydrodynamics has it:
    // for a flying boat, what the wheels' weight is for a landplane - a hull
    // afloat or planing has no weight on any wheel. False for an aircraft
    // with no hydrodynamics.
    bool in_water() const;
    // Whether her model has JSBSim's hydrodynamics at all: a hull or floats
    // that can be in the water.
    bool alights_on_water() const { return hydrodynamics_; }
    // **What is touching the ground this step**: a wheel - a leg of the
    // undercarriage, which retracts, steers or brakes - and any other part of
    // the airframe: a wingtip, a nose, a belly, a flying boat's keel. What the
    // server judges a crash by (sim/crash.hpp).
    struct Contact {
        bool wheels = false;
        bool airframe = false;
    };
    Contact contact() const;
    // **Every point her model can touch the ground with**, touching or not:
    // where it is on the airframe - JSBSim's structural frame, inches, x aft,
    // y right, z up - and whether it is a wheel, in `contact`'s sense, and
    // whether it is undercarriage at all: JSBSim's BOGEY, which a wheel is,
    // and a flying boat's keel and floats are, against a STRUCTURE point - a
    // nose, a tail, a wingtip.
    struct ContactPoint {
        double x_in = 0.0;
        double y_in = 0.0;
        double z_in = 0.0;
        bool wheel = false;
        std::string name; // as her model names it
        bool bogey = false;
    };
    std::vector<ContactPoint> contact_points() const;
    // **What she stands on, worked from those points**: whether on a tail
    // wheel, the attitude she stands at, and the attitude her tail strikes
    // the ground at, pivoting on her main wheels - 90 where nothing behind
    // them can, as for a tail-wheel aeroplane, whose tail is down already.
    // `found` is false where the points name no main wheels, or nothing she
    // falls on to from them; the rest is then as initialised.
    struct Stance {
        bool found = false;
        bool tail_wheel = false;
        double standing_pitch_deg = 0.0;
        double strike_pitch_deg = 90.0;
    };
    Stance stance() const;
    // **The ground's tilt under her**, facing `heading_deg` at that place:
    // the plane through her terrain's height under each of her contact
    // points, by least squares, as the pitch (nose up positive) and the
    // roll (right wing down positive) that lay her along it. Nought with no
    // terrain, where JSBSim's own ground is level, and where her contacts
    // span no area to fit a plane to.
    struct GroundTilt {
        double pitch_deg = 0.0;
        double roll_deg = 0.0;
    };
    GroundTilt ground_tilt(double latitude_deg, double longitude_deg, double heading_deg) const;
    // Whether the last `initialize` asked to trim and JSBSim could.
    bool trimmed() const {
        return trimmed_;
    }
    // And whether that trim was lateral too (InitialConditions::trim_lateral).
    bool trimmed_laterally() const {
        return trimmed_laterally_;
    }
    // **What became of a trim that failed**, where the last `initialize`
    // asked to trim and a trim it tried failed: her model, where and how
    // fast she was started, what she weighed, each trim that failed and
    // why, and what she was left as - trimmed in pitch alone, or untrimmed
    // as she was set. None where every trim asked for succeeded. A failed
    // trim is otherwise silent - `initialize` sets her again and carries on
    // - so whoever starts an aircraft says this (the server, glideslope_cli).
    std::optional<std::string> trim_fallback() const {
        return trim_fallback_;
    }
    // **Her held trim, where her model has one** (tools/make_f22.py, "The
    // held trim"): a deflection after a fly-by-wire pitch loop, which the
    // trim finds and no control sets, -1 to 1; none where her model has none.
    std::optional<double> held_trim() const;
    // Put her held trim at `v`, where her model has one; nothing where not.
    void set_held_trim(double v);
    // **Her pitch law armed or not, where her model has one**
    // (`fcs/pitch-law-armed`, tools/make_f35b.py): armed, her stick asks a
    // load factor wing-borne; not, it is her stabilator's. Put by sim::apply
    // every step from who flies her; nothing where her model has none.
    void set_pitch_law_armed(bool armed);

    // The controls take effect from the next step.
    void set_controls(const Controls& controls);

    // **Whether it has a lift system** (LiftSystem), and its commands, which
    // take effect from the next step. set_lift_system throws
    // std::logic_error on an aircraft without one, and std::invalid_argument
    // for STOVL mode asked above the airspeed her model clears it to
    // (`fcs/stovl-limit-kcas`). The transition law (sim/transition.hpp)
    // flies her between wing-borne flight and a hover, for her pilot's STOVL
    // mode selector and for a plan's vertical landing (sim::Controller).
    bool has_lift_system() const;
    void set_lift_system(const LiftSystem& lift);
    // **Where her lift system stands**: the fan's doors' travel (0 shut, 1
    // open), the nozzle's swivel and the fan's vanes, degrees - what a
    // client joining her mid-flight is told, its own model just loaded with
    // the doors shut (net::LawState).
    struct LiftPositions {
        double conversion = 0.0;
        double nozzle_deg = 0.0;
        double fan_deg = 90.0;
        bool operator==(const LiftPositions&) const = default;
    };
    LiftPositions lift_positions() const;
    // **Her lift system put where `at` says, commanded as `lift`**: the
    // doors, nozzle and vanes moved there at once - the flight-control
    // system run once as a trim runs it, the clock and the motion not moved,
    // so that the actuators' rate limits start from there - and then the
    // commands on. Throws std::logic_error on an aircraft without one.
    void seat_lift_system(const LiftPositions& at, const LiftSystem& lift);

    // Stops engine `engine` - 0 the first, the port engine of a twin - as a
    // failure does, and feathers its propeller if `feather`.
    void fail_engine(int engine, bool feather);
    // Undoes `fail_engine`: ignition on (both magnetos) or fuel on, running,
    // and unfeathered.
    void restart_engine(int engine);
    // **Whether any of its engines has stopped** - failed, or run dry: what a
    // state update says as `engine_stopped`, and what a predicting client
    // holds its own flight model to.
    bool any_engine_stopped() const;
    // The first engine stopped, by its number from 0, or nothing.
    std::optional<int> first_stopped_engine() const;
    // How many engines it has, and whether engine `engine` runs.
    int engine_count() const;
    bool engine_running(int engine) const;

    // Fuel neither burns nor moves while `frozen`: an aircraft measured at a
    // weight - a fighter's minutes in afterburner would burn half its fuel -
    // stays at it.
    void freeze_fuel(bool frozen);

    // Advances the flight model by exactly one 120 Hz step.
    void step();

    AircraftState state() const;

    // The aircraft's state, as far as it can be read out of JSBSim.
    AircraftSnapshot capture() const;

    // Puts this aircraft - freshly loaded, or already flying - into the state
    // `snapshot` was captured in. Throws std::invalid_argument for a snapshot of
    // a different model. See aircraft.cpp for what is restored exactly, what
    // is settled, and why.
    void restore(const AircraftSnapshot& snapshot);
    // Its motion, and its motion set - nothing else about it touched, and
    // nothing settled: the integrator starts afresh from the new state.
    Motion motion() const;
    void set_motion(const Motion& m);
    // What a replay must start from besides the motion, and that set -
    // nothing else touched. set_replay_state throws std::invalid_argument for
    // a state of another model (a different number of engines or values).
    ReplayState replay_state() const;
    void set_replay_state(const ReplayState& state);
    // **What of her flight controls every state update tells her client**
    // (her catalogue's `told`, by replay name): the state of a law in her
    // model that a prediction cannot work out from her motion - an F-35B's
    // pitch law's integrator, its path's angle a step before, and its weight
    // fading in - which a prediction otherwise flew on from its own, so
    // that once the two ends' sticks differed the two stayed apart. Empty
    // for a model with none. `put_told` sets them, nothing else touched; it
    // throws std::invalid_argument for the wrong number of values. Both
    // throw std::runtime_error if her catalogue names a value she has not.
    std::vector<double> told() const;
    void put_told(const std::vector<double>& values);
    // **Her accelerations made her motion's own**: JSBSim reads her rate of
    // change of angle of attack and sideslip (`aero/alphadot-rad_sec`) from
    // the accelerations of the run before, so a motion set (`set_motion`)
    // on an aircraft that was flying otherwise - another aircraft's, taken
    // over - kept that one's for a step, and through her integrator's
    // history for more: a C172P left pitching up on 0.4 of elevator began
    // the one taken over with 0.10 rad/s of it where the server's had
    // 0.0013, and her pitch rate 0.09 rad/s apart a step on (docs/status,
    // 2026-12-05). Run again without advancing the clock, as `set_motion`
    // runs, until alphadot moves by less than 1e-9 rad/s between runs, at
    // most `most_runs` runs; how many it took, or `most_runs` + 1 where it
    // had not settled by then.
    int settle_accelerations(int most_runs = 16);
    // **Where her flaps are, over their travel**: 0 up, 1 fully down.
    // Where a kinematic moves them - every aeroplane with a flap lever but
    // the S.23 - its output from its first setting to its last: the 737's
    // flaps at 20 degrees of her 40 are 0.5, where her normaliser's
    // `fcs/flap-pos-norm` says 0.6875. Otherwise `fcs/flap-pos-norm` (the
    // S.23's motor's, the F-22A's own); none where she has neither. What
    // the server tells a client (net::Watched::flaps_at), and what an
    // aeroplane's start asks of her flap lever (InitialConditions::flaps).
    std::optional<double> flaps_at() const;
    // **Her flaps put where `travel` says**, as flaps_at reads them, and
    // left to run on from there: a kinematic's output put where it reads it
    // back from - JSBSim's normaliser after it a step later, so
    // `fcs/flap-pos-norm` until then is where they were - or her flaps'
    // position and the motor that winds them (the S.23's) - her lever left
    // alone. For a client taking her over or back: the server says where
    // her flaps are (net::Watched::flaps_at), which no motion carries.
    // Nothing where flaps_at is none.
    void put_flaps_at(double travel);
    // The flight controls' properties ReplayState::controls holds, by name.
    std::vector<std::string> replay_properties() const;
    // **Every number in her JSBSim property tree**: the names of every
    // readable floating-point property, in a fixed order taken once, and
    // their values now in that order - for a test that watches the whole
    // flight model for a value going NaN or infinite.
    std::vector<std::string> number_names() const;
    std::vector<double> numbers() const;
    // **The names of those numbers not finite now**, the first `most` of
    // them in that order: what a prediction that went to a NaN or an
    // infinity says it went to (sim::Prediction::lost), and what the
    // client's trap prints of the aircraft it was flying.
    std::vector<std::string> not_finite_numbers(std::size_t most) const;

    // Any JSBSim property by name, for code that needs more than state()
    // reports - the published-figure checks read the gear, the flaps and the
    // propeller. Throws std::out_of_range for a property the model does not
    // have.
    double property(const std::string& name) const;
    // **The property each of her flight-control components drives**, in
    // JSBSim's order - every filter, integrator, pid, actuator and switch of
    // her flight controls and her systems - for a test that holds two of her
    // starts against each other.
    std::vector<std::string> flight_control_outputs() const;

    // **Whether its angle of attack or sideslip is past what its
    // aerodynamics' tables hold** - the widest breakpoints of any table keyed
    // on either, read from the model when it loads - or is not a number. A
    // trial stops a flight there and judges it not held: past them the model
    // only holds its tables' last values, and a departure has carried the
    // state to a NaN that a debug JSBSim asserts on.
    bool outside_its_tables() const;
    std::pair<double, double> alpha_range_rad() const {
        return alpha_range_rad_;
    }
    std::pair<double, double> beta_range_rad() const {
        return beta_range_rad_;
    }
    // Whether this model has the property at all.
    bool has_property(const std::string& name) const;
    // Whether any of its gear retracts. JSBSim has a gear command for every
    // model, fixed gear or not, so the property alone does not say.
    bool gear_retracts() const;

private:
    Aircraft(const std::filesystem::path& jsbsim_root, const std::string& model,
             const CatalogueFacts& catalogue);

    // **A property by name, found once** - and one the model has not got,
    // found absent once, until it can have come (sim/property_nodes.hpp).
    // Null for a property the model does not have.
    SGPropertyNode* node(const std::string& name) const;
    double value(const std::string& name) const;
    void set(const std::string& name, double v);
    PropertyNodes nodes_;
    // ReplayState's flight-control nodes, found once, and their names.
    std::vector<SGPropertyNode*> replay_nodes_;
    // What her flight controls' integrators, filters and actuators carry from
    // step to step, by name: JSBSim's own members, which live as long as
    // `exec_`.
    std::vector<std::pair<std::string, double*>> replay_histories_;
    // Her catalogue's `told`, and each one's place in ReplayState::controls.
    std::vector<std::string> told_names_;
    std::vector<std::size_t> told_at_;
    void find_told() const;
    // number_names' nodes and names, found on first asking.
    mutable std::vector<SGPropertyNode*> number_nodes_;
    mutable std::vector<std::string> number_names_;
    void find_numbers() const;
    std::vector<std::string> replay_names_;
    void find_replay_nodes();
    // Her flap motor's integrator wound to where her flaps are now, where
    // her flaps are wound by one (restore, set_replay_state).
    void wind_flap_integrator_to_flaps();

    void apply_weather();
    void moved_with_the_wind(const InitialConditions& ic);
    void apply_ground(double latitude_deg, double longitude_deg);
    bool meets_the_surface() const;

    std::optional<double> climb_floor_kts_;
    bool mixture_lever_ = false;
    double full_rich_below_ft_ = 0.0;
    std::optional<double> coarse_above_kcas_;
    bool speedbrakes_ = false;
    std::optional<double> reverse_idle_kts_;
    std::pair<double, double> alpha_range_rad_{-std::numeric_limits<double>::infinity(),
                                               std::numeric_limits<double>::infinity()};
    std::pair<double, double> beta_range_rad_{-std::numeric_limits<double>::infinity(),
                                              std::numeric_limits<double>::infinity()};
    double yaw_damper_per_degps_ = 0.05;
    double rudder_integral_rate_ = 0.05;
    std::optional<double> go_around_flaps_;
    double throttle_lag_s_ = 0.0;
    std::optional<WheelBrakes> wheel_brakes_;
    bool squat_switch_ = false;
    // **Steps after a start on the ground that her squat switch holds her
    // gear whether or not a wheel bears weight**: one second, while she
    // settles onto her wheels; this project's choice. Counted in steps, so
    // it is the same on every machine; a restore is no start.
    static constexpr std::int64_t settling_steps = 120;
    std::int64_t steps_since_standing_start_ = settling_steps;
    std::vector<double> flap_notches_;
    bool flap_lever_ = false;
    // **Her flaps' travel, where her flap lever drives a kinematic**: the
    // property it moves (the 172P's fcs/flap-pos-deg) and its first and
    // last settings (flaps_at).
    struct FlapTravel {
        std::string output;
        double first = 0.0;
        double last = 1.0;
    };
    std::optional<FlapTravel> flap_travel_;
    // Where her flaps are wound by an integrator and not run by a
    // kinematic (the S.23's motor), the property that sets where it starts
    // (aircraft.cpp); empty for every other aeroplane.
    std::string flap_integrator_start_;
    std::string model_;
    std::unique_ptr<JSBSim::FGFDMExec> exec_;
    bool trimmed_ = false;
    bool trimmed_laterally_ = false;
    std::optional<std::string> trim_fallback_;
    bool initialized_ = false;
    // Each flight-control component's output as the model was loaded, taken
    // by the constructor and given back at every start (initialize).
    std::vector<std::pair<std::string, double>> loaded_outputs_;
    // Started in the air and not yet stepped: weather given now would come
    // after her trim (set_weather).
    bool started_moving_unstepped_ = false;
    // Weather given her while started_moving_unstepped_: refused by step().
    bool weather_after_start_ = false;
    std::shared_ptr<Terrain> terrain_;
    // Each contact point's height above the surface, by JSBSim's property:
    // gear/unit[i] for a wheel, contact/unit[i] for structure.
    std::vector<std::string> contact_heights_;
    bool hydrodynamics_ = false; // the model has JSBSim's hydrodynamics
    std::shared_ptr<Weather> weather_;
    // What was last given to JSBSim's atmosphere, which rebuilds itself when
    // its sea-level values change and so is told only when they do.
    double applied_temperature_offset_c_ = 0.0;
    double applied_pressure_hpa_ = 1013.25;
    int applied_turbulence_ = 0;
    double dry_braking_friction_ = 0.0;
    double dry_rolling_friction_ = 0.0;
    int runway_condition_ = 6;
    double gust_factor_kt_ = 0.0;
    // The pedals as asked, and the share of them the runway takes.
    double left_brake_ = 0.0;
    double right_brake_ = 0.0;
    double brake_share_ = 1.0;
    double runway_braking_coefficient_ = std::numeric_limits<double>::quiet_NaN();
    // Each wheel's static friction property and its dry value, the side
    // grip share last laid on them, and the pedal's scale that keeps the
    // brakes as the runway gives them (apply_weather).
    std::vector<std::pair<std::string, double>> wheel_static_friction_;
    double side_grip_ = 1.0;
    double applied_side_grip_ = 1.0;
    double brake_scale_ = 1.0;
    std::optional<double> held_side_grip_;
};

} // namespace glideslope::sim
