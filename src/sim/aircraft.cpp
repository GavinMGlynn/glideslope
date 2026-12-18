#include "sim/aircraft.hpp"

#include "sim/catalogue.hpp"
#include "sim/departure.hpp"
#include "sim/figures.hpp"
#include "sim/fixed_step.hpp"
#include "sim/runway_condition.hpp"
#include "sim/terrain.hpp"
#include "sim/weather.hpp"

#include <FGFDMExec.h>
#include <input_output/FGGroundCallback.h>
#include <initialization/FGInitialCondition.h>
#include <initialization/FGTrim.h>
#include <input_output/FGPropertyManager.h>
#include <input_output/FGXMLElement.h>
#include <input_output/FGXMLFileRead.h>
#include <math/FGColumnVector3.h>
#include <math/FGLocation.h>
#include <math/FGMatrix33.h>
#include <math/FGQuaternion.h>
#include <models/FGAccelerations.h>
#include <models/FGAerodynamics.h>
#include <models/FGAircraft.h>
#include <models/FGAtmosphere.h>
#include <models/FGAuxiliary.h>
#include <models/FGBuoyantForces.h>
#include <models/FGExternalReactions.h>
#include <models/FGFCS.h>
#include <models/FGGroundReactions.h>
#include <models/FGInertial.h>
#include <models/FGLGear.h>
#include <models/FGMassBalance.h>
#include <models/FGPropagate.h>
#include <models/FGPropulsion.h>
#include <models/atmosphere/FGWinds.h>
#include <models/flight_control/FGActuator.h>
#include <models/flight_control/FGFilter.h>
#include <models/flight_control/FGPID.h>
// After it: it uses FGFCSComponent and does not declare it.
#include <models/FGFCSChannel.h>
#include <models/propulsion/FGEngine.h>
#include <models/propulsion/FGPiston.h>
#include <models/propulsion/FGPropeller.h>
#include <models/propulsion/FGTank.h>
#include <models/propulsion/FGThruster.h>
#include <models/propulsion/FGTurbine.h>
#include <models/propulsion/FGTurboProp.h>
#include <simgear/misc/sg_path.hxx>
#include <simgear/props/props.hxx>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <limits>
#include <numbers>
#include <sstream>
#include <stdexcept>
#include <string>

namespace glideslope::sim {

namespace {

// **A piston's manifold pressure before its boost** (FGPiston's `TMAP`),
// which JSBSim lags behind the throttle - a second, the C172P's - and keeps
// in a private member with no setter: ReplayState carries it, and this
// reaches it. An explicit instantiation may name a private member
// ([temp.spec.general]: the usual access checking rules do not apply to
// the names in it), and the friend it defines hands that member out.
double JSBSim::FGPiston::*piston_manifold();
template <double JSBSim::FGPiston::*Member>
struct PistonManifold {
    friend double JSBSim::FGPiston::*piston_manifold() { return Member; }
};
template struct PistonManifold<&JSBSim::FGPiston::TMAP>;

// **And what the flight controls' components carry from step to step**, reached
// the same way, through their channels (FGFCS's `SystemChannels`): an
// integrator's sum and last input, a filter's last input and output, and an
// actuator's lag, rate limit and hysteresis. Only the sum has a setter, and
// none a getter. Each has an empty type to ask for it by.
struct IntegratorSum {};
struct IntegratorLastInput {};
struct FilterLastInput {};
struct FilterLastOutput {};
struct ActuatorLagInput {};
struct ActuatorLagOutput {};
struct ActuatorRateLimited {};
struct ActuatorHysteresis {};
double JSBSim::FGPID::*history_member(const IntegratorSum&);
double JSBSim::FGPID::*history_member(const IntegratorLastInput&);
double JSBSim::FGFilter::*history_member(const FilterLastInput&);
double JSBSim::FGFilter::*history_member(const FilterLastOutput&);
double JSBSim::FGActuator::*history_member(const ActuatorLagInput&);
double JSBSim::FGActuator::*history_member(const ActuatorLagOutput&);
double JSBSim::FGActuator::*history_member(const ActuatorRateLimited&);
double JSBSim::FGActuator::*history_member(const ActuatorHysteresis&);
template <class Tag, class Of, double Of::*Member>
struct HandOut {
    friend double Of::*history_member(const Tag&) { return Member; }
};
template struct HandOut<IntegratorSum, JSBSim::FGPID, &JSBSim::FGPID::I_out_total>;
template struct HandOut<IntegratorLastInput, JSBSim::FGPID, &JSBSim::FGPID::Input_prev>;
template struct HandOut<FilterLastInput, JSBSim::FGFilter, &JSBSim::FGFilter::PreviousInput1>;
template struct HandOut<FilterLastOutput, JSBSim::FGFilter, &JSBSim::FGFilter::PreviousOutput1>;
template struct HandOut<ActuatorLagInput, JSBSim::FGActuator,
                        &JSBSim::FGActuator::PreviousLagInput>;
template struct HandOut<ActuatorLagOutput, JSBSim::FGActuator,
                        &JSBSim::FGActuator::PreviousLagOutput>;
template struct HandOut<ActuatorRateLimited, JSBSim::FGActuator,
                        &JSBSim::FGActuator::PreviousRateLimOutput>;
template struct HandOut<ActuatorHysteresis, JSBSim::FGActuator,
                        &JSBSim::FGActuator::PreviousHystOutput>;
std::vector<JSBSim::FGFCSChannel*> JSBSim::FGFCS::*fcs_channels();
template <std::vector<JSBSim::FGFCSChannel*> JSBSim::FGFCS::*Channels>
struct FcsChannels {
    friend std::vector<JSBSim::FGFCSChannel*> JSBSim::FGFCS::*fcs_channels() { return Channels; }
};
template struct FcsChannels<&JSBSim::FGFCS::SystemChannels>;

// The lift system's commands (Aircraft::set_lift_system), in LiftSystem's
// order: STOVL mode, the nozzle, the fan's vane box, the fan's share, the
// roll posts, the nozzle's swivel and the thrust's split.
constexpr std::array<const char*, 7> lift_system_commands{
    "fcs/stovl-cmd-norm",      "fcs/nozzle-cmd-deg",       "fcs/fan-cmd-deg",
    "fcs/lift-fan-cmd-norm",   "fcs/roll-post-cmd-norm",   "fcs/nozzle-yaw-cmd-norm",
    "fcs/thrust-split-cmd-norm"};

// JSBSim's hydrodynamics' water level, in feet above its sea level, and where
// it is put to be out of a flying boat's reach: as far below it as a flying
// boat 100,000 ft up.
constexpr const char* water_level = "hydro/environment/water-level-ft";
constexpr double out_of_reach_ft = -1.0e5;

// glideslope's held trim, where a model has one (tools/make_f22.py): a
// deflection after a fly-by-wire pitch loop, found by the trim and held.
constexpr const char* held_trim_property = "fcs/pitch-trim-held-norm";

// **An alpha limit kept out of the trim**, where a model has one
// (tools/make_f22.py, the F-22A's with her gear down): JSBSim's trim runs her
// flight controls at every angle of attack it tries, up to 45 degrees, and
// her limit, asked there, wound her pitch loop's integrator to its stop and
// left her held trim a full stabilator out (her approach, 2026-11-04: she
// touched at 814 ft/min, her stick held fully back). It is disarmed while
// she is trimmed and armed again once she is.
constexpr const char* alpha_limit_armed_property = "fcs/alpha-limit-armed";

// JSBSim reports what it is doing on standard output unless told otherwise. The
// simulation is a library; what reaches the user's terminal is the frontend's
// call, so JSBSim is kept quiet unless JSBSIM_DEBUG asks for more.
// JSBSim's debug level is one for the process: set once, so that aircraft
// built on two threads at once - a client builds its next one while it flies
// (frontend/cli/main.cpp) - do not both write it.
std::unique_ptr<JSBSim::FGFDMExec> quiet_exec() {
    static const bool quiet = [] {
        JSBSim::FGJSBBase::debug_lvl = 0;
        return true;
    }();
    (void)quiet;
    return std::make_unique<JSBSim::FGFDMExec>();
}

// Whether any of the aircraft's gear retracts. Fixed gear stays down whatever
// the pilot's lever says: some models, JSBSim's pa28 among them, charge their
// gear's drag by its position, which would otherwise go up with the lever.
bool retractable_gear(const JSBSim::FGFDMExec& exec) {
    const auto ground = exec.GetGroundReactions();
    for (int i = 0; i < ground->GetNumGearUnits(); ++i) {
        if (ground->GetGearUnit(i)->GetRetractable()) {
            return true;
        }
    }
    return false;
}

// JSBSim's ground, from a Terrain.
//
// The contact point is straight below the location asked about, at the
// terrain's height; the normal comes from the terrain's slope there, by central
// differences 15 m to each side - half a Copernicus DEM sample, so it is the
// slope of the cell the wheel is on. JSBSim works in feet.
//
// **A place asked about again is answered from what was found there**, not
// from five more of the terrain's heights. JSBSim asks about the aircraft's
// own location at every read of its height above the ground or of the
// ground's elevation - several times a step, and twice more in every
// Aircraft::state - and the same location gets the same answer, so the
// answer is kept: the places asked about lately, each matched on its exact
// Earth-centred coordinates, bit for bit, under the same ellipsoid. Nothing
// near a place stands for it, so the ground is exactly where the terrain
// says, and the answer is the one working it out again would give, because
// the terrain is a function of position (sim/terrain.hpp).
class TerrainGround : public JSBSim::FGGroundCallback {
public:
    TerrainGround(std::shared_ptr<Terrain> terrain, double semimajor_ft,
                  double semiminor_ft)
        : terrain_(std::move(terrain)), a_(semimajor_ft), b_(semiminor_ft) {}

    double GetAGLevel(double, const JSBSim::FGLocation& location,
                      JSBSim::FGLocation& contact, JSBSim::FGColumnVector3& normal,
                      JSBSim::FGColumnVector3& velocity,
                      JSBSim::FGColumnVector3& angular_velocity) const override {
        velocity.InitMatrix();
        angular_velocity.InitMatrix();
        const std::array<double, 3> at{location(1), location(2), location(3)};
        Found& slot = found_[slot_of(at)];
        if (!slot.known || !same_bits(slot.at, at)) {
            slot.agl_ft = work_out(location, slot.contact, slot.normal);
            slot.at = at;
            slot.known = true;
        }
        contact = slot.contact;
        normal = slot.normal;
        return slot.agl_ft;
    }

    void SetEllipse(double semimajor_ft, double semiminor_ft) override {
        a_ = semimajor_ft;
        b_ = semiminor_ft;
        found_ = {};
    }

private:
    // A place, and what was found there.
    struct Found {
        bool known = false;
        std::array<double, 3> at{};
        double agl_ft = 0.0;
        JSBSim::FGLocation contact;
        JSBSim::FGColumnVector3 normal;
    };
    // Enough for the aircraft's own location to stay while each of its
    // contacts is asked about in a step. A place's slot is picked by its
    // bits, so which slot it lands in changes only how often it is worked
    // out again, never what is found.
    static constexpr std::size_t slots = 64;

    static std::uint64_t bits_of(double d) {
        std::uint64_t bits = 0;
        std::memcpy(&bits, &d, sizeof bits);
        return bits;
    }

    // The same place bit for bit: not ==, which takes -0 for 0.
    static bool same_bits(const std::array<double, 3>& a, const std::array<double, 3>& b) {
        return bits_of(a[0]) == bits_of(b[0]) && bits_of(a[1]) == bits_of(b[1]) &&
               bits_of(a[2]) == bits_of(b[2]);
    }

    static std::size_t slot_of(const std::array<double, 3>& at) {
        std::uint64_t h = 0xcbf29ce484222325ULL;
        for (const double d : at) {
            h = (h ^ bits_of(d)) * 0x100000001b3ULL;
            h ^= h >> 29;
        }
        return static_cast<std::size_t>(h % slots);
    }

    // The contact point below `location`, the ground's normal there, and the
    // height above it in feet, from the terrain.
    double work_out(const JSBSim::FGLocation& location, JSBSim::FGLocation& contact,
                    JSBSim::FGColumnVector3& normal) const {
        constexpr double feet_per_metre = 1.0 / 0.3048;
        constexpr double degrees = 180.0 / 3.14159265358979323846;
        JSBSim::FGLocation here = location;
        here.SetEllipse(a_, b_);
        const double latitude = here.GetGeodLatitudeRad();
        const double longitude = here.GetLongitude();
        const double lat_deg = latitude * degrees;
        const double lon_deg = longitude * degrees;
        const double height_m = terrain_->height_m(lat_deg, lon_deg);

        constexpr double half_span_m = 15.0;
        constexpr double earth_radius_m = 6378137.0;
        const double cos_lat = std::max(std::cos(latitude), 1e-6);
        const double d_lat = half_span_m / earth_radius_m * degrees;
        const double d_lon = half_span_m / (earth_radius_m * cos_lat) * degrees;
        const double north_slope = (terrain_->height_m(lat_deg + d_lat, lon_deg) -
                                    terrain_->height_m(lat_deg - d_lat, lon_deg)) /
                                   (2.0 * half_span_m);
        const double east_slope = (terrain_->height_m(lat_deg, lon_deg + d_lon) -
                                   terrain_->height_m(lat_deg, lon_deg - d_lon)) /
                                  (2.0 * half_span_m);

        const double sin_lat = std::sin(latitude);
        const double sin_lon = std::sin(longitude);
        const double cos_lon = std::cos(longitude);
        const JSBSim::FGColumnVector3 up(cos_lat * cos_lon, cos_lat * sin_lon, sin_lat);
        const JSBSim::FGColumnVector3 north(-sin_lat * cos_lon, -sin_lat * sin_lon,
                                            cos_lat);
        const JSBSim::FGColumnVector3 east(-sin_lon, cos_lon, 0.0);
        JSBSim::FGColumnVector3 n = up - north * north_slope - east * east_slope;
        normal = n / n.Magnitude();

        const double height_ft = height_m * feet_per_metre;
        contact.SetEllipse(a_, b_);
        contact.SetPositionGeodetic(longitude, latitude, height_ft);
        return here.GetGeodAltitude() - height_ft;
    }

    std::shared_ptr<Terrain> terrain_;
    double a_;
    double b_;
    mutable std::array<Found, slots> found_{};
};

} // namespace

namespace {

// What the catalogue in `data` says of the model that the aircraft keeps,
// read once for both: a light aeroplane's published best-climb speed, from its
// figures (none for any other class), whether its engines have a mixture
// lever, whether it has speedbrakes, and the flap lever a go-around takes
// its flaps up to, from its figures. None of it where there is no
// catalogue.
CatalogueFacts from_catalogue(const std::filesystem::path& data, const std::string& model) {
    CatalogueFacts found;
    if (!std::filesystem::is_directory(data / "aircraft")) {
        return found;
    }
    for (const CatalogueEntry& e : read_catalogue(data)) {
        if (e.model != model) {
            continue;
        }
        if (e.aircraft_class == AircraftClass::light_aircraft) {
            found.climb_floor_kts = departure_speeds(data, model).climb_kts;
        }
        if (e.mixture_lever) {
            found.mixture_lever = true;
            found.full_rich_below_ft = e.full_rich_below_ft;
        }
        found.coarse_above_kcas = e.coarse_above_kcas;
        found.speedbrakes = found.speedbrakes || e.speedbrakes;
        found.reverse_idle_kts = e.reverse_idle_kts;
        found.yaw_damper_per_degps = e.yaw_damper_per_degps;
        found.brakes = e.brakes;
        found.squat_switch = e.squat_switch;
        found.told = e.told;
        found.rudder_integral_rate = e.rudder_integral_rate;
        const std::filesystem::path figures = data / "figures" / (model + ".xml");
        if (std::filesystem::is_regular_file(figures)) {
            const PublishedFigures published = read_published_figures(figures);
            found.throttle_lag_s = published.throttle_lag_s;
            if (published.go_around_flaps_deg) {
                found.go_around_flaps =
                    *published.go_around_flaps_deg / published.flaps_full_deg;
            }
        }
    }
    return found;
}

// **The angles of attack and sideslip the model's aerodynamics has data
// for**: the widest breakpoints of every table in its <aerodynamics> keyed on
// aero/alpha-rad or -deg, and on aero/beta-rad or -deg (aero/mag-beta-rad
// either way). Past them every table holds its last value - and a departure
// there has been seen to carry the state to a NaN, which a debug JSBSim
// asserts on in a table lookup (MSVC's, the F-22A at 130 kt, 2026-10-07).
struct Tabulated {
    double alpha_low = std::numeric_limits<double>::infinity();
    double alpha_high = -std::numeric_limits<double>::infinity();
    double beta_low = std::numeric_limits<double>::infinity();
    double beta_high = -std::numeric_limits<double>::infinity();
};

std::vector<double> numbers_in(const std::string& line) {
    std::istringstream in(line);
    std::vector<double> out;
    double v = 0.0;
    while (in >> v) {
        out.push_back(v);
    }
    return out;
}

void read_tables(JSBSim::Element* el, Tabulated& t) {
    if (el->GetName() == "table") {
        // Each axis's property, and the keys of each: the row's the first
        // number of every line (after the column keys' line, if any), the
        // column's that first line, the table's each tableData's breakPoint.
        std::string row;
        std::string column;
        std::string layer;
        for (unsigned int i = 0; i < el->GetNumElements(); ++i) {
            JSBSim::Element* c = el->GetElement(i);
            if (c->GetName() != "independentVar") {
                continue;
            }
            const std::string lookup = c->GetAttributeValue("lookup");
            const std::string name = c->GetDataLine();
            if (lookup == "column" || lookup == "axis2") {
                column = name;
            } else if (lookup == "table" || lookup == "axis3") {
                layer = name;
            } else {
                row = name;
            }
        }
        const auto take = [&](const std::string& property, double key) {
            double k = key;
            if (property.find("-deg") != std::string::npos) {
                k = key * std::numbers::pi / 180.0;
            }
            if (property.rfind("aero/alpha-", 0) == 0) {
                t.alpha_low = std::min(t.alpha_low, k);
                t.alpha_high = std::max(t.alpha_high, k);
            } else if (property.rfind("aero/beta-", 0) == 0) {
                t.beta_low = std::min(t.beta_low, k);
                t.beta_high = std::max(t.beta_high, k);
            } else if (property.rfind("aero/mag-beta-", 0) == 0) {
                t.beta_low = std::min(t.beta_low, -std::abs(k));
                t.beta_high = std::max(t.beta_high, std::abs(k));
            }
        };
        for (unsigned int i = 0; i < el->GetNumElements(); ++i) {
            JSBSim::Element* data = el->GetElement(i);
            if (data->GetName() != "tableData") {
                continue;
            }
            if (!layer.empty() && data->HasAttribute("breakPoint")) {
                take(layer, std::stod(data->GetAttributeValue("breakPoint")));
            }
            const unsigned int first = column.empty() ? 0u : 1u;
            if (!column.empty() && data->GetNumDataLines() > 0) {
                for (const double k : numbers_in(data->GetDataLine(0))) {
                    take(column, k);
                }
            }
            for (unsigned int l = first; l < data->GetNumDataLines(); ++l) {
                const std::vector<double> n = numbers_in(data->GetDataLine(l));
                if (!n.empty()) {
                    take(row, n.front());
                }
            }
        }
        return;
    }
    for (unsigned int i = 0; i < el->GetNumElements(); ++i) {
        read_tables(el->GetElement(i), t);
    }
}

Tabulated tabulated(const std::filesystem::path& file) {
    Tabulated t;
    JSBSim::FGXMLFileRead reader;
    const std::u8string utf8 = file.u8string();
    JSBSim::Element* root =
        reader.LoadXMLDocument(SGPath::fromUtf8(std::string(utf8.begin(), utf8.end())), false);
    if (root == nullptr) {
        return t;
    }
    for (JSBSim::Element* aero = root->FindElement("aerodynamics"); aero != nullptr;
         aero = root->FindNextElement("aerodynamics")) {
        // Its aerodynamics may be a file of its own, beside the model's.
        const std::string other = aero->GetAttributeValue("file");
        if (other.empty()) {
            read_tables(aero, t);
            continue;
        }
        JSBSim::FGXMLFileRead other_reader;
        const std::u8string path = (file.parent_path() / other).u8string();
        JSBSim::Element* in_its_file = other_reader.LoadXMLDocument(
            SGPath::fromUtf8(std::string(path.begin(), path.end())), false);
        if (in_its_file != nullptr) {
            read_tables(in_its_file, t);
        }
    }
    return t;
}

// **The flap lever's notches**: the settings of the kinematic the flap
// command drives (`<kinematic>` with `<input>fcs/flap-cmd-norm</input>`), in
// the model or in a system file it names, as lever positions - each setting
// over the last, which is where JSBSim's kinematic puts a command of 1
// (FGKinemat::Run). The 172P's 0, 10, 20 and 30 degrees are 0, 1/3, 2/3 and
// 1. Empty where no kinematic is found. **And the property it moves**, into
// `output`: where her flaps are in the kinematic's own units (the 172P's
// fcs/flap-pos-deg), which JSBSim reads back from at every step.
void find_flap_settings(JSBSim::Element* el, std::vector<double>& settings,
                        std::string& output) {
    if (el == nullptr || !settings.empty()) {
        return;
    }
    if (el->GetName() == "kinematic") {
        JSBSim::Element* input = el->FindElement("input");
        JSBSim::Element* traverse = el->FindElement("traverse");
        if (input != nullptr && traverse != nullptr &&
            input->GetDataLine().find("fcs/flap-cmd-norm") != std::string::npos) {
            if (JSBSim::Element* out = el->FindElement("output")) {
                const std::string line = out->GetDataLine();
                const std::size_t first = line.find_first_not_of(" \t\r\n");
                const std::size_t last = line.find_last_not_of(" \t\r\n");
                if (first != std::string::npos) {
                    output = line.substr(first, last - first + 1);
                }
            }
            for (JSBSim::Element* setting = traverse->FindElement("setting"); setting != nullptr;
                 setting = traverse->FindNextElement("setting")) {
                JSBSim::Element* position = setting->FindElement("position");
                if (position != nullptr) {
                    const std::vector<double> v = numbers_in(position->GetDataLine());
                    if (!v.empty()) {
                        settings.push_back(v.front());
                    }
                }
            }
            return;
        }
    }
    for (unsigned int i = 0; i < el->GetNumElements(); ++i) {
        find_flap_settings(el->GetElement(i), settings, output);
    }
}

JSBSim::Element* load_xml(JSBSim::FGXMLFileRead& reader, const std::filesystem::path& file) {
    if (!std::filesystem::is_regular_file(file)) {
        return nullptr;
    }
    const std::u8string utf8 = file.u8string();
    return reader.LoadXMLDocument(SGPath::fromUtf8(std::string(utf8.begin(), utf8.end())), false);
}

// **The kinematic her flap lever drives**: its settings, first to last as
// the model gives them, and the property it moves. Empty where there is none.
struct FlapKinematic {
    std::vector<double> settings;
    std::string output;
};

FlapKinematic flap_kinematic_of(const std::filesystem::path& file) {
    std::vector<double> settings;
    std::string output;
    JSBSim::FGXMLFileRead reader;
    JSBSim::Element* root = load_xml(reader, file);
    if (root == nullptr) {
        return {};
    }
    find_flap_settings(root, settings, output);
    for (JSBSim::Element* system = root->FindElement("system");
         system != nullptr && settings.empty(); system = root->FindNextElement("system")) {
        std::string name = system->GetAttributeValue("file");
        if (name.empty()) {
            continue;
        }
        if (name.size() < 4 || name.substr(name.size() - 4) != ".xml") {
            name += ".xml";
        }
        for (const std::filesystem::path& at :
             {file.parent_path() / "Systems" / name, file.parent_path() / name}) {
            JSBSim::FGXMLFileRead system_reader;
            find_flap_settings(load_xml(system_reader, at), settings, output);
            if (!settings.empty()) {
                break;
            }
        }
    }
    if (settings.size() < 2 || settings.back() <= settings.front()) {
        return {};
    }
    return {settings, output};
}

std::vector<double> flap_notches_of(const FlapKinematic& kinematic) {
    const std::vector<double>& settings = kinematic.settings;
    if (settings.empty()) {
        return {};
    }
    std::vector<double> notches;
    for (const double setting : settings) {
        notches.push_back((setting - settings.front()) / (settings.back() - settings.front()));
    }
    std::sort(notches.begin(), notches.end());
    notches.erase(std::unique(notches.begin(), notches.end()), notches.end());
    return notches;
}

// **Whether a flap lever moves her flaps**: whether any element of the model,
// or of a system file it names, reads the flap command. The F-22A's flaps
// are her own, scheduled on her speed and Mach number, and read no lever.
bool reads_flap_command(JSBSim::Element* el) {
    if (el == nullptr) {
        return false;
    }
    for (unsigned int i = 0; i < el->GetNumDataLines(); ++i) {
        if (el->GetDataLine(i).find("fcs/flap-cmd-norm") != std::string::npos) {
            return true;
        }
    }
    for (unsigned int i = 0; i < el->GetNumElements(); ++i) {
        if (reads_flap_command(el->GetElement(i))) {
            return true;
        }
    }
    return false;
}

// **The integrator her flaps are wound by**, where they are wound and not
// moved by a kinematic: an `<integrator>` or `<pid>` whose output is
// fcs/flap-pos-norm - the S.23's electric motor (tools/make_short_s23.py) -
// by its component name. A kinematic reaches its command in one step of a trim; an
// integrator only by time, and RunIC stops time. Empty where there is none.
std::string flap_integrator_in(JSBSim::Element* el) {
    if (el == nullptr) {
        return {};
    }
    if (el->GetName() == "integrator" || el->GetName() == "pid") {
        for (JSBSim::Element* output = el->FindElement("output"); output != nullptr;
             output = el->FindNextElement("output")) {
            // The whole line, trimmed: an output named fcs/flap-pos-norm-x
            // is not her flaps.
            const std::string line = output->GetDataLine();
            const std::size_t first = line.find_first_not_of(" \t\r\n");
            const std::size_t last = line.find_last_not_of(" \t\r\n");
            if (first != std::string::npos &&
                line.substr(first, last - first + 1) == "fcs/flap-pos-norm") {
                return el->GetAttributeValue("name");
            }
        }
    }
    for (unsigned int i = 0; i < el->GetNumElements(); ++i) {
        std::string found = flap_integrator_in(el->GetElement(i));
        if (!found.empty()) {
            return found;
        }
    }
    return {};
}

std::string flap_integrator_of(const std::filesystem::path& file) {
    JSBSim::FGXMLFileRead reader;
    JSBSim::Element* root = load_xml(reader, file);
    if (root == nullptr) {
        return {};
    }
    std::string found = flap_integrator_in(root);
    for (JSBSim::Element* system = root->FindElement("system");
         system != nullptr && found.empty(); system = root->FindNextElement("system")) {
        std::string name = system->GetAttributeValue("file");
        if (name.empty()) {
            continue;
        }
        if (name.size() < 4 || name.substr(name.size() - 4) != ".xml") {
            name += ".xml";
        }
        for (const std::filesystem::path& at :
             {file.parent_path() / "Systems" / name, file.parent_path() / name}) {
            JSBSim::FGXMLFileRead system_reader;
            found = flap_integrator_in(load_xml(system_reader, at));
            if (!found.empty()) {
                break;
            }
        }
    }
    return found;
}

bool flap_lever_of(const std::filesystem::path& file) {
    JSBSim::FGXMLFileRead reader;
    JSBSim::Element* root = load_xml(reader, file);
    if (root == nullptr) {
        return false;
    }
    if (reads_flap_command(root)) {
        return true;
    }
    for (JSBSim::Element* system = root->FindElement("system"); system != nullptr;
         system = root->FindNextElement("system")) {
        std::string name = system->GetAttributeValue("file");
        if (name.empty()) {
            continue;
        }
        if (name.size() < 4 || name.substr(name.size() - 4) != ".xml") {
            name += ".xml";
        }
        for (const std::filesystem::path& at :
             {file.parent_path() / "Systems" / name, file.parent_path() / name}) {
            JSBSim::FGXMLFileRead system_reader;
            if (reads_flap_command(load_xml(system_reader, at))) {
                return true;
            }
        }
    }
    return false;
}

} // namespace

Aircraft::Aircraft(const std::filesystem::path& jsbsim_root, const std::string& model)
    : Aircraft(jsbsim_root, model, from_catalogue(jsbsim_root.parent_path(), model)) {}

Aircraft::Aircraft(const std::filesystem::path& jsbsim_root, const std::string& model,
                   const CatalogueFacts& catalogue)
    : climb_floor_kts_(catalogue.climb_floor_kts), mixture_lever_(catalogue.mixture_lever),
      full_rich_below_ft_(catalogue.full_rich_below_ft),
      coarse_above_kcas_(catalogue.coarse_above_kcas), speedbrakes_(catalogue.speedbrakes),
      reverse_idle_kts_(catalogue.reverse_idle_kts),
      yaw_damper_per_degps_(catalogue.yaw_damper_per_degps),
      rudder_integral_rate_(catalogue.rudder_integral_rate),
      go_around_flaps_(catalogue.go_around_flaps),
      throttle_lag_s_(catalogue.throttle_lag_s),
      wheel_brakes_(catalogue.brakes), squat_switch_(catalogue.squat_switch),
      model_(model),
      exec_(quiet_exec()) {
    nodes_ = PropertyNodes(exec_->GetPropertyManager()->GetNode());
    told_names_ = catalogue.told;
    const std::u8string utf8 = jsbsim_root.u8string();
    const SGPath root = SGPath::fromUtf8(std::string(utf8.begin(), utf8.end()));
    exec_->SetRootDir(root);
    exec_->SetAircraftPath(SGPath("aircraft"));
    exec_->SetEnginePath(SGPath("engine"));
    exec_->SetSystemsPath(SGPath("systems"));
    exec_->Setdt(FixedStep::step_seconds());
    if (!exec_->LoadModel(model)) {
        throw std::runtime_error("JSBSim could not load aircraft '" + model +
                                 "' from " +
                                 (jsbsim_root / "aircraft" / model).string());
    }
    // A flying boat on JSBSim's own ground, which is land, has no water within
    // reach until a terrain says where water is (apply_ground).
    hydrodynamics_ = exec_->GetPropertyManager()->HasNode(water_level);
    const Tabulated t = tabulated(jsbsim_root / "aircraft" / model / (model + ".xml"));
    if (t.alpha_low <= t.alpha_high) {
        alpha_range_rad_ = {t.alpha_low, t.alpha_high};
    }
    if (t.beta_low <= t.beta_high) {
        beta_range_rad_ = {t.beta_low, t.beta_high};
    }
    {
        const FlapKinematic kinematic =
            flap_kinematic_of(jsbsim_root / "aircraft" / model / (model + ".xml"));
        flap_notches_ = flap_notches_of(kinematic);
        // Her flaps' travel, where a kinematic moves them: from its first
        // setting to its last (aircraft.hpp, flaps_at).
        if (!kinematic.output.empty() && kinematic.settings.size() >= 2) {
            // **From nought**: a start's flap lever asks for her kinematic's
            // last setting times itself (FGKinemat's scale), which is her
            // travel only where the first is nought - as every model's is.
            if (kinematic.settings.front() != 0.0) {
                throw std::runtime_error(
                    model + "'s flap kinematic begins at " +
                    std::to_string(kinematic.settings.front()) +
                    ", not nought: her flap lever and her flaps' travel would part");
            }
            if (!exec_->GetPropertyManager()->HasNode(kinematic.output)) {
                throw std::runtime_error(model + "'s flap kinematic moves " + kinematic.output +
                                         ", which is not a property of hers");
            }
            flap_travel_ = FlapTravel{kinematic.output, kinematic.settings.front(),
                                      kinematic.settings.back()};
        }
    }
    flap_lever_ = flap_lever_of(jsbsim_root / "aircraft" / model / (model + ".xml"));
    // The property JSBSim ties to that integrator's start (FGPID::bind).
    if (const std::string wound =
            flap_integrator_of(jsbsim_root / "aircraft" / model / (model + ".xml"));
        !wound.empty()) {
        flap_integrator_start_ =
            (wound.find('/') == std::string::npos
                 ? "fcs/" + exec_->GetPropertyManager()->mkPropertyName(wound, true)
                 : wound) +
            "/initial-integrator-value";
        if (!exec_->GetPropertyManager()->HasNode(flap_integrator_start_)) {
            throw std::runtime_error(model + "'s flaps are wound by " + wound +
                                     ", whose start JSBSim does not tie to " +
                                     flap_integrator_start_);
        }
    }
    // **What her braked wheels grip a dry runway with**: the static and
    // rolling friction of the wheel with brakes that grips most, which a
    // slippery runway's brake share is worked from (apply_weather).
    {
        const auto ground = exec_->GetGroundReactions();
        for (int i = 0; i < ground->GetNumGearUnits(); ++i) {
            const auto unit = ground->GetGearUnit(i);
            if (unit->IsBogey() && unit->GetBrakeGroup() != JSBSim::FGLGear::bgNone &&
                unit->GetstaticFCoeff() > dry_braking_friction_) {
                dry_braking_friction_ = unit->GetstaticFCoeff();
                dry_rolling_friction_ = exec_->GetPropertyValue(
                    "gear/unit[" + std::to_string(i) + "]/rolling_friction_coeff");
            }
            // **Her wheels' dry grip sideways**: JSBSim's side force peaks
            // at a wheel's static friction, which a runway that is not dry
            // scales (apply_weather). A wheel is a bogey that rolls more
            // freely than it grips; a bogey that does not - the A320's
            // tail and wingtips, a flying boat's keel - is a scraping
            // point, and keeps its own.
            const std::string unit_name = "gear/unit[" + std::to_string(i) + "]";
            // **A wheel that has never touched the ground grips nothing
            // sideways**: JSBSim's FGLGear leaves FCoeff, its side friction,
            // unset until the unit first touches (v1.3.1 and its master
            // alike), and reports it; a unit that never does - the A320's
            // nose tip - reported whatever the heap held, once a NaN
            // (windows-clang, CI run 45972866440). Zero is what JSBSim
            // works out for a wheel that is not slipping, and what it
            // overwrites at the first touch.
            if (unit->IsBogey()) {
                exec_->SetPropertyValue(unit_name + "/side_friction_coeff", 0.0);
            }
            if (unit->IsBogey() &&
                exec_->GetPropertyValue(unit_name + "/rolling_friction_coeff") <
                    unit->GetstaticFCoeff()) {
                wheel_static_friction_.push_back(
                    {unit_name + "/static_friction_coeff", unit->GetstaticFCoeff()});
            }
        }
    }
    if (hydrodynamics_) {
        exec_->SetPropertyValue(water_level, out_of_reach_ft);
    }
    // Each flight-control component's output as she is loaded, nothing yet
    // run, which every start gives back (initialize).
    for (const std::string& name : flight_control_outputs()) {
        loaded_outputs_.emplace_back(name, exec_->GetPropertyValue(name));
    }
}

Aircraft::~Aircraft() = default;

AircraftFigures Aircraft::figures() const {
    AircraftFigures f;
    f.model = model_;
    f.description = exec_->GetAircraft()->GetAircraftName();
    f.wing_area_sqft = exec_->GetPropertyValue("metrics/Sw-sqft");
    f.wingspan_ft = exec_->GetPropertyValue("metrics/bw-ft");
    f.chord_ft = exec_->GetPropertyValue("metrics/cbarw-ft");
    f.empty_weight_lbs = exec_->GetPropertyValue("inertia/empty-weight-lbs");
    f.engines = static_cast<int>(exec_->GetPropulsion()->GetNumEngines());
    f.jet = f.engines > 0;
    for (std::size_t i = 0; i < exec_->GetPropulsion()->GetNumEngines(); ++i) {
        if (exec_->GetPropulsion()->GetEngine(static_cast<unsigned>(i))->GetType() !=
            JSBSim::FGEngine::etTurbine) {
            f.jet = false;
        }
    }
    return f;
}

std::vector<double> Aircraft::tank_capacities_lbs() const {
    std::vector<double> out;
    const auto propulsion = exec_->GetPropulsion();
    for (unsigned i = 0; i < propulsion->GetNumTanks(); ++i) {
        out.push_back(propulsion->GetTank(i)->GetCapacity());
    }
    return out;
}

double Aircraft::loaded_weight_lbs() const {
    const auto mass = exec_->GetMassBalance();
    return mass->GetEmptyWeight() + mass->GetTotalPointMassWeight() +
           exec_->GetPropulsion()->GetTanksWeight();
}

void Aircraft::load(const Loading& loading) {
    const auto set = [this](const std::string& name, double value) {
        if (!exec_->GetPropertyManager()->HasNode(name)) {
            throw std::out_of_range(model_ + " has no " + name);
        }
        exec_->SetPropertyValue(name, value);
    };
    for (const auto& [index, lbs] : loading.pointmass_lbs) {
        set("inertia/pointmass-weight-lbs[" + std::to_string(index) + "]", lbs);
    }
    for (const auto& [index, lbs] : loading.tank_lbs) {
        set("propulsion/tank[" + std::to_string(index) + "]/contents-lbs", lbs);
    }
}

void Aircraft::set_terrain(std::shared_ptr<Terrain> terrain) {
    if (!terrain) {
        throw std::invalid_argument("no terrain");
    }
    const auto inertial = exec_->GetInertial();
    inertial->SetGroundCallback(
        new TerrainGround(terrain, inertial->GetSemimajor(), inertial->GetSemiminor()));
    terrain_ = std::move(terrain);
    contact_heights_.clear();
    const auto ground = exec_->GetGroundReactions();
    for (int i = 0; i < ground->GetNumGearUnits(); ++i) {
        contact_heights_.push_back((ground->GetGearUnit(i)->IsBogey() ? "gear/unit["
                                                                       : "contact/unit[") +
                                   std::to_string(i) + "]/AGL-ft");
    }
}

// Water, to JSBSim, is ground that is not solid: a BOGEY contact - a wheel -
// takes no weight on it, and a STRUCTURE contact still does. It has one ground
// for every contact, so the whole aircraft is on water or on land, as the
// terrain is below its centre.
//
// JSBSim's hydrodynamics keeps a water level of its own, above JSBSim's sea
// level - the ellipsoid, with a terrain - and 0 unless it is told: it is set to
// the terrain's height where the terrain is water, and a hundred thousand feet
// below it where it is land, where the hull is as far from water as a flying
// boat at that height in the air.
void Aircraft::apply_ground(double latitude_deg, double longitude_deg) {
    constexpr double feet_per_metre = 1.0 / 0.3048;
    const bool water = terrain_->water(latitude_deg, longitude_deg);
    exec_->GetGroundReactions()->SetSolid(!water);
    if (hydrodynamics_) {
        exec_->SetPropertyValue(
            water_level, water ? terrain_->height_m(latitude_deg, longitude_deg) *
                                     feet_per_metre
                               : out_of_reach_ft);
    }
}

// JSBSim gives each contact point's height above the surface, at its lowest
// nought, whether the point takes weight there or not.
bool Aircraft::meets_the_surface() const {
    for (const std::string& height : contact_heights_) {
        if (exec_->GetPropertyValue(height) <= 0.0) {
            return true;
        }
    }
    return false;
}

void Aircraft::initialize(const InitialConditions& ic) {
    // **Her fuel frozen while she is started**: leaning her, settling her
    // engines and flying her boost loops still run her engines, which burn
    // fuel - the S.23 settled her throttle loops 1.5 lb lighter than she was
    // loaded. JSBSim's own freeze (FGPropulsion::SetFuelFreeze, the
    // `propulsion/fuel_freeze` property) stops every engine drawing on her
    // tanks; it is given back as it was however the start ends.
    struct FuelFrozen {
        JSBSim::FGPropulsion* propulsion;
        bool was;
        ~FuelFrozen() { propulsion->SetFuelFreeze(was); }
    } fuel_frozen{exec_->GetPropulsion().get(), exec_->GetPropulsion()->GetFuelFreeze()};
    fuel_frozen.propulsion->SetFuelFreeze(true);
    // **Every start begins her flight controls from the start, not from her
    // last flight.** JSBSim's RunIC sets her motion and leaves her flight
    // controls' and systems' filters, integrators and pids where her last
    // flight left them (FGFDMExec::RunIC runs no InitModel): the F-22A
    // started again after twenty seconds of stick held over began with her
    // rate loops wound up and was 28 ft and 4.9 degrees of pitch from a fresh
    // F-22A two seconds later, the S.23 with her boost loops' and her wave's
    // integrators as they were. FGFCS::InitModel resets every component's
    // past state (FGFCSChannel::Reset) and every property her systems
    // declare to its declared value, as a freshly loaded model has them; it
    // zeroes the pilot's commands too, which are not the flight's state but
    // her controls as the caller has set them (set_controls,
    // set_lift_system), so those are kept across it. The water level her
    // hydrodynamics declare is set again below by apply_ground, or here.
    {
        std::vector<std::string> commands{
            "fcs/elevator-cmd-norm",   "fcs/aileron-cmd-norm",    "fcs/rudder-cmd-norm",
            "fcs/flap-cmd-norm",       "fcs/speedbrake-cmd-norm", "fcs/spoiler-cmd-norm",
            "fcs/reverse-cmd-norm",    "fcs/supercharger-cmd-norm",
            "fcs/left-brake-cmd-norm", "fcs/right-brake-cmd-norm",
            "fcs/pitch-trim-cmd-norm", "fcs/roll-trim-cmd-norm",  "fcs/yaw-trim-cmd-norm",
            "gear/gear-cmd-norm"};
        commands.insert(commands.end(), lift_system_commands.begin(),
                        lift_system_commands.end());
        for (unsigned i = 0; i < exec_->GetPropulsion()->GetNumEngines(); ++i) {
            const std::string n = "[" + std::to_string(i) + "]";
            for (const char* lever : {"fcs/throttle-cmd-norm", "fcs/mixture-cmd-norm",
                                      "fcs/advance-cmd-norm", "fcs/cooling-flaps-cmd-norm",
                                      "fcs/feather-cmd-norm"}) {
                commands.push_back(lever + n);
            }
        }
        std::vector<std::pair<std::string, double>> held;
        for (const std::string& c : commands) {
            if (exec_->GetPropertyManager()->HasNode(c)) {
                held.emplace_back(c, exec_->GetPropertyValue(c));
            }
        }
        // **Her components' outputs as she was loaded**, not as her last
        // flight left them: InitModel resets a component's past state but
        // not the property it writes until it runs again, so a component
        // read before it runs - the S.23's battery charge, read by her
        // bus voltage ahead of the integrator that keeps it - was read at
        // her last flight's value through her start's first run, and her
        // flap motor turned 2e-7 degrees from a fresh one's two seconds
        // on. Taken as she was loaded (the constructor), before anything
        // has run - not at her first start, which an aircraft first put
        // back from another's state (restore) never has.
        exec_->GetFCS()->InitModel();
        for (const auto& [name, v] : loaded_outputs_) {
            exec_->SetPropertyValue(name, v);
        }
        for (const auto& [c, v] : held) {
            exec_->SetPropertyValue(c, v);
        }
        if (hydrodynamics_ && !terrain_) {
            exec_->SetPropertyValue(water_level, out_of_reach_ft);
        }
    }
    // **Every start begins her engines, and what her last flight's forces
    // left, from the start**, as her flight controls are begun above. RunIC
    // runs no InitModel, so a start after a flight began with her engines
    // turning, hot and burning as her last flight left them, and with her
    // last flight's accelerations, forces and rates of change: JSBSim's
    // RunIC works her angle-of-attack rate from the accelerations it finds
    // and seeds her integrators' history from what it then works out, so
    // the F-22A started untrimmed after twenty seconds of stick held over
    // was 0.19 ft from a fresh one two seconds on, her start's pitching
    // moment 39,000 lbft where a fresh one's was 68,000. JSBSim's own reset
    // (FGFDMExec::ResetToInitialConditions) runs every model's InitModel;
    // here that is every model whose InitModel clears only past state -
    // her aerodynamics (and their stall hysteresis), accelerations,
    // auxiliary rates, forces, gear, centre-of-gravity rate and the
    // turbulence's filters - and not her atmosphere's or her motion's, which
    // hold the weather she is given and the integrators she is flown with,
    // nor the simulation's clock. FGPropulsion::InitModel resets every
    // engine and its thruster (FGEngine::ResetToIC and each kind's own) as
    // a freshly loaded model has them, and every tank to its declared
    // state - which takes back the fuel she was loaded with, so each tank's
    // contents are kept across it - and lets her engines draw fuel again,
    // so her fuel is frozen once more for the rest of the start.
    {
        exec_->GetAerodynamics()->InitModel();
        exec_->GetAccelerations()->InitModel();
        exec_->GetAuxiliary()->InitModel();
        exec_->GetAircraft()->InitModel();
        exec_->GetGroundReactions()->InitModel();
        exec_->GetExternalReactions()->InitModel();
        exec_->GetBuoyantForces()->InitModel();
        exec_->GetMassBalance()->InitModel();
        exec_->GetWinds()->InitModel();
        const auto propulsion = exec_->GetPropulsion();
        std::vector<double> contents;
        for (unsigned t = 0; t < propulsion->GetNumTanks(); ++t) {
            contents.push_back(propulsion->GetTank(t)->GetContents());
        }
        // A piston engine is reset to the air her engines last read - her
        // manifold pressure, oil, cylinder heads and exhaust at its pressure
        // and temperature (FGPiston::ResetToIC), a turbine's exhaust and oil
        // at its total temperature - which after a flight is the air she
        // last flew in, and in a freshly loaded model JSBSim's standard sea
        // level. The C182 standing, her cylinder heads 5 degrees cooler,
        // made 29 horsepower less as her start settled her engine, and
        // pitched 0.008 degrees from a fresh one two seconds on. So they are
        // reset to that standard air, as a fresh one's are.
        propulsion->in.Pressure = JSBSim::FGAtmosphere::StdDaySLpressure;
        propulsion->in.Temperature = JSBSim::FGAtmosphere::StdDaySLtemperature;
        propulsion->in.TAT_c = JSBSim::FGAtmosphere::StdDaySLtemperature / 1.8 - 273.15;
        propulsion->InitModel();
        for (unsigned t = 0; t < propulsion->GetNumTanks(); ++t) {
            propulsion->GetTank(t)->SetContents(contents[t]);
        }
        propulsion->SetFuelFreeze(true);
    }
    const auto fgic = exec_->GetIC();
    // **Her initial conditions begun afresh**, as a fresh aircraft's are
    // (FGInitialCondition's constructor): each setter below works from
    // what the last start left in them - her velocity, her angles, an angle
    // of attack asked of a start before - so a start again rounded a
    // nought sideslip to the other side of zero on Windows' builds, and the
    // S.23's angles wrapped by a whole turn.
    fgic->InitializeIC();
    // **Trimmed in her weather's temperature and pressure, not JSBSim's
    // standard air**: both set before her airspeed is, since JSBSim turns a
    // calibrated airspeed into a true one through the atmosphere it has
    // then, and before her trim. Until 2026-11-12 they arrived on her first
    // step, after her trim: a C182 trimmed in JSBSim's standard air and
    // flown in a calm METAR of 20 degrees and 1015 hPa was 6 degrees off her
    // heading thirty seconds later, where in no weather she held it. Her
    // wind is given her once she is trimmed (moved_with_the_wind, below).
    if (weather_) {
        constexpr double psf_per_hpa = 2.0885434233;
        const Conditions c = weather_->at(ic.latitude_deg, ic.longitude_deg,
                                          ic.altitude_ft * 0.3048, exec_->GetSimTime());
        set("atmosphere/delta-T", c.temperature_offset_c * 1.8);
        applied_temperature_offset_c_ = c.temperature_offset_c;
        set("atmosphere/P-sl-psf", c.sea_level_pressure_hpa * psf_per_hpa);
        applied_pressure_hpa_ = c.sea_level_pressure_hpa;
    }
    // Geodetic, as every latitude here is. JSBSim's SetLatitudeDegIC is the
    // geocentric latitude: given 45 degrees it started the aircraft 0.19
    // degrees - 21 km - north of where it was asked to be.
    fgic->SetGeodLatitudeDegIC(ic.latitude_deg);
    fgic->SetLongitudeDegIC(ic.longitude_deg);
    fgic->SetTerrainElevationFtIC(ic.terrain_elevation_ft);
    fgic->SetAltitudeASLFtIC(ic.altitude_ft);
    fgic->SetPsiDegIC(ic.heading_deg);
    fgic->SetThetaDegIC(ic.pitch_deg);
    fgic->SetPhiDegIC(ic.roll_deg);
    fgic->SetVcalibratedKtsIC(ic.airspeed_kts);
    if (ic.flight_path_deg != 0.0) {
        fgic->SetFlightPathAngleDegIC(ic.flight_path_deg);
    }
    if (ic.alpha_deg) {
        fgic->SetAlphaDegIC(*ic.alpha_deg);
    }
    if (retractable_gear(*exec_)) {
        exec_->SetPropertyValue("gear/gear-cmd-norm", ic.gear);
        exec_->SetPropertyValue("gear/gear-pos-norm", ic.gear);
    }
    exec_->SetHoldDown(false); // started again
    // Started standing, she settles onto her wheels (the squat switch).
    steps_since_standing_start_ = ic.airspeed_kts == 0.0 ? 0 : settling_steps;
    if (terrain_) {
        apply_ground(ic.latitude_deg, ic.longitude_deg);
    }
    // A flying boat started at rest on water is set down as on land, its keel
    // on the surface - the water taken as solid while it is placed - and
    // settles into it; set down at the water's own height, its hull was under
    // it, and the water threw it out.
    const bool placed_on_water = hydrodynamics_ && ic.airspeed_kts == 0.0 &&
                                 !exec_->GetGroundReactions()->GetSolid();
    if (placed_on_water) {
        exec_->GetGroundReactions()->SetSolid(true);
    }
    // The flaps are a kinematic that runs to its command at the model's own
    // rate; while JSBSim is trimming, it reaches the command in one step
    // (FGKinemat::Run). So the initial conditions are run in trim, and the
    // flaps start where asked. Speedbrakes are the same, where the model has
    // them. **Every start, flaps asked or not**: an actuator's reset (the
    // InitModel above) leaves it marked as run (FGActuator::ResetPastStates
    // leaves `initialized`), so its lag and rate limit ran from nought - the
    // F-35B's fan vanes at 41.75 degrees where a fresh one began at the 90
    // asked - and only a run in trim puts it at its input, as a fresh one's
    // first run does; and a kinematic not in trim kept the flaps her last
    // flight left.
    const bool braked =
        ic.speedbrake > 0.0 && exec_->GetPropertyManager()->HasNode("fcs/speedbrake-cmd-norm");
    // **Flaps wound by a motor start where they are asked**, as a
    // kinematic's do in trim: an integrator moves only with time, which
    // RunIC stops, so the S.23 started again kept the flaps her last flight
    // left - put back on the approach after the AI's landing, 0.0004 where
    // the lesson began with 0.99 - and her motor wound them out from there.
    // Her lever with them, up too: left out from her last flight, her motor
    // wound them out to 0.015 in the start's own steps.
    const auto start_wound_flaps = [&] {
        if (!flap_integrator_start_.empty()) {
            exec_->SetPropertyValue("fcs/flap-cmd-norm", ic.flaps);
            exec_->SetPropertyValue(flap_integrator_start_, ic.flaps);
        }
    };
    start_wound_flaps();
    exec_->SetPropertyValue("fcs/flap-cmd-norm", ic.flaps);
    if (braked) {
        exec_->SetPropertyValue("fcs/speedbrake-cmd-norm", ic.speedbrake);
    }
    exec_->SetTrimStatus(true);
    const bool accepted = exec_->RunIC();
    exec_->SetTrimStatus(false);
    if (!accepted) {
        throw std::runtime_error("JSBSim refused the initial conditions for " + model_);
    }
    // **A tail-wheel aeroplane started on the ground stands on her tail
    // wheel.** Started level, as JSBSim starts her, she balances on her main
    // wheels with her tail in the air and her centre of gravity a few degrees
    // behind them - the J-3 Cub's nine, against twenty-one at her standing
    // attitude - and idle thrust from her running engine, or full brakes,
    // tipped her on to her nose: on Rocky 9's and Ubuntu's builds (no fused
    // multiply-adds) she went over in her first two seconds, on Rocky 10's
    // she rocked back (CI run 38472468661). So a start at rest with no
    // attitude asked sets her at the one she stands at (`stance`), worked out
    // once JSBSim has placed her: before it, her centre of gravity reads 0.
    // At rest means on the ground: a wheel of hers touches once JSBSim has
    // placed her, so a tail-wheel aeroplane asked to hang still in the air
    // is left level.
    const auto on_a_wheel = [this] {
        const auto ground = exec_->GetGroundReactions();
        for (int i = 0; i < ground->GetNumGearUnits(); ++i) {
            const auto gear = ground->GetGearUnit(i);
            if (gear->IsBogey() && gear->GetWOW()) {
                return true;
            }
        }
        return false;
    };
    //
    // **And on sloping ground she stands tilted with it**, her standing
    // attitude taken from the ground under her, not from the horizon.
    // Started level on Courchevel's slope, 11 degrees up her heading, the
    // C172P stood on her nose wheel alone, her mains 1.5 ft above the
    // ground, and fell on to them pitching up at half a radian a second: she
    // went on over them until her tail struck, 22.8 degrees nose up, and
    // whether she came back to her nose wheel or sat on her tail turned on
    // that contact's damping - 1,692 lb/ft/s brought her back, 391 left her
    // on her tail. A start must not hang on a damper; set down along the
    // ground, she settles on her struts alone. The ground is the plane
    // through the terrain under every contact she has, by least squares, so
    // that it spans her wheels and her wing tips; level terrain, and
    // JSBSim's own ground with no terrain, tilt her not at all.
    if (ic.airspeed_kts == 0.0 && ic.pitch_deg == 0.0 && !hydrodynamics_ && on_a_wheel()) {
        double pitch_deg = 0.0;
        if (const Stance s = stance(); s.found && s.tail_wheel) {
            pitch_deg = s.standing_pitch_deg;
        }
        const GroundTilt tilt = ground_tilt(ic.latitude_deg, ic.longitude_deg, ic.heading_deg);
        pitch_deg += tilt.pitch_deg;
        const double roll_deg = ic.roll_deg == 0.0 ? tilt.roll_deg : ic.roll_deg;
        if (pitch_deg != 0.0 || roll_deg != ic.roll_deg) {
            fgic->SetThetaDegIC(pitch_deg);
            fgic->SetPhiDegIC(roll_deg);
            // In trim, as the first run was, so that asked flap reaches its
            // command here too.
            exec_->SetTrimStatus(true);
            const bool stood = exec_->RunIC();
            exec_->SetTrimStatus(false);
            if (!stood) {
                throw std::runtime_error("JSBSim refused the initial conditions for " + model_ +
                                         " at her standing attitude");
            }
        }
    }
    // A start on the ground puts the wheels on it. The altitude is the centre
    // of gravity's, and set at the ground's own height it buries the wheels
    // as far as they hang below it - four feet for the Cessna 172P, which its
    // struts threw back into the air, nine for the A320, which they threw
    // hard enough to end its flight in NaNs. Raised by the deepest wheel's
    // compression, the aircraft starts with that wheel touching and settles
    // onto its struts.
    if (ic.airspeed_kts == 0.0) {
        double buried_ft = 0.0;
        const auto ground = exec_->GetGroundReactions();
        for (int i = 0; i < ground->GetNumGearUnits(); ++i) {
            const auto gear = ground->GetGearUnit(i);
            if (gear->IsBogey()) {
                buried_ft = std::max(buried_ft, gear->GetCompLen());
            }
        }
        if (buried_ft > 0.0) {
            fgic->SetAltitudeASLFtIC(ic.altitude_ft + buried_ft);
            if (!exec_->RunIC()) {
                throw std::runtime_error("JSBSim refused the initial conditions for " +
                                         model_ + " set down on the ground");
            }
        }
    }
    if (placed_on_water) {
        exec_->GetGroundReactions()->SetSolid(false);
    }
    const auto start_engines = [&] {
        exec_->SetPropertyValue("propulsion/set-running", -1.0);
        // JSBSim settles running engines by stepping them half a second at a
        // time, which a constant-speed propeller's governor cannot follow: it
        // overshoots, drives the blades to full coarse pitch and stalls the
        // engine. Those engines are started again here without settling, the
        // blades at the fine-pitch stop, to spin up in the first steps.
        const auto propulsion = exec_->GetPropulsion();
        for (unsigned i = 0; i < propulsion->GetNumEngines(); ++i) {
            const auto engine = propulsion->GetEngine(i);
            const auto* propeller =
                dynamic_cast<const JSBSim::FGPropeller*>(engine->GetThruster());
            if (propeller != nullptr && propeller->IsVPitch()) {
                engine->InitRunning();
                // The governor raises it to the fine stop on the first step.
                exec_->SetPropertyValue(
                    "propulsion/engine[" + std::to_string(i) + "]/blade-angle", 0.0);
            }
        }
    };
    if (ic.engine_running) {
        start_engines();
    }
    // **Trimmed with her propellers governed, and her power found with her
    // engines run at the simulation's own step.** JSBSim's trim finds her
    // power by running each engine to a steady state half a second at a
    // time, which a constant-speed propeller's governor cannot follow
    // (`start_engines`): the C182's drove her blades to full coarse and
    // trimmed her at 2,015 rpm, which her governor took to 2,400 as she flew,
    // and she climbed; the Mosquito's Merlins overran and stopped, and she
    // could not be trimmed at all. So for an aircraft with a governed
    // propeller the throttle is found here instead: at each throttle tried
    // her engines are started again and run at the simulation's step, the
    // aircraft held still, until their rpm and blades settle; JSBSim trims
    // the rest - her angle of attack and pitch trim, and laterally her bank,
    // aileron and rudder - with the engines as they settled, which a trim's
    // runs with time stopped leave where they are; and the engines settle
    // again at what it found, until the two agree. The throttle that leaves
    // her neither gaining nor losing speed is found between closed and open.
    // Her propeller lever is where every pilot's Controls leaves it
    // (`Controls::propeller`), as she will be flown: JSBSim's own default is
    // the lowest rpm.
    const bool held_trim = exec_->GetPropertyManager()->HasNode(held_trim_property);
    if (held_trim) {
        exec_->SetPropertyValue(held_trim_property, 0.0);
    }
    const bool alpha_limited = exec_->GetPropertyManager()->HasNode(alpha_limit_armed_property);
    if (alpha_limited) {
        exec_->SetPropertyValue(alpha_limit_armed_property, 0.0);
    }
    struct Governed {
        JSBSim::FGEngine* engine;
        JSBSim::FGPropeller* propeller;
    };
    std::vector<Governed> governed;
    // **Her levers as her book flies this height and speed** (the project
    // owner, 2026-10-23), every start the same, server's, player's and AI's:
    // her propeller lever where every pilot's Controls leaves it (1, the
    // highest rpm) - but two-pitch airscrews in coarse above the speed her
    // catalogue entry gives (`airscrew-coarse-above`), as her book flies
    // cruise; and her mixture full rich, leaned for the most power below
    // (`lean_for_best_power`) where she has a mixture lever and is above the
    // height her handbook leans from (`mixture-lever`). She is held on them
    // until her first input (sim::held_until_moved).
    const double propeller_lever =
        coarse_above_kcas_ && ic.engine_running && ic.airspeed_kts > *coarse_above_kcas_
            ? 0.0
            : Controls{}.propeller;
    double mixture_lever = Controls{}.mixture;
    const auto set_levers = [&] {
        for (unsigned i = 0; i < exec_->GetPropulsion()->GetNumEngines(); ++i) {
            exec_->GetFCS()->SetPropAdvanceCmd(static_cast<int>(i), propeller_lever);
            exec_->GetFCS()->SetMixtureCmd(static_cast<int>(i), mixture_lever);
        }
    };
    set_levers();
    if (ic.trim) {
        const auto propulsion = exec_->GetPropulsion();
        for (unsigned i = 0; i < propulsion->GetNumEngines(); ++i) {
            const auto engine = propulsion->GetEngine(i);
            auto* propeller = dynamic_cast<JSBSim::FGPropeller*>(engine->GetThruster());
            if (propeller != nullptr && propeller->IsVPitch() &&
                propeller->GetConstantSpeed() != 0) {
                governed.push_back({engine.get(), propeller});
            }
        }
    }
    // A run with time stopped, which carries her controls to her engines.
    const auto stopped_run = [&] {
        exec_->SetTrimStatus(true);
        exec_->SuspendIntegration();
        exec_->Run();
        exec_->ResumeIntegration();
        exec_->SetTrimStatus(false);
    };
    // Each engine run alone at the simulation's step, a second at a time,
    // until a second moves its rpm by less than a tenth and its blades by
    // less than a thousandth of a degree; a minute at most.
    const auto settle_engines = [&] {
        const auto propulsion = exec_->GetPropulsion();
        const double step = propulsion->in.TotalDeltaT;
        propulsion->in.TotalDeltaT = exec_->GetDeltaT();
        for (unsigned i = 0; i < propulsion->GetNumEngines(); ++i) {
            const auto engine = propulsion->GetEngine(i);
            const auto* propeller =
                dynamic_cast<const JSBSim::FGPropeller*>(engine->GetThruster());
            for (int second = 0; second < 60; ++second) {
                const double rpm = propeller != nullptr ? propeller->GetRPM() : 0.0;
                const double blade_deg = propeller != nullptr ? propeller->GetPitch() : 0.0;
                for (int k = 0; k < static_cast<int>(steps_per_second); ++k) {
                    engine->Calculate();
                }
                if (propeller == nullptr ||
                    (std::abs(propeller->GetRPM() - rpm) < 0.1 &&
                     std::abs(propeller->GetPitch() - blade_deg) < 0.001)) {
                    break;
                }
            }
        }
        propulsion->in.TotalDeltaT = step;
        stopped_run();
    };
    // **Leaned for the most power**, as her handbook leans above the height
    // it gives (sim/leaner.hpp, which leans her so in flight): at full
    // throttle, her engines run at the simulation's step until they settle
    // at each mixture tried, the lever that gives the most power - each
    // fiftieth of its travel from 0.3 to full rich, then the best's
    // neighbourhood by golden section to a thousandth. Her throttle is
    // given back.
    const auto lean_for_best_power = [&] {
        const auto fcs = exec_->GetFCS();
        const auto propulsion = exec_->GetPropulsion();
        const std::size_t engines = propulsion->GetNumEngines();
        std::vector<double> throttles;
        for (std::size_t i = 0; i < engines; ++i) {
            throttles.push_back(fcs->GetThrottleCmd(static_cast<int>(i)));
            fcs->SetThrottleCmd(static_cast<int>(i), 1.0);
        }
        // Each started again first: an engine a mixture stopped (full rich
        // at height stops some) would stay stopped for every lever after.
        const auto power_at = [&](double lever) {
            start_engines();
            for (std::size_t i = 0; i < engines; ++i) {
                fcs->SetMixtureCmd(static_cast<int>(i), lever);
                fcs->SetThrottleCmd(static_cast<int>(i), 1.0);
            }
            stopped_run();
            settle_engines();
            double hp = 0.0;
            for (std::size_t i = 0; i < engines; ++i) {
                hp += exec_->GetPropertyValue("propulsion/engine[" + std::to_string(i) +
                                              "]/power-hp");
            }
            return hp;
        };
        double best = 1.0;
        double most = power_at(1.0);
        for (double lever = 0.98; lever > 0.29; lever -= 0.02) {
            const double hp = power_at(lever);
            if (hp > most) {
                most = hp;
                best = lever;
            }
        }
        double low = std::max(0.3, best - 0.02);
        double high = std::min(1.0, best + 0.02);
        constexpr double golden = 0.6180339887498949;
        while (high - low > 0.001) {
            const double a = high - golden * (high - low);
            const double b = low + golden * (high - low);
            if (power_at(a) >= power_at(b)) {
                high = b;
            } else {
                low = a;
            }
        }
        mixture_lever = 0.5 * (low + high);
        for (std::size_t i = 0; i < engines; ++i) {
            fcs->SetThrottleCmd(static_cast<int>(i), throttles[i]);
        }
        set_levers();
        // Started again as `start_engines` starts them: a lean engine
        // settled at her throttle before the trim found it - closed - could
        // stop, and JSBSim's trim does not start one. Starting sets her
        // mixture full rich (FGPropulsion::SetEngineRunning), so her levers
        // are set again after.
        start_engines();
        set_levers();
        stopped_run();
    };
    // Airborne starts alone (the owner, 2026-10-23: "an airborne start sets
    // its levers as the book flies that height"): one on the ground, at a
    // high airfield too, keeps her levers as her pilot leaves them - full
    // rich, to be leaned by her pilot for the take-off.
    if (ic.engine_running && ic.airspeed_kts > 0.0 && mixture_lever_ &&
        exec_->GetPropertyValue("atmosphere/pressure-altitude") >= full_rich_below_ft_) {
        lean_for_best_power();
    }
    // Her acceleration along her path, trimmed but for her power, at a
    // throttle: her engines started again as `start_engines` starts them, so
    // that what one throttle finds does not hang on the throttles tried
    // before it.
    const auto trimmed_at = [&](double throttle, bool lateral) {
        const auto propulsion = exec_->GetPropulsion();
        for (unsigned i = 0; i < propulsion->GetNumEngines(); ++i) {
            exec_->GetFCS()->SetThrottleCmd(static_cast<int>(i), throttle);
        }
        stopped_run();
        for (unsigned i = 0; i < propulsion->GetNumEngines(); ++i) {
            const auto engine = propulsion->GetEngine(i);
            engine->InitRunning();
            const auto* propeller =
                dynamic_cast<const JSBSim::FGPropeller*>(engine->GetThruster());
            if (propeller != nullptr && propeller->IsVPitch()) {
                exec_->SetPropertyValue(
                    "propulsion/engine[" + std::to_string(i) + "]/blade-angle", 0.0);
            }
        }
        settle_engines();
        constexpr int passes = 10;
        for (int pass = 0;; ++pass) {
            std::vector<double> rpm;
            std::vector<double> blade_deg;
            for (const Governed& g : governed) {
                rpm.push_back(g.propeller->GetRPM());
                blade_deg.push_back(g.propeller->GetPitch());
            }
            JSBSim::FGTrim trim(exec_.get(), JSBSim::tCustom);
            trim.ClearStates();
            trim.AddState(JSBSim::tWdot, JSBSim::tAlpha);
            trim.AddState(JSBSim::tQdot, JSBSim::tPitchTrim);
            if (lateral) {
                trim.AddState(JSBSim::tVdot, JSBSim::tPhi);
                trim.AddState(JSBSim::tPdot, JSBSim::tAileron);
                trim.AddState(JSBSim::tRdot, JSBSim::tRudder);
            }
            if (!trim.DoTrim()) {
                throw std::runtime_error("her trim failed at a throttle of " +
                                         std::to_string(throttle));
            }
            settle_engines();
            bool settled = true;
            for (std::size_t i = 0; i < governed.size(); ++i) {
                settled = settled && std::abs(governed[i].propeller->GetRPM() - rpm[i]) < 0.1 &&
                          std::abs(governed[i].propeller->GetPitch() - blade_deg[i]) < 0.001;
            }
            if (settled) {
                return exec_->GetPropertyValue("accelerations/udot-ft_sec2");
            }
            if (pass + 1 == passes) {
                throw std::runtime_error("her engines did not settle where she was trimmed");
            }
        }
    };
    // **A root between two ends, by the Illinois method**: the false
    // position, with the end that stays put twice running given half its
    // weight, so that it is not stuck. `f` at the two ends must differ in
    // sign; it returns once |f| is within `tolerance`.
    const auto find_root = [](const auto& f, double low, double high, double tolerance,
                              const char* what) {
        double at_low = f(low);
        double at_high = f(high);
        if ((at_low > 0.0) == (at_high > 0.0)) {
            throw std::runtime_error(std::string("nothing between the ends ") + what);
        }
        int side = 0;
        for (int i = 0; i < 40; ++i) {
            const double x = (low * at_high - high * at_low) / (at_high - at_low);
            const double at = f(x);
            if (std::abs(at) < tolerance) {
                return;
            }
            if ((at > 0.0) == (at_low > 0.0)) {
                low = x;
                at_low = at;
                if (side == -1) {
                    at_high *= 0.5;
                }
                side = -1;
            } else {
                high = x;
                at_high = at;
                if (side == 1) {
                    at_low *= 0.5;
                }
                side = 1;
            }
        }
        throw std::runtime_error(std::string("nothing found that ") + what);
    };
    // **A held trim, where her model has one** (tools/make_f22.py): a
    // deflection after a fly-by-wire pitch loop, which JSBSim's own trim
    // cannot move - its pitch trim is the pilot's, which commands a pitch
    // rate. JSBSim trims her angle of attack and power (and laterally her
    // bank, aileron and rudder) at each held trim tried, and the held trim
    // is the one that leaves her no pitching acceleration, to JSBSim's own
    // tolerance on it.
    const auto trim_held = [&](bool lateral) {
        find_root(
            [&](double held) {
                exec_->SetPropertyValue(held_trim_property, held);
                JSBSim::FGTrim trim(exec_.get(), JSBSim::tCustom);
                trim.ClearStates();
                trim.AddState(JSBSim::tWdot, JSBSim::tAlpha);
                trim.AddState(JSBSim::tUdot, JSBSim::tThrottle);
                if (lateral) {
                    trim.AddState(JSBSim::tVdot, JSBSim::tPhi);
                    trim.AddState(JSBSim::tPdot, JSBSim::tAileron);
                    trim.AddState(JSBSim::tRdot, JSBSim::tRudder);
                }
                if (!trim.DoTrim()) {
                    throw std::runtime_error("her trim failed at a held trim of " +
                                             std::to_string(held));
                }
                return exec_->GetPropertyValue("accelerations/qdot-rad_sec2");
            },
            -1.0, 1.0, 1e-4, "holds her pitch");
    };
    // **Loops in her flight controls that move her throttle valves, settled
    // by flying** (`glideslope/trim/settle-throttle-loops`, which her model
    // sets; the S.23's variable datum boost controls, tools/
    // make_short_s23.py). They hold still while time is stopped, as in a
    // trim; so she is trimmed, flown a second as trimmed, which moves them
    // toward where they settle, and trimmed again from her start, until a
    // second's flight leaves every throttle valve within a ten-thousandth of
    // where the trim put it: her trim with each loop at rest. Two minutes at
    // most.
    const bool settles_loops =
        exec_->GetPropertyManager()->HasNode("glideslope/trim/settle-throttle-loops") &&
        exec_->GetPropertyValue("glideslope/trim/settle-throttle-loops") > 0.0;
    const auto settle_throttle_loops = [&](JSBSim::TrimMode mode) {
        const auto fcs = exec_->GetFCS();
        const std::size_t engines = exec_->GetPropulsion()->GetNumEngines();
        for (int pass = 0; pass < 120; ++pass) {
            std::vector<double> trimmed;
            for (std::size_t i = 0; i < engines; ++i) {
                trimmed.push_back(fcs->GetThrottlePos(static_cast<int>(i)));
            }
            for (int k = 0; k < static_cast<int>(steps_per_second); ++k) {
                exec_->Run();
            }
            bool still = true;
            for (std::size_t i = 0; i < engines; ++i) {
                still = still &&
                        std::abs(fcs->GetThrottlePos(static_cast<int>(i)) - trimmed[i]) < 1e-4;
            }
            exec_->DoTrim(mode);
            if (still) {
                return;
            }
        }
        throw std::runtime_error("her throttle valves' loops did not settle");
    };
    const auto trim = [&](JSBSim::TrimMode mode) {
        const bool lateral = mode == JSBSim::tFull;
        if (held_trim) {
            trim_held(lateral);
        } else if (governed.empty()) {
            exec_->DoTrim(mode);
            if (settles_loops) {
                settle_throttle_loops(mode);
            }
        } else {
            // JSBSim's own tolerance on the acceleration along her path.
            find_root([&](double throttle) { return trimmed_at(throttle, lateral); }, 0.0, 1.0,
                      1e-3, "holds her speed");
        }
    };
    // **Trimmed where JSBSim can trim her, as she was where it cannot.** Its
    // trim fails on the B-2, whose elevons are its elevator and its ailerons
    // at once, and a failed trim leaves the state wherever the search gave
    // up - so the start is set again, untrimmed, and `trimmed()` says so.
    trimmed_ = false;
    trimmed_laterally_ = false;
    // **Set again as it was before a trim that failed** - her flight
    // controls' own state too. JSBSim's RunIC sets her motion again and
    // leaves her flight-control system's filters and integrators where the
    // search left them: an F-22A, whose trim fails, then fell 3,000 ft in
    // thirty seconds where started untrimmed she fell 500.
    const auto untrimmed = [&] {
        exec_->GetFCS()->InitModel();
        start_wound_flaps();
        set_levers();
        if (held_trim) {
            exec_->SetPropertyValue(held_trim_property, 0.0);
        }
        exec_->SetPropertyValue("fcs/flap-cmd-norm", ic.flaps);
        if (braked) {
            exec_->SetPropertyValue("fcs/speedbrake-cmd-norm", ic.speedbrake);
        }
        exec_->SetTrimStatus(true);
        const bool again = exec_->RunIC();
        exec_->SetTrimStatus(false);
        if (!again) {
            throw std::runtime_error("JSBSim refused the initial conditions for " + model_ +
                                     " after a trim that failed");
        }
        if (ic.engine_running) {
            start_engines();
            set_levers();
        }
    };
    // **Laterally too, where asked and JSBSim can**, and longitudinally
    // alone where it cannot.
    trim_fallback_.reset();
    std::string failures;
    if (ic.trim && ic.trim_lateral) {
        try {
            trim(JSBSim::tFull);
            trimmed_ = true;
            trimmed_laterally_ = true;
        } catch (const std::exception& e) {
            failures += std::string("; her full trim failed: ") + e.what();
            untrimmed();
        }
    }
    if (ic.trim && !trimmed_) {
        try {
            trim(JSBSim::tLongitudinal);
            trimmed_ = true;
        } catch (const std::exception& e) {
            failures += std::string("; her trim in pitch failed: ") + e.what();
            untrimmed();
        }
    }
    // **Said, not silent**: where a trim failed, what she was started at
    // and what she was left as.
    if (!failures.empty()) {
        char at[160];
        std::snprintf(at, sizeof at, " at %.0f ft, %.0f kt, %.0f lb, flight path %.1f degrees, "
                                     "flaps %.2f",
                      ic.altitude_ft, ic.airspeed_kts, loaded_weight_lbs(), ic.flight_path_deg,
                      ic.flaps);
        trim_fallback_ = model_ + at + failures +
                         (trimmed_ ? "; she is trimmed in pitch alone"
                                   : "; she is not trimmed, started as she was set");
    }
    if (alpha_limited) {
        exec_->SetPropertyValue(alpha_limit_armed_property, 1.0);
    }
    // **Her integrators' history begun from her start as it ends**, not
    // from the first of its runs. RunIC seeds her motion's integrators
    // (FGPropagate::InitializeDerivatives) from the accelerations of the
    // run before its last, its first, which a model's later outputs reach
    // only as her last run left them - her flight controls' outputs, her
    // mass, her aerodynamics' coefficients - so after a flight they were
    // her last flight's, where a fresh aircraft's are nought: the F-22A's
    // start was seeded 14 ft/s/s apart in her normal acceleration, and the
    // Learjet untrimmed was 0.02 ft from a fresh one two seconds on. They
    // are seeded again here from the accelerations of her start's last run,
    // which read only what the start set. Not by a run more: a run with
    // time stopped stops a piston engine started without its fuel flow
    // worked out (the Mosquito's, started again for her governor).
    {
        const auto propagate = exec_->GetPropagate();
        const auto accelerations = exec_->GetAccelerations();
        propagate->in.vPQRidot = accelerations->GetPQRidot();
        propagate->in.vUVWidot = accelerations->GetUVWidot();
        propagate->InitializeDerivatives();
    }
    moved_with_the_wind(ic);
    initialized_ = true;
    started_moving_unstepped_ = ic.airspeed_kts > 0.0;
    weather_after_start_ = false;
}

// **Started moving with the air she is in.** She is trimmed, and her levers
// set, in still air; a steady wind changes no force on her, so her trimmed
// state is the same in it once the air she flies through is moving with it.
// Her velocity over the ground is her airspeed's plus the wind's, and the
// wind is set with it, so she starts at the airspeed she was given, along
// the heading she was given, and drifts with the wind - where until
// 2026-11-12 she started at that speed over the ground and the wind arrived
// on her first step as a gust. Not through JSBSim's initial conditions: its
// FGInitialCondition takes a wind as her airspeed less her velocity over
// the ground (GetWindNEDFpsIC), and FGFDMExec::Initialize hands that to
// FGWinds, which takes it the other way round (FGAuxiliary: airspeed is her
// velocity less the wind) - a wind given there was felt twice over, and
// turned her airspeed along it. An aircraft started at rest is left at
// rest, in the wind.
void Aircraft::moved_with_the_wind(const InitialConditions& ic) {
    if (!weather_ || ic.airspeed_kts <= 0.0) {
        return;
    }
    constexpr double feet_per_metre = 1.0 / 0.3048;
    const Conditions c = weather_->at(value("position/lat-geod-deg"),
                                      value("position/long-gc-deg"),
                                      value("position/geod-alt-ft") * 0.3048, exec_->GetSimTime());
    const JSBSim::FGColumnVector3 wind(c.wind_north_mps * feet_per_metre,
                                       c.wind_east_mps * feet_per_metre,
                                       c.wind_down_mps * feet_per_metre);
    if (wind.Magnitude() == 0.0) {
        return;
    }
    const auto propagate = exec_->GetPropagate();
    propagate->SetInertialVelocity(propagate->GetInertialVelocity() + propagate->GetTl2i() * wind);
    set("atmosphere/wind-north-fps", wind(1));
    set("atmosphere/wind-east-fps", wind(2));
    set("atmosphere/wind-down-fps", wind(3));
}

std::optional<double> Aircraft::held_trim() const {
    if (!exec_->GetPropertyManager()->HasNode(held_trim_property)) {
        return std::nullopt;
    }
    return exec_->GetPropertyValue(held_trim_property);
}

void Aircraft::set_held_trim(double v) {
    if (exec_->GetPropertyManager()->HasNode(held_trim_property)) {
        exec_->SetPropertyValue(held_trim_property, v);
    }
}

void Aircraft::set_pitch_law_armed(bool armed) {
    if (SGPropertyNode* n = node("fcs/pitch-law-armed")) {
        n->setDoubleValue(armed ? 1.0 : 0.0);
    }
}

namespace {

// **A wheel is a leg of the undercarriage**: one that retracts, steers or
// brakes. JSBSim's BOGEY is any rolling contact, and some models give the
// airframe rolling contacts too - the A320's nose, tail, engines and
// wingtips are BOGEYs - so the contact type alone called a belly landing on
// its engines a landing on wheels.
bool is_wheel(const JSBSim::FGLGear& unit) {
    return unit.IsBogey() && (unit.GetRetractable() || unit.GetSteerable() ||
                              unit.GetBrakeGroup() != JSBSim::FGLGear::bgNone);
}

} // namespace

std::vector<Aircraft::ContactPoint> Aircraft::contact_points() const {
    std::vector<ContactPoint> out;
    const auto ground = exec_->GetGroundReactions();
    for (int i = 0; i < ground->GetNumGearUnits(); ++i) {
        const auto unit = ground->GetGearUnit(i);
        out.push_back({unit->GetLocationX(), unit->GetLocationY(), unit->GetLocationZ(),
                       is_wheel(*unit), unit->GetName(), unit->IsBogey()});
    }
    return out;
}

// The plane h = c + a f + b r through the terrain's height h under each
// contact, f feet ahead of her centre of gravity and r to her right, by least
// squares. Offsets on the WGS84 ellipsoid's meridian and prime-vertical
// radii at her latitude. Her pitch along it is atan(a); across it, the
// ground rising to her right lifts her right wheels, so she rolls left:
// -atan(b cos pitch).
Aircraft::GroundTilt Aircraft::ground_tilt(double latitude_deg, double longitude_deg,
                                           double heading_deg) const {
    GroundTilt out;
    if (!terrain_) {
        return out;
    }
    constexpr double degrees = 180.0 / 3.14159265358979323846;
    constexpr double feet_per_metre = 1.0 / 0.3048;
    constexpr double a_m = 6378137.0;
    constexpr double e2 = 6.69437999014e-3;
    const double s = std::sin(latitude_deg / degrees);
    const double w = 1.0 - e2 * s * s;
    const double meridian_ft = a_m * (1.0 - e2) / (w * std::sqrt(w)) * feet_per_metre;
    const double vertical_ft = a_m / std::sqrt(w) * feet_per_metre;
    const double psi = heading_deg / degrees;
    const double cg_x = property("inertia/cg-x-in");
    const double cg_y = property("inertia/cg-y-in");
    double n = 0.0, sf = 0.0, sr = 0.0, sh = 0.0, sff = 0.0, srr = 0.0, sfr = 0.0, sfh = 0.0,
           srh = 0.0;
    double h0_ft = 0.0;
    for (const ContactPoint& p : contact_points()) {
        const double f = -(p.x_in - cg_x) / 12.0; // structural x runs aft
        const double r = (p.y_in - cg_y) / 12.0;
        const double north = f * std::cos(psi) - r * std::sin(psi);
        const double east = f * std::sin(psi) + r * std::cos(psi);
        // From the first, so that level terrain fits exactly level.
        const double h_ft =
            terrain_->height_m(latitude_deg + north / meridian_ft * degrees,
                               longitude_deg + east / (vertical_ft * std::cos(latitude_deg /
                                                                              degrees)) *
                                                   degrees) *
            feet_per_metre;
        if (n == 0.0) {
            h0_ft = h_ft;
        }
        const double h = h_ft - h0_ft;
        n += 1.0;
        sf += f;
        sr += r;
        sh += h;
        sff += f * f;
        srr += r * r;
        sfr += f * r;
        sfh += f * h;
        srh += r * h;
    }
    if (n < 3.0) {
        return out;
    }
    // Centred, the normal equations for a and b alone.
    const double cff = sff - sf * sf / n;
    const double crr = srr - sr * sr / n;
    const double cfr = sfr - sf * sr / n;
    const double cfh = sfh - sf * sh / n;
    const double crh = srh - sr * sh / n;
    const double det = cff * crr - cfr * cfr;
    if (det <= 1e-9 * (cff * crr) || cff <= 0.0 || crr <= 0.0) {
        return out;
    }
    const double a = (cfh * crr - crh * cfr) / det;
    const double b = (crh * cff - cfh * cfr) / det;
    out.pitch_deg = std::atan(a) * degrees;
    out.roll_deg = -std::atan(b * std::cos(std::atan(a))) * degrees;
    return out;
}

// **What she stands on, worked from her model's own contacts**, as they are
// placed - not from which of them touch, since a nose-wheel aeroplane is
// started level and settles on to her nose after (and `initialize` uses this
// to start a tail-wheel one standing). Her main wheels are the lowest
// contacts off the centreline. Pivoting on them, she falls the way her
// centre of gravity lies until the first centreline contact that way meets
// the ground: that is her nose wheel, or her tail wheel, and the angle it
// takes is the attitude she stands at. The A320's model makes its tail skid
// and wing tips wheels as well, and counting every wheel took it for a
// tail-wheel aeroplane. JSBSim's structural x runs aft and z up, in inches.
// (The take-off autopilot's, first; the approach autopilot flares short of
// the same strike attitude.)
Aircraft::Stance Aircraft::stance() const {
    constexpr double degrees = 180.0 / 3.14159265358979323846;
    Stance out;
    struct Point {
        double x, y, z;
        bool wheel;
    };
    std::vector<Point> points;
    for (const Aircraft::ContactPoint& p : contact_points()) {
        points.push_back({p.x_in, p.y_in, p.z_in, p.wheel});
    }
    double main_z = 1e9;
    for (const Point& p : points) {
        if (std::abs(p.y) > 1.0) {
            main_z = std::min(main_z, p.z);
        }
    }
    double main_x = -1e9;
    for (const Point& p : points) {
        if (std::abs(p.y) > 1.0 && p.z < main_z + 1.0) {
            main_x = std::max(main_x, p.x);
        }
    }
    if (main_x < -1e8) {
        return out;
    }
    // The pitch, nose up positive, at which a point meets the ground
    // pivoting on the main wheels.
    const auto meets = [&](const Point& p) {
        return std::atan((p.z - main_z) / (p.x - main_x)) * degrees;
    };
    const bool tail_down = property("inertia/cg-x-in") > main_x;
    const Point* stands_on = nullptr;
    for (const Point& p : points) {
        if (std::abs(p.y) <= 1.0 && std::abs(p.x - main_x) > 1.0 &&
            (p.x > main_x) == tail_down &&
            (stands_on == nullptr || std::abs(meets(p)) < std::abs(meets(*stands_on)))) {
            stands_on = &p;
        }
    }
    if (stands_on == nullptr) {
        return out;
    }
    out.found = true;
    out.tail_wheel = tail_down;
    out.standing_pitch_deg = meets(*stands_on);
    // **The attitude her tail strikes at**: the lowest, pivoting on her
    // main wheels, at which anything behind them meets the ground - a tail
    // skid, a tail cone, a nacelle. None, for a tail-wheel aeroplane, whose
    // tail is on the ground already. **Not a wheel**: a wheel behind the
    // main wheels - a second row of a bogie, a body gear - is another main
    // wheel, which she rolls on as her nose comes up, not strikes.
    if (!out.tail_wheel) {
        for (const Point& p : points) {
            if (p.x > main_x + 1.0 && !p.wheel) {
                out.strike_pitch_deg = std::min(out.strike_pitch_deg, meets(p));
            }
        }
    }
    return out;
}

Aircraft::Contact Aircraft::contact() const {
    Contact out;
    const auto ground = exec_->GetGroundReactions();
    for (int i = 0; i < ground->GetNumGearUnits(); ++i) {
        const auto unit = ground->GetGearUnit(i);
        if (!unit->GetWOW()) {
            continue;
        }
        if (is_wheel(*unit)) {
            out.wheels = true;
        } else {
            out.airframe = true;
        }
    }
    return out;
}

bool Aircraft::in_water() const {
    return hydrodynamics_ && exec_->GetPropertyValue("hydro/active-norm") > 0.0;
}

void Aircraft::set_controls(const Controls& c) {
    set("fcs/elevator-cmd-norm", -c.elevator);
    set("fcs/aileron-cmd-norm", c.aileron);
    set("fcs/rudder-cmd-norm", c.rudder);
    const std::size_t engines = exec_->GetPropulsion()->GetNumEngines();
    for (std::size_t i = 0; i < engines; ++i) {
        const std::string n = "[" + std::to_string(i) + "]";
        const double offset = i < c.throttle_offset.size() ? c.throttle_offset[i] : 0.0;
        set("fcs/throttle-cmd-norm" + n,
                                std::clamp(c.throttle + offset, 0.0, 1.0));
        set("fcs/mixture-cmd-norm" + n, c.mixture);
        set("fcs/advance-cmd-norm" + n, c.propeller);
        // Only a model that declares them has cooling flaps.
        const std::string cooling = "fcs/cooling-flaps-cmd-norm" + n;
        if (i < c.cooling_flaps.size() &&
            has_property(cooling)) {
            set(cooling, c.cooling_flaps[i]);
        }
    }
    set("fcs/flap-cmd-norm", c.flaps);
    if (retractable_gear(*exec_)) {
        // **Her squat switch** (catalogue `squat-switch`): while any wheel
        // bears weight the gear is not driven up, whatever the lever says -
        // held where it is - and follows the lever again once she is off.
        // **And while she settles onto her wheels after a start on the
        // ground** (`settling_steps`, this project's choice, not a source's):
        // started standing, a wheel can be off the ground for a step before
        // she settles - the Mosquito's was - and a real switch is already
        // closed by her standing weight.
        double gear = c.gear;
        if (squat_switch_) {
            const auto ground = exec_->GetGroundReactions();
            bool weight = steps_since_standing_start_ < settling_steps;
            for (int i = 0; i < ground->GetNumGearUnits(); ++i) {
                weight = weight || ground->GetGearUnit(i)->GetWOW();
            }
            if (weight) {
                gear = std::max(gear, exec_->GetPropertyValue("gear/gear-pos-norm"));
            }
        }
        // **And not let down while her airframe rests on the ground**: a
        // real gear cannot come down through the ground, and its actuator
        // cannot lift her on to it - one landed on her belly is lifted on
        // jacks or air bags before her gear is lowered. Held where it is
        // while anything of hers but a wheel touches and it is not yet down,
        // and following the lever again once she is off. JSBSim counts a
        // retractable wheel only once it is out (FGLGear: above 0.99), and
        // then at its full length: let down on her belly, the wheels came
        // back feet below the runway with their springs' whole force, and
        // threw her - the Learjet's put-back to NaN (2026-11-29).
        const double down = exec_->GetPropertyValue("gear/gear-pos-norm");
        if (down < 1.0 && contact().airframe) {
            gear = down;
        }
        set("gear/gear-cmd-norm", gear);
    }
    // Only a model that declares them has speedbrakes or ground spoilers.
    for (const char* spoilers : {"fcs/speedbrake-cmd-norm", "fcs/spoiler-cmd-norm"}) {
        if (has_property(spoilers)) {
            set(spoilers, c.speedbrake);
        }
    }
    // Only a model that declares them has thrust reversers.
    if (has_reversers()) {
        set("fcs/reverse-cmd-norm", c.reverse);
    }
    // Only a model that declares the switch has one.
    if (has_property("fcs/supercharger-cmd-norm")) {
        set("fcs/supercharger-cmd-norm", c.supercharger);
    }
    // As much of the pedals as the runway takes (apply_weather): all of
    // them, dry.
    left_brake_ = c.left_brake;
    right_brake_ = c.right_brake;
    set("fcs/left-brake-cmd-norm", std::min(left_brake_, brake_share_));
    set("fcs/right-brake-cmd-norm", std::min(right_brake_, brake_share_));
    set("fcs/pitch-trim-cmd-norm", -c.pitch_trim);
    set("fcs/roll-trim-cmd-norm", c.roll_trim);
    set("fcs/yaw-trim-cmd-norm", c.yaw_trim);
}

bool Aircraft::has_reversers() const {
    return has_property("fcs/reverse-cmd-norm");
}

bool Aircraft::has_lift_system() const {
    return has_property("fcs/stovl-cmd-norm");
}

void Aircraft::set_lift_system(const LiftSystem& lift) {
    if (!has_lift_system()) {
        throw std::logic_error("this aircraft has no lift system");
    }
    // **Her STOVL envelope**: converted, or converting, only at or below the
    // airspeed her model states (tools/make_f35b.py).
    const double limit_kcas = value("fcs/stovl-limit-kcas");
    if (lift.stovl > 0.0 && value("velocities/vc-kts") > limit_kcas) {
        throw std::invalid_argument("STOVL mode refused at " + std::to_string(value("velocities/vc-kts")) +
                                    " KCAS: her lift system is cleared to " + std::to_string(limit_kcas));
    }
    const std::array<double, lift_system_commands.size()> values{
        lift.stovl, lift.nozzle_deg, lift.fan_deg,    lift.fan,
        lift.roll_post, lift.nozzle_yaw, lift.split};
    for (std::size_t i = 0; i < values.size(); ++i) {
        set(lift_system_commands[i], values[i]);
    }
}

Aircraft::LiftPositions Aircraft::lift_positions() const {
    if (!has_lift_system()) {
        throw std::logic_error("this aircraft has no lift system");
    }
    return {value("fcs/stovl-pos-norm"), value("fcs/nozzle-pos-deg"), value("fcs/fan-pos-deg")};
}

void Aircraft::seat_lift_system(const LiftPositions& at, const LiftSystem& lift) {
    if (!has_lift_system()) {
        throw std::logic_error("this aircraft has no lift system");
    }
    // The nozzle asks its command times the doors' travel (her model's
    // "Nozzle Demand"), so with the doors part-open it is asked as much
    // more; shut, the nozzle is held at nought.
    set("fcs/stovl-cmd-norm", at.conversion);
    set("fcs/nozzle-cmd-deg", at.conversion > 0.0 ? at.nozzle_deg / at.conversion : 0.0);
    set("fcs/fan-cmd-deg", at.fan_deg);
    exec_->SetTrimStatus(true);
    exec_->SuspendIntegration();
    exec_->Run();
    exec_->ResumeIntegration();
    exec_->SetTrimStatus(false);
    exec_->GetPropagate()->InitializeDerivatives();
    const std::array<double, lift_system_commands.size()> values{
        lift.stovl, lift.nozzle_deg, lift.fan_deg,    lift.fan,
        lift.roll_post, lift.nozzle_yaw, lift.split};
    for (std::size_t i = 0; i < values.size(); ++i) {
        set(lift_system_commands[i], values[i]);
    }
}

void Aircraft::fail_engine(int engine, bool feather) {
    const std::string n = "[" + std::to_string(engine) + "]";
    const auto e = exec_->GetPropulsion()->GetEngine(static_cast<unsigned>(engine));
    // A stopped piston engine with spark and fuel starts again as soon as it
    // windmills fast enough, so its ignition goes off with it.
    if (const auto piston = std::dynamic_pointer_cast<JSBSim::FGPiston>(e)) {
        piston->SetMagnetos(0);
    }
    // A turbine with fuel relights as it spools down; its fuel is cut off.
    if (const auto turbine = std::dynamic_pointer_cast<JSBSim::FGTurbine>(e)) {
        turbine->SetCutoff(true);
    }
    e->SetRunning(false);
    if (feather) {
        exec_->SetPropertyValue("fcs/feather-cmd-norm" + n, 1.0);
    }
}

void Aircraft::restart_engine(int engine) {
    const std::string n = "[" + std::to_string(engine) + "]";
    const auto e = exec_->GetPropulsion()->GetEngine(static_cast<unsigned>(engine));
    if (const auto piston = std::dynamic_pointer_cast<JSBSim::FGPiston>(e)) {
        piston->SetMagnetos(3);
    }
    if (const auto turbine = std::dynamic_pointer_cast<JSBSim::FGTurbine>(e)) {
        turbine->SetCutoff(false);
    }
    e->SetRunning(true);
    if (has_property("fcs/feather-cmd-norm" + n)) {
        exec_->SetPropertyValue("fcs/feather-cmd-norm" + n, 0.0);
    }
}

std::optional<int> Aircraft::first_stopped_engine() const {
    const auto propulsion = exec_->GetPropulsion();
    for (unsigned i = 0; i < propulsion->GetNumEngines(); ++i) {
        if (!propulsion->GetEngine(i)->GetRunning()) {
            return static_cast<int>(i);
        }
    }
    return std::nullopt;
}

int Aircraft::engine_count() const {
    return static_cast<int>(exec_->GetPropulsion()->GetNumEngines());
}

bool Aircraft::engine_running(int engine) const {
    return engine >= 0 && engine < engine_count() &&
           exec_->GetPropulsion()->GetEngine(static_cast<unsigned>(engine))->GetRunning();
}

bool Aircraft::any_engine_stopped() const {
    return first_stopped_engine().has_value();
}

void Aircraft::freeze_fuel(bool frozen) {
    exec_->GetPropulsion()->SetFuelFreeze(frozen);
}

void Aircraft::set_weather(std::shared_ptr<Weather> weather, int turbulence_seed) {
    if (started_moving_unstepped_) {
        weather_after_start_ = true;
    }
    weather_ = std::move(weather);
    // The same turbulence every flight, so a flight in it can be repeated.
    exec_->SetPropertyValue("atmosphere/randomseed", static_cast<double>(turbulence_seed));
    applied_temperature_offset_c_ = std::nan("");
    applied_pressure_hpa_ = std::nan("");
    applied_turbulence_ = -1;
}

void Aircraft::apply_weather() {
    constexpr double feet_per_metre = 1.0 / 0.3048;
    constexpr double psf_per_hpa = 2.0885434233;
    const Conditions c = weather_->at(
        value("position/lat-geod-deg"),
        value("position/long-gc-deg"),
        value("position/geod-alt-ft") * 0.3048, exec_->GetSimTime());
    set("atmosphere/wind-north-fps",
                            c.wind_north_mps * feet_per_metre);
    set("atmosphere/wind-east-fps",
                            c.wind_east_mps * feet_per_metre);
    set("atmosphere/wind-down-fps",
                            c.wind_down_mps * feet_per_metre);
    if (c.temperature_offset_c != applied_temperature_offset_c_) {
        set("atmosphere/delta-T", c.temperature_offset_c * 1.8);
        applied_temperature_offset_c_ = c.temperature_offset_c;
    }
    if (c.sea_level_pressure_hpa != applied_pressure_hpa_) {
        set("atmosphere/P-sl-psf",
                                c.sea_level_pressure_hpa * psf_per_hpa);
        applied_pressure_hpa_ = c.sea_level_pressure_hpa;
    }
    if (c.turbulence_severity != applied_turbulence_) {
        // Type 3 is MIL-F-8785C; 0 is none.
        set("atmosphere/turb-type",
                                c.turbulence_severity > 0 ? 3.0 : 0.0);
        set("atmosphere/turbulence/milspec/severity",
                                static_cast<double>(c.turbulence_severity));
        applied_turbulence_ = c.turbulence_severity;
    }
    set("atmosphere/turbulence/milspec/windspeed_at_20ft_AGL-fps",
                            c.wind_at_20ft_mps * feet_per_metre);
    // **The runway's grip on a braked wheel, and on nothing else.** JSBSim
    // brakes a wheel with its rolling friction r and, as the pedal b goes
    // down, up to its static friction s: r + b (s - r). Its brakes never
    // lock, as an anti-skid's do not. On a runway that is not dry the most
    // the brakes are given is the share of the pedal that makes that the
    // code's wheel braking coefficient mu at her groundspeed (AC 25-32):
    // (mu - r) / (s - r), at most all of it - as an anti-skid lets through
    // only the pressure the runway takes. The ground's own friction factor,
    // which JSBSim also scales the wheels' side force, steering and the
    // airframe's scraping by, is left at 1: a wet runway's braking
    // coefficient is no measure of a free-rolling wheel's cornering. The
    // runway's mu is read for her own tyres' pressure and her own anti-skid
    // (wheel_brakes_, from her catalogue file). The share is a ceiling, not a
    // scale: a pedal pressed less than it is given as pressed, as a wheel
    // braked below the runway's limit grips what it is asked (it was the
    // pedal times the share until 2026-10-13, which took grip from a light
    // steering brake that the runway would have given).
    //
    // **And its grip on a rolling wheel sideways**, since 2026-10-14. JSBSim
    // gives a wheel no more side force than its static friction s - the
    // peak of its cornering curve - times the ground's factor. On a runway
    // that is not dry every wheel's s is scaled by her side grip share
    // (sim/runway_condition.hpp): the wet tyre's cornering coefficient over
    // the dry tyre's, from NASA's measurements, at her groundspeed and her
    // main tyres' pressure. JSBSim brakes with the same s, so the pedal
    // sent is scaled back up, (s - r) / (share s - r), to brake exactly as
    // before: a wet wheel's braking is the code's coefficient, as above,
    // and its cornering is its own. Dry, nothing is touched.
    runway_condition_ = c.runway_condition;
    gust_factor_kt_ = c.gust_factor_kt;
    brake_share_ = 1.0;
    side_grip_ = 1.0;
    brake_scale_ = 1.0;
    runway_braking_coefficient_ = std::numeric_limits<double>::quiet_NaN();
    const bool wheels =
        dry_braking_friction_ > dry_rolling_friction_ || !wheel_static_friction_.empty();
    if (c.runway_condition != dry_runway && wheels) {
        if (!wheel_brakes_) {
            throw std::runtime_error(model_ + " is on a runway of condition code " +
                                     std::to_string(c.runway_condition) +
                                     ", and nothing says what tyres and anti-skid she has");
        }
        const double kts = value("velocities/vg-fps") / 1.68781;
        side_grip_ = held_side_grip_ ? *held_side_grip_
                                     : side_grip_share(c.runway_condition, kts,
                                                       wheel_brakes_->tyre_pressure_psi);
        if (dry_braking_friction_ > dry_rolling_friction_) {
            runway_braking_coefficient_ =
                wheel_braking_coefficient(c.runway_condition, kts, *wheel_brakes_);
            brake_share_ = std::clamp(
                (runway_braking_coefficient_ - dry_rolling_friction_) /
                    (dry_braking_friction_ - dry_rolling_friction_),
                0.0, 1.0);
            // **The scale needs share s well above r**, or (s - r) / (share
            // s - r) runs away. Twice r is the floor: no runway code reaches
            // it for any catalogue aeroplane - the least share, code 2 past
            // a 29 psi tyre's hydroplaning speed, is about 0.09, and the
            // largest 2r/s is 0.08 (static 0.5, rolling 0.02) - and were one
            // to, her wheels would be given that much grip sideways rather
            // than a pedal beyond reach.
            side_grip_ = std::max(side_grip_, 2.0 * dry_rolling_friction_ / dry_braking_friction_);
            if (side_grip_ < 1.0) {
                // A pedal above 1: JSBSim's FGFCS::SetLBrake and SetRBrake
                // store the command as given, unclamped, and FGLGear brakes
                // with r + pedal (s - r), which is what this relies on.
                brake_scale_ = (dry_braking_friction_ - dry_rolling_friction_) /
                               (side_grip_ * dry_braking_friction_ - dry_rolling_friction_);
            }
        }
    }
    if (side_grip_ != applied_side_grip_) {
        for (const auto& [property, dry] : wheel_static_friction_) {
            set(property, dry * side_grip_);
        }
        applied_side_grip_ = side_grip_;
    }
    set("fcs/left-brake-cmd-norm", std::min(left_brake_, brake_share_) * brake_scale_);
    set("fcs/right-brake-cmd-norm", std::min(right_brake_, brake_share_) * brake_scale_);
}

namespace {
thread_local std::uint64_t steps_here = 0;
} // namespace

std::uint64_t steps_on_this_thread() {
    return steps_here;
}

void Aircraft::step() {
    ++steps_here;
    if (steps_since_standing_start_ < settling_steps) {
        ++steps_since_standing_start_;
    }
    if (weather_after_start_) {
        throw std::logic_error(model_ + " was given her weather after she was started in the "
                                        "air and trimmed, and not started again in it: give it "
                                        "before initialize");
    }
    started_moving_unstepped_ = false;
    if (weather_) {
        apply_weather();
    }
    if (terrain_) {
        apply_ground(value("position/lat-geod-deg"),
                     value("position/long-gc-deg"));
    }
    exec_->Run();
    // Hold-down stops the aircraft - its velocities and rates to nothing - and
    // keeps it stopped, its attitude as it was.
    if (terrain_ && !hydrodynamics_ && !exec_->GetGroundReactions()->GetSolid() &&
        !exec_->GetHoldDown() && meets_the_surface()) {
        exec_->SetHoldDown(true);
    }
}

AircraftState Aircraft::state() const {
    AircraftState s;
    s.sim_time_s = exec_->GetSimTime();
    s.latitude_deg = value("position/lat-geod-deg");
    s.longitude_deg = value("position/long-gc-deg");
    s.altitude_ft = value("position/h-sl-ft");
    s.height_above_ground_ft = value("position/h-agl-ft");
    s.terrain_elevation_ft =
        value("position/terrain-elevation-asl-ft");
    s.on_water = !exec_->GetGroundReactions()->GetSolid();
    s.ditched = exec_->GetHoldDown();
    s.roll_deg = value("attitude/phi-deg");
    s.pitch_deg = value("attitude/theta-deg");
    s.heading_deg = value("attitude/psi-deg");
    s.u_fps = value("velocities/u-fps");
    s.v_fps = value("velocities/v-fps");
    s.w_fps = value("velocities/w-fps");
    s.p_radps = value("velocities/p-rad_sec");
    s.q_radps = value("velocities/q-rad_sec");
    s.r_radps = value("velocities/r-rad_sec");
    s.airspeed_kts = value("velocities/vc-kts");
    s.climb_rate_fpm = value("velocities/h-dot-fps") * 60.0;
    s.engine_rpm = value("propulsion/engine[0]/engine-rpm");
    return s;
}

// ---------------------------------------------------------------------------
// Capture and restore.
//
// **JSBSim has no snapshot call**, so a snapshot is assembled from what can be
// read out of it: the rigid-body state (position relative to the Earth,
// attitude, velocities and rates), each engine's running flag and propeller
// RPM, and every property that is both readable and writable - the controls,
// the control surfaces and flaps where they have got to, fuel, loads, mixture
// and magnetos. Properties describing the run, the weather or the rigid body are
// left out; see captured() below.
//
// That is not all of JSBSim's state. Its engine keeps a lagged manifold
// pressure and its temperatures, its actuators and filters keep their own
// histories, and its integrators keep past derivatives - none of it reachable.
// Restoring only what can be read left the engine 60 hp adrift of the original
// and the copy 80 ft and 3.6 degrees away after thirty seconds of manoeuvring.
// So restore() settles those hidden states before it finishes: for two seconds
// of simulated time it holds the aircraft at the captured state, re-applying
// it before every step, so the engine and actuators converge on what that
// flight condition implies; then it applies the state once more, exactly,
// recomputes the forces with no time passing, and seeds the integrators' history
// from them - which is what JSBSim itself does when it starts a flight.
//
// **The Earth's rotation is not part of the snapshot.** JSBSim integrates in an
// inertial frame whose angle to the Earth grows with simulated time, so an
// inertial position captured from one instance means a different place in
// another. The snapshot holds the Earth-relative state, and restore() rebuilds
// the inertial position, orientation and velocity in this instance's own
// frame. Getting this wrong put the copy 25,000 ft away after twenty seconds.
// ---------------------------------------------------------------------------

namespace {

constexpr int settle_steps = 2 * static_cast<int>(steps_per_second);

// Left out of the properties:
//   - the run's settings and the initial conditions it was started from;
//   - the atmosphere, which is the weather's to set. Writing it back also made
//     JSBSim complain, on every settling step, that the dew point it was given
//     was below what it allows;
//   - the rigid-body state - position, attitude, velocities - which the snapshot
//     holds in its own fields. Several of those properties' setters move the
//     aircraft as a side effect, and restoring the state both ways at once hid
//     whether the explicit restore below was right: removing its inertial
//     position did not change a single test.
bool captured(const std::string& name) {
    for (const char* excluded : {"simulation", "ic[", "ic/", "atmosphere", "position",
                                 "attitude", "velocities"}) {
        if (name.rfind(excluded, 0) == 0) {
            return false;
        }
    }
    return true;
}

void for_each_property(
    SGPropertyNode* base, SGPropertyNode* node,
    const std::function<void(const std::string&, SGPropertyNode*)>& fn) {
    for (int i = 0; i < node->nChildren(); ++i) {
        SGPropertyNode* child = node->getChild(i);
        if (child->nChildren() > 0) {
            for_each_property(base, child, fn);
            continue;
        }
        if (!child->hasValue() || !child->getAttribute(SGPropertyNode::READ) ||
            !child->getAttribute(SGPropertyNode::WRITE)) {
            continue;
        }
        switch (child->getType()) {
        case simgear::props::BOOL:
        case simgear::props::INT:
        case simgear::props::LONG:
        case simgear::props::FLOAT:
        case simgear::props::DOUBLE: {
            // Paths relative to this instance: two instances in one process
            // sit at different indices in the property tree.
            const std::string full = child->getPath();
            const std::string prefix = base->getPath() + "/";
            const std::string name = full.substr(prefix.size());
            if (captured(name)) {
                fn(name, child);
            }
            break;
        }
        default: break;
        }
    }
}

void every_number(SGPropertyNode* base, SGPropertyNode* node,
                  std::vector<SGPropertyNode*>& nodes, std::vector<std::string>& names) {
    for (int i = 0; i < node->nChildren(); ++i) {
        SGPropertyNode* child = node->getChild(i);
        if (child->nChildren() > 0) {
            every_number(base, child, nodes, names);
            continue;
        }
        if (!child->hasValue() || !child->getAttribute(SGPropertyNode::READ)) {
            continue;
        }
        if (child->getType() == simgear::props::DOUBLE ||
            child->getType() == simgear::props::FLOAT) {
            nodes.push_back(child);
            names.push_back(child->getPath(true).substr(base->getPath(true).size() + 1));
        }
    }
}

// This instance's inertial frame, from its own Earth position angle.
JSBSim::FGMatrix33 inertial_to_earth(double epa) {
    return {std::cos(epa), std::sin(epa), 0.0, -std::sin(epa), std::cos(epa), 0.0,
            0.0,           0.0,           1.0};
}

} // namespace

AircraftSnapshot Aircraft::capture() const {
    AircraftSnapshot s;
    s.model = model_;
    s.sim_time_s = exec_->GetSimTime();
    s.latitude_deg = exec_->GetPropertyValue("position/lat-geod-deg");
    s.longitude_deg = exec_->GetPropertyValue("position/long-gc-deg");
    s.altitude_ft = exec_->GetPropertyValue("position/h-sl-ft");
    s.terrain_elevation_ft =
        exec_->GetPropertyValue("position/terrain-elevation-asl-ft");

    const auto& vs = exec_->GetPropagate()->GetVState();
    for (unsigned i = 1; i <= 3; ++i) {
        s.location_ecef_ft[i - 1] = vs.vLocation(i);
        s.uvw_fps[i - 1] = vs.vUVW(i);
        s.pqr_radps[i - 1] = vs.vPQR(i);
    }
    for (unsigned i = 1; i <= 4; ++i) {
        s.attitude_local[i - 1] = vs.qAttitudeLocal(i);
    }

    const auto propulsion = exec_->GetPropulsion();
    for (unsigned i = 0; i < propulsion->GetNumEngines(); ++i) {
        const auto engine = propulsion->GetEngine(i);
        s.engines_running.push_back(engine->GetRunning());
        s.thruster_rpm.push_back(engine->GetThruster()->GetRPM());
    }

    SGPropertyNode* base = exec_->GetPropertyManager()->GetNode();
    for_each_property(base, base, [&](const std::string& name, SGPropertyNode* node) {
        s.properties.emplace_back(name, node->getDoubleValue());
    });
    return s;
}

void Aircraft::find_numbers() const {
    if (number_nodes_.empty()) {
        SGPropertyNode* base = exec_->GetPropertyManager()->GetNode();
        every_number(base, base, number_nodes_, number_names_);
    }
}

std::vector<std::string> Aircraft::number_names() const {
    find_numbers();
    return number_names_;
}

std::vector<double> Aircraft::numbers() const {
    find_numbers();
    std::vector<double> out;
    out.reserve(number_nodes_.size());
    for (SGPropertyNode* n : number_nodes_) {
        out.push_back(n->getDoubleValue());
    }
    return out;
}

std::vector<std::string> Aircraft::not_finite_numbers(std::size_t most) const {
    find_numbers();
    std::vector<std::string> out;
    for (std::size_t i = 0; i < number_nodes_.size() && out.size() < most; ++i) {
        if (!std::isfinite(number_nodes_[i]->getDoubleValue())) {
            out.push_back(number_names_[i]);
        }
    }
    return out;
}

void Aircraft::restore(const AircraftSnapshot& s) {
    if (s.model != model_) {
        throw std::invalid_argument("a snapshot of " + s.model +
                                    " cannot be restored into " + model_);
    }
    // A state put back is not a start: her wheels bear what they bore.
    steps_since_standing_start_ = settling_steps;
    const auto propulsion = exec_->GetPropulsion();
    if (s.engines_running.size() != propulsion->GetNumEngines()) {
        throw std::invalid_argument("the snapshot has a different number of engines");
    }

    const JSBSim::FGColumnVector3 location_ecef(
        s.location_ecef_ft[0], s.location_ecef_ft[1], s.location_ecef_ft[2]);

    if (!initialized_) {
        // A fresh instance needs JSBSim's own start before anything else, from
        // where it is going. Starting it anywhere else is not harmless: a first
        // version estimated the altitude from the Earth's mean radius, started a
        // copy 37,000 ft underground at 34 degrees south, and JSBSim's start left
        // NaN in the engine that nothing afterwards could wash out.
        const auto fgic = exec_->GetIC();
        fgic->SetGeodLatitudeDegIC(s.latitude_deg);
        fgic->SetLongitudeDegIC(s.longitude_deg);
        fgic->SetTerrainElevationFtIC(s.terrain_elevation_ft);
        fgic->SetAltitudeASLFtIC(s.altitude_ft);
        if (!exec_->RunIC()) {
            throw std::runtime_error("JSBSim refused to start " + model_ +
                                     " for a restore");
        }
        initialized_ = true;
    }

    // The location takes this instance's Earth ellipse from its current state.
    JSBSim::FGLocation location = exec_->GetPropagate()->GetVState().vLocation;
    location = location_ecef;

    for (unsigned i = 0; i < propulsion->GetNumEngines(); ++i) {
        if (s.engines_running[i]) {
            propulsion->InitRunning(static_cast<int>(i));
        } else {
            propulsion->GetEngine(i)->SetRunning(false);
        }
    }

    const auto apply = [&] {
        SGPropertyNode* base = exec_->GetPropertyManager()->GetNode();
        for (const auto& [name, value] : s.properties) {
            base->setDoubleValue(name.c_str(), value);
        }
        // **Her flaps wound by a motor put back where they were**: the
        // flaps' position is a property, but the integrator that winds them
        // keeps its own value and writes it over that position at its next
        // step - a fresh copy's at 0, so a late joiner's S.23 had her flaps
        // up.
        wind_flap_integrator_to_flaps();

        const auto propagate = exec_->GetPropagate();
        JSBSim::FGPropagate::VehicleState vs = propagate->GetVState();
        vs.vLocation = location;
        vs.vUVW = JSBSim::FGColumnVector3(s.uvw_fps[0], s.uvw_fps[1], s.uvw_fps[2]);
        vs.vPQR =
            JSBSim::FGColumnVector3(s.pqr_radps[0], s.pqr_radps[1], s.pqr_radps[2]);
        for (unsigned i = 1; i <= 4; ++i) {
            vs.qAttitudeLocal(i) = s.attitude_local[i - 1];
        }
        const JSBSim::FGMatrix33 i2ec =
            inertial_to_earth(propagate->GetEarthPositionAngle());
        vs.vInertialPosition = i2ec.Transposed() * location_ecef;
        const JSBSim::FGMatrix33 i2l = location.GetTec2l() * i2ec;
        vs.qAttitudeECI = i2l.GetQuaternion() * vs.qAttitudeLocal;
        propagate->SetVState(vs);
        const JSBSim::FGColumnVector3& omega = exec_->GetInertial()->GetOmegaPlanet();
        propagate->SetInertialVelocity(propagate->GetTb2i() * vs.vUVW +
                                       omega * vs.vInertialPosition);

        for (unsigned i = 0; i < propulsion->GetNumEngines(); ++i) {
            propulsion->GetEngine(i)->GetThruster()->SetRPM(s.thruster_rpm[i]);
        }
    };

    for (int i = 0; i < settle_steps; ++i) {
        apply();
        exec_->Run();
    }
    apply();
    exec_->SuspendIntegration();
    exec_->Run();
    exec_->ResumeIntegration();
    exec_->GetPropagate()->InitializeDerivatives();
    exec_->Setsim_time(s.sim_time_s);
}

Motion Aircraft::motion() const {
    constexpr double m_per_ft = 0.3048;
    Motion m;
    const auto& vs = exec_->GetPropagate()->GetVState();
    for (unsigned i = 1; i <= 3; ++i) {
        m.location_ecef_m[i - 1] = vs.vLocation(i) * m_per_ft;
        m.uvw_mps[i - 1] = vs.vUVW(i) * m_per_ft;
        m.pqr_radps[i - 1] = vs.vPQR(i);
    }
    for (unsigned i = 1; i <= 4; ++i) {
        m.attitude_local[i - 1] = vs.qAttitudeLocal(i);
    }
    return m;
}

void Aircraft::set_motion(const Motion& m) {
    started_moving_unstepped_ = false;
    weather_after_start_ = false;
    constexpr double ft_per_m = 1.0 / 0.3048;
    const auto propagate = exec_->GetPropagate();
    JSBSim::FGPropagate::VehicleState vs = propagate->GetVState();
    const JSBSim::FGColumnVector3 location_ecef(m.location_ecef_m[0] * ft_per_m,
                                                m.location_ecef_m[1] * ft_per_m,
                                                m.location_ecef_m[2] * ft_per_m);
    JSBSim::FGLocation location = vs.vLocation;
    location = location_ecef;
    vs.vLocation = location;
    vs.vUVW = JSBSim::FGColumnVector3(m.uvw_mps[0] * ft_per_m, m.uvw_mps[1] * ft_per_m,
                                      m.uvw_mps[2] * ft_per_m);
    vs.vPQR = JSBSim::FGColumnVector3(m.pqr_radps[0], m.pqr_radps[1], m.pqr_radps[2]);
    for (unsigned i = 1; i <= 4; ++i) {
        vs.qAttitudeLocal(i) = m.attitude_local[i - 1];
    }
    // The same frame arithmetic as restore(): the inertial position and
    // attitude follow from the Earth-fixed ones at this instant.
    const JSBSim::FGMatrix33 i2ec = inertial_to_earth(propagate->GetEarthPositionAngle());
    vs.vInertialPosition = i2ec.Transposed() * location_ecef;
    const JSBSim::FGMatrix33 i2l = location.GetTec2l() * i2ec;
    vs.qAttitudeECI = i2l.GetQuaternion() * vs.qAttitudeLocal;
    propagate->SetVState(vs);
    const JSBSim::FGColumnVector3& omega = exec_->GetInertial()->GetOmegaPlanet();
    propagate->SetInertialVelocity(propagate->GetTb2i() * vs.vUVW +
                                   omega * vs.vInertialPosition);
    // **No longer held on the water's surface**: hold-down is what a step
    // that met it left (step()), and the motion set is another moment's,
    // the server's. Kept, a prediction that met the water ahead of the
    // server's word was held there for good - flown again after the wreck
    // at the server's word, it flew every step after on its velocity alone,
    // no force or moment acting, until it met the water again. A step that
    // meets the surface from here holds it down again.
    exec_->SetHoldDown(false);
    // Recompute everything that follows from the state - the forces, the
    // ground under it - without advancing the clock, and forget the old
    // derivatives, which belong to where it was. **A turbine is kept in the
    // phase it was in**: JSBSim takes a run that does not advance the clock
    // for a trim, and the step after a trim puts a running turbine's spools
    // where its throttle would settle them, so every correction of a jet put
    // its N1 there (PROJECT_STATUS.md, 2026-10-09).
    const auto propulsion = exec_->GetPropulsion();
    std::vector<std::pair<std::shared_ptr<JSBSim::FGTurbine>, JSBSim::FGTurbine::phaseType>>
        turbines;
    std::vector<std::pair<std::shared_ptr<JSBSim::FGTurboProp>, JSBSim::FGTurboProp::phaseType>>
        turboprops;
    for (unsigned i = 0; i < propulsion->GetNumEngines(); ++i) {
        const auto e = propulsion->GetEngine(i);
        if (const auto turbine = std::dynamic_pointer_cast<JSBSim::FGTurbine>(e)) {
            turbines.emplace_back(turbine, turbine->GetPhase());
        }
        if (const auto turboprop = std::dynamic_pointer_cast<JSBSim::FGTurboProp>(e)) {
            turboprops.emplace_back(turboprop, turboprop->GetPhase());
        }
    }
    // **Her flight-control system not run**: every stateful component of
    // JSBSim's moves by its channel's own fixed step whether or not the
    // clock advances (FGFCS::GetChannelDeltaT) - a kinematic toward its
    // input (FGKinemat: flaps, gear, speedbrakes, doors), an actuator by its
    // rate limit and lag, a filter's lag, lead-lag, washout, second order
    // and integrator, a PID's integral and derivative, a sensor's lag, drift
    // and noise, a linear actuator, every delay line, and a channel with an
    // execution rate counts a frame. So this run moved her a step: a window
    // client's take-back began a C172P's flaps 0.0028 short of the server's
    // (CI run 46629844061), and the S.23's motor's integrator wound on.
    // Her surfaces and systems are where her last step left them, which is
    // what the forces of this instant follow from, so the run leaves her
    // flight-control system out: a model's rate of 0 makes FGModel::Run
    // report nothing to do, which FGFCS::Run takes as its fast exit, and
    // leaves its frame counter at 1 as it was made - as a rate of 1 (every
    // model's, and never changed here) leaves it.
    const auto fcs = exec_->GetFCS();
    const unsigned int fcs_rate = fcs->GetRate();
    fcs->SetRate(0);
    exec_->SuspendIntegration();
    exec_->Run();
    exec_->ResumeIntegration();
    fcs->SetRate(fcs_rate);
    propagate->InitializeDerivatives();
    for (const auto& [turbine, phase] : turbines) {
        turbine->SetPhase(phase);
    }
    for (const auto& [turboprop, phase] : turboprops) {
        turboprop->SetPhase(phase);
    }
}

int Aircraft::settle_accelerations(int most_runs) {
    const Motion m = motion();
    double before = value("aero/alphadot-rad_sec");
    for (int run = 1; run <= most_runs; ++run) {
        set_motion(m);
        const double now = value("aero/alphadot-rad_sec");
        if (std::abs(now - before) < 1e-9) {
            return run;
        }
        before = now;
    }
    return most_runs + 1;
}

void Aircraft::find_replay_nodes() {
    if (!replay_nodes_.empty()) {
        return;
    }
    SGPropertyNode* base = exec_->GetPropertyManager()->GetNode();
    const auto keep = [&](const std::string& name, SGPropertyNode* node) {
        replay_names_.push_back(name);
        replay_nodes_.push_back(node);
    };
    if (SGPropertyNode* fcs = base->getNode("fcs")) {
        for_each_property(base, fcs, [&](const std::string& name, SGPropertyNode* node) {
            // The commands are the controls', set before every step - but
            // for the lift system's, below.
            if (name.find("cmd") == std::string::npos) {
                keep(name, node);
            }
        });
    }
    // **Every integrator, filter and actuator of her flight controls**:
    // what each carries from step to step (`replay_histories_`) - not a
    // second-order filter's or an Adams-Bashforth 3 integrator's values of
    // two steps ago, nor a delay's line, which none of the models has - and its
    // output, which the walk above takes for a branch and not a value where
    // JSBSim ties a property beneath it (an integrator's start, an actuator's
    // malfunctions). **All of them or none**: left out, the S.23's boost
    // controls were wound on again by every replay; and the F-22A's
    // integrators alone put back, her filters and actuators left where the
    // newest step had them, her prediction against a server held up
    // swung wider for as long as she flew (docs/status, 2026-12-08).
    for (JSBSim::FGFCSChannel* channel : (*exec_->GetFCS()).*fcs_channels()) {
        for (unsigned i = 0; i < channel->GetNumComponents(); ++i) {
            JSBSim::FGFCSComponent* component = channel->GetComponent(i);
            std::string name = component->GetName();
            if (name.find('/') == std::string::npos) {
                name = "fcs/" + exec_->GetPropertyManager()->mkPropertyName(name, true);
            }
            if (name.rfind("fcs/", 0) != 0) {
                continue;
            }
            const auto carries = [&, this](const char* what, double& value) {
                replay_histories_.emplace_back(name + "/" + what, &value);
            };
            const std::size_t before = replay_histories_.size();
            if (auto* integrator = dynamic_cast<JSBSim::FGPID*>(component)) {
                carries("sum", integrator->*history_member(IntegratorSum{}));
                carries("last-input", integrator->*history_member(IntegratorLastInput{}));
            } else if (auto* filter = dynamic_cast<JSBSim::FGFilter*>(component)) {
                carries("last-input", filter->*history_member(FilterLastInput{}));
                carries("last-output", filter->*history_member(FilterLastOutput{}));
            } else if (auto* actuator = dynamic_cast<JSBSim::FGActuator*>(component)) {
                carries("lag-input", actuator->*history_member(ActuatorLagInput{}));
                carries("lag-output", actuator->*history_member(ActuatorLagOutput{}));
                carries("rate-limited", actuator->*history_member(ActuatorRateLimited{}));
                carries("hysteresis", actuator->*history_member(ActuatorHysteresis{}));
            }
            if (replay_histories_.size() == before) {
                continue;
            }
            SGPropertyNode* output = base->getNode(name.c_str());
            if (output != nullptr && output->getAttribute(SGPropertyNode::WRITE) &&
                std::find(replay_nodes_.begin(), replay_nodes_.end(), output) ==
                    replay_nodes_.end()) {
                keep(name, output);
            }
        }
    }
    // **The lift system's commands are kept**: they are set only while
    // her flight-control laws fly it, and left as they were given
    // otherwise (Controller::lift), so a replay flown from before her
    // STOVL selector was on flew those steps with the newest step's -
    // the fan's doors commanded open - and the law made on the selector's
    // step in the replay found them part-open and was made jet-borne: 3
    // steps after the selector on the client, the server's converting
    // until 9 s (COMPLETION_PLAN.md, "A STOVL prediction's law changes
    // stage when the server's does not").
    for (const char* name : lift_system_commands) {
        if (SGPropertyNode* node = base->getNode(name)) {
            keep(name, node);
        }
    }
    if (SGPropertyNode* gear = base->getNode("gear/gear-pos-norm");
        gear != nullptr && gear->getAttribute(SGPropertyNode::WRITE)) {
        keep("gear/gear-pos-norm", gear);
    }
    // After the nodes' own.
    for (const auto& [name, value] : replay_histories_) {
        replay_names_.push_back(name);
    }
    // **Her catalogue's names are a property's own**, where a replay name
    // may carry the walk's indices (`fcs[0]/pitch-law-air[0]`).
    const auto plain = [](std::string name) {
        for (std::size_t at = name.find("[0]"); at != std::string::npos; at = name.find("[0]")) {
            name.erase(at, 3);
        }
        return name;
    };
    for (const std::string& name : told_names_) {
        std::size_t at = replay_names_.size(); // none
        for (std::size_t i = 0; i < replay_names_.size(); ++i) {
            if (plain(replay_names_[i]) == name) {
                at = i;
                break;
            }
        }
        told_at_.push_back(at);
    }
}

// Each told value's place in ReplayState::controls, or the first her
// catalogue names that she has not.
void Aircraft::find_told() const {
    const_cast<Aircraft*>(this)->find_replay_nodes();
    for (std::size_t k = 0; k < told_at_.size(); ++k) {
        if (told_at_[k] >= replay_names_.size()) {
            throw std::runtime_error(model_ + "'s catalogue tells " + told_names_[k] +
                                     ", which is none of the values her replay keeps");
        }
    }
}

std::vector<double> Aircraft::told() const {
    find_told();
    std::vector<double> out;
    out.reserve(told_at_.size());
    for (const std::size_t i : told_at_) {
        out.push_back(i < replay_nodes_.size()
                          ? replay_nodes_[i]->getDoubleValue()
                          : *replay_histories_[i - replay_nodes_.size()].second);
    }
    return out;
}

void Aircraft::put_told(const std::vector<double>& values) {
    find_told();
    if (values.size() != told_at_.size()) {
        throw std::invalid_argument("told " + std::to_string(values.size()) + " values of " +
                                    model_ + "'s flight controls, not her " +
                                    std::to_string(told_at_.size()));
    }
    for (std::size_t k = 0; k < values.size(); ++k) {
        const std::size_t i = told_at_[k];
        if (i < replay_nodes_.size()) {
            replay_nodes_[i]->setDoubleValue(values[k]);
        } else {
            *replay_histories_[i - replay_nodes_.size()].second = values[k];
        }
    }
}

std::vector<std::string> Aircraft::replay_properties() const {
    const_cast<Aircraft*>(this)->find_replay_nodes();
    return replay_names_;
}

ReplayState Aircraft::replay_state() const {
    const_cast<Aircraft*>(this)->find_replay_nodes();
    ReplayState out;
    const auto propulsion = exec_->GetPropulsion();
    for (unsigned i = 0; i < propulsion->GetNumEngines(); ++i) {
        const auto e = propulsion->GetEngine(i);
        out.thruster_rpm.push_back(e->GetThruster()->GetRPM());
        const std::string n = "propulsion/engine[" + std::to_string(i) + "]/";
        out.n1.push_back(has_property(n + "n1") ? value(n + "n1") : std::nan(""));
        out.n2.push_back(has_property(n + "n2") ? value(n + "n2") : std::nan(""));
        if (const auto piston = std::dynamic_pointer_cast<JSBSim::FGPiston>(e)) {
            out.manifold_pa.push_back((*piston).*piston_manifold());
        } else {
            out.manifold_pa.push_back(std::nan(""));
        }
        if (const auto turbine = std::dynamic_pointer_cast<JSBSim::FGTurbine>(e)) {
            out.phase.push_back(static_cast<int>(turbine->GetPhase()));
        } else if (const auto turboprop = std::dynamic_pointer_cast<JSBSim::FGTurboProp>(e)) {
            out.phase.push_back(static_cast<int>(turboprop->GetPhase()));
        } else {
            out.phase.push_back(-1);
        }
    }
    out.controls.reserve(replay_names_.size());
    for (const SGPropertyNode* node : replay_nodes_) {
        out.controls.push_back(node->getDoubleValue());
    }
    for (const auto& [name, value] : replay_histories_) {
        out.controls.push_back(*value);
    }
    for (unsigned i = 0; i < propulsion->GetNumTanks(); ++i) {
        out.tank_lbs.push_back(propulsion->GetTank(i)->GetContents());
    }
    return out;
}

void Aircraft::set_replay_state(const ReplayState& state) {
    find_replay_nodes();
    const auto propulsion = exec_->GetPropulsion();
    const std::size_t engines = propulsion->GetNumEngines();
    if (state.thruster_rpm.size() != engines || state.n1.size() != engines ||
        state.n2.size() != engines || state.phase.size() != engines ||
        state.manifold_pa.size() != engines || state.controls.size() != replay_names_.size() ||
        state.tank_lbs.size() != propulsion->GetNumTanks()) {
        throw std::invalid_argument("the replay state is of another model");
    }
    // **A phase JSBSim numbers no such engine's** is no state of hers: a
    // turbine's run off nought to its trim, 6, a turboprop's to its trim, 4.
    for (unsigned i = 0; i < engines; ++i) {
        const auto e = propulsion->GetEngine(i);
        const int most = std::dynamic_pointer_cast<JSBSim::FGTurbine>(e)     ? 6
                         : std::dynamic_pointer_cast<JSBSim::FGTurboProp>(e) ? 4
                                                                              : -1;
        if (state.phase[i] < -1 || state.phase[i] > most || (most >= 0 && state.phase[i] < 0)) {
            throw std::invalid_argument("engine " + std::to_string(i) + "'s phase " +
                                        std::to_string(state.phase[i]) +
                                        " is none JSBSim numbers hers");
        }
    }
    for (unsigned i = 0; i < engines; ++i) {
        const auto e = propulsion->GetEngine(i);
        e->GetThruster()->SetRPM(state.thruster_rpm[i]);
        const std::string n = "propulsion/engine[" + std::to_string(i) + "]/";
        if (!std::isnan(state.n1[i])) {
            set(n + "n1", state.n1[i]);
        }
        if (!std::isnan(state.n2[i])) {
            set(n + "n2", state.n2[i]);
        }
        if (const auto turbine = std::dynamic_pointer_cast<JSBSim::FGTurbine>(e)) {
            turbine->SetPhase(static_cast<JSBSim::FGTurbine::phaseType>(state.phase[i]));
        } else if (const auto turboprop = std::dynamic_pointer_cast<JSBSim::FGTurboProp>(e)) {
            turboprop->SetPhase(static_cast<JSBSim::FGTurboProp::phaseType>(state.phase[i]));
        }
        // **With the integrators that answer it** (below): the S.23's boost
        // controls trim her throttles on it, and it put back without them
        // wound her stopped engine down 70 rpm apart from flown once.
        if (const auto piston = std::dynamic_pointer_cast<JSBSim::FGPiston>(e);
            piston && !std::isnan(state.manifold_pa[i])) {
            (*piston).*piston_manifold() = state.manifold_pa[i];
        }
    }
    for (std::size_t i = 0; i < replay_nodes_.size(); ++i) {
        replay_nodes_[i]->setDoubleValue(state.controls[i]);
    }
    // **And what her integrators, filters and actuators carry**, the motor
    // winding the S.23's flaps among them: left where the newest step had it,
    // every replay wound her flaps on again from there - 0.13 of their travel
    // ahead of the server's in two seconds of corrections.
    for (std::size_t i = 0; i < replay_histories_.size(); ++i) {
        *replay_histories_[i].second = state.controls[replay_nodes_.size() + i];
    }
    for (unsigned i = 0; i < propulsion->GetNumTanks(); ++i) {
        propulsion->GetTank(i)->SetContents(state.tank_lbs[i]);
    }
}

std::optional<double> Aircraft::flaps_at() const {
    if (flap_travel_) {
        return (property(flap_travel_->output) - flap_travel_->first) /
               (flap_travel_->last - flap_travel_->first);
    }
    if (!has_property("fcs/flap-pos-norm")) {
        return std::nullopt;
    }
    return property("fcs/flap-pos-norm");
}

void Aircraft::put_flaps_at(double travel) {
    const double at = std::clamp(travel, 0.0, 1.0);
    if (flap_travel_) {
        // The kinematic's own output, which it reads back and runs on from
        // at its next step (FGKinemat::Run); what follows it - the
        // normaliser to fcs/flap-pos-norm, her aerodynamics - reads it there.
        set(flap_travel_->output,
            flap_travel_->first + at * (flap_travel_->last - flap_travel_->first));
        return;
    }
    if (!has_property("fcs/flap-pos-norm")) {
        return;
    }
    set("fcs/flap-pos-norm", at);
    wind_flap_integrator_to_flaps();
}

// **The integrator her flaps are wound by, put where her flaps are**:
// JSBSim's FGPID keeps its sum in a member with no getter, and ties only its
// setter (`initial-integrator-value`, FGPID::SetInitialOutput). Her flaps'
// position is its output, so it is set from that; what it held past a stop -
// the step or two it winds on after the flaps' clip - is not kept, nor its
// last input (the trapezoid's half step), which no setter reaches.
void Aircraft::wind_flap_integrator_to_flaps() {
    if (!flap_integrator_start_.empty()) {
        exec_->SetPropertyValue(flap_integrator_start_,
                                exec_->GetPropertyValue("fcs/flap-pos-norm"));
    }
}

bool Aircraft::gear_retracts() const {
    return retractable_gear(*exec_);
}

SGPropertyNode* Aircraft::node(const std::string& name) const {
    return nodes_.find(name);
}

void Aircraft::set(const std::string& name, double v) {
    if (SGPropertyNode* n = node(name)) {
        n->setDoubleValue(v);
    } else {
        // As JSBSim's own SetPropertyValue: made where it is not.
        exec_->SetPropertyValue(name, v);
    }
}

double Aircraft::value(const std::string& name) const {
    const SGPropertyNode* n = node(name);
    return n != nullptr ? n->getDoubleValue() : 0.0;
}

bool Aircraft::has_property(const std::string& name) const {
    return node(name) != nullptr;
}

bool Aircraft::outside_its_tables() const {
    const double alpha = property("aero/alpha-rad");
    const double beta = property("aero/beta-rad");
    return !(alpha >= alpha_range_rad_.first && alpha <= alpha_range_rad_.second) ||
           !(beta >= beta_range_rad_.first && beta <= beta_range_rad_.second);
}

std::vector<std::string> Aircraft::flight_control_outputs() const {
    // The property FGFCSComponent::bind ties each component's output to.
    std::vector<std::string> out;
    std::istringstream names(exec_->GetFCS()->GetComponentStrings("\n"));
    for (std::string name; std::getline(names, name);) {
        out.push_back(name.find('/') == std::string::npos
                          ? "fcs/" + exec_->GetPropertyManager()->mkPropertyName(name, true)
                          : name);
    }
    return out;
}

double Aircraft::property(const std::string& name) const {
    const SGPropertyNode* n = node(name);
    if (n == nullptr) {
        throw std::out_of_range(model_ + " has no property " + name);
    }
    return n->getDoubleValue();
}

} // namespace glideslope::sim
