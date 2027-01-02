#include "flight.hpp"

#include "frontend/own_words.hpp"
#include "frontend/given_told.hpp"
#include "frontend/law_told.hpp"
#include "frontend/sent_stamp.hpp"

#include "gfx/terrain_colour.hpp"
#include "sim/figures.hpp"
#include "sim/learnt.hpp"
#include "sim/terrain.hpp"
#include "world/download.hpp"
#include "world/geodesy.hpp"
#include "world/winds_aloft.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <stdexcept>

namespace glideslope::client {

namespace {

constexpr double radians = 3.14159265358979323846 / 180.0;
constexpr double feet_per_metre = 1.0 / 0.3048;

world::Ecef add(const world::Ecef& a, const world::Ecef& b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

world::Ecef scale(const world::Ecef& a, double k) {
    return {a.x * k, a.y * k, a.z * k};
}

} // namespace

Flight::Flight(const std::filesystem::path& data, const std::filesystem::path& cache,
               const FlightStart& flight_start) {
    FlightStart start = flight_start;
    std::ifstream coverage_file(data / "dem" / "coverage.txt", std::ios::binary);
    if (!coverage_file) {
        throw std::runtime_error("cannot read " +
                                 (data / "dem" / "coverage.txt").string());
    }
    coverage_ = std::make_unique<world::DemCoverage>(
        std::string(std::istreambuf_iterator<char>(coverage_file), {}));
    fetch_ = world::http_fetch();
    station_runways_.emplace(cache, fetch_);
    if (const auto said = frontend::dem_source_said()) {
        std::fprintf(stderr, "glideslope: %s\n", said->c_str());
    }
    tiles_ = std::make_unique<world::DownloadedTiles>(cache, fetch_);
    geoid_ = std::make_shared<const world::Geoid>(world::egm2008_geoid(cache, fetch_));
    collision_ = std::make_shared<world::CollisionGround>(
        std::make_shared<world::Dem>(*coverage_, *tiles_, geoid_.get()),
        world::runway_surfaces(data));
    air_tiles_ = std::make_shared<world::TilesAhead>(*coverage_, cache, fetch_);

    // A plan's altitudes are above sea level; the aircraft's, the ellipsoid.
    if (start.plan) {
        plan_ = start.plan;
        for (sim::Waypoint& w : plan_->waypoints) {
            w.altitude_ft +=
                geoid_->undulation(w.latitude_deg, w.longitude_deg) * feet_per_metre;
        }
        if (const auto& from = plan_->start) {
            start.latitude_deg = from->latitude_deg;
            start.longitude_deg = from->longitude_deg;
            start.height_m =
                from->altitude_ft / feet_per_metre +
                geoid_->undulation(from->latitude_deg, from->longitude_deg);
            start.heading_deg = from->heading_deg;
            start.airspeed_kts = from->airspeed_kts;
        }
        start.autopilot = true;
    }
    start_with_ai_ = start.autopilot;

    aircraft_entry_ = sim::find_aircraft(data, start.aircraft);
    aircraft_ = std::make_unique<sim::Aircraft>(data / "jsbsim", aircraft_entry_.model);
    // **At her loading**, before she is put anywhere - the server's, so that
    // her prediction is as heavy as the server's aircraft. A name her figures
    // here do not hold - a server's, since `--loading` is checked before -
    // is flown at her model's own, and said so.
    if (!start.loading.empty()) {
        if (const auto loading = sim::named_loading(data, aircraft_entry_.model, start.loading)) {
            aircraft_->load(loading->loading);
        } else {
            std::fprintf(stderr, "glideslope: the %s's figures here name no loading %s: she is "
                                 "flown at her model's own\n",
                         aircraft_entry_.id.c_str(), start.loading.c_str());
        }
    }
    // How she lands and takes off, as the server's controllers are told.
    figures_ = sim::her_figures(data, aircraft_entry_.model);
    for (const std::string& why : figures_.unread) {
        std::fprintf(stderr, "  %s: %s\n", aircraft_entry_.model.c_str(), why.c_str());
    }

    // Its checklists. Every aircraft in the roster ships them and a test
    // holds that, so a missing file is a fault - but not one worth ending a
    // flight over, and the screen simply has none to show.
    try {
        checklist_.emplace(sim::find_checklists(data, aircraft_entry_.id));
    } catch (const sim::ChecklistError&) {
        checklist_.reset();
    }

    // Its visual model, where it ships one: every aircraft in the roster
    // does, and docs/ASSETS.md records each one's source and licence.
    // Where there is one, there is an alignment saying where it sits on this
    // aeroplane, and a model without one is a mistake rather than an absence.
    if (auto visual = visual_of(data, aircraft_entry_.id)) {
        visual_ = std::move(*visual);
        model_radius_ = gfx::model_radius(visual_->model);
        alignment_ = visual_->alignment;
    }
    const std::shared_ptr<world::CollisionGround> ground = collision_;
    aircraft_->set_terrain(std::make_shared<sim::FunctionTerrain>(
        [ground](double lat, double lon) { return ground->height_above_ellipsoid(lat, lon); },
        [ground](double lat, double lon) {
            return ground->water(lat, lon) != world::Water::none;
        }));
    sim::InitialConditions ic;
    ic.latitude_deg = start.latitude_deg;
    ic.longitude_deg = start.longitude_deg;
    ic.altitude_ft = start.height_m * feet_per_metre;
    ic.heading_deg = start.heading_deg;
    ic.airspeed_kts = start.airspeed_kts.value_or(aircraft_entry_.start_airspeed_kts);
    ic.engine_running = true;
    ic.gear = 0.0; // begun in the air, with its wheels up
    ic.pitch_deg = start.pitch_deg;
    ic.roll_deg = start.roll_deg;
    ic.flaps = start.flaps;
    if (start.on_ground) {
        // Where the DEM's mask says water, only a seaplane can stand: it floats,
        // where a landplane would ditch as it was put there.
        const bool water = collision_->water(start.latitude_deg, start.longitude_deg) !=
                           world::Water::none;
        if (water && !aircraft_entry_.seaplane) {
            throw std::runtime_error("the " + aircraft_entry_.name +
                                     " is a landplane, and --at is on water, where it would "
                                     "ditch; stand it on land");
        }
        afloat_at_start_ = water;
        // Standing on the DEM, its wheels down: sim::Aircraft raises it by
        // their springs' compression.
        ic.altitude_ft =
            collision_->height_above_ellipsoid(start.latitude_deg, start.longitude_deg) *
            feet_per_metre;
        ic.airspeed_kts = 0.0;
        ic.gear = 1.0;
    }
    if (start.weather_station == weather_around) {
        // **The stations around her**, found before she flies, as a
        // server finds them; one that cannot be had stops the flight, as a
        // station's does.
        weather_refresh_s_ = start.weather_refresh_s;
        stations_ = std::make_shared<world::StationSlots>(
            geoid_.get(), frontend::air_ground(collision_, air_tiles_, geoid_.get()),
            frontend::air_water(collision_, air_tiles_, geoid_.get()));
        const std::pair<double, double> at{start.latitude_deg, start.longitude_deg};
        world::StationsFound found = world::fetch_stations_weather(
            {at}, world::utc_hour(std::chrono::system_clock::now()), fetch_);
        for (const std::string& why : found.unanswered) {
            std::printf("glideslope: stations kept: %s\n", why.c_str());
        }
        for (world::SlotChange& c : world::slot_changes(*stations_, std::move(found.stations))) {
            if (c.report) {
                std::printf("glideslope: station %s at %.4f,%.4f: %s\n",
                            c.report->surface.metar.station.c_str(),
                            c.report->surface.latitude_deg, c.report->surface.longitude_deg,
                            c.report->surface.metar.raw.c_str());
            }
            stations_->set(c.slot, std::move(c.report), 0.0, weather_blend_seconds, 0.0);
        }
        std::fflush(stdout);
        stations_around_ = std::make_unique<world::StationsAround>(fetch_, weather_refresh_s_,
                                                                   start.restation_m);
        stations_around_->had({at}, 0.0);
        weather_ = stations_->nearest(at.first, at.second);
        aircraft_->set_weather(stations_);
    } else if (!start.weather_station.empty()) {
        weather_station_ = start.weather_station;
        weather_refresh_s_ = start.weather_refresh_s;
        world::WeatherReport report = world::fetch_weather(
            weather_station_, world::utc_hour(std::chrono::system_clock::now()),
            fetch_);
        report.microbursts = start.microbursts;
        microbursts_ = start.microbursts;
        // The air rises and sinks over the same ground the aircraft meets,
        // read as the stations around her read it (frontend::air_ground): a
        // tile not had yet is fetched ahead, never waited for in a step.
        weather_ = std::make_shared<world::ReportedWeather>(
            std::move(report), geoid_.get(), weather_blend_seconds,
            frontend::air_ground(collision_, air_tiles_, geoid_.get()), 0.0,
            frontend::air_water(collision_, air_tiles_, geoid_.get()));
        aircraft_->set_weather(weather_);
    }
    ic.trim = ic.trim_lateral = start.trim && !start.on_ground;
    // **Started once her weather is hers**, so that she is trimmed in it
    // (sim::Aircraft::set_weather).
    aircraft_->initialize(ic);
    if (ic.trim) {
        // A trim that failed, said: she starts as she was set.
        if (const auto why = aircraft_->trim_fallback()) {
            std::printf("glideslope: not trimmed as asked: %s\n", why->c_str());
        }
        if (aircraft_->trimmed()) {
            held_at_start_ = sim::held_until_moved(*aircraft_);
        }
    }
    // Each tank as her flight begins, for what a loading naming no tank
    // leaves burned (`load`).
    for (std::size_t i = 0; i < aircraft_->tank_capacities_lbs().size(); ++i) {
        tanks_at_start_lbs_.push_back(
            aircraft_->property("propulsion/tank[" + std::to_string(i) + "]/contents-lbs"));
    }
    // What she weighs as her flight begins - at her loading if she has one -
    // so that a test reads it, as glideslope_cli says what its prediction
    // weighed.
    std::printf("glideslope: the %s's flight begins at %.0f lb, loaded %s\n",
                aircraft_entry_.id.c_str(), aircraft_->property("inertia/weight-lbs"),
                start.loading.empty() ? "as her model is" : start.loading.c_str());
    std::fflush(stdout);
}

std::pair<double, double> Flight::place() const {
    return {aircraft_->property("position/lat-geod-deg"),
            aircraft_->property("position/long-gc-deg")};
}

void Flight::lay_runways_when_had() {
    if (stations_) {
        for (const auto& slot : stations_->slots()) {
            std::string why;
            if (slot && station_runways_->lay(*slot, &why)) {
                std::printf("glideslope: runways laid at %s: %zu reported contaminated\n",
                            slot->report().surface.metar.station.c_str(),
                            slot->report().contaminated.size());
                std::fflush(stdout);
            }
            if (!why.empty()) {
                std::fprintf(stderr, "glideslope: %s\n", why.c_str());
            }
        }
        return;
    }
    if (!weather_ || server_air_) {
        return;
    }
    std::string why;
    if (station_runways_->lay(*weather_, &why)) {
        std::printf("glideslope: runways laid: %zu reported contaminated\n",
                    weather_->report().contaminated.size());
        std::fflush(stdout);
    }
    if (!why.empty()) {
        std::fprintf(stderr, "glideslope: %s\n", why.c_str());
    }
}

void Flight::adopt(const sim::Motion& motion) {
    aircraft_->set_motion(motion);
    prediction_ = std::make_unique<sim::Prediction>(*aircraft_);
    begun_on_held_ = held_.has_value();
    if (held_) {
        prediction_->held_by_server(held_->controls, held_->trim);
    }
    loss_counted_ = false;
    predicted_at_.clear();
    pitch_on_law_.reset();
    // A prediction begun again numbers its steps from nought: its clocks'
    // difference is held anew, from the pace the loop has learnt
    // (sim::Pacing::hold).
    pacing_.hold();
}

std::optional<Flight::Loaded> Flight::load(const std::filesystem::path& data,
                                           const std::string& name) {
    const auto loading = sim::named_loading(data, aircraft_entry_.model, name);
    if (!loading) {
        return std::nullopt;
    }
    aircraft_->load(loading->loading);
    if (prediction_) {
        adopt(aircraft_->motion());
    }
    Loaded out;
    out.weight_lbs = aircraft_->loaded_weight_lbs();
    for (std::size_t i = 0; i < tanks_at_start_lbs_.size(); ++i) {
        if (loading->loading.tank_lbs.count(static_cast<int>(i)) == 0) {
            out.burned_lbs += tanks_at_start_lbs_[i] -
                              aircraft_->property("propulsion/tank[" + std::to_string(i) +
                                                  "]/contents-lbs");
        }
    }
    return out;
}

std::optional<Flight::Tanked> Flight::put_tanks(const std::vector<double>& tank_lbs) {
    const std::vector<double> capacities = aircraft_->tank_capacities_lbs();
    if (tank_lbs.size() != capacities.size()) {
        return std::nullopt;
    }
    sim::Loading tanks;
    Tanked out;
    for (std::size_t i = 0; i < tank_lbs.size(); ++i) {
        if (!(tank_lbs[i] >= 0.0 && tank_lbs[i] <= capacities[i])) {
            return std::nullopt;
        }
        tanks.tank_lbs[static_cast<int>(i)] = tank_lbs[i];
        out.changed = out.changed ||
                      aircraft_->property("propulsion/tank[" + std::to_string(i) +
                                          "]/contents-lbs") != tank_lbs[i];
    }
    if (out.changed) {
        if (prediction_) {
            prediction_->put_tanks(tank_lbs);
        } else {
            aircraft_->load(tanks);
        }
    }
    out.weight_lbs = aircraft_->loaded_weight_lbs();
    return out;
}

std::uint32_t Flight::sent(std::uint32_t sequence, std::uint64_t steps_owed) {
    if (prediction_) {
        return frontend::stamp_sent(*prediction_, sequence, steps_owed);
    }
    return net::step_not_said;
}

bool Flight::put_given(const net::GivenState& given) {
    try {
        aircraft_->set_replay_state(frontend::given_heard(given));
    } catch (const std::invalid_argument& e) {
        std::printf("glideslope: her engines and flight controls as given were not put on "
                    "her: %s\n",
                    e.what());
        std::fflush(stdout);
        return false;
    }
    (void)aircraft_->settle_accelerations();
    return true;
}

void Flight::adopt(const sim::Motion& motion, const std::optional<net::LawState>& law,
                   const std::optional<net::GivenState>& given) {
    adopt(motion);
    if (given) {
        (void)put_given(*given);
    }
    if (law) {
        (void)prediction_->reconcile(
            motion, law->last_input_applied, law->motion.steps_into_input,
            static_cast<std::uint64_t>(std::llround(
                law->simulation_time_s * static_cast<double>(sim::steps_per_second))),
            net::stovl_height_asked(law->motion),
            frontend::carried_told(law->motion),
            frontend::law_heard(*law), frontend::told_heard(law->motion));
        // **Her pitch held against the server's from here**: begun on her
        // law at joining as at a take-over (adopt_to_now), so that the
        // window's join on a law is measured as glideslope_cli's is.
        pitch_on_law_.emplace();
        pitch_on_law_->law_steps =
            static_cast<std::int64_t>(frontend::server_steps_of(law->simulation_time_s));
    }
}

void Flight::note_gone_by(const sim::Controls& controls) {
    gone_by_.push_back({sequence_, controls});
    while (gone_by_.size() > sim::most_unacknowledged) {
        gone_by_.pop_front();
    }
}

std::size_t Flight::adopt_to_now(const sim::Motion& motion,
                                 const std::optional<net::LawState>& law,
                                 const std::optional<net::GivenState>& given,
                                 const std::optional<sim::Prediction::HeldUntil>& held) {
    adopt(motion, law, given);
    // Flown in place of the inputs sent before the take-over, below too.
    if (held) {
        held_until_after(*held);
    }
    if (!law) {
        return 0;
    }
    const auto began = std::find_if(gone_by_.begin(), gone_by_.end(), [&](const GoneBy& g) {
        return g.sequence == law->last_input_applied;
    });
    // Not among them, or the oldest of as many as are kept: where it began
    // is not known.
    if (began == gone_by_.end() ||
        (began == gone_by_.begin() && gone_by_.size() >= sim::most_unacknowledged)) {
        return 0;
    }
    const auto size = static_cast<long long>(gone_by_.size());
    const std::optional<long long> owed = frontend::steps_owed_on_law(
        size, began - gone_by_.begin(), law->motion.steps_into_input, 0, size);
    const auto flown = static_cast<std::size_t>(owed.value_or(0));
    for (std::size_t i = gone_by_.size() - flown; i < gone_by_.size(); ++i) {
        const std::uint64_t step = prediction_->steps();
        prediction_->step(gone_by_[i].sequence, gone_by_[i].controls);
        // Kept, as every step flown is, for the words about them; not
        // counted in the error.
        const sim::Motion now = aircraft_->motion();
        predicted_at_.push_back({step, now.location_ecef_m, false, frontend::pitch_of(now)});
    }
    return flown;
}

void Flight::fly_held_on_law(std::size_t steps, const sim::Controls& held) {
    if (!prediction_) {
        return;
    }
    for (std::size_t i = 0; i < steps; ++i) {
        const std::uint64_t step = prediction_->steps();
        prediction_->step(0, held);
        const sim::Motion now = aircraft_->motion();
        predicted_at_.push_back({step, now.location_ecef_m, false, frontend::pitch_of(now)});
        if (predicted_at_.size() > sim::most_unacknowledged) {
            predicted_at_.pop_front();
        }
    }
}

void Flight::pace_by_clocks(double local_s, std::optional<double> rate) {
    if (!prediction_) {
        return;
    }
    pacing_.follow(*prediction_, local_s, rate);
}

std::size_t Flight::adopt(const sim::Motion& motion, std::uint64_t server_steps,
                          std::optional<double> flaps_at,
                          const std::optional<sim::Prediction::HeldUntil>& held,
                          const std::optional<net::GivenState>& given) {
    if (!prediction_) {
        if (flaps_at) {
            begin_flaps_at(*flaps_at);
        }
        adopt(motion, std::nullopt, given);
        if (held) {
            held_until_after(*held);
        }
        return 0;
    }
    const std::size_t flown = prediction_->adopt(
        motion, server_steps, flaps_at, held,
        given ? std::optional<sim::ReplayState>(frontend::given_heard(*given)) : std::nullopt);
    // Where the aircraft left behind was flown is not this one's error.
    predicted_at_.clear();
    pitch_on_law_.reset();
    placed_at_join_.reset();
    (void)let_go_if_lost(motion);
    return flown;
}

bool Flight::let_go_if_lost(const sim::Motion& motion) {
    if (!prediction_ || !prediction_->lost()) {
        return false;
    }
    const sim::Prediction::Lost lost = *prediction_->lost();
    // **Counted once for each prediction lost**, not for every word heard
    // while the server's stays not finite and it is not yet started again.
    if (!loss_counted_) {
        loss_counted_ = true;
        ++let_go_;
        compared_when_let_go_ = prediction_errors_m_.size();
    }
    if (said_lost_.insert(lost.what).second) {
        std::fprintf(stderr,
                     "glideslope: the prediction of the %s went to a number not finite at "
                     "its step %llu - %s - and is let go of, and started again from the "
                     "server's word on the aircraft it has\n",
                     aircraft_entry_.id.c_str(), static_cast<unsigned long long>(lost.step),
                     lost.what.c_str());
    }
    // Begun again mid-flight: not on what she was held on at joining.
    held_.reset();
    // A server's word not finite is no start: the next is waited for.
    if (!sim::first_not_finite(motion)) {
        adopt(motion);
    }
    return true;
}

sim::Prediction::Correction Flight::reconcile(const sim::Motion& motion,
                                              std::uint32_t last_applied,
                                              std::optional<std::uint64_t> placed_at,
                                              std::optional<int> engine_stopped,
                                              bool wrecked,
                                              std::optional<double> stovl_height_asked_ft,
                                              const sim::Transition::Carried& stovl_carried,
                                              const std::vector<double>& told) {
    if (!prediction_) {
        return {};
    }
    const sim::Motion heard = as_heard(motion);
    if (let_go_if_lost(heard)) {
        return {};
    }
    (void)prediction_->hear_engine_stopped(engine_stopped);
    prediction_->hear_wrecked(wrecked);
    const sim::Prediction::Correction c = prediction_->reconcile_placed(
        heard, last_applied, placed_at, stovl_height_asked_ft, stovl_carried, std::nullopt, told);
    if (let_go_if_lost(heard)) {
        return {};
    }
    return c;
}

std::optional<std::uint64_t> Flight::place(std::uint32_t last_applied, std::size_t steps_into,
                                           std::uint64_t server_steps) {
    if (!prediction_) {
        return std::nullopt;
    }
    return prediction_->hear_clock(last_applied, steps_into, server_steps);
}

sim::Motion Flight::as_heard(const sim::Motion& motion) const {
    // **A test's words not finite** (`--test-nan-words-at`): the server's
    // motion as heard given a NaN for the ticks it says.
    sim::Motion heard = motion;
    if (nan_words_at_ >= 0 && tick_ >= nan_words_at_ && tick_ < nan_words_at_ + nan_words_for_) {
        heard.uvw_mps[0] = std::numeric_limits<double>::quiet_NaN();
    }
    return heard;
}

frontend::Held Flight::compare(const sim::Motion& motion, std::uint64_t at_step,
                               std::uint64_t server_steps) {
    const std::uint64_t own =
        prediction_ ? prediction_->compared_at(server_steps).value_or(at_step) : at_step;
    const Predicted* p = frontend::flown_at(predicted_at_, own);
    // Kept from two seconds before that step on, as glideslope_cli keeps
    // them: a later word may be placed earlier, the clocks' difference having
    // moved, and is held against its own step too.
    while (!predicted_at_.empty() &&
           predicted_at_.front().step + 1 + static_cast<std::uint64_t>(2 * sim::steps_per_second) <
               at_step) {
        predicted_at_.pop_front();
    }
    // **A word not finite** - the server's, or a test's - is held against
    // nothing: it measures no prediction (Flight::let_go_if_lost). Only its
    // place is taken, as the one put right from has it.
    if (sim::first_not_finite(as_heard(motion))) {
        return frontend::Held::not_finite;
    }
    if (p == nullptr) {
        return frontend::Held::not_kept;
    }
    if (p->counted) {
        prediction_errors_m_.push_back(frontend::apart_m(p->where, motion));
        if (placed_at_join_ && !placed_at_join_->clocks_off) {
            if (const auto difference = prediction_->clocks_difference()) {
                placed_at_join_->clocks_off = *difference - placed_at_join_->began_steps;
            }
        }
        if (pitch_on_law_) {
            if (const auto difference = prediction_->clocks_difference();
                difference && pitch_on_law_->compared == 0) {
                pitch_on_law_->clocks_off = *difference - pitch_on_law_->law_steps;
            }
            ++pitch_on_law_->compared;
            pitch_on_law_->worst_deg = std::max(
                pitch_on_law_->worst_deg, std::abs(p->pitch_deg - frontend::pitch_of(motion)));
        }
    }
    return frontend::Held::compared;
}

void Flight::hear_clock(std::uint32_t last_applied, std::size_t steps_into,
                        std::uint64_t server_steps) {
    if (prediction_) {
        prediction_->hear_clock(last_applied, steps_into, server_steps);
    }
}

void Flight::step(const sim::Controls& controls) {
    if (prediction_) {
        const std::uint64_t step = prediction_->steps();
        const bool counted = prediction_->settled() && sequence_ > 0;
        sim::Controls fed = controls;
        if (nan_at_ >= 0 && tick_ >= nan_at_) {
            fed.elevator = std::numeric_limits<double>::quiet_NaN();
            nan_at_ = -1;
        }
        prediction_->step(sequence_, fed);
        note_gone_by(controls);
        const sim::Motion now = aircraft_->motion();
        predicted_at_.push_back({step, now.location_ecef_m, counted, frontend::pitch_of(now)});
        if (predicted_at_.size() > sim::most_unacknowledged) {
            predicted_at_.pop_front();
        }
        ++tick_;
        if (checklist_) {
            checklist_->update(*aircraft_, tick_);
        }
        if (weather_ || server_air_ || stations_) {
            refresh_weather();
        }
        return;
    }
    if (!controller_) {
        controller_ = std::make_unique<sim::Controller>(*aircraft_, controls);
        controller_->told(figures_);
        // On which runway, as the server's controllers are told.
        controller_->finds_runways_with([ground = collision_](const sim::Aircraft& rolling) {
            return world::runway_rolled_on(ground->runways(), rolling,
                                           [&ground](double lat, double lon) {
                                               return ground->height_above_ellipsoid(lat, lon);
                                           });
        });
        if (start_with_ai_) {
            swap_pilot();
        }
    }
    controller_->set_pilot(controls);
    glideslope::sim::apply(*aircraft_, *controller_);
    aircraft_->step();
    ++tick_;
    if (checklist_) {
        checklist_->update(*aircraft_, tick_);
    }
    report_navigation();
    if (weather_ || server_air_ || stations_) {
        refresh_weather();
    }
}

void Flight::swap_pilot() {
    if (!controller_) {
        start_with_ai_ = !start_with_ai_;
        return;
    }
    if (ai_flying()) {
        controller_->to_pilot();
        return;
    }
    if (plan_ && passed_ < plan_->waypoints.size()) {
        // What is left of it.
        sim::FlightPlan rest = *plan_;
        rest.waypoints.erase(rest.waypoints.begin(),
                             rest.waypoints.begin() +
                                 static_cast<std::ptrdiff_t>(passed_));
        controller_->to_ai(rest);
        handed_from_ = passed_;
        closest_m_ = std::numeric_limits<double>::infinity();
    } else {
        controller_->to_ai();
    }
}

void Flight::report_navigation() {
    const sim::Navigator* nav = controller_ ? controller_->navigator() : nullptr;
    if (nav == nullptr || !plan_ || plan_flown_) {
        return;
    }
    const auto sea_level_ft = [&](double lat, double lon, double ellipsoid_ft) {
        return ellipsoid_ft - geoid_->undulation(lat, lon) * feet_per_metre;
    };
    // The navigator counts from where it was handed the plan.
    const std::size_t next = handed_from_ + nav->next();
    while (passed_ < next) {
        const sim::Waypoint& w = plan_->waypoints[passed_];
        std::printf("glideslope: passed %s %.1f m off at %.0f ft, tick %lld\n",
                    w.name.c_str(), closest_m_,
                    sea_level_ft(w.latitude_deg, w.longitude_deg, altitude_there_ft_),
                    static_cast<long long>(tick_));
        ++passed_;
        closest_m_ = std::numeric_limits<double>::infinity();
    }
    if (passed_ >= plan_->waypoints.size()) {
        std::printf("glideslope: the plan is flown, at tick %lld\n",
                    static_cast<long long>(tick_));
        plan_flown_ = true;
        return;
    }
    const sim::Waypoint& w = plan_->waypoints[passed_];
    const double d = sim::distance_m(aircraft_->property("position/lat-geod-deg"),
                                     aircraft_->property("position/long-gc-deg"),
                                     w.latitude_deg, w.longitude_deg);
    if (!(d >= closest_m_)) {
        closest_m_ = d;
        altitude_there_ft_ = aircraft_->property("position/h-sl-ft");
    }
}

double Flight::weather_time_s() const {
    if (server_air_) {
        if (prediction_) {
            if (const auto t = prediction_->session_time_s()) {
                return *t;
            }
        }
        if (session_clock_) {
            return session_clock_();
        }
    }
    return time_s();
}

void Flight::fly_server_air(std::shared_ptr<const frontend::HeardAir> air,
                            std::function<double()> clock) {
    session_clock_ = clock;
    if (air != server_air_) {
        server_air_ = std::move(air);
        server_stations_flown_.reset();
        // None of its own from now: what was being fetched is let go.
        next_weather_.reset();
    }
    // Still air from the start is no weather at all, as on a server given
    // none.
    if (!server_air_ || !server_air_->stations() ||
        server_air_->stations() == server_stations_flown_) {
        return;
    }
    server_stations_flown_ = server_air_->stations();
    // Over the collision ground, as the server's is (glideslope_server's
    // Fleet::fly_in), on the clock of the step being flown, forward or again in a replay, as
    // the server will fly it (sim::Prediction::session_time_s); before that
    // is known, `clock`, this machine's estimate of the session's.
    aircraft_->set_weather(std::make_shared<frontend::SessionClocked>(
        server_stations_flown_, [this, frame = std::move(clock)] {
            if (prediction_) {
                if (const auto t = prediction_->session_time_s()) {
                    return *t;
                }
            }
            return frame();
        }));
    weather_ = server_air_->reported(aircraft_->property("position/lat-geod-deg"),
                                     aircraft_->property("position/long-gc-deg"));
}

void Flight::refresh_weather() {
    // The server's weather is the server's to change: what is drawn is
    // its station nearest the aircraft.
    if (server_air_) {
        weather_ = server_air_->reported(aircraft_->property("position/lat-geod-deg"),
                                         aircraft_->property("position/long-gc-deg"));
        return;
    }
    lay_runways_when_had();
    const double now = aircraft_->state().sim_time_s;
    if (stations_) {
        // **The stations around her, as a server's**: found again when
        // due, each change blended from now (world::slot_changes).
        try {
            if (auto found = stations_around_->found(now)) {
                for (const std::string& why : found->unanswered) {
                    std::printf("glideslope: stations kept: %s\n", why.c_str());
                }
                std::printf("glideslope: stations at %.3f s: %zu found\n", now,
                            found->stations.size());
                std::fflush(stdout);
                for (world::SlotChange& c :
                     world::slot_changes(*stations_, std::move(found->stations))) {
                    stations_->set(c.slot, std::move(c.report), now, weather_blend_seconds, now);
                }
            }
        } catch (const std::exception& e) {
            std::fprintf(stderr, "glideslope: the stations are not updated: %s\n", e.what());
        }
        stations_around_->look({place()}, now, [this] { return stations_->stations_flown(); });
        const auto [lat, lon] = place();
        weather_ = stations_->nearest(lat, lon);
        constexpr double mps_per_fps = 0.3048;
        air_flown_.note({aircraft_->property("atmosphere/wind-north-fps") * mps_per_fps,
                         aircraft_->property("atmosphere/wind-east-fps") * mps_per_fps,
                         aircraft_->property("atmosphere/wind-down-fps") * mps_per_fps},
                        lat, lon, *stations_);
        return;
    }
    if (next_weather_) {
        if (!next_weather_->done()) {
            return;
        }
        try {
            world::WeatherReport report = next_weather_->get();
            report.microbursts = microbursts_;
            weather_->update(std::move(report), now);
        } catch (const std::exception& e) {
            std::fprintf(stderr, "glideslope: the weather is not updated: %s\n",
                         e.what());
        }
        next_weather_.reset();
        weather_fetched_at_s_ = now;
        return;
    }
    if (now - weather_fetched_at_s_ >= weather_refresh_s_) {
        next_weather_.emplace(weather_station_,
                              world::utc_hour(std::chrono::system_clock::now()), fetch_);
        // Said as it begins, so a test can time from it
        // (tests/cmake/client_quits_mid_refresh.cmake).
        std::printf("glideslope: fetching the weather again, at tick %lld\n",
                    static_cast<long long>(tick_));
        std::fflush(stdout);
    }
}

Axes Flight::axes() const {
    const sim::AircraftState s = aircraft_->state();
    return axes_at(world::to_ecef({s.latitude_deg, s.longitude_deg,
                                   aircraft_->property("position/geod-alt-ft") * 0.3048}),
                   s.heading_deg, s.pitch_deg, s.roll_deg);
}

std::optional<Visual> visual_of(const std::filesystem::path& data, const std::string& id) {
    // **Only an aeroplane in the catalogue.** The id may have come off the
    // wire, from a server (`AIRCRAFT`), and joined to a path as it stood
    // would open whatever `../` it was told to.
    if (!sim::known_aircraft(data, id)) {
        return std::nullopt;
    }
    const std::filesystem::path mesh = data / "models" / (id + ".mesh");
    if (!std::filesystem::exists(mesh)) {
        return std::nullopt;
    }
    const std::map<std::string, gfx::ModelAlignment> aligned =
        gfx::read_alignments(data / "models" / "alignment.txt");
    const auto found = aligned.find(id);
    if (found == aligned.end()) {
        throw std::runtime_error(id + " has a visual model and no alignment in "
                                      "models/alignment.txt");
    }
    Visual visual{gfx::read_model(mesh), found->second, {}, {}, {}, {}, {}};
    visual.livery = gfx::read_livery(data / "models" / (id + ".livery"));
    visual.surfaces = gfx::read_surfaces(data / "models" / (id + ".surfaces"));
    for (const gfx::Surface& surface : visual.surfaces) {
        visual.hinges.push_back(gfx::hinge_of(surface));
        const std::optional<std::size_t> slot = net::carried_surface(surface.property);
        if (!slot) {
            throw std::runtime_error(id + "'s " + surface.name + " is turned by " +
                                     surface.property +
                                     ", which a state update does not carry");
        }
        visual.carried.push_back(*slot);
    }
    visual.parts = gfx::split_model(visual.model, visual.livery, visual.surfaces);
    return visual;
}

std::vector<double> carried_angles(const Visual& visual,
                                   const std::array<double, net::carried_surfaces>& carried_rad) {
    std::vector<double> out;
    for (const std::size_t slot : visual.carried) {
        out.push_back(carried_rad.at(slot));
    }
    return out;
}

std::vector<double> Flight::surface_angles_rad() const {
    std::vector<double> out;
    if (visual_) {
        for (const gfx::Surface& surface : visual_->surfaces) {
            out.push_back(aircraft_->property(surface.property));
        }
    }
    return out;
}

world::Ecef sun_over(const gfx::Placement& placement) {
    const world::Geodetic g = world::to_geodetic(placement.origin);
    return gfx::sun_from(gfx::up_at(g.latitude_deg, g.longitude_deg));
}

ModelGeometry geometry_of(const std::filesystem::path& data, const sim::CatalogueEntry& entry) {
    // JSBSim's structural frame is +x aft, +y starboard, +z up, in inches;
    // the body frame +x forward, +y starboard, +z down, in metres.
    const sim::Aircraft aircraft(data / "jsbsim", entry.model);
    constexpr double metres_per_inch = 0.0254;
    const auto inches = [&](const std::string& prefix, const std::string& suffix) {
        return std::array<double, 3>{aircraft.property(prefix + "x" + suffix),
                                     aircraft.property(prefix + "y" + suffix),
                                     aircraft.property(prefix + "z" + suffix)};
    };
    const std::array<double, 3> cg = inches("inertia/cg-", "-in");
    const std::array<double, 3> vrp = inches("metrics/visualrefpoint-", "-in");
    const std::array<double, 3> eye = inches("metrics/eyepoint-", "-in");
    const auto body = [&](const std::array<double, 3>& to, const std::array<double, 3>& from) {
        return std::array<double, 3>{-(to[0] - from[0]) * metres_per_inch,
                                     (to[1] - from[1]) * metres_per_inch,
                                     -(to[2] - from[2]) * metres_per_inch};
    };
    return {body(vrp, cg), body(eye, vrp)};
}

double Flight::geoid_m(double latitude_deg, double longitude_deg) const {
    return geoid_->undulation(latitude_deg, longitude_deg);
}

gfx::Placement placement_of(const world::Ecef& centre, double heading_deg,
                            double pitch_deg, double roll_deg,
                            const gfx::ModelAlignment& alignment,
                            const ModelGeometry& geometry) {
    const Axes a = axes_at(centre, heading_deg, pitch_deg, roll_deg);
    std::array<double, 3> from_centre{};
    for (std::size_t i = 0; i < 3; ++i) {
        from_centre[i] = geometry.reference_from_centre[i] + alignment.offset[i];
    }
    gfx::Placement placement;
    placement.origin = add(a.position, add(add(scale(a.forward, from_centre[0]),
                                               scale(a.right, from_centre[1])),
                                           scale(a.down, from_centre[2])));
    placement.world_from_local = gfx::Mat3::columns(a.forward, a.right, a.down);
    return placement;
}

Axes axes_at(const world::Ecef& position, double heading_deg, double pitch_deg,
             double roll_deg) {
    const world::Geodetic g = world::to_geodetic(position);
    const double lat = g.latitude_deg * radians;
    const double lon = g.longitude_deg * radians;
    const world::Ecef north{-std::sin(lat) * std::cos(lon),
                            -std::sin(lat) * std::sin(lon), std::cos(lat)};
    const world::Ecef east{-std::sin(lon), std::cos(lon), 0.0};
    const world::Ecef down{-std::cos(lat) * std::cos(lon),
                           -std::cos(lat) * std::sin(lon), -std::sin(lat)};
    const auto ned = [&](double n, double e, double d) {
        return add(add(scale(north, n), scale(east, e)), scale(down, d));
    };
    const double cp = std::cos(heading_deg * radians);
    const double sp = std::sin(heading_deg * radians);
    const double ct = std::cos(pitch_deg * radians);
    const double st = std::sin(pitch_deg * radians);
    const double cr = std::cos(roll_deg * radians);
    const double sr = std::sin(roll_deg * radians);
    // The body's axes in north-east-down: forward, right and down.
    Axes a;
    a.forward = ned(ct * cp, ct * sp, -st);
    a.right = ned(sr * st * cp - cr * sp, sr * st * sp + cr * cp, sr * ct);
    a.down = ned(cr * st * cp + sr * sp, cr * st * sp - sr * cp, cr * ct);
    a.position = position;
    return a;
}

std::array<double, 3> Flight::from_model_origin(const char* what) const {
    // JSBSim's structural frame is +x aft, +y starboard, +z up, in inches;
    // the body frame is +x forward, +y starboard, +z down, in metres. The
    // model's origin is the visual reference point moved by the alignment,
    // so a structural point is measured from the reference point and the
    // alignment taken off it.
    constexpr double metres_per_inch = 0.0254;
    const auto inches = [&](const std::string& name) {
        return std::array<double, 3>{aircraft_->property("metrics/" + name + "-x-in"),
                                     aircraft_->property("metrics/" + name + "-y-in"),
                                     aircraft_->property("metrics/" + name + "-z-in")};
    };
    const std::array<double, 3> point = inches(what);
    const std::array<double, 3> vrp = inches("visualrefpoint");
    return {-(point[0] - vrp[0]) * metres_per_inch - alignment_.offset[0],
            (point[1] - vrp[1]) * metres_per_inch - alignment_.offset[1],
            -(point[2] - vrp[2]) * metres_per_inch - alignment_.offset[2]};
}

std::array<double, 3> Flight::velocity_ecef_mps() const {
    constexpr double m_per_ft = 0.3048;
    const sim::AircraftState s = aircraft_->state();
    // Turned where it is, not at some origin: 100 km off, that would be a
    // degree out.
    const world::Ecef v = world::ned_to_ecef(
        {s.latitude_deg, s.longitude_deg, 0.0},
        aircraft_->property("velocities/v-north-fps") * m_per_ft,
        aircraft_->property("velocities/v-east-fps") * m_per_ft,
        aircraft_->property("velocities/v-down-fps") * m_per_ft);
    return {v.x, v.y, v.z};
}

gfx::Placement Flight::model_placement() const {
    const Axes a = axes();
    // JSBSim reports the aircraft's position at its centre of gravity; the
    // model is drawn about the visual reference point, moved by the
    // alignment. See gfx/model.hpp.
    constexpr double metres_per_inch = 0.0254;
    const auto at = [&](const char* name, const char* axis) {
        return aircraft_->property(std::string("metrics/") + name + axis);
    };
    const double cg_x = aircraft_->property("inertia/cg-x-in");
    const double cg_y = aircraft_->property("inertia/cg-y-in");
    const double cg_z = aircraft_->property("inertia/cg-z-in");
    const std::array<double, 3> origin_in_body{
        -(at("visualrefpoint", "-x-in") - cg_x) * metres_per_inch +
            alignment_.offset[0],
        (at("visualrefpoint", "-y-in") - cg_y) * metres_per_inch +
            alignment_.offset[1],
        -(at("visualrefpoint", "-z-in") - cg_z) * metres_per_inch +
            alignment_.offset[2]};
    gfx::Placement placement;
    placement.origin = add(a.position,
                           add(add(scale(a.forward, origin_in_body[0]),
                                   scale(a.right, origin_in_body[1])),
                               scale(a.down, origin_in_body[2])));
    placement.world_from_local = gfx::Mat3::columns(a.forward, a.right, a.down);
    return placement;
}

world::Ecef Flight::sun_in_body() const {
    const sim::AircraftState s = aircraft_->state();
    const world::Ecef sun =
        gfx::sun_from(gfx::up_at(s.latitude_deg, s.longitude_deg));
    const Axes a = axes();
    // The same vector in the body frame: its components along the body's own
    // axes, which is the transpose of the rotation that takes body to world.
    return {a.forward.x * sun.x + a.forward.y * sun.y + a.forward.z * sun.z,
            a.right.x * sun.x + a.right.y * sun.y + a.right.z * sun.z,
            a.down.x * sun.x + a.down.y * sun.y + a.down.z * sun.z};
}

gfx::Camera Flight::camera(gfx::View view, double orbit_rad) const {
    const gfx::Placement placement = model_placement();
    return gfx::camera_for(view, placement, model_radius_,
                           from_model_origin("eyepoint"), orbit_rad);
}

gfx::HudReadings Flight::hud() const {
    const sim::AircraftState s = aircraft_->state();
    gfx::HudReadings r;
    r.airspeed_kts = s.airspeed_kts;
    r.altitude_ft = sea_level_ft();
    r.heading_deg = s.heading_deg;
    r.vertical_speed_fpm = s.climb_rate_fpm;
    r.pitch_deg = s.pitch_deg;
    r.roll_deg = s.roll_deg;
    r.mach = aircraft_->property("velocities/mach");
    r.pressure_altitude_ft = aircraft_->property("atmosphere/pressure-altitude");
    r.ai_flying = ai_flying();
    r.controls = controls_shown();
    if (ai_flying()) {
        const sim::Navigator* nav = controller_->navigator();
        if (nav != nullptr && plan_ && passed_ < plan_->waypoints.size()) {
            r.autopilot = "NAV " + plan_->waypoints[passed_].name;
        } else {
            r.autopilot = "HOLD";
        }
    }
    if (weather_) {
        r.credits.push_back(world::open_meteo_credit);
    }
    if (checklist_ && checklist_showing_) {
        r.checklist.phase = sim::phase_name(checklist_->showing());
        const sim::Checklist& list = checklist_->list();
        const std::vector<sim::ItemProgress>& progress = checklist_->progress();
        for (std::size_t i = 0; i < list.items.size() && i < progress.size(); ++i) {
            r.checklist.items.emplace_back(progress[i].ticked, list.items[i].text);
        }
    }
    return r;
}

void Flight::show_checklist(sim::Phase phase) {
    if (!checklist_) {
        return; // this aircraft ships none
    }
    checklist_->show(phase);
    checklist_showing_ = true;
}

void Flight::hide_checklist() {
    checklist_showing_ = false;
}

std::optional<sim::Phase> Flight::showing_checklist() const {
    if (!checklist_ || !checklist_showing_) {
        return std::nullopt;
    }
    return checklist_->showing();
}

const world::WeatherReport* Flight::weather_report() const {
    return weather_ ? &weather_->report() : nullptr;
}

gfx::Station Flight::weather_station() const {
    return weather_ ? station_of(weather_->report()) : gfx::Station{};
}

gfx::Station Flight::station_of(const world::WeatherReport& report) const {
    const world::SurfaceReport& surface = report.surface;
    gfx::Station s;
    s.latitude_deg = surface.latitude_deg;
    s.longitude_deg = surface.longitude_deg;
    s.elevation_m = surface.elevation_m;
    s.geoid_m = geoid_->undulation(surface.latitude_deg, surface.longitude_deg);
    return s;
}

std::vector<world::ReportShare> Flight::sky_shares() const {
    const double t = weather_time_s();
    const double lat = aircraft_->property("position/lat-geod-deg");
    const double lon = aircraft_->property("position/long-gc-deg");
    // The stations she flies: the server's, or her own around her.
    if (server_stations_flown_ && server_stations_flown_->any()) {
        return server_stations_flown_->shares(lat, lon, t);
    }
    if (stations_ && stations_->any()) {
        return stations_->shares(lat, lon, t);
    }
    if (weather_) {
        return weather_->shares(t);
    }
    return {};
}

double Flight::sea_level_ft() const {
    const sim::AircraftState s = aircraft_->state();
    return s.altitude_ft -
           geoid_->undulation(s.latitude_deg, s.longitude_deg) * feet_per_metre;
}

gfx::ControlsShown Flight::controls_shown() const {
    gfx::ControlsShown c;
    c.aileron = aircraft_->property("fcs/aileron-cmd-norm");
    c.elevator = -aircraft_->property("fcs/elevator-cmd-norm");
    c.rudder = aircraft_->property("fcs/rudder-cmd-norm");
    c.throttle = aircraft_->property("fcs/throttle-cmd-norm[0]");
    c.flaps = aircraft_->property("fcs/flap-cmd-norm");
    if (aircraft_->gear_retracts()) {
        c.gear = aircraft_->property("gear/gear-cmd-norm");
    }
    if (aircraft_->speedbrakes()) {
        c.speedbrake = aircraft_->property("fcs/speedbrake-cmd-norm");
    }
    return c;
}

std::string Flight::trace() const {
    const sim::AircraftState s = aircraft_->state();
    const gfx::ControlsShown c = controls_shown();
    char line[768];
    std::snprintf(line, sizeof line,
                  "trace tick %lld time %.4f lat %.7f lon %.7f alt_ft %.3f ell_ft %.3f "
                  "agl_ft %.3f kcas %.3f heading %.3f vs_fpm %.3f pitch %.3f roll %.3f "
                  "wind_north_fps %.3f wind_east_fps %.3f wind_down_fps %.3f "
                  "mach %.4f pa_ft %.3f ai %d aileron %.4f elevator %.4f rudder %.4f "
                  "throttle %.4f flaps %.4f gear %.4f speedbrake %.4f",
                  static_cast<long long>(tick_), s.sim_time_s, s.latitude_deg,
                  s.longitude_deg, sea_level_ft(), s.altitude_ft,
                  s.height_above_ground_ft, s.airspeed_kts, s.heading_deg,
                  s.climb_rate_fpm, s.pitch_deg, s.roll_deg,
                  aircraft_->property("atmosphere/wind-north-fps"),
                  aircraft_->property("atmosphere/wind-east-fps"),
                  aircraft_->property("atmosphere/wind-down-fps"),
                  aircraft_->property("velocities/mach"),
                  aircraft_->property("atmosphere/pressure-altitude"), ai_flying() ? 1 : 0,
                  c.aileron, c.elevator, c.rudder, c.throttle, c.flaps,
                  c.gear ? *c.gear : -1.0, c.speedbrake ? *c.speedbrake : -1.0);
    return line;
}

} // namespace glideslope::client
