#include "sim/prediction.hpp"

#include "sim/navigator.hpp"

#include <algorithm>
#include <array>
#include <initializer_list>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include <cmath>

namespace glideslope::sim {
namespace {
constexpr double metres_per_foot = 0.3048;

// The controls' names are `control_fields`' (sim/aircraft.hpp).

} // namespace

// The first number of a snapshot not finite, by name.
std::optional<std::string> first_not_finite(const AircraftSnapshot& s) {
    const auto first = [](const auto& v, const char* name) -> std::optional<std::string> {
        for (std::size_t i = 0; i < v.size(); ++i) {
            if (!std::isfinite(v[i])) {
                return std::string(name) + "[" + std::to_string(i) + "]";
            }
        }
        return std::nullopt;
    };
    for (const auto& [name, value] : std::initializer_list<std::pair<const char*, double>>{
             {"sim_time_s", s.sim_time_s},
             {"latitude_deg", s.latitude_deg},
             {"longitude_deg", s.longitude_deg},
             {"altitude_ft", s.altitude_ft},
             {"terrain_elevation_ft", s.terrain_elevation_ft}}) {
        if (!std::isfinite(value)) {
            return std::string(name);
        }
    }
    if (auto b = first(s.location_ecef_ft, "location_ecef_ft")) {
        return b;
    }
    if (auto b = first(s.attitude_local, "attitude_local")) {
        return b;
    }
    if (auto b = first(s.uvw_fps, "uvw_fps")) {
        return b;
    }
    if (auto b = first(s.pqr_radps, "pqr_radps")) {
        return b;
    }
    if (auto b = first(s.thruster_rpm, "thruster_rpm")) {
        return b;
    }
    for (const auto& [name, value] : s.properties) {
        if (!std::isfinite(value)) {
            return name;
        }
    }
    return std::nullopt;
}

std::optional<std::string> first_not_finite(const Controls& c) {
    const auto v = c.as_list();
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (!std::isfinite(v[i])) {
            return std::string(control_fields[i].name);
        }
    }
    return std::nullopt;
}

std::optional<std::string> first_not_finite(const Motion& m) {
    const auto first = [](const auto& v, const char* name) -> std::optional<std::string> {
        for (std::size_t i = 0; i < v.size(); ++i) {
            if (!std::isfinite(v[i])) {
                return std::string(name) + "[" + std::to_string(i) + "]";
            }
        }
        return std::nullopt;
    };
    if (auto b = first(m.location_ecef_m, "location_ecef_m")) {
        return b;
    }
    if (auto b = first(m.attitude_local, "attitude_local")) {
        return b;
    }
    if (auto b = first(m.uvw_mps, "uvw_mps")) {
        return b;
    }
    return first(m.pqr_radps, "pqr_radps");
}

double how_far_apart_m(const AircraftState& a, const AircraftState& b) {
    const double over_ground =
        distance_m(a.latitude_deg, a.longitude_deg, b.latitude_deg, b.longitude_deg);
    const double up = (a.altitude_ft - b.altitude_ft) * metres_per_foot;
    return std::sqrt(over_ground * over_ground + up * up);
}

Prediction::Prediction(Aircraft& aircraft) : aircraft_(aircraft) {
    if (aircraft_.has_lift_system()) {
        laws_.emplace(aircraft_, Controls{});
    }
}

void Prediction::held_by_server(const Controls& held, std::optional<double> held_trim) {
    // The server's levers are an input too, and so is the trim it held her on.
    if (!lost_) {
        if (const auto bad = first_not_finite(held)) {
            lost_ = Lost{"the server's held " + *bad, flying_step_};
        } else if (held_trim && !std::isfinite(*held_trim)) {
            lost_ = Lost{"the server's held trim", flying_step_};
        }
    }
    if (lost_) {
        return;
    }
    if (held_trim) {
        aircraft_.set_held_trim(*held_trim);
    }
    aircraft_.set_controls(held);
    commanded_ = held;
    // **And her controller made from them**, as the server makes one for her
    // STOVL mode selector - from what she was flown on the step before
    // (glideslope_server's `flown_on`) - so that a law made on her first
    // step keeps what the law does not fly, her pitch trim among them, from
    // what she was held on. Made from nothing, her law kept a pitch trim of
    // nought where the server's kept the trim it had held her on.
    // Only before the first step (prediction.hpp): a controller flying her
    // already is not thrown away mid-flight.
    if (laws_ && steps_ == 0) {
        laws_.emplace(aircraft_, held);
    }
}

void Prediction::put(const Controls& controls) {
    if (laws_) {
        laws_->set_pilot(controls);
        // Armed as the server told it (Aircraft::told), not by this
        // client's own controller.
        commanded_ = apply(aircraft_, *laws_, Arming::as_told);
    } else {
        aircraft_.set_controls(controls);
        commanded_ = controls;
    }
}

void Prediction::put_tanks(const std::vector<double>& tank_lbs) {
    const std::vector<double> now = aircraft_.replay_state().tank_lbs;
    Loading tanks;
    for (std::size_t i = 0; i < tank_lbs.size(); ++i) {
        tanks.tank_lbs[static_cast<int>(i)] = tank_lbs[i];
    }
    aircraft_.load(tanks);
    // Each held step's tanks moved by the same difference, kept between
    // empty and full: a tank filled to its brim, with fuel burned since a
    // held step, is not put past it there.
    const std::vector<double> full = aircraft_.tank_capacities_lbs();
    const std::size_t n = std::min({tank_lbs.size(), now.size(), full.size()});
    for (Applied& a : held_) {
        for (std::size_t i = 0; i < n && i < a.before.tank_lbs.size(); ++i) {
            a.before.tank_lbs[i] =
                std::clamp(a.before.tank_lbs[i] + (tank_lbs[i] - now[i]), 0.0, full[i]);
        }
    }
}

void Prediction::held_until_after(const HeldUntil& held) {
    held_until_ = held;
    for (Applied& a : held_) {
        if (a.sequence <= held.through) {
            a.controls = held.controls;
        }
    }
}

void Prediction::step(std::uint32_t sequence, const Controls& sent) {
    // **Held until a later input** (`held_until_after`): the server flies her
    // on what it holds her on, not on what was sent before.
    if (held_until_ && sequence > held_until_->through) {
        held_until_.reset();
    }
    const Controls& controls = held_until_ ? held_until_->controls : sent;
    ReplayState before = aircraft_.replay_state();
    std::optional<Controller::PilotsLaws> laws_before;
    if (laws_) {
        laws_before.emplace(laws_->pilots_laws());
    }
    const std::optional<Controls> commanded_before = commanded_;
    flying_step_ = steps_;
    if (!wrecked_ && !lost_) {
        fly(controls, steps_);
    }
    // **Where an input began here**, known only where the sequence changes
    // after a step of another: the first input a prediction flies may have
    // begun before it did - one begun from the first update, or after a
    // take-back, begins part-way through - and taken as begun on this step
    // it put the clocks' difference short by as much, for two seconds of
    // updates (a metre at 200 ms).
    if (steps_ > 0 && sequence != flying_) {
        began_.try_emplace(sequence, steps_);
    }
    flying_ = sequence;
    // **The difference this step was flown under** (`compared_at`): the
    // anchor, or the difference as known where nothing has been put right
    // from yet.
    if (const std::optional<std::int64_t> under = anchor_ ? anchor_ : offsets_.value()) {
        if (flown_under_.empty() || flown_under_.back().second != *under) {
            flown_under_.emplace_back(steps_, *under);
        }
    }
    // Kept as far back as the steps a client keeps (most_unacknowledged),
    // the newest run's beginning always.
    while (flown_under_.size() > 1 && flown_under_[1].first + most_unacknowledged < steps_) {
        flown_under_.pop_front();
    }
    held_.push_back({sequence, controls, steps_, std::move(before), std::move(laws_before),
                     commanded_before});
    ++steps_;
    // A client this far behind has a problem this layer cannot solve; the
    // oldest inputs are dropped rather than held for ever.
    while (held_.size() > most_unacknowledged) {
        held_.pop_front();
        began_.erase(began_.begin(), began_.lower_bound(held_.front().sequence));
        sent_.erase(sent_.begin(), sent_.lower_bound(held_.front().sequence));
    }
}

void Prediction::sent(std::uint32_t sequence, std::uint64_t step) {
    stamps_ = true;
    sent_.try_emplace(sequence, step);
    while (sent_.size() > most_unacknowledged) {
        sent_.erase(sent_.begin());
    }
}

Prediction::Correction Prediction::reconcile(const AircraftSnapshot& server,
                                             std::uint32_t last_applied) {
    const AircraftState was = aircraft_.state();

    // Everything the server has already seen is done with.
    while (!held_.empty() && held_.front().sequence <= last_applied) {
        held_.pop_front();
    }
    began_.erase(began_.begin(), began_.upper_bound(last_applied));
    sent_.erase(sent_.begin(), sent_.upper_bound(last_applied));
    // The server's snapshot is an input too.
    if (!lost_) {
        if (const auto bad = first_not_finite(server)) {
            lost_ = Lost{"the server's snapshot's " + *bad, flying_step_};
        }
    }
    if (lost_) {
        return {};
    }

    // **The snapshot is the whole of what the replay starts from**: every
    // writable property - the controls, the actuators, the tanks - and the
    // engines, the server's own. So no held ReplayState is put back here, as
    // the motion's reconcile does (as_at_first_held): that would put this
    // client's own over the server's, and the first step held is kept, by
    // fly_held_again, as the server had it.
    aircraft_.restore(server);
    if (laws_ && !held_.empty() && held_.front().laws_before) {
        laws_->restore(*held_.front().laws_before);
    }

    // And forward again through everything it had not.
    Correction out;
    out.replayed = fly_held_again();

    out.moved_m = how_far_apart_m(was, aircraft_.state());
    out.snapped = out.moved_m > snap_beyond_m;
    return out;
}

bool Prediction::hear_engine_stopped(std::optional<int> engine) {
    // **Running again on the server** - flown again after a wreck - or
    // another named, and stopped here for its word: started again.
    if (stopped_for_the_server_ && stopped_for_the_server_ != engine) {
        aircraft_.restart_engine(*stopped_for_the_server_);
        stopped_for_the_server_.reset();
    }
    if (!engine || stopped_for_the_server_ == engine || !aircraft_.engine_running(*engine)) {
        return false;
    }
    aircraft_.fail_engine(*engine, false);
    stopped_for_the_server_ = engine;
    ++engines_stopped_;
    return true;
}

Prediction::Correction Prediction::reconcile(const Motion& server,
                                             std::uint32_t last_applied,
                                             std::size_t steps_into,
                                             std::uint64_t server_steps,
                                             std::optional<double> stovl_height_asked_ft,
                                             const Transition::Carried& stovl_carried,
                                             const std::optional<Controller::LawState>& stovl_law,
                                             const std::vector<double>& told) {
    return reconcile_placed(server, last_applied,
                            hear_clock(last_applied, steps_into, server_steps),
                            stovl_height_asked_ft, stovl_carried, stovl_law, told);
}

Prediction::Correction Prediction::reconcile_placed(const Motion& server,
                                                    std::uint32_t last_applied,
                                                    std::optional<std::uint64_t> placed_at,
                                                    std::optional<double> stovl_height_asked_ft,
                                                    const Transition::Carried& stovl_carried,
                                                    const std::optional<Controller::LawState>& stovl_law,
                                                    const std::vector<double>& told) {
    const AircraftState was = aircraft_.state();
    Correction out;
    out.at_step = placed_at;
    // **Placed by the difference the word was placed with**: the steps
    // flown from here on are flown under it (`compared_at`).
    if (placed_at) {
        const auto placed = std::find_if(
            placed_with_.rbegin(), placed_with_.rend(),
            [&](const std::pair<std::uint64_t, std::int64_t>& p) { return p.first == *placed_at; });
        anchor_ = placed != placed_with_.rend() ? std::optional<std::int64_t>(placed->second)
                                                : offsets_.value();
    }
    if (out.at_step) {
        while (!held_.empty() && held_.front().step < *out.at_step) {
            held_.pop_front();
        }
    } else {
        // Nothing to place it by: everything up to the input's end is taken
        // as done.
        while (!held_.empty() && held_.front().sequence <= last_applied) {
            held_.pop_front();
        }
    }
    // **Her own law at the step placed at**, before the word puts her
    // right: as the held step began, or as she is now where the word is
    // about the step to be flown next.
    if (laws_ && out.at_step) {
        if (!held_.empty() && held_.front().step == *out.at_step && held_.front().laws_before) {
            out.law_held_here = held_.front().laws_before->stovl.has_value();
        } else if (held_.empty() && *out.at_step == steps_) {
            out.law_held_here = laws_->transition() != nullptr;
        }
    }
    // Kept from `last_applied` on: a later word may say more of it.
    began_.erase(began_.begin(), began_.lower_bound(last_applied));
    sent_.erase(sent_.begin(), sent_.lower_bound(last_applied));
    // The server's word is an input too: its motion, and the STOVL law's
    // height asked, pitch integral and speed held where it carries them.
    if (!lost_) {
        if (const auto bad = first_not_finite(server)) {
            lost_ = Lost{"the server's word's " + *bad, flying_step_};
        } else if (stovl_height_asked_ft && !std::isfinite(*stovl_height_asked_ft)) {
            lost_ = Lost{"the server's word's stovl_height_asked_ft", flying_step_};
        } else if (stovl_carried.pitch_integral_deg &&
                   !std::isfinite(*stovl_carried.pitch_integral_deg)) {
            lost_ = Lost{"the server's word's stovl pitch_integral_deg", flying_step_};
        } else if (stovl_carried.speed_held &&
                   !std::isfinite(stovl_carried.speed_held->climb_limit_fpm)) {
            lost_ = Lost{"the server's word's stovl climb_limit_fpm", flying_step_};
        } else if (stovl_carried.speed_held &&
                   !std::isfinite(stovl_carried.speed_held->throttle_integral)) {
            lost_ = Lost{"the server's word's stovl throttle_integral", flying_step_};
        } else if (const auto odd = std::find_if(told.begin(), told.end(),
                                                 [](double v) { return !std::isfinite(v); });
                   odd != told.end()) {
            lost_ = Lost{"the server's word's told value " +
                             std::to_string(odd - told.begin()),
                         flying_step_};
        }
    }
    if (lost_) {
        return out;
    }
    aircraft_.set_motion(server);
    as_at_first_held();
    // What of her flight controls the server tells, on what was held.
    if (!told.empty()) {
        try {
            aircraft_.put_told(told);
        } catch (const std::invalid_argument& e) {
            lost_ = Lost{std::string("the server's word: ") + e.what(), flying_step_};
            return out;
        }
    }
    // The server's height asked, where a law flies her here too.
    if (laws_ && laws_->transition() && stovl_height_asked_ft) {
        Controller::PilotsLaws said = laws_->pilots_laws();
        said.stovl_height_ft = *stovl_height_asked_ft;
        said.stovl->carry(stovl_carried);
        laws_->restore(said);
    }
    if (laws_ && stovl_law && aircraft_.has_lift_system()) {
        laws_->take_law(*stovl_law);
        aircraft_.seat_lift_system(stovl_law->positions, stovl_law->commands);
        commanded_ = laws_->pilots_laws().applied;
        aircraft_.set_controls(*commanded_);
    }
    out.replayed = fly_held_again();
    out.moved_m = how_far_apart_m(was, aircraft_.state());
    out.snapped = out.moved_m > snap_beyond_m;
    return out;
}

void Prediction::fly(const Controls& controls, std::uint64_t step) {
    if (const auto bad = first_not_finite(controls)) {
        lost_ = Lost{"the input's " + *bad, step};
        return;
    }
    put(controls);
    // What a lift system's laws made of them, which is what JSBSim is given.
    if (laws_ && commanded_) {
        if (const auto bad = first_not_finite(*commanded_)) {
            lost_ = Lost{"the laws' commanded " + *bad, step};
            return;
        }
    }
    aircraft_.step();
    if (const auto bad = first_not_finite(aircraft_.motion())) {
        // Named by the numbers in her property tree gone with it, the first
        // few, which say where it went first better than the motion does.
        std::string what = "the motion's " + *bad;
        const auto numbers = aircraft_.not_finite_numbers(4);
        for (std::size_t i = 0; i < numbers.size(); ++i) {
            what += (i == 0 ? ", with " : ", ") + numbers[i];
        }
        lost_ = Lost{what, step};
    }
}

std::size_t Prediction::fly_held_again() {
    // **Each step held is kept as it was flown again**: what the motion does
    // not carry and the lift system's controller, as the step began, from
    // this replay - the server's word and the steps since - and no longer
    // from the pass that first flew it. Kept from the first pass, each word
    // put her controller back to whichever line of its own past that pass
    // had flown: an F-35B's transition law was put back, word after word, to
    // one of four such lines - its autopilot's engaging offset cycling
    // among four values the server's never had, and at one word its pitch
    // integral put back to a value its line had left 25 steps before
    // (PROJECT_STATUS.md, 2026-10-14).
    for (Applied& a : held_) {
        a.before = aircraft_.replay_state();
        if (laws_) {
            a.laws_before.emplace(laws_->pilots_laws());
        }
        a.commanded_before = commanded_;
        flying_step_ = a.step;
        // A wreck is held at the server's word (hear_wrecked), and a
        // prediction lost is flown no further (lost).
        if (!wrecked_ && !lost_) {
            fly(a.controls, a.step);
        }
    }
    return held_.size();
}

void Prediction::as_at_first_held() {
    // **As it was at the first step flown again**: the motion is the
    // server's at that step and the steps since are flown again from it, and
    // what the motion does not carry is put back with it (ReplayState). Left
    // as the newest step had it, an engine winding down was wound down again
    // by every replay: the Cessna's propeller, stopped on the server, took six
    // seconds to stop there and under two here, and for those seconds the
    // client was put right at every word by the drag it did not have
    // (PROJECT_STATUS.md, 2026-10-09). A speedbrake moving moved on the same
    // way.
    if (!held_.empty()) {
        aircraft_.set_replay_state(held_.front().before);
        // And the lift system's controller as it was then, and the
        // controls on her that a law made on the step is seeded from - put
        // on after the replay state, which runs her flight-control system
        // once on what she has.
        if (laws_ && held_.front().laws_before) {
            laws_->restore(*held_.front().laws_before);
        }
        if (laws_ && held_.front().commanded_before) {
            aircraft_.set_controls(*held_.front().commanded_before);
            commanded_ = held_.front().commanded_before;
        }
    }
}

std::optional<std::uint64_t> Prediction::hear_clock(std::uint32_t last_applied,
                                                    std::size_t steps_into,
                                                    std::uint64_t server_steps) {
    // **The clocks' difference this word implies**: where the server applied
    // `last_applied`, less where this client began it. An input never flown
    // here - sent before this prediction began - has no beginning, and says
    // nothing.
    // **Stamped where its client sent it** (`sent`), once a client stamps:
    // where it was flown from says nothing of when it left, and a sample not
    // stamped is not taken.
    const auto began = began_.find(last_applied);
    const auto sent = sent_.find(last_applied);
    if (last_applied != 0 && began != began_.end() && steps_into <= server_steps &&
        (!stamps_ || sent != sent_.end())) {
        const std::uint64_t from =
            stamps_ ? std::max(sent->second, began->second) : began->second;
        const std::int64_t difference = static_cast<std::int64_t>(server_steps - steps_into) -
                                        static_cast<std::int64_t>(from);
        ++samples_taken_;
        newest_sample_ = Sample{difference, static_cast<std::int64_t>(from - began->second),
                                static_cast<std::int64_t>(server_steps - steps_into) -
                                    static_cast<std::int64_t>(began->second)};
        offsets_.hear(difference);
    }
    // **And the step of this client's it places the word at**: the server's
    // step less the clocks' difference as now known.
    if (offsets_.empty()) {
        return std::nullopt;
    }
    const std::int64_t offset = *offsets_.value();
    const std::int64_t at = static_cast<std::int64_t>(server_steps) - offset;
    const auto placed = static_cast<std::uint64_t>(std::max<std::int64_t>(at, 0));
    placed_with_.emplace_back(placed, offset);
    while (placed_with_.size() > most_unacknowledged) {
        placed_with_.pop_front();
    }
    return placed;
}

std::optional<std::int64_t> Prediction::flown_under(std::uint64_t step) const {
    if (step >= steps_ || flown_under_.empty() || step < flown_under_.front().first) {
        return std::nullopt;
    }
    // The last run begun at or before it.
    const auto after = std::upper_bound(
        flown_under_.begin(), flown_under_.end(), step,
        [](std::uint64_t s, const std::pair<std::uint64_t, std::int64_t>& run) {
            return s < run.first;
        });
    return std::prev(after)->second;
}

std::optional<std::uint64_t> Prediction::compared_at(std::uint64_t server_steps) const {
    if (offsets_.empty()) {
        return std::nullopt;
    }
    const std::int64_t now = *offsets_.value();
    const auto server = static_cast<std::int64_t>(server_steps);
    // The difference as now known first, then every one a kept step was
    // flown under, newest first: a difference may move by many steps at
    // once - the least of the window rising with a client paced slow - and
    // a word about a step flown before is still placed by that step's.
    const auto maps = [&](std::int64_t d) -> std::optional<std::uint64_t> {
        const std::int64_t at = server - d;
        if (at < 0 || flown_under(static_cast<std::uint64_t>(at)) != d) {
            return std::nullopt;
        }
        return static_cast<std::uint64_t>(at);
    };
    if (const auto at = maps(now)) {
        return at;
    }
    for (auto run = flown_under_.rbegin(); run != flown_under_.rend(); ++run) {
        if (const auto at = maps(run->second)) {
            return at;
        }
    }
    return static_cast<std::uint64_t>(std::max<std::int64_t>(server - now, 0));
}

std::optional<double> Prediction::session_time_s() const {
    if (offsets_.empty()) {
        return std::nullopt;
    }
    const std::int64_t offset = *offsets_.value();
    return static_cast<double>(static_cast<std::int64_t>(flying_step_) + offset + 1) /
           static_cast<double>(steps_per_second);
}

std::size_t Prediction::adopt(const Motion& motion, std::uint64_t server_steps,
                              std::optional<double> flaps_at,
                              const std::optional<HeldUntil>& held,
                              const std::optional<ReplayState>& given) {
    if (!lost_) {
        if (const auto bad = first_not_finite(motion)) {
            lost_ = Lost{"the server's word's " + *bad, flying_step_};
        } else if (held) {
            if (const auto bad_held = first_not_finite(held->controls)) {
                lost_ = Lost{"the server's held " + *bad_held, flying_step_};
            }
        }
    }
    if (lost_) {
        return 0;
    }
    if (held) {
        held_until_after(*held);
    }
    // Her engines and flight controls as given, or the prediction lost: one
    // of another model is no start for her.
    const auto put_given = [&] {
        if (!given) {
            return true;
        }
        try {
            aircraft_.set_replay_state(*given);
        } catch (const std::invalid_argument& e) {
            lost_ = Lost{std::string("the server's given state: ") + e.what(), flying_step_};
            return false;
        }
        // And her accelerations her motion's, not the aircraft left's.
        (void)aircraft_.settle_accelerations();
        return true;
    };
    if (offsets_.empty()) {
        held_.clear();
        aircraft_.set_motion(motion);
        if (!put_given()) {
            return 0;
        }
        // Her flaps are in what was given, at its step.
        if (flaps_at && !given) {
            aircraft_.put_flaps_at(*flaps_at);
        }
        return 0;
    }
    const std::int64_t offset = *offsets_.value();
    const std::int64_t at = static_cast<std::int64_t>(server_steps) - offset;
    anchor_ = offset;
    while (!held_.empty() && static_cast<std::int64_t>(held_.front().step) < at) {
        held_.pop_front();
    }
    aircraft_.set_motion(motion);
    as_at_first_held();
    // After what was held is put back - the aircraft left behind's engines,
    // flight controls and flaps.
    if (!put_given()) {
        return 0;
    }
    if (flaps_at && !given) {
        aircraft_.put_flaps_at(*flaps_at);
    }
    return fly_held_again();
}

} // namespace glideslope::sim
