#include "sim/instructor.hpp"

#include "sim/figures.hpp"
#include "sim/plan.hpp"

#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace glideslope::sim {
namespace {

constexpr int steps_per_second = 120;
constexpr double degrees = 57.29577951308232;
constexpr double metres_per_nm = 1852.0;
constexpr double feet_per_metre = 3.280839895013123;

// **Where a lesson in the air is flown** when it names no height: high enough
// that a turn, a climb or a descent is nowhere near the ground.
constexpr double in_the_air_ft = 3000.0;

// The figures file of a model.
PublishedFigures figures_of(const std::filesystem::path& data, const std::string& model) {
    return read_published_figures(data / "figures" / (model + ".xml"));
}

// The loading's name returned: the spec's, or the file's first, which a
// figure naming none is flown at.
std::string load_as_measured(Aircraft& aircraft, const PublishedFigures& figures,
                             const FigureSpec* spec) {
    const std::string& name = spec != nullptr ? spec->loading : std::string();
    const auto it = figures.loadings.find(name);
    if (it != figures.loadings.end()) {
        aircraft.load(it->second.loading);
        return name;
    }
    aircraft.load(figures.loading);
    return figures.first_loading;
}

// The pilot's hands, before a person's are on the controls: somewhere a pilot
// might hold them. The caller sets them from the first step it has its own.
Controls hands_at_rest(double flaps, double gear) {
    Controls c;
    c.throttle = 0.55;
    c.flaps = flaps;
    c.gear = gear;
    return c;
}

// **A flying boat set on the water** settles on her hull for half a minute
// at idle before anything is asked of her.
void settle_afloat(Aircraft& aircraft) {
    const Controls idle;
    for (int i = 0; i < 30 * steps_per_second; ++i) {
        aircraft.set_controls(idle);
        aircraft.step();
    }
}

} // namespace

std::optional<Runway> water_lane(Terrain& terrain, double latitude_deg, double longitude_deg,
                                 std::string& why) {
    constexpr double look_m = 100.0;
    constexpr double surface_rise = 1.0 / 20.0;
    constexpr double out_m = 8.0 * metres_per_nm;
    constexpr double side_m = 100.0;
    const double north = metres_per_degree_latitude(latitude_deg);
    const double east = metres_per_degree_longitude(latitude_deg);
    const double water_m = terrain.height_m(latitude_deg, longitude_deg);
    bool any_lane = false;
    for (int heading = 0; heading < 360; heading += 10) {
        const double rad = static_cast<double>(heading) / degrees;
        const auto at = [&](double along_m, double across_m, double& lat, double& lon) {
            lat = latitude_deg + (along_m * std::cos(rad) - across_m * std::sin(rad)) / north;
            lon = longitude_deg + (along_m * std::sin(rad) + across_m * std::cos(rad)) / east;
        };
        bool all_water = true;
        for (double m = 0.0; m <= water_lane_m && all_water; m += look_m) {
            double lat = 0.0;
            double lon = 0.0;
            at(m, 0.0, lat, lon);
            all_water = terrain.water(lat, lon);
        }
        if (!all_water) {
            continue;
        }
        any_lane = true;
        bool clear = true;
        // Out from each end, the approach behind her and the departure
        // past the lane: land there is under the surface, and water is no
        // obstacle - the sea's own height moves with the geoid, some
        // centimetres in a few miles.
        for (double beyond_m = look_m; beyond_m <= out_m && clear; beyond_m += look_m) {
            for (const double m : {-beyond_m, water_lane_m + beyond_m}) {
                for (const double across : {-side_m, 0.0, side_m}) {
                    double lat = 0.0;
                    double lon = 0.0;
                    at(m, across, lat, lon);
                    clear = clear && (terrain.water(lat, lon) ||
                                      terrain.height_m(lat, lon) <=
                                          water_m + beyond_m * surface_rise);
                }
            }
        }
        if (!clear) {
            continue;
        }
        Runway lane;
        lane.name = "water " + std::to_string(heading);
        lane.threshold_lat_deg = latitude_deg;
        lane.threshold_lon_deg = longitude_deg;
        lane.heading_deg = static_cast<double>(heading);
        lane.length_m = water_lane_m;
        lane.elevation_ft = water_m * feet_per_metre;
        return lane;
    }
    why = any_lane ? "no 3,000 m of water under her for a flying boat to be taught on with its "
                     "approach and departure clear of the ground"
                   : "no 3,000 m of water under her for a flying boat to be taught on";
    return std::nullopt;
}

std::vector<LakePlace> lake_places(Terrain& terrain, double latitude_deg, double longitude_deg,
                                   double spacing_m, double within_m) {
    const double north = metres_per_degree_latitude(latitude_deg);
    const double east = metres_per_degree_longitude(latitude_deg);
    std::vector<LakePlace> places;
    std::set<std::pair<int, int>> seen{{0, 0}};
    std::vector<std::pair<int, int>> next{{0, 0}};
    while (!next.empty()) {
        const auto [n, e] = next.back();
        next.pop_back();
        LakePlace place;
        place.latitude_deg = latitude_deg + n * spacing_m / north;
        place.longitude_deg = longitude_deg + e * spacing_m / east;
        if (std::hypot(n * spacing_m, e * spacing_m) > within_m ||
            !terrain.water(place.latitude_deg, place.longitude_deg)) {
            continue;
        }
        std::string why;
        place.lane = water_lane(terrain, place.latitude_deg, place.longitude_deg, why);
        place.too_short =
            !place.lane && why.find("clear of the ground") == std::string::npos;
        places.push_back(std::move(place));
        for (const auto& step : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
            const std::pair<int, int> beside{n + step.first, e + step.second};
            if (seen.insert(beside).second) {
                next.push_back(beside);
            }
        }
    }
    return places;
}

LessonSpeeds lesson_speeds(const std::filesystem::path& data, const std::string& model) {
    LessonSpeeds speeds;
    try {
        const auto departure = book_departure_speeds(data, model);
        speeds.rotate_kts = departure.rotate_kts;
        speeds.climb_kts = departure.climb_kts;
    } catch (const std::exception&) {
    }
    try {
        const auto approach = approach_speeds(data, model);
        speeds.vref_kts = approach.vref_kts;
        speeds.stall_kts = approach.stall_kts;
    } catch (const std::exception&) {
    }
    return speeds;
}

DepartureSpeeds book_departure_speeds(const std::filesystem::path& data,
                                      const std::string& model) {
    DepartureSpeeds speeds = departure_speeds(data, model);
    if (speeds.measured_from_model) {
        throw std::runtime_error(model + "'s take-off speeds are measured from its model at "
                                         "one weight, for a plan, not taken from a book");
    }
    return speeds;
}

std::string load_as_its_figures_were_measured(Aircraft& aircraft,
                                              const std::filesystem::path& data,
                                              const std::string& model) {
    try {
        const auto figures = figures_of(data, model);
        const FigureSpec* climb = nullptr;
        for (const auto& spec : figures.figures) {
            if (spec.flight == "climb_rate") {
                climb = &spec;
            }
        }
        if (climb != nullptr) {
            return load_as_measured(aircraft, figures, climb);
        }
        if (!figures.approach_loading.empty()) {
            // With no climb figure, at her approach speed's loading: the
            // 747-400's speeds are Boeing's at her maximum landing weight.
            const auto it = figures.loadings.find(figures.approach_loading);
            if (it != figures.loadings.end()) {
                aircraft.load(it->second.loading);
                return figures.approach_loading;
            }
        }
    } catch (const std::exception&) {
    }
    return {};
}

std::string load_for_the_take_off(Aircraft& aircraft, const std::filesystem::path& data,
                                  const std::string& model) {
    const auto figures = figures_of(data, model);
    for (const auto& spec : figures.figures) {
        if (spec.flight == "takeoff_ground_roll" && spec.conditions.count("lift_off_kcas") != 0) {
            return load_as_measured(aircraft, figures, &spec);
        }
    }
    // A jet rotates from its stall at its field length's take-off flap, as
    // `departure_speeds` works it out, so it flies at that stall's loading.
    for (const auto& field : figures.figures) {
        if (field.flight != "takeoff_field_length") {
            continue;
        }
        const auto flap = field.conditions.find("flaps_deg");
        const double field_flap = flap == field.conditions.end() ? 0.0 : flap->second;
        for (const auto& spec : figures.figures) {
            const auto at = spec.conditions.find("flaps_deg");
            if (spec.flight == "stall_speed" && at != spec.conditions.end() &&
                std::abs(at->second - field_flap) < 0.5) {
                return load_as_measured(aircraft, figures, &spec);
            }
        }
    }
    const FigureSpec* chosen = nullptr;
    double least_flap_deg = 0.0;
    for (const auto& spec : figures.figures) {
        if (spec.flight == "stall_speed") {
            const auto flap = spec.conditions.find("flaps_deg");
            const double flap_deg = flap == spec.conditions.end() ? 0.0 : flap->second;
            if (chosen == nullptr || flap_deg < least_flap_deg) {
                chosen = &spec;
                least_flap_deg = flap_deg;
            }
        }
    }
    return load_as_measured(aircraft, figures, chosen);
}

std::string load_for_the_approach(Aircraft& aircraft, const std::filesystem::path& data,
                                  const std::string& model) {
    const auto figures = figures_of(data, model);
    // A manual's own approach speed is for the weight it names.
    if (figures.approach_kcas > 0.0) {
        aircraft.load(figures.loadings.at(figures.approach_loading).loading);
        return figures.approach_loading;
    }
    const FigureSpec* chosen = nullptr;
    double most_flap_deg = -1.0;
    for (const auto& spec : figures.figures) {
        if (spec.flight != "stall_speed") {
            continue;
        }
        const auto flap = spec.conditions.find("flaps_deg");
        const double flap_deg = flap == spec.conditions.end() ? 0.0 : flap->second;
        if (flap_deg > most_flap_deg) {
            most_flap_deg = flap_deg;
            chosen = &spec;
        }
    }
    return load_as_measured(aircraft, figures, chosen);
}

double a_climb_it_can_manage(const std::filesystem::path& data, const std::string& model,
                             double most_fpm) {
    try {
        for (const auto& spec : figures_of(data, model).figures) {
            if (spec.flight == "climb_rate" && spec.published > 0.0) {
                return std::min(most_fpm, 0.7 * spec.published);
            }
        }
    } catch (const std::exception&) {
    }
    return most_fpm;
}

namespace {

Demonstration demonstrated_as(const Lesson& lesson) {
    if (!lesson.demonstration) {
        throw LessonError(lesson.id + ".lesson does not say how it is demonstrated: "
                                      "instructor EXERCISE");
    }
    return *lesson.demonstration;
}

// **A lesson teaches a class**, and its bands are that class's: a fighter's
// stall lesson flown in a Cessna judges her against a jet's. Throws why an
// aeroplane cannot be taught it.
void refuse_what_cannot_be_taught(const CatalogueEntry& entry, const Lesson& lesson,
                                  const LessonSpeeds& speeds) {
    if (entry.aircraft_class != lesson.teaches) {
        throw LessonError(entry.id + " is " + std::string(name_of(entry.aircraft_class)) +
                          ", and " + lesson.id + " teaches " +
                          std::string(name_of(lesson.teaches)));
    }
    if (const std::string why = cannot_be_taught(lesson, speeds); !why.empty()) {
        throw LessonError(entry.id + " cannot be taught " + lesson.id + ": " + why);
    }
}

} // namespace

LessonFigures read_lesson_figures(const std::filesystem::path& data, const CatalogueEntry& entry,
                                  const Lesson& lesson) {
    LessonFigures out;
    out.speeds = lesson_speeds(data, entry.model);
    if (!lesson.demonstration) {
        return out; // refused as the instructor is made
    }
    const Demonstration d = *lesson.demonstration;
    try {
        if (d == Demonstration::take_off || d == Demonstration::circuit) {
            out.departure = book_departure_speeds(data, entry.model);
        }
        if (d == Demonstration::circuit || d == Demonstration::approach ||
            d == Demonstration::stalls) {
            out.approach = approach_speeds(data, entry.model);
        }
        if (d == Demonstration::circuit) {
            out.joined_climb_fpm = a_climb_it_can_manage(data, entry.model, 2000.0);
        }
        if (d == Demonstration::climb_and_descent || d == Demonstration::stalls ||
            d == Demonstration::turns) {
            out.climb_fpm = a_climb_it_can_manage(data, entry.model);
        }
    } catch (...) {
        out.failed = std::current_exception();
    }
    return out;
}

Instructor::Instructor(const std::filesystem::path& data, const CatalogueEntry& entry,
                       Lesson lesson, const Runway& runway, std::shared_ptr<Terrain> terrain)
    : data_(data), entry_(entry), runway_(runway), speeds_(lesson_speeds(data, entry.model)),
      run_(lesson, speeds_), attempt_(lesson, speeds_), demonstration_(demonstrated_as(lesson)) {
    refuse_what_cannot_be_taught(entry, lesson, speeds_);
    own_aircraft_ = std::make_unique<Aircraft>(data / "jsbsim", entry.model);
    aircraft_ = own_aircraft_.get();
    aircraft_->set_terrain(std::move(terrain));
    making_ = &own_controller_;
    slot_ = making_;
    begin(lesson, read_lesson_figures(data, entry, lesson));
    making_ = nullptr;
}

Instructor::Instructor(const std::filesystem::path& data, const CatalogueEntry& entry,
                       Lesson lesson, const Runway& runway, Aircraft& aircraft,
                       std::unique_ptr<Controller>& controller)
    : Instructor(data, entry, lesson, runway, aircraft, controller,
                 read_lesson_figures(data, entry, lesson)) {}

Instructor::Instructor(const std::filesystem::path& data, const CatalogueEntry& entry,
                       Lesson lesson, const Runway& runway, Aircraft& aircraft,
                       std::unique_ptr<Controller>& controller, const LessonFigures& figures)
    : data_(data), entry_(entry), runway_(runway), speeds_(figures.speeds),
      run_(lesson, speeds_), attempt_(lesson, speeds_), demonstration_(demonstrated_as(lesson)) {
    refuse_what_cannot_be_taught(entry, lesson, speeds_);
    aircraft_ = &aircraft;
    making_ = &controller;
    slot_ = making_;
    settle_in_steps_ = true;
    begin(lesson, figures);
    making_ = nullptr;
}

void Instructor::make_controller(const Controls& held) {
    *making_ = std::make_unique<Controller>(*aircraft_, held);
    controller_ = making_->get();
}

void Instructor::begin(const Lesson& lesson, const LessonFigures& figures) {
    start_heading_deg_ = runway_.heading_deg;
    // **Every figure she is flown by, read first** (read_lesson_figures),
    // before she is loaded, moved or given a controller: an aeroplane whose
    // figures throw is refused as she was, and an owner's aircraft is left
    // as it was.
    if (figures.failed) {
        std::rethrow_exception(figures.failed);
    }
    const std::optional<DepartureSpeeds> dep = figures.departure;
    if (figures.approach) {
        approach_ = *figures.approach;
    }
    if (figures.joined_climb_fpm) {
        joined_.climb_fpm = *figures.joined_climb_fpm;
    }
    if (figures.climb_fpm) {
        climb_fpm_ = *figures.climb_fpm;
    }

    switch (demonstration_) {
    case Demonstration::take_off:
    case Demonstration::circuit: {
        departure_ = dep;
        put_on_the_threshold();
        if (afloat_ != Afloat::none) {
            // **Settling afloat first, in the owner's steps**: her
            // controller one that holds nothing, flown by nothing - the
            // owner's slot has one - and the lesson's made once she has
            // settled, as it is made after the other constructor's settle.
            // **The AI's**, as the instructor's always is: an owner says who
            // flies her by it, and a server that said her person did had
            // her window client predict her through the settling - and
            // stall, let go for its silence (CI run 50398512862).
            make_controller(Controls{});
            controller_->to_ai();
            afloat_ = Afloat::before_the_lesson;
            part_ = Part::settling;
            break;
        }
        begin_from_the_runway();
        break;
    }
    case Demonstration::approach: {
        put_on_the_approach();
        Controls flying;
        flying.throttle = 0.4;
        flying.gear = 1.0;
        make_controller(flying);
        controller_->to_ai_approach(runway_, approach_);
        Controls pilot;
        pilot.throttle = 0.25;
        pilot.gear = 1.0;
        controller_->set_pilot(pilot);
        part_ = Part::demonstrating;
        break;
    }
    case Demonstration::climb_and_descent:
        begin_in_the_air(in_the_air_ft, 0.0);
        settle_until_ = 30 * steps_per_second;
        break;
    case Demonstration::stalls:
        // Flaps as they are for the landing, which is what `stall` is the
        // stall speed in; at the height the lesson is practised at.
        begin_in_the_air(lesson.practised_at_ft.value_or(in_the_air_ft), approach_.flap);
        settle_until_ = 20 * steps_per_second;
        break;
    case Demonstration::turns:
        begin_in_the_air(in_the_air_ft, 0.0);
        settle_until_ = 15 * steps_per_second;
        break;
    }
}

void Instructor::begin_from_the_runway() {
    make_controller(Controls{});
    if (demonstration_ == Demonstration::take_off) {
        controller_->to_ai_take_off(runway_, *departure_);
        controller_->set_pilot(hands_at_rest(0.0, 1.0));
    } else {
        // The climb out: straight ahead to 650 ft, clear of where the
        // lesson's climb out ends, and joined to the go-around's
        // circuit there.
        controller_->to_ai_take_off(runway_, *departure_, 650.0);
        joined_.from_take_off = true;
        joined_.climb_kts = departure_->initial_climb_kts;
        joined_.flaps = departure_->flap;
        Controls pilot;
        pilot.throttle = 0.25;
        pilot.gear = 1.0;
        controller_->set_pilot(pilot);
    }
    part_ = Part::demonstrating;
}

void Instructor::hand_over_put_back(const Controls& held) {
    making_ = slot_;
    make_controller(held);
    making_ = nullptr;
    part_ = Part::handed_over;
    handed_over_at_ = tick_;
    controller_->to_pilot();
}

Instructor::~Instructor() = default;

void Instructor::loaded() {
    ++loads_;
    tanks_at_load_lbs_.clear();
    for (std::size_t i = 0; i < aircraft_->tank_capacities_lbs().size(); ++i) {
        tanks_at_load_lbs_.push_back(
            aircraft_->property("propulsion/tank[" + std::to_string(i) + "]/contents-lbs"));
    }
}

// **On the threshold, lined up, the engine running.**
void Instructor::put_on_the_threshold() {
    InitialConditions ic;
    ic.latitude_deg = runway_.threshold_lat_deg;
    ic.longitude_deg = runway_.threshold_lon_deg;
    ic.altitude_ft = runway_.elevation_ft + (entry_.seaplane ? 6.0 : 0.0);
    ic.terrain_elevation_ft = runway_.elevation_ft;
    ic.heading_deg = runway_.heading_deg;
    ic.airspeed_kts = 0.0;
    ic.engine_running = true;
    ic.gear = 1.0;
    // **A circuit is flown at the weight its approach speed belongs
    // to**: a training circuit is flown light, and the approach at the
    // end of it is judged against a third above the landing stall.
    if (demonstration_ == Demonstration::circuit) {
        loading_ = load_for_the_approach(*aircraft_, data_, entry_.model);
    } else {
        loading_ = load_for_the_take_off(*aircraft_, data_, entry_.model);
    }
    loaded();
    aircraft_->initialize(ic);
    if (entry_.seaplane && settle_in_steps_) {
        afloat_until_ = tick_ + 30 * steps_per_second;
        afloat_ = Afloat::before_the_lesson; // or her turn: the caller says which
    } else if (entry_.seaplane) {
        settle_afloat(*aircraft_);
    }
}

void Instructor::put_on_the_approach() {
    // **Two miles out on the glidepath, established**: the landing flap
    // down and coming down the path, at the weight her reference speed
    // was measured at.
    load_as_its_figures_were_measured(*aircraft_, data_, entry_.model);
    const double out_m = 2.0 * metres_per_nm;
    const double heading = runway_.heading_deg / degrees;
    InitialConditions ic;
    ic.latitude_deg = runway_.threshold_lat_deg +
                      (-out_m * std::cos(heading)) /
                          metres_per_degree_latitude(runway_.threshold_lat_deg);
    ic.longitude_deg = runway_.threshold_lon_deg +
                       (-out_m * std::sin(heading)) /
                           metres_per_degree_longitude(runway_.threshold_lat_deg);
    ic.altitude_ft = runway_.elevation_ft +
                     (out_m + approach_.aim_m) * std::tan(3.0 / degrees) * feet_per_metre;
    ic.terrain_elevation_ft = runway_.elevation_ft;
    ic.heading_deg = runway_.heading_deg;
    ic.airspeed_kts = approach_.vref_kts;
    ic.engine_running = true;
    ic.gear = 1.0;
    loading_ = load_for_the_approach(*aircraft_, data_, entry_.model);
    loaded();
    ic.flaps = approach_.flap;
    ic.speedbrake = approach_.speedbrake;
    ic.flight_path_deg = -3.0;
    ic.trim = true;
    aircraft_->initialize(ic);
}

void Instructor::begin_in_the_air(double agl_ft, double flaps) {
    InitialConditions ic;
    ic.latitude_deg = runway_.threshold_lat_deg;
    ic.longitude_deg = runway_.threshold_lon_deg;
    ic.altitude_ft = runway_.elevation_ft + agl_ft;
    ic.terrain_elevation_ft = runway_.elevation_ft;
    ic.heading_deg = start_heading_deg_;
    ic.airspeed_kts = entry_.start_airspeed_kts;
    ic.engine_running = true;
    ic.gear = 0.0;
    loading_ = load_as_its_figures_were_measured(*aircraft_, data_, entry_.model);
    loaded();
    aircraft_->initialize(ic);

    Controls held;
    held.throttle = 0.7;
    held.flaps = flaps;
    make_controller(held);
    controller_->to_ai();
    AutopilotModes modes = controller_->autopilot()->modes();
    modes.heading_deg = start_heading_deg_;
    modes.altitude_ft = ic.altitude_ft;
    modes.airspeed_kts = entry_.start_airspeed_kts;
    if (demonstration_ == Demonstration::climb_and_descent) {
        // Climbing on rate alone while she settles: the height to level off
        // at is set once the lesson has begun, because the lesson asks for
        // nine hundred feet from there.
        modes.altitude_ft.reset();
        modes.vertical_speed_fpm = climb_fpm_;
        modes.airspeed_kts = speeds_.climb_kts;
    }
    controller_->autopilot()->set(modes);
    Controls pilot = hands_at_rest(flaps, 0.0);
    pilot.elevator = 0.02;
    controller_->set_pilot(pilot);
    part_ = Part::settling;
}

void Instructor::leave_in_the_stall(double seconds) {
    dawdle_steps_ = static_cast<std::int64_t>(std::lround(seconds * steps_per_second));
}

const LessonStage* Instructor::stage() const {
    return run_.finished() ? nullptr : &run_.lesson().stages[run_.stage()];
}

// **What the instructor asks for, this step**: only while demonstrating.
void Instructor::instruct() {
    const std::int64_t since = tick_ - settle_until_;
    switch (demonstration_) {
    case Demonstration::take_off:
    case Demonstration::approach:
        return; // the take-off's and the approach's autopilots fly it all
    case Demonstration::turns:
        if (since == 0) {
            AutopilotModes m = controller_->autopilot()->modes();
            m.heading_deg = start_heading_deg_ - 90.0;
            m.altitude_ft = runway_.elevation_ft + in_the_air_ft;
            m.airspeed_kts = entry_.start_airspeed_kts;
            controller_->autopilot()->set(m);
        }
        return;
    case Demonstration::climb_and_descent: {
        AutopilotModes m = controller_->autopilot()->modes();
        const double asl = aircraft_->property("position/h-sl-ft");
        if (since == 0) {
            m.altitude_ft = asl + 1100.0;
            controller_->autopilot()->set(m);
        } else if (!descending_ && run_.stage() >= 2) {
            descending_ = true;
            m.altitude_ft = asl - 700.0;
            m.vertical_speed_fpm = 600.0;
            m.airspeed_kts = speeds_.climb_kts + 25.0;
            controller_->autopilot()->set(m);
        }
        return;
    }
    case Demonstration::stalls: {
        AutopilotModes m = controller_->autopilot()->modes();
        if (since == 0) {
            fly_the_stall_entry(m, speeds_);
            controller_->autopilot()->set(m);
        } else if (!recovering_ && run_.stage() >= 1) {
            if (stalled_at_ < 0) {
                stalled_at_ = since;
            }
            if (since - stalled_at_ < dawdle_steps_) {
                return;
            }
            recovering_ = true;
            fly_the_stall_recovery(m, run_.lesson(), speeds_);
            controller_->autopilot()->set(m);
        }
        return;
    }
    case Demonstration::circuit: {
        // **The pattern is the go-around's circuit** (sim/circuit.hpp),
        // joined from the take-off at 650 ft; on final, the approach.
        if (climbing_out_ && aircraft_->property("position/h-agl-ft") >= 650.0) {
            climbing_out_ = false;
            controller_->to_ai();
            if (entry_.aircraft_class == AircraftClass::light_aircraft) {
                joined_.flaps = flown_flaps_;
            }
            pattern_.emplace(*aircraft_, runway_, approach_, joined_);
        }
        if (pattern_ && !pattern_->on_final()) {
            AutopilotModes m = pattern_->modes();
            if (pattern_->on_final()) {
                approach_flown_ = true;
                controller_->to_ai_approach(runway_, approach_);
            } else {
                if (fault_) {
                    fault_(m);
                }
                controller_->autopilot()->set(m);
            }
        }
        return;
    }
    }
}

Controls Instructor::step() {
    const Controls flown = fly();
    aircraft_->set_controls(flown);
    aircraft_->step();
    stepped();
    return flown;
}

Controls Instructor::fly() {
    // **Afloat, at idle, until she has settled**: as settle_afloat sets her
    // controls, nothing flown and nothing judged; then what it was for.
    if (afloat_ != Afloat::none) {
        if (tick_ < afloat_until_) {
            return Controls{};
        }
        const Afloat was = afloat_;
        afloat_ = Afloat::none;
        if (was == Afloat::before_the_lesson) {
            making_ = slot_;
            begin_from_the_runway();
            making_ = nullptr;
        } else {
            hand_over_put_back(Controls{});
        }
    }
    if (part_ == Part::settling && tick_ >= settle_until_) {
        part_ = Part::demonstrating;
    }
    if (part_ == Part::demonstrating && run_.finished() && !(showing_ && showing_())) {
        // **Her turn, from where the lesson begins**: a lesson begun on the
        // runway or on the approach ended somewhere else - in the climb, or
        // stopped on the runway - so she is put back where it began, as she
        // was when it was asked for, while the instructor still has her. A
        // lesson in the air is flown on from where the demonstration left
        // her. From the hand-over nothing moves her but her own hands.
        // **With the levers it begins with**: her controller made afresh,
        // as the lesson's beginning made it, so that what is handed to her
        // is carried from the gear down and the flap set there - not from
        // the AI's last levers, gear up in the climb, which retracted a
        // retractable gear on the runway in the half second before her
        // first input.
        const bool on_the_runway = demonstration_ == Demonstration::take_off ||
                                   demonstration_ == Demonstration::circuit;
        const bool on_the_approach = demonstration_ == Demonstration::approach;
        if (put_back_ && fail_put_back_ && (on_the_runway || on_the_approach)) {
            throw std::runtime_error("trim failed (a test's)");
        }
        if (put_back_ && on_the_runway) {
            put_on_the_threshold();
            if (afloat_ != Afloat::none) {
                // Settled afloat in the owner's steps before she is handed
                // over: the instructor has her meanwhile, at idle.
                afloat_ = Afloat::before_her_turn;
                return Controls{};
            }
            hand_over_put_back(Controls{});
        } else if (put_back_ && on_the_approach) {
            put_on_the_approach();
            Controls flying;
            flying.throttle = 0.4;
            flying.gear = 1.0;
            flying.flaps = approach_.flap;
            hand_over_put_back(flying);
        } else {
            part_ = Part::handed_over;
            handed_over_at_ = tick_;
            controller_->to_pilot();
        }
    }
    if (part_ == Part::demonstrating) {
        instruct();
    }
    Controls flown = controller_->fly();
    if (demonstration_ == Demonstration::circuit && part_ == Part::demonstrating) {
        flown_flaps_ = flown.flaps;
        if (pattern_ && !approach_flown_) {
            pattern_->configure(flown);
        }
    }
    return flown;
}

void Instructor::stepped() {
    if (afloat_ != Afloat::none) {
        // Settling afloat: nothing judged.
    } else if (part_ == Part::demonstrating) {
        run_.update(*aircraft_, tick_);
    } else if (part_ == Part::handed_over && !attempt_over()) {
        // **Her own flying, judged as she flies it**, by the same lesson.
        attempt_.update(*aircraft_, tick_);
    }
    ++tick_;
}

bool Instructor::attempt_over() const {
    return attempt_stopped_ || attempt_.finished();
}

void Instructor::stop_the_attempt(bool flight_over) {
    if (part_ != Part::handed_over || attempt_over()) {
        return;
    }
    // Counted before a flight over is judged, which takes the lesson to its
    // end: a wreck is not every stage flown.
    attempt_flown_ = attempt_.completed();
    if (flight_over) {
        attempt_.ended(*aircraft_, tick_);
        attempt_wrecked_ = true;
    }
    attempt_stopped_ = true;
}

} // namespace glideslope::sim
