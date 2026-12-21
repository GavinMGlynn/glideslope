#pragma once

// **Her STOVL law's state as the wire carries it** (`LAW_STATE`,
// net::LawState) and as the simulation holds it (sim::Controller::LawState),
// each made from the other: the server says it to a client it gives an
// aircraft whose law flies her, and the client's prediction is put there
// (sim::Prediction::reconcile). Shared by the server and both clients so
// that the three cannot carry it differently.

#include "net/state.hpp"
#include "sim/catalogue.hpp"
#include "sim/controller.hpp"
#include "sim/fixed_step.hpp"
#include "sim/transition.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <vector>

namespace glideslope::frontend {

// **How far a plain join's own count and the server's may differ and hers
// be flown**: the server's ping is one sample a second with each end's loop
// in it - 7 steps long on a Windows runner - and some.
inline constexpr long long plain_agree_steps = 12;

// **Whether a join asking for no levers flies the server's count** - what
// it owed at the word she begins on and her round trip (since protocol 42)
// - rather than her own: her inputs since the input the word says applied,
// `own`. Hers, where the server owed nothing and the two agree within
// `plain_agree_steps`: begun on her first word, hers is her round trip
// exactly. The server's otherwise: begun seconds late beside a loaded
// machine the two differ by hundreds, and where it owed steps hers cannot
// know them (docs/status/
// 2026-12-21-a-plain-predict-join-counts-what-the-server-owes-at-her-word.md).
// **Hers, too, before the server has measured her round trip**
// (`net::no_round_trip`): it pings once a second, and a release build begun
// on her first word, 0.3 s in, had none - her own count is then all there
// is, and it was counted by neither rule and said by neither (CI, 2026-12-21).
inline bool plain_join_counts_the_servers(std::size_t own, std::uint16_t owed,
                                          std::uint16_t round_trip) {
    if (round_trip == net::no_round_trip) {
        return false;
    }
    const long long server = static_cast<long long>(owed) + static_cast<long long>(round_trip);
    const long long apart = static_cast<long long>(own) - server;
    return owed > 0 || apart > plain_agree_steps || -apart > plain_agree_steps;
}

static_assert(net::most_told == sim::most_told, "the wire tells what a catalogue may name");

// The controls the law last gave her that the wire carries, in its order.
inline std::array<double*, 9> told_controls(sim::Controls& c) {
    return {&c.elevator, &c.aileron,    &c.rudder,    &c.throttle, &c.flaps,
            &c.gear,     &c.pitch_trim, &c.roll_trim, &c.yaw_trim};
}
inline std::array<double*, 7> told_lift(sim::LiftSystem& l) {
    return {&l.stovl, &l.nozzle_deg, &l.fan_deg, &l.fan, &l.roll_post, &l.nozzle_yaw, &l.split};
}

// **What of her law every word carries** (sim::Transition::Carried), put in
// the own motion and taken out of it: both of its parts or neither.
inline void say_carried(const sim::Transition::Carried& carried, net::OwnMotion& out) {
    if (!carried.pitch_integral_deg || !carried.speed_held) {
        return;
    }
    out.stovl_pitch_integral_deg = static_cast<float>(*carried.pitch_integral_deg);
    out.stovl_speed_held = {carried.speed_held->holding, carried.speed_held->early,
                            static_cast<float>(carried.speed_held->climb_limit_fpm),
                            static_cast<float>(carried.speed_held->throttle_integral)};
}
inline sim::Transition::Carried carried_told(const net::OwnMotion& m) {
    sim::Transition::Carried out;
    out.pitch_integral_deg = net::stovl_pitch_integral(m);
    if (out.pitch_integral_deg) {
        const net::OwnMotion::SpeedHeld& held = m.stovl_speed_held;
        out.speed_held = {held.holding, held.early, static_cast<double>(held.climb_limit_fpm),
                          static_cast<double>(held.throttle_integral)};
    }
    return out;
}

// **What of her flight controls every word tells** (sim::Aircraft::told),
// as the wire carries it and as a prediction takes it.
inline std::vector<float> told_said(const std::vector<double>& told) {
    std::vector<float> out;
    out.reserve(told.size());
    for (const double v : told) out.push_back(static_cast<float>(v));
    return out;
}
inline std::vector<double> told_heard(const net::OwnMotion& m) {
    return {m.told.begin(), m.told.end()};
}

inline net::LawState law_said(const sim::Controller::LawState& s, std::uint8_t aircraft,
                              double simulation_time_s, std::uint32_t last_input_applied,
                              const net::OwnMotion& motion) {
    net::LawState out;
    out.aircraft = aircraft;
    out.simulation_time_s = simulation_time_s;
    out.last_input_applied = last_input_applied;
    out.motion = motion;
    const sim::Transition::State& t = s.law;
    out.stage = static_cast<std::uint8_t>(t.stage);
    out.autopilot = t.autopilot;
    out.last_asked_hover = t.last_asked_hover;
    out.height_asked_ft = s.height_asked_ft;
    out.heading_deg = t.heading_deg;
    out.bank_held_deg = t.bank_held_deg;
    out.hover_base_ft = t.hover_base_ft;
    out.speed_asked_kt = t.speed_asked_kt;
    out.pitch_from_deg = t.pitch_from_deg;
    out.speed_from_kt = t.speed_from_kt;
    out.back_pitch_from_deg = t.back_pitch_from_deg;
    out.throttle_integral = t.throttle_integral;
    out.angle_integral_deg = t.angle_integral_deg;
    out.elevator_integral = t.elevator_integral;
    out.fan_integral = t.fan_integral;
    out.post_integral = t.post_integral;
    out.pitch_integral_deg = t.pitch_integral_deg;
    if (t.autopilot_carries) {
        out.autopilot_carries.numbers = t.autopilot_carries->numbers;
        out.autopilot_carries.flags = t.autopilot_carries->flags;
    }
    out.lever_at_selection = s.lever_at_selection;
    out.selector_at_take_back = s.selector_at_take_back;
    out.selected_at_take_back = s.selector_at_take_back && s.selected_at_take_back;
    sim::Controls controls = t.last.controls;
    const auto c = told_controls(controls);
    for (std::size_t i = 0; i < c.size(); ++i) out.controls[i] = *c[i];
    sim::LiftSystem lift = t.last.lift;
    const auto l = told_lift(lift);
    for (std::size_t i = 0; i < l.size(); ++i) out.lift[i] = *l[i];
    out.positions = {s.positions.conversion, s.positions.nozzle_deg, s.positions.fan_deg};
    if (t.hover) {
        net::LawState::Hovering h;
        h.standing_ft = t.hover->standing_ft;
        h.heading_deg = t.hover->heading_deg;
        h.latitude_deg = t.hover->latitude_deg;
        h.longitude_deg = t.hover->longitude_deg;
        h.throttle_integral = t.hover->throttle_integral;
        h.fan_integral = t.hover->fan_integral;
        h.post_integral = t.hover->post_integral;
        h.translating = t.hover->translating;
        out.hover = h;
    }
    return out;
}

// **The law as told, for the simulation**: the controls the wire does not
// carry are left at a model's defaults, and the commands are the law's last.
inline sim::Controller::LawState law_heard(const net::LawState& m) {
    sim::Controller::LawState s;
    sim::Transition::State& t = s.law;
    t.stage = static_cast<sim::Transition::Stage>(m.stage);
    t.autopilot = m.autopilot;
    t.last_asked_hover = m.last_asked_hover;
    s.height_asked_ft = m.height_asked_ft;
    t.heading_deg = m.heading_deg;
    t.bank_held_deg = m.bank_held_deg;
    t.hover_base_ft = m.hover_base_ft;
    t.speed_asked_kt = m.speed_asked_kt;
    t.pitch_from_deg = m.pitch_from_deg;
    t.speed_from_kt = m.speed_from_kt;
    t.back_pitch_from_deg = m.back_pitch_from_deg;
    t.throttle_integral = m.throttle_integral;
    t.angle_integral_deg = m.angle_integral_deg;
    t.elevator_integral = m.elevator_integral;
    t.fan_integral = m.fan_integral;
    t.post_integral = m.post_integral;
    t.pitch_integral_deg = m.pitch_integral_deg;
    if (m.autopilot) {
        t.autopilot_carries = sim::Autopilot::Carried{m.autopilot_carries.numbers,
                                                      m.autopilot_carries.flags};
    }
    s.lever_at_selection = m.lever_at_selection;
    s.selector_at_take_back = m.selector_at_take_back;
    s.selected_at_take_back = m.selected_at_take_back;
    const auto c = told_controls(t.last.controls);
    for (std::size_t i = 0; i < c.size(); ++i) *c[i] = m.controls[i];
    const auto l = told_lift(t.last.lift);
    for (std::size_t i = 0; i < l.size(); ++i) *l[i] = m.lift[i];
    s.commands = t.last.lift;
    s.positions = {m.positions[0], m.positions[1], m.positions[2]};
    if (m.hover) {
        sim::Hover::State h;
        h.standing_ft = m.hover->standing_ft;
        h.heading_deg = m.hover->heading_deg;
        h.latitude_deg = m.hover->latitude_deg;
        h.longitude_deg = m.hover->longitude_deg;
        h.throttle_integral = m.hover->throttle_integral;
        h.fan_integral = m.hover->fan_integral;
        h.post_integral = m.hover->post_integral;
        h.translating = m.hover->translating;
        h.last = t.last;
        t.hover = h;
    }
    return s;
}

// **The steps a prediction begun on a law told flies to reach its present**
// (glideslope_cli's `start`): from where the server's last applied input
// began here, `began_step`, as far into it as the server had flown,
// `steps_into`, to `now_step` - never fewer than none nor more than `most`,
// the steps a client keeps. **Nothing when the count is saturated**: the
// wire carries it in two bytes, and 65,535 says only that it is at least
// that - counted from an input from before the AI had flown her 546 s, a
// prediction caught up from it flew up to `most` steps more than the server
// had (the review of #502).
//
// **Less what the server let slip while it flew them**, `slipped_into`
// (net::OwnMotion::slipped_into_input, since protocol 41): steps that came
// due on its clock and were never flown, which a client's clock, counting
// from her initiation, counts as flown. Joining under her law with a giving
// held 600 steps, 180 of them let slip, both clients flew 179 and 180 steps
// too many (docs/status/
// 2026-12-20-the-server-says-what-it-let-slip-and-a-join-counts-it.md). A
// count that is not a join's passes 0: its start is an input this client
// sent on a clock paced by the server's words, which is not this count's
// clock, and nothing has measured it. Nothing when it is saturated, as the
// steps.
inline std::optional<long long> steps_owed_on_law(long long now_step, long long began_step,
                                                  std::uint16_t steps_into,
                                                  std::uint16_t slipped_into, long long most) {
    if (steps_into == std::numeric_limits<std::uint16_t>::max() ||
        slipped_into == std::numeric_limits<std::uint16_t>::max()) {
        return std::nullopt;
    }
    return std::clamp(now_step - (began_step + static_cast<long long>(steps_into) +
                                  static_cast<long long>(slipped_into)),
                      0LL, most);
}

// **The steps a prediction begun on her levers flies at a join** (glideslope_cli's
// `start`): the round trip her asking for them (`WATCH`) took, from
// `asked_step` to `read_step` when the word she begins on was read - after
// the server's giving of her aircraft, however long that took and whether it
// caught it up or let it slip - and `asked_due_on`, where that word says the
// asking was read on the server's clock (net::Watched::asked_due_on, since
// protocol 40): the step an input read with it was due at, less what the
// server let slip since, less the word's own step. An input sent now is
// read a round trip after the asking was, so it is due that round trip on
// from the asking's step, whatever the word's step is: a server behind real
// time sends a word that many steps short of what it owes and catches them
// up after, and one that let steps slip after reading the asking flies none
// of them. Counted from the word's step alone, beside 40 busy loops, her
// first words were placed -8 to 382 steps off (docs/status/
// 2026-12-18-a-joins-steps-owed-counted-beside-a-loaded-server.md). A client
// told no `asked_due_on` passes 0. Never fewer than none nor more than `most`.
inline long long steps_owed_on_levers(long long asked_step, long long read_step,
                                      long long asked_due_on, long long most) {
    return std::clamp(read_step - asked_step + asked_due_on, 0LL, most);
}

// **The pace of the server's clock while the window built her flight**: the
// server's steps from the newest word read at joining, `joined_steps` read
// at `joined_s`, to the word she is begun on, `word_steps` read at `word_s`,
// over this client's steps between - at most 1, and 1 where the two are read
// less than a second apart. A round trip on this client's clock is that many
// of the server's steps: a server run at 0.6 of real time (`--test-pace`)
// flies 600 in this client's 1,000, and counted as 1,000 a join 8.3 s away
// flew 400 too many and was put right 189 m (run 50627786682). **Never above
// 1**: a server behind real time at joining catches its steps up after, and
// the step an input is due at runs at the wall's pace all the same
// (net::HeldInputs), which `asked_due_on` already counts from. One that lets
// steps slip runs slow, and is counted so. **Not counted**: one that falls
// behind during her building without letting steps slip is read as slow, by
// up to the quarter-second it may owe (30 steps). glideslope_cli's join
// (JoinLeversCount) counts at a pace measured over the asking's own span
// (join_pace_over_asking); this window's is measured over the words read, a
// span that is not the asking's (a tail: docs/status/
// 2026-12-21-glideslope-cli-counts-a-joins-round-trip-at-the-servers-pace.md).
inline double join_pace(long long joined_steps, double joined_s, long long word_steps,
                        double word_s) {
    const double apart_s = word_s - joined_s;
    if (!(apart_s >= 1.0)) {
        return 1.0;
    }
    const double pace = static_cast<double>(word_steps - joined_steps) /
                        (apart_s * static_cast<double>(sim::steps_per_second));
    return std::clamp(pace, 0.0, 1.0);
}

// **The pace of the server's clock over the asking's own span**
// (glideslope_cli's join): the server's steps the word says it flew from
// reading her asking to sending the word are `-asked_due_on`, over the wall
// steps from sending the asking to reading the word (`trip`) less the first
// answer's round trip (`first_trip`), which the server did not fly
// between. It is the same trip the count uses, so the count's two large
// numbers (the trip in the server's steps, and what the word says it flew)
// cancel to the round trip's own steps, not to an error in a pace measured
// over some other span: 1% of pace was ten steps of placing at an 8 s hold,
// and -18 to -168 on a loaded machine and CI. At most 1, and 1 where the
// span is under a second or the word says none flown.
inline double join_pace_over_asking(long long asked_due_on, long long trip,
                                    long long first_trip) {
    const long long span = trip - first_trip;
    if (span < sim::steps_per_second || asked_due_on >= 0) {
        return 1.0;
    }
    return std::clamp(static_cast<double>(-asked_due_on) / static_cast<double>(span), 0.0, 1.0);
}

// **The steps owed on her levers, counted from the word she is begun on**
// (the window's join, Online::hear): the round trip from the asking that
// word answers, sent at `asked_s`, to its reading at `read_s`, in the
// server's steps at `pace` (join_pace), and where it says the server read
// the asking (`asked_due_on`) - steps_owed_on_levers on the server's clock.
inline long long steps_owed_from_word(double asked_s, double read_s, long long asked_due_on,
                                      double pace, long long most) {
    const auto trip = static_cast<long long>(
        std::llround((read_s - asked_s) * pace * static_cast<double>(sim::steps_per_second)));
    return steps_owed_on_levers(0, trip, asked_due_on, most);
}

// **The step an answer's asking was sent at**, by the number the answer
// carries (net::Watched::asking, since protocol 38), from `asked`, each
// asking's step by its number: not the newest asking sent. A client asks
// again each second while unanswered, and an older asking answered more
// than a second late, counted from the newest, was up to 120 steps short.
// **An answer carrying 0 - unnumbered, as a client of its own that rode
// along unnumbered left it - or a number not sent counts from the newest
// asking sent**, the count before protocol 38, rather than none: nothing at
// all, the round trip went uncounted. Nothing only when nothing was asked.
inline std::optional<long long> asked_step_answered(const std::map<std::uint16_t, long long>& asked,
                                                    std::uint16_t answered) {
    if (asked.empty()) {
        return std::nullopt;
    }
    const auto found = answered == 0 ? asked.end() : asked.find(answered);
    if (found == asked.end()) {
        return asked.rbegin()->second;
    }
    return found->second;
}

// **The window's join on a word: whether it says her levers, and when the
// asking it answers was sent** (Online::join), `watched` the word's watched
// controls, `mine` her number, `asked` each asking of this join's by its
// number and when it was sent. Her levers only from her own watched
// controls answering **an asking this join sent**: an answer carrying 0 or
// a number this join did not send (one of a join before, or from before
// the server took this join's first) is nothing, and the window waits for
// a numbered one - it asks again each second until one comes. Counted from
// the newest asking sent, such an answer, read just after an asking, was a
// round trip of 1 step instead of about 24. glideslope_cli keeps the
// newest-asking count for those (asked_step_answered), its own rule; this
// is the window's.
inline std::optional<double> join_levers_asked_s(const std::optional<net::Watched>& watched,
                                                 std::uint8_t mine,
                                                 const std::map<std::uint16_t, double>& asked) {
    if (!watched || watched->aircraft != mine || watched->asking == 0) {
        return std::nullopt;
    }
    const auto found = asked.find(watched->asking);
    if (found == asked.end()) {
        return std::nullopt;
    }
    return found->second;
}

// **The pace for the word read now at `now_step`**, answering asking
// `answering` of `asked` (asked_step_answered, so one answering a number not
// sent counts from the newest): join_pace_over_asking over that asking's own
// trip. 1 where nothing was asked.
inline double join_pace_answered(const std::map<std::uint16_t, long long>& asked,
                                 std::uint16_t answering, long long now_step,
                                 long long asked_due_on, long long first_trip) {
    const auto from = asked_step_answered(asked, answering);
    if (!from) {
        return 1.0;
    }
    return join_pace_over_asking(asked_due_on, now_step - *from, first_trip);
}

// **A join's count on her levers, made again from every word read until
// she begins** (glideslope_cli): each word from its own asking - the one its
// watched controls answer (net::Watched::asking), looked up in `asked` -
// and its own `asked_due_on`. Counted only from words answering the asking
// her levers first answered, a client that asked again (once a second,
// through a relay slower than that) kept the count of an older word when
// the words came to answer the newer asking, and began on a later word
// with it: the count that placed her -96 steps off when the words stopped
// saying it (docs/status/
// 2026-12-18-a-joins-steps-owed-counted-beside-a-loaded-server.md).
// **In the server's steps, at its pace** (join_pace; 1 where none is
// given), as the window's join counts them: a `--test-pace` server flies
// 0.6 of the steps in the round trip, and counted on the wall's a join
// flew the rest on too many.
class JoinLeversCount {
public:
    // A word saying her levers, answering asking `answering`, read at
    // `read_step` on the clock `asked` is on, the server flying `pace` of
    // that clock's steps. A word answering an asking not sent counts from
    // the newest (asked_step_answered).
    void word(const std::map<std::uint16_t, long long>& asked, std::uint16_t answering,
              long long read_step, long long asked_due_on, long long most, double pace = 1.0) {
        const auto from = asked_step_answered(asked, answering);
        if (!from) {
            return;
        }
        trip_ = static_cast<long long>(std::llround(static_cast<double>(read_step - *from) * pace));
        asked_due_on_ = asked_due_on;
        owed_ = steps_owed_on_levers(0, trip_, asked_due_on, most);
    }
    // The steps owed by the newest word's count, if any word has counted.
    std::optional<long long> owed() const { return owed_; }
    // Its round trip and the word's `asked_due_on`, as said.
    long long trip() const { return trip_; }
    long long asked_due_on() const { return asked_due_on_; }
    void reset() { *this = JoinLeversCount{}; }

private:
    std::optional<long long> owed_;
    long long trip_ = 0;
    long long asked_due_on_ = 0;
};

} // namespace glideslope::frontend
