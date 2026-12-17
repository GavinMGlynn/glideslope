#pragma once

// The aircraft on offer, as data (assets/aircraft): one file each, named for
// the aircraft - `c172p.aircraft` - so an aircraft is added by adding its file
// and its flight model, and no code changes.
//
//   name TEXT...                 what it is called
//   model NAME                   its JSBSim model, in data/jsbsim/aircraft
//   start AIRSPEED_KT THROTTLE   a flight begun in the air: its calibrated
//                                airspeed, and the throttle that holds it
//   class NAME                   what kind of flying it is for, one of
//                                light-aircraft, seaplane, second-world-war,
//                                business-jet, airliner, fighter, bomber
//   seaplane                     it stands on water, and takes off from and
//                                alights on it, as a flying boat does
//   mixture-lever FULL_RICH_BELOW_FT
//                                its engines have a mixture lever the pilot
//                                leans, and the autopilot leans it for best
//                                power (sim/leaner.hpp) - but full rich below
//                                the pressure altitude, as its handbook says
//   airscrew-coarse-above KCAS   its airscrews have two pitches, and an
//                                airborne start faster than KCAS puts them
//                                in coarse, as its book flies cruise, and
//                                slower in fine (sim::Aircraft::initialize)
//   speedbrakes                  its flight model has speedbrakes or spoilers
//                                that the speedbrake lever works; a test flies
//                                every aircraft to hold this to its model
//   yaw-damper PER_DEGPS INTEGRAL_RATE
//                                the autopilot's rudder for this aircraft:
//                                its yaw damper's travel per degree a second
//                                of yaw rate, and its sideslip integral's
//                                travel a second per degree; 0.05 and 0.05
//                                where it says none (sim/autopilot.cpp)
//   brakes TYRE_PSI ANTI_SKID    her main tyres' maximum operating pressure,
//                                and her brakes' anti-skid: fully-modulating,
//                                quasi-modulating, on-off or none - what a
//                                wet runway's grip is read for
//                                (sim/runway_condition.hpp). Every aircraft
//                                that is not a seaplane must give it
//   reversers IDLE_BY_KT         her engines have thrust reversers that the
//                                reverse lever works, and her type's training
//                                manual has them brought to idle reverse at
//                                this speed, knots: Boeing's 60, Airbus's 70.
//                                A test holds this to her flight model
//   gear-extended KCAS           her gear-extended speed, VLE: the fastest
//                                she may fly with any of her gear out. Every
//                                aircraft whose model's gear retracts must
//                                give it, a test says; her file says where
//                                it is from, or that it stands in for one
//                                not published
//   squat-switch                 her gear does not retract while any wheel
//                                bears weight, whatever the lever says: a
//                                squat (weight-on-wheels) switch, or locks
//                                the load holds. Every aircraft whose model's
//                                gear retracts must say it, a test says; her
//                                file says where it is from
//   told NAME...                 values of her flight controls that every
//                                state update carries to her client, as
//                                Aircraft::replay_properties names them (an
//                                integrator's `NAME/sum`): the state of a
//                                law in her model that her prediction cannot
//                                work out from her motion (Aircraft::told).
//                                At most `most_told` of them, on one line
//   flap-limit DEG KCAS          her flap limit speed, VFE, for her flap at
//                                DEG degrees: the fastest she may fly with
//                                it out that far. One line for each setting
//                                her placard gives, in any order; her file
//                                says where each is from, or names her as
//                                publishing none (sim::flap_limit_kts)
//
// with `#` beginning a comment. Its published figures, if it has them, are
// data/figures/MODEL.xml, and its selftest's log data/selftest/MODEL.log.

#include <cstddef>
#include <filesystem>
#include <stdexcept>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "sim/runway_condition.hpp"

namespace glideslope::sim {

// The most values of her flight controls a state update tells (`told`):
// what the wire has room for (net::OwnMotion::told).
inline constexpr std::size_t most_told = 6;

struct CatalogueError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// **What kind of flying an aircraft is for**, which is what a lesson is
// written against: a circuit in a Cub and a circuit in a 747 are not the same
// lesson. The seven are `REQUIREMENTS.md`'s own table in section 4.2, and a
// test holds this list and that table to each other.
enum class AircraftClass {
    light_aircraft,
    seaplane,
    second_world_war,
    business_jet,
    airliner,
    fighter,
    bomber,
};

inline constexpr std::size_t aircraft_class_count = 7;

// The name a `class` line gives, and the reverse. Nothing for a name that is
// not one of the seven.
std::string_view name_of(AircraftClass of);
std::optional<AircraftClass> class_from_name(std::string_view name);

struct CatalogueEntry {
    std::string id; // the file's name, less .aircraft
    std::string name;
    std::string model;
    double start_airspeed_kts = 0.0;
    double start_throttle = 0.0;
    bool seaplane = false;
    bool mixture_lever = false;
    double full_rich_below_ft = 0.0; // with a mixture lever
    // Two-pitch airscrews: coarse above this calibrated airspeed at an
    // airborne start, fine at or below it; none for any other.
    std::optional<double> coarse_above_kcas;
    bool speedbrakes = false;
    // Her thrust reversers, and the speed they are brought to idle at; none
    // where she has none.
    std::optional<double> reverse_idle_kts;
    // Her gear-extended speed, VLE, knots; none where her file gives none.
    std::optional<double> gear_extended_kts;
    // **Her gear does not retract while any wheel bears her weight** - a
    // squat (weight-on-wheels) switch, or a geometric lock the load holds:
    // the lever may be moved up on the ground, and nothing happens until
    // she is off it. Her file's `squat-switch`, with its source beside it.
    bool squat_switch = false;
    // **What of her flight controls every state update tells her client**
    // (her file's `told`): replay names, in its order; empty for most.
    std::vector<std::string> told;
    // Her flap limit speeds, VFE: each setting's flap, degrees, and the
    // fastest she may fly with it, knots, least flap first; empty where her
    // file gives none.
    std::vector<std::pair<double, double>> flap_limits_kts;
    // The autopilot's rudder: its yaw damper's travel per degree a second of
    // yaw rate, and its integral's rate on the sideslip (sim/autopilot.cpp).
    double yaw_damper_per_degps = 0.05;
    double rudder_integral_rate = 0.05;
    // Her main tyres and her brakes' anti-skid; none for a seaplane.
    std::optional<WheelBrakes> brakes;
    AircraftClass aircraft_class = AircraftClass::light_aircraft;
};

// **The fastest she may fly with her flap at `flap_deg`**, from `limits`
// (CatalogueEntry::flap_limits_kts): the limit of the least setting at or
// past it, so a flap between two settings - running from one to the next -
// is held to the limit of the setting with more flap; past her last, its
// limit. None with her flap in, within `flap_in_deg` of up, or where she
// has no limits.
inline constexpr double flap_in_deg = 0.5;
std::optional<double> flap_limit_kts(const std::vector<std::pair<double, double>>& limits,
                                     double flap_deg);

// One aircraft's file. Throws CatalogueError naming the line of anything it
// cannot read, and for a file missing its name, model, start or class, or
// a landplane's missing its brakes.
CatalogueEntry parse_catalogue_entry(const std::string& id, std::string_view text);

// Every aircraft in `data`/aircraft, by id. Throws CatalogueError for a file
// it cannot read, or an aircraft whose model is not in `data`/jsbsim.
std::vector<CatalogueEntry> read_catalogue(const std::filesystem::path& data);

// One aircraft, by id. Throws CatalogueError if there is none.
CatalogueEntry find_aircraft(const std::filesystem::path& data, const std::string& id);

// **One aircraft, by an id that may have come from anywhere** - a server's
// `AIRCRAFT` message - or nothing. The id is looked up among the catalogue's,
// never joined to a path: an id of `../../somewhere` names no aircraft.
std::optional<CatalogueEntry> known_aircraft(const std::filesystem::path& data,
                                             const std::string& id);

} // namespace glideslope::sim
