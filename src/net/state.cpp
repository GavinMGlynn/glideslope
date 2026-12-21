#include "net/state.hpp"

#include "net/inputs.hpp"
#include "net/inside.hpp"
#include "net/protocol.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace glideslope::net {
namespace {

bool a_number(double v) {
    return std::isfinite(v);
}

bool a_number(float v) {
    return std::isfinite(v);
}

// A height asked that is one: a number, nought or more, or exactly
// `no_stovl_law`.
bool a_height_asked(float v) {
    return a_number(v) && (v >= 0.0F || v == no_stovl_law);
}

// A pitch integral that is one: a number, and none without a law.
bool a_pitch_integral(const OwnMotion& m) {
    return !m.stovl_pitch_integral_deg ||
           (a_number(*m.stovl_pitch_integral_deg) && m.stovl_height_asked_ft != no_stovl_law);
}

// Whether every bit of a float is nought, as none is written.
bool every_bit_nought(float v) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &v, sizeof bits);
    return bits == 0;
}

// A speed held that is one: numbers, and nothing of one without the pitch
// integral it is told with.
bool a_speed_held(const OwnMotion& m) {
    const OwnMotion::SpeedHeld& h = m.stovl_speed_held;
    if (!m.stovl_pitch_integral_deg) {
        return !h.holding && !h.early && every_bit_nought(h.climb_limit_fpm) &&
               every_bit_nought(h.throttle_integral);
    }
    return a_number(h.climb_limit_fpm) && a_number(h.throttle_integral);
}

// **An own motion that is one**: every number a number, the height asked
// one, a pitch integral only with a law, and a speed held only with that.
bool own_motion_is_one(const OwnMotion& m) {
    bool numbers = a_number(m.x_m) && a_number(m.y_m) && a_number(m.z_m);
    for (const float v : m.attitude) numbers = numbers && a_number(v);
    for (const float v : m.uvw_mps) numbers = numbers && a_number(v);
    for (const float v : m.pqr_radps) numbers = numbers && a_number(v);
    for (const float v : m.told) numbers = numbers && a_number(v);
    return numbers && m.told.size() <= most_told && a_height_asked(m.stovl_height_asked_ft) &&
           a_pitch_integral(m) && a_speed_held(m);
}

// A client's own motion as a state update carries it (and `LAW_STATE`).
void write_own_motion(Writer& w, const OwnMotion& m) {
    w.f64(m.x_m);
    w.f64(m.y_m);
    w.f64(m.z_m);
    for (const float v : m.attitude) {
        w.f32(v);
    }
    for (const float v : m.uvw_mps) {
        w.f32(v);
    }
    for (const float v : m.pqr_radps) {
        w.f32(v);
    }
    w.u16(m.steps_into_input);
    w.u16(m.slipped_into_input);
    w.f32(m.stovl_height_asked_ft);
    // Its flag, and the value - nought when there is none, so that what
    // is read writes back to the same bytes.
    w.u8(m.stovl_pitch_integral_deg ? 1 : 0);
    w.f32(m.stovl_pitch_integral_deg.value_or(0.0F));
    const OwnMotion::SpeedHeld& held = m.stovl_speed_held;
    w.u8(static_cast<std::uint8_t>((held.holding ? 1 : 0) | (held.early ? 2 : 0)));
    w.f32(held.climb_limit_fpm);
    w.f32(held.throttle_integral);
    // The told values' count, and every slot - nought past the count, so
    // that what is read writes back to the same bytes.
    w.u8(static_cast<std::uint8_t>(m.told.size()));
    for (std::size_t i = 0; i < most_told; ++i) {
        w.f32(i < m.told.size() ? m.told[i] : 0.0F);
    }
}

bool read_own_motion(Reader& r, OwnMotion& m) {
    m.x_m = r.f64();
    m.y_m = r.f64();
    m.z_m = r.f64();
    for (float& v : m.attitude) {
        v = r.f32();
    }
    for (float& v : m.uvw_mps) {
        v = r.f32();
    }
    for (float& v : m.pqr_radps) {
        v = r.f32();
    }
    m.steps_into_input = r.u16();
    m.slipped_into_input = r.u16();
    m.stovl_height_asked_ft = r.f32();
    const std::uint8_t has_integral = r.u8();
    const float integral = r.f32();
    const std::uint8_t held = r.u8();
    m.stovl_speed_held.climb_limit_fpm = r.f32();
    m.stovl_speed_held.throttle_integral = r.f32();
    const std::uint8_t told = r.u8();
    std::array<float, most_told> slots{};
    for (float& v : slots) {
        v = r.f32();
    }
    if (!r.ok() || has_integral > 1 || held > 3 || told > most_told) {
        return false;
    }
    // None past the count is written as nought, every bit of it.
    for (std::size_t i = told; i < most_told; ++i) {
        if (!every_bit_nought(slots[i])) {
            return false;
        }
    }
    m.told.assign(slots.begin(), slots.begin() + told);
    m.stovl_speed_held.holding = (held & 1U) != 0;
    m.stovl_speed_held.early = (held & 2U) != 0;
    if (has_integral == 1) {
        m.stovl_pitch_integral_deg = integral;
    } else if (!every_bit_nought(integral)) {
        // None is written as nought, every bit of it.
        return false;
    }
    return own_motion_is_one(m);
}

// **Her levers, every one a number**: quantising a NaN is undefined
// (`std::lround`), so one is refused before it is written, in a `WATCH`'s
// and a given state's alike; an infinity too, as everywhere else.
bool levers_are_numbers(const Watched& c) {
    for (const double v : {c.aileron, c.elevator, c.rudder, c.throttle, c.flaps, c.pitch_trim,
                           c.roll_trim, c.yaw_trim, c.mixture, c.propeller, c.flaps_at}) {
        if (!a_number(v)) return false;
    }
    for (const std::optional<double>& v : {c.gear, c.speedbrake, c.held_trim}) {
        if (v && !a_number(*v)) return false;
    }
    return true;
}

// **Her levers, after the aircraft's number** (`WATCH`'s, and since
// protocol 29 a given state's): ten controls, the held trim, the mixture and
// propeller levers, and where her flaps are, each a 16-bit fraction.
void write_levers(Writer& w, const Watched& c) {
    for (const double v : {c.aileron, c.elevator, c.rudder, c.throttle, c.flaps}) {
        w.u16(static_cast<std::uint16_t>(quantise(v)));
    }
    w.u16(static_cast<std::uint16_t>(c.gear ? quantise(*c.gear) : gear_fixed));
    w.u16(static_cast<std::uint16_t>(c.speedbrake ? quantise(*c.speedbrake)
                                                  : no_speedbrakes));
    for (const double v : {c.pitch_trim, c.roll_trim, c.yaw_trim}) {
        w.u16(static_cast<std::uint16_t>(quantise(v)));
    }
    w.u16(static_cast<std::uint16_t>(c.held_trim ? quantise(*c.held_trim) : no_held_trim));
    for (const double v : {c.mixture, c.propeller, c.flaps_at}) {
        w.u16(static_cast<std::uint16_t>(quantise(v)));
    }
}

// Read into `c`, all but its number; false where they are not levers.
bool read_levers(Reader& r, Watched& c) {
    // The value that means "fixed" is not a control: nothing writes it
    // for one, and a control read from it would lie outside -1 to 1.
    bool controls = true;
    for (double* v : {&c.aileron, &c.elevator, &c.rudder, &c.throttle, &c.flaps}) {
        const auto wire = static_cast<std::int16_t>(r.u16());
        controls = controls && wire != gear_fixed;
        *v = unquantise(wire);
    }
    if (!controls) {
        return false;
    }
    const auto gear = static_cast<std::int16_t>(r.u16());
    const auto speedbrake = static_cast<std::int16_t>(r.u16());
    // The pitch, roll and yaw trim, last (since version 0F): controls,
    // never "fixed".
    for (double* v : {&c.pitch_trim, &c.roll_trim, &c.yaw_trim}) {
        const auto wire = static_cast<std::int16_t>(r.u16());
        if (!r.ok() || wire == gear_fixed) {
            return false;
        }
        *v = unquantise(wire);
    }
    // The held trim, after them (since version 0F), or none.
    const auto held_trim = static_cast<std::int16_t>(r.u16());
    c.held_trim.reset();
    if (held_trim != no_held_trim) {
        c.held_trim = unquantise(held_trim);
    }
    // The mixture and propeller levers (since 0F), and where her flaps
    // are, last (since 19): never "fixed".
    for (double* v : {&c.mixture, &c.propeller, &c.flaps_at}) {
        const auto wire = static_cast<std::int16_t>(r.u16());
        if (!r.ok() || wire == gear_fixed) {
            return false;
        }
        *v = unquantise(wire);
    }
    c.gear.reset();
    c.speedbrake.reset();
    if (gear != gear_fixed) {
        c.gear = unquantise(gear);
    }
    if (speedbrake != no_speedbrakes) {
        c.speedbrake = unquantise(speedbrake);
    }
    return r.ok();
}

} // namespace

std::optional<std::size_t> carried_surface(std::string_view property) {
    for (std::size_t i = 0; i < carried_surfaces; ++i) {
        if (carried_surface_properties[i] == property) {
            return i;
        }
    }
    return std::nullopt;
}

std::int8_t surface_on_the_wire(double rad) {
    constexpr double half_degrees_per_rad = 360.0 / 3.14159265358979323846;
    if (!std::isfinite(rad)) {
        return 0;
    }
    return static_cast<std::int8_t>(
        std::clamp(std::lround(rad * half_degrees_per_rad), -128L, 127L));
}

double surface_off_the_wire(std::int8_t half_degrees) {
    constexpr double rad_per_half_degree = 3.14159265358979323846 / 360.0;
    return static_cast<double>(half_degrees) * rad_per_half_degree;
}

std::array<std::int8_t, carried_surfaces> surfaces_on_the_wire(
    const std::function<std::optional<double>(const std::string& property)>& deflection) {
    std::array<std::int8_t, carried_surfaces> out{};
    for (std::size_t i = 0; i < carried_surfaces; ++i) {
        out[i] = surface_on_the_wire(
            deflection(std::string(carried_surface_properties[i])).value_or(0.0));
    }
    return out;
}

std::int16_t velocity_on_the_wire(float mps) {
    return static_cast<std::int16_t>(std::clamp(
        std::lround(static_cast<double>(mps) * velocity_steps_per_mps), -32768L, 32767L));
}

std::uint16_t steps_owed_said(std::int64_t owed) {
    return static_cast<std::uint16_t>(std::clamp<std::int64_t>(owed, 0, 65535));
}

std::uint16_t round_trip_said(double ping_s, double steps_per_second) {
    if (!(ping_s >= 0.0)) {
        return no_round_trip;
    }
    const double steps = std::round(ping_s * steps_per_second);
    return steps >= static_cast<double>(no_round_trip - 1)
               ? static_cast<std::uint16_t>(no_round_trip - 1)
               : static_cast<std::uint16_t>(steps);
}

std::size_t state_bytes(std::size_t count, bool with_yours, bool with_watched) {
    // The flags that say whether this client's motion follows, and the
    // watched aircraft's controls, are always there.
    return state_header_bytes + count * state_per_aircraft_bytes +
           (with_yours ? own_motion_bytes : 1) + (with_watched ? watched_bytes : 1);
}

std::optional<std::vector<std::uint8_t>> write_state(const StatePacket& state) {
    if (state.aircraft.size() > most_aircraft_in_a_state) {
        return std::nullopt;
    }
    // **A number that is not one is refused here rather than on the wire.**
    // Writing a NaN would put it where the reader has to catch it, and a
    // caller that has one has a bug worth failing on.
    if (!a_number(state.simulation_time_s)) {
        return std::nullopt;
    }
    for (const AircraftState& a : state.aircraft) {
        if (!a_number(a.x_m) || !a_number(a.y_m) || !a_number(a.z_m) ||
            !a_number(a.vx_mps) || !a_number(a.vy_mps) || !a_number(a.vz_mps) ||
            !a_number(a.heading_deg) || !a_number(a.pitch_deg) ||
            !a_number(a.roll_deg)) {
            return std::nullopt;
        }
        if (!known_controller(static_cast<std::uint8_t>(a.controller)) ||
            !known_condition(static_cast<std::uint8_t>(a.condition)) ||
            (a.condition == Condition::engine_stopped) != (a.stopped_engine != no_engine)) {
            return std::nullopt;
        }
    }
    if (state.yours && !own_motion_is_one(*state.yours)) {
        return std::nullopt;
    }
    if (state.watched && !levers_are_numbers(*state.watched)) {
        return std::nullopt;
    }

    Writer w;
    w.u8(static_cast<std::uint8_t>(Inside::state));
    w.f64(state.simulation_time_s);
    w.u32(state.last_input_applied);
    w.u16(state.steps_owed);
    w.u16(state.round_trip_steps);
    w.u8(state.your_aircraft);
    w.u8(static_cast<std::uint8_t>(state.aircraft.size()));
    for (const AircraftState& a : state.aircraft) {
        w.u8(a.index);
        w.u8(static_cast<std::uint8_t>(a.controller));
        w.u8(static_cast<std::uint8_t>(a.condition));
        w.u8(a.stopped_engine);
        w.f64(a.x_m);
        w.f64(a.y_m);
        w.f64(a.z_m);
        for (const float v : {a.vx_mps, a.vy_mps, a.vz_mps}) {
            w.u16(static_cast<std::uint16_t>(velocity_on_the_wire(v)));
        }
        w.f32(a.heading_deg);
        w.f32(a.pitch_deg);
        w.f32(a.roll_deg);
        for (const std::int8_t v : a.surfaces) {
            w.u8(static_cast<std::uint8_t>(v));
        }
    }
    w.u8(state.yours ? 1 : 0);
    if (state.yours) {
        write_own_motion(w, *state.yours);
    }
    w.u8(state.watched ? 1 : 0);
    if (state.watched) {
        w.u8(state.watched->aircraft);
        write_levers(w, *state.watched);
        w.u16(state.watched->asking);
        w.u16(static_cast<std::uint16_t>(state.watched->asked_due_on));
    }
    return w.take();
}

bool known_condition(std::uint8_t value) {
    return value == static_cast<std::uint8_t>(Condition::flying) ||
           value == static_cast<std::uint8_t>(Condition::wrecked) ||
           value == static_cast<std::uint8_t>(Condition::engine_stopped);
}

namespace {

// The flags byte: which of the optional parts follow, and the two flags.
constexpr std::uint8_t flag_autopilot = 0x01;
constexpr std::uint8_t flag_asked = 0x02;
constexpr std::uint8_t flag_asked_hover = 0x04;
constexpr std::uint8_t flag_lever = 0x08;
constexpr std::uint8_t flag_hover = 0x10;
constexpr std::uint8_t flag_translating = 0x20;
constexpr std::uint8_t flag_selector = 0x40;
constexpr std::uint8_t flag_selected = 0x80;
constexpr std::uint8_t flags_known = 0xFF;

// The law's numbers, in the document's order.
std::vector<double*> law_numbers(LawState& m) {
    std::vector<double*> out{&m.height_asked_ft,    &m.heading_deg,        &m.bank_held_deg,
                             &m.hover_base_ft,      &m.speed_asked_kt,     &m.pitch_from_deg,
                             &m.speed_from_kt,      &m.back_pitch_from_deg, &m.throttle_integral,
                             &m.angle_integral_deg, &m.elevator_integral,  &m.fan_integral,
                             &m.post_integral,      &m.pitch_integral_deg};
    for (double& v : m.controls) out.push_back(&v);
    for (double& v : m.lift) out.push_back(&v);
    for (double& v : m.positions) out.push_back(&v);
    return out;
}

std::vector<double*> hover_numbers(LawState::Hovering& h) {
    return {&h.standing_ft,       &h.heading_deg,  &h.latitude_deg, &h.longitude_deg,
            &h.throttle_integral, &h.fan_integral, &h.post_integral};
}

bool law_state_is_one(const LawState& m) {
    LawState copy = m;
    bool numbers = a_number(copy.simulation_time_s) && own_motion_is_one(copy.motion) &&
                   copy.motion.stovl_height_asked_ft != no_stovl_law;
    for (double* v : law_numbers(copy)) numbers = numbers && a_number(*v);
    for (const double v : copy.autopilot_carries.numbers) numbers = numbers && a_number(v);
    if (!copy.autopilot) {
        numbers = numbers && copy.autopilot_carries == LawState::AutopilotCarries{};
    }
    // It flies her wing-borne and converting alone.
    numbers = numbers && (!copy.autopilot || copy.stage <= law_stage_converting) &&
              copy.autopilot_carries.numbers[LawState::autopilot_most_bank] >= 0.0;
    if (copy.lever_at_selection) numbers = numbers && a_number(*copy.lever_at_selection);
    if (copy.selector_at_take_back) {
        numbers = numbers && a_number(*copy.selector_at_take_back);
    }
    if (copy.hover) {
        for (double* v : hover_numbers(*copy.hover)) numbers = numbers && a_number(*v);
    }
    return numbers && copy.stage < law_stages &&
           copy.hover.has_value() == (copy.stage == law_stage_hovering);
}

} // namespace

std::optional<std::vector<std::uint8_t>> write_law_state(const LawState& m) {
    if (!law_state_is_one(m)) {
        return std::nullopt;
    }
    LawState copy = m;
    Writer w;
    w.u8(static_cast<std::uint8_t>(Message::law_state));
    w.u8(copy.aircraft);
    w.f64(copy.simulation_time_s);
    w.u32(copy.last_input_applied);
    write_own_motion(w, copy.motion);
    w.u8(copy.stage);
    std::uint8_t flags = 0;
    if (copy.autopilot) flags |= flag_autopilot;
    if (copy.last_asked_hover) flags |= flag_asked;
    if (copy.last_asked_hover.value_or(false)) flags |= flag_asked_hover;
    if (copy.lever_at_selection) flags |= flag_lever;
    if (copy.hover) flags |= flag_hover;
    if (copy.hover && copy.hover->translating) flags |= flag_translating;
    if (copy.selector_at_take_back) flags |= flag_selector;
    if (copy.selector_at_take_back && copy.selected_at_take_back) flags |= flag_selected;
    w.u8(flags);
    for (double* v : law_numbers(copy)) w.f64(*v);
    w.f64(copy.lever_at_selection.value_or(0.0));
    w.f64(copy.selector_at_take_back.value_or(0.0));
    if (copy.hover) {
        for (double* v : hover_numbers(*copy.hover)) w.f64(*v);
    }
    if (copy.autopilot) {
        for (const double v : copy.autopilot_carries.numbers) w.f64(v);
        std::uint16_t carried = 0;
        for (std::size_t i = 0; i < copy.autopilot_carries.flags.size(); ++i) {
            if (copy.autopilot_carries.flags[i]) {
                carried = static_cast<std::uint16_t>(carried | (1U << i));
            }
        }
        w.u16(carried);
    }
    return w.take();
}

bool read(std::span<const std::uint8_t> body, LawState& out) {
    Reader r(body);
    if (r.u8() != static_cast<std::uint8_t>(Message::law_state)) {
        return false;
    }
    LawState got;
    got.aircraft = r.u8();
    got.simulation_time_s = r.f64();
    got.last_input_applied = r.u32();
    if (!r.ok() || !read_own_motion(r, got.motion)) {
        return false;
    }
    got.stage = r.u8();
    const std::uint8_t flags = r.u8();
    if (!r.ok() || (flags & ~flags_known) != 0 ||
        ((flags & flag_asked) == 0 && (flags & flag_asked_hover) != 0) ||
        ((flags & flag_hover) == 0 && (flags & flag_translating) != 0) ||
        ((flags & flag_selector) == 0 && (flags & flag_selected) != 0)) {
        return false;
    }
    got.autopilot = (flags & flag_autopilot) != 0;
    if ((flags & flag_asked) != 0) {
        got.last_asked_hover = (flags & flag_asked_hover) != 0;
    }
    for (double* v : law_numbers(got)) *v = r.f64();
    // None is written as nought, every bit of it.
    const double lever = r.f64();
    if ((flags & flag_lever) != 0) {
        got.lever_at_selection = lever;
    } else if (std::signbit(lever) || lever != 0.0) {
        return false;
    }
    const double selector = r.f64();
    if ((flags & flag_selector) != 0) {
        got.selector_at_take_back = selector;
        got.selected_at_take_back = (flags & flag_selected) != 0;
    } else if (std::signbit(selector) || selector != 0.0) {
        return false;
    }
    if ((flags & flag_hover) != 0) {
        LawState::Hovering h;
        h.translating = (flags & flag_translating) != 0;
        for (double* v : hover_numbers(h)) *v = r.f64();
        got.hover = h;
    }
    if ((flags & flag_autopilot) != 0) {
        for (double& v : got.autopilot_carries.numbers) v = r.f64();
        const std::uint16_t carried = r.u16();
        if ((carried >> LawState::autopilot_flags) != 0) {
            return false;
        }
        for (std::size_t i = 0; i < got.autopilot_carries.flags.size(); ++i) {
            got.autopilot_carries.flags[i] = (carried & (1U << i)) != 0;
        }
    }
    if (!r.done() || !law_state_is_one(got)) {
        return false;
    }
    out = std::move(got);
    return true;
}

namespace {

constexpr std::uint8_t engine_n1 = 0x01;
constexpr std::uint8_t engine_n2 = 0x02;
constexpr std::uint8_t engine_manifold = 0x04;
constexpr std::uint8_t engine_phase = 0x08;
constexpr std::uint8_t engine_flags_known = 0x0F;

// The bytes of a part's header (kind, aircraft, step, part, parts, the
// values' count, the run's first and its length), and of the first part's
// own block for `engines` and `tanks`.
constexpr std::size_t given_header_bytes = 1 + 1 + 8 + 1 + 1 + 2 + 2 + 2;
// Her levers, as `WATCH` says them but for its flag and the aircraft's
// number, which the header says (since protocol 29).
constexpr std::size_t given_levers_bytes = watched_levers_bytes;
// Her left and right brakes and her STOVL selector, as the server holds her
// on them, each a 16-bit fraction (since protocol 36).
constexpr std::size_t given_held_bytes = 3 * 2;
std::size_t first_block_bytes(std::size_t engines, std::size_t tanks) {
    // The last input, the own motion (but for the state update's flag before
    // it), the engines' count and each engine's, the tanks'.
    // And her levers (since protocol 29).
    // And her brakes and selector held (since protocol 36).
    return 4 + (own_motion_bytes - 1) + 1 + engines * (1 + 1 + 4 * 8) + 1 + tanks * 8 +
           given_levers_bytes + given_held_bytes;
}

bool given_is_one(const GivenState& m) {
    if (m.none || !a_number(m.simulation_time_s) || !own_motion_is_one(m.motion) ||
        m.engines.size() > most_given_engines || m.controls.size() > most_given_controls ||
        m.tank_lbs.size() > most_tanks || m.levers.aircraft != m.aircraft ||
        !levers_are_numbers(m.levers) || !a_number(m.left_brake) || !a_number(m.right_brake) ||
        !a_number(m.selector)) {
        return false;
    }
    for (const GivenState::Engine& e : m.engines) {
        if ((e.phase && *e.phase > most_given_phase) || !a_number(e.rpm) ||
            (e.n1 && !a_number(*e.n1)) || (e.n2 && !a_number(*e.n2)) ||
            (e.manifold_pa && !a_number(*e.manifold_pa))) {
            return false;
        }
    }
    for (const double v : m.controls) {
        if (!a_number(v)) return false;
    }
    for (const double v : m.tank_lbs) {
        if (!a_number(v) || v < 0.0) return false;
    }
    return true;
}

// A value none is written as: nought, every bit of it.
bool none_written(double v) {
    return !std::signbit(v) && v == 0.0;
}

} // namespace

std::optional<std::vector<std::vector<std::uint8_t>>> write_given_state(const GivenState& m) {
    if (!given_is_one(m)) {
        return std::nullopt;
    }
    const std::size_t first_room =
        (most_given_part_bytes - given_header_bytes -
         first_block_bytes(m.engines.size(), m.tank_lbs.size())) /
        8;
    const std::size_t room = (most_given_part_bytes - given_header_bytes) / 8;
    std::vector<std::pair<std::size_t, std::size_t>> runs{
        {0, std::min(first_room, m.controls.size())}};
    while (runs.back().first + runs.back().second < m.controls.size()) {
        const std::size_t first = runs.back().first + runs.back().second;
        runs.emplace_back(first, std::min(room, m.controls.size() - first));
    }
    if (runs.size() > most_given_parts) {
        return std::nullopt;
    }
    std::vector<std::vector<std::uint8_t>> out;
    for (std::size_t part = 0; part < runs.size(); ++part) {
        Writer w;
        w.u8(static_cast<std::uint8_t>(Message::given_state));
        w.u8(m.aircraft);
        w.f64(m.simulation_time_s);
        w.u8(static_cast<std::uint8_t>(part));
        w.u8(static_cast<std::uint8_t>(runs.size()));
        w.u16(static_cast<std::uint16_t>(m.controls.size()));
        w.u16(static_cast<std::uint16_t>(runs[part].first));
        w.u16(static_cast<std::uint16_t>(runs[part].second));
        if (part == 0) {
            w.u32(m.last_input_applied);
            write_own_motion(w, m.motion);
            w.u8(static_cast<std::uint8_t>(m.engines.size()));
            for (const GivenState::Engine& e : m.engines) {
                std::uint8_t flags = 0;
                if (e.n1) flags |= engine_n1;
                if (e.n2) flags |= engine_n2;
                if (e.manifold_pa) flags |= engine_manifold;
                if (e.phase) flags |= engine_phase;
                w.u8(flags);
                w.u8(e.phase.value_or(0));
                w.f64(e.rpm);
                w.f64(e.n1.value_or(0.0));
                w.f64(e.n2.value_or(0.0));
                w.f64(e.manifold_pa.value_or(0.0));
            }
            w.u8(static_cast<std::uint8_t>(m.tank_lbs.size()));
            for (const double v : m.tank_lbs) w.f64(v);
            write_levers(w, m.levers);
            for (const double v : {m.left_brake, m.right_brake, m.selector}) {
                w.u16(static_cast<std::uint16_t>(quantise(v)));
            }
        }
        for (std::size_t i = 0; i < runs[part].second; ++i) {
            w.f64(m.controls[runs[part].first + i]);
        }
        out.push_back(w.take());
    }
    return out;
}

std::vector<std::uint8_t> write_given_none(std::uint8_t aircraft, double simulation_time_s) {
    Writer w;
    w.u8(static_cast<std::uint8_t>(Message::given_state));
    w.u8(aircraft);
    w.f64(simulation_time_s);
    for (int i = 0; i < 2; ++i) w.u8(0);
    for (int i = 0; i < 3; ++i) w.u16(0);
    return w.take();
}

bool read(std::span<const std::uint8_t> body, GivenPart& out) {
    Reader r(body);
    if (r.u8() != static_cast<std::uint8_t>(Message::given_state)) {
        return false;
    }
    GivenPart got;
    got.state.aircraft = r.u8();
    got.state.simulation_time_s = r.f64();
    got.part = r.u8();
    got.parts = r.u8();
    got.controls = r.u16();
    got.first = r.u16();
    const std::uint16_t count = r.u16();
    // **None to say**: every count nought, and nothing after.
    if (r.ok() && got.parts == 0) {
        if (got.part != 0 || got.controls != 0 || got.first != 0 || count != 0 || !r.done() ||
            !a_number(got.state.simulation_time_s)) {
            return false;
        }
        got.state.none = true;
        out = std::move(got);
        return true;
    }
    if (!r.ok() || got.parts > most_given_parts || got.part >= got.parts ||
        got.controls > most_given_controls ||
        static_cast<std::size_t>(got.first) + count > got.controls ||
        (got.part == 0) != (got.first == 0)) {
        return false;
    }
    // Her levers are hers whom the header names: the first part says them,
    // a later part none of its own.
    got.state.levers.aircraft = got.state.aircraft;
    if (got.part == 0) {
        got.state.last_input_applied = r.u32();
        if (!r.ok() || !read_own_motion(r, got.state.motion)) {
            return false;
        }
        const std::uint8_t engines = r.u8();
        if (!r.ok() || engines > most_given_engines) {
            return false;
        }
        for (std::uint8_t i = 0; i < engines; ++i) {
            const std::uint8_t flags = r.u8();
            const std::uint8_t phase = r.u8();
            GivenState::Engine e;
            e.rpm = r.f64();
            const double n1 = r.f64();
            const double n2 = r.f64();
            const double manifold = r.f64();
            if (!r.ok() || (flags & ~engine_flags_known) != 0 ||
                ((flags & engine_phase) == 0 && phase != 0) || phase > most_given_phase) {
                return false;
            }
            const auto take = [&](std::uint8_t flag, double v, std::optional<double>& into) {
                if ((flags & flag) != 0) {
                    into = v;
                    return true;
                }
                return none_written(v);
            };
            if (!take(engine_n1, n1, e.n1) || !take(engine_n2, n2, e.n2) ||
                !take(engine_manifold, manifold, e.manifold_pa)) {
                return false;
            }
            if ((flags & engine_phase) != 0) {
                e.phase = phase;
            }
            got.state.engines.push_back(e);
        }
        const std::uint8_t tanks = r.u8();
        if (!r.ok() || tanks > most_tanks) {
            return false;
        }
        for (std::uint8_t i = 0; i < tanks; ++i) {
            got.state.tank_lbs.push_back(r.f64());
        }
        // Her levers, last of the first part's own (since protocol 29).
        if (!read_levers(r, got.state.levers)) {
            return false;
        }
        // Her brakes and selector held, after them (since protocol 36):
        // controls, never "fixed".
        for (double* v : {&got.state.left_brake, &got.state.right_brake, &got.state.selector}) {
            const auto wire = static_cast<std::int16_t>(r.u16());
            if (!r.ok() || wire == gear_fixed) {
                return false;
            }
            *v = unquantise(wire);
        }
    }
    for (std::uint16_t i = 0; i < count; ++i) {
        got.state.controls.push_back(r.f64());
    }
    if (!r.done() || !given_is_one(got.state)) {
        return false;
    }
    out = std::move(got);
    return true;
}

std::optional<StatePacket> read_state(std::span<const std::uint8_t> body) {
    Reader r(body);
    if (r.u8() != static_cast<std::uint8_t>(Inside::state)) {
        return std::nullopt;
    }
    StatePacket out;
    out.simulation_time_s = r.f64();
    out.last_input_applied = r.u32();
    out.steps_owed = r.u16();
    out.round_trip_steps = r.u16();
    out.your_aircraft = r.u8();
    const std::uint8_t count = r.u8();
    if (!r.ok() || count > most_aircraft_in_a_state) {
        return std::nullopt;
    }
    if (!a_number(out.simulation_time_s)) {
        return std::nullopt;
    }
    out.aircraft.reserve(count);
    for (std::uint8_t i = 0; i < count; ++i) {
        AircraftState a;
        a.index = r.u8();
        const std::uint8_t controller = r.u8();
        if (!known_controller(controller)) {
            return std::nullopt;
        }
        a.controller = static_cast<Controller>(controller);
        const std::uint8_t condition = r.u8();
        if (!known_condition(condition)) {
            return std::nullopt;
        }
        a.condition = static_cast<Condition>(condition);
        // An engine named exactly when one is said to have stopped.
        a.stopped_engine = r.u8();
        if ((a.condition == Condition::engine_stopped) != (a.stopped_engine != no_engine)) {
            return std::nullopt;
        }
        a.x_m = r.f64();
        a.y_m = r.f64();
        a.z_m = r.f64();
        for (float* v : {&a.vx_mps, &a.vy_mps, &a.vz_mps}) {
            *v = static_cast<float>(static_cast<double>(static_cast<std::int16_t>(r.u16())) /
                                    velocity_steps_per_mps);
        }
        a.heading_deg = r.f32();
        a.pitch_deg = r.f32();
        a.roll_deg = r.f32();
        for (std::int8_t& v : a.surfaces) {
            v = static_cast<std::int8_t>(r.u8());
        }
        if (!r.ok()) {
            return std::nullopt;
        }
        if (!a_number(a.x_m) || !a_number(a.y_m) || !a_number(a.z_m) ||
            !a_number(a.vx_mps) || !a_number(a.vy_mps) || !a_number(a.vz_mps) ||
            !a_number(a.heading_deg) || !a_number(a.pitch_deg) ||
            !a_number(a.roll_deg)) {
            return std::nullopt;
        }
        out.aircraft.push_back(a);
    }
    // **This client's own motion**, after a flag saying whether it is there.
    const std::uint8_t has_yours = r.u8();
    if (!r.ok() || has_yours > 1) {
        return std::nullopt;
    }
    if (has_yours == 1) {
        OwnMotion m;
        if (!read_own_motion(r, m)) {
            return std::nullopt;
        }
        out.yours = m;
    }
    // **The watched aircraft's controls**, after a flag of their own.
    const std::uint8_t has_watched = r.u8();
    if (!r.ok() || has_watched > 1) {
        return std::nullopt;
    }
    if (has_watched == 1) {
        Watched c;
        c.aircraft = r.u8();
        if (!read_levers(r, c)) {
            return std::nullopt;
        }
        c.asking = r.u16();
        c.asked_due_on = static_cast<std::int16_t>(r.u16());
        if (!r.ok()) {
            return std::nullopt;
        }
        out.watched = c;
    }
    // **Anything trailing means it is not this packet.** A reader that
    // ignored the tail would take a longer thing for a shorter one.
    if (!r.done()) {
        return std::nullopt;
    }
    return out;
}

} // namespace glideslope::net
