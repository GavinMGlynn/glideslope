#include "net/messages.hpp"

#include "net/inside.hpp"
#include "net/protocol.hpp"
#include "net/reliable.hpp"
#include "net/sealing.hpp"
#include "platform/socket.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>

namespace glideslope::net {

// **The most a body may be, held to what it is made of** (messages.hpp): a
// datagram, less the envelope, the sealing, the inside byte and the reliable
// header, each from where it is defined.
static_assert(most_message_bytes == platform::largest_datagram - envelope_size -
                                        sealing_overhead - sizeof(Inside) -
                                        reliable_header_size,
              "most_message_bytes is what a sealed reliable datagram leaves for its body");
namespace {

// **A reader that refuses a number that is not one.** Eight bytes on the
// wire can say NaN or infinity as easily as they can say a latitude, and
// nothing above this layer would notice: a NaN position spreads through the
// floating origin and the terrain query, and an infinite duration never
// ends. So the refusal is here, in the one place every floating-point field
// of every message goes through, rather than at each field - where a field
// added later would be a field nobody remembered to check.
//
// It wraps a `Reader` rather than deriving from one, and forwards only what
// the messages here actually read: a field wanting anything else is a
// compile error, to be answered by adding it below on purpose, rather than a
// way round the check that nobody sees. Everything it does forward is
// unchanged, including the rule that a broken reader stays broken and
// answers zero.
class MessageReader {
public:
    explicit MessageReader(std::span<const std::uint8_t> in) : r_(in) {}

    std::uint8_t u8() { return r_.u8(); }
    std::uint16_t u16() { return r_.u16(); }
    std::uint64_t u64() { return r_.u64(); }

    double f64() {
        const double v = r_.f64();
        if (!std::isfinite(v)) {
            not_a_number_ = true;
            return 0.0;
        }
        return v;
    }

    // **Printable ASCII (`20` to `7E`) and nothing else**, here for the
    // reason a number is refused here: a server's words are printed on its
    // player's terminal and drawn on the HUD, and an escape from a hostile
    // one would reach the terminal. Until 2027-01-02 only the fields
    // somebody had remembered to check refused one: a session's name, a
    // METAR, an aircraft's id and a dataset's name did not.
    std::string text(std::size_t most) {
        std::string s = r_.text(most);
        if (std::any_of(s.begin(), s.end(), [](char c) { return c < 0x20 || c > 0x7E; })) {
            unprintable_ = true;
            return {};
        }
        return s;
    }
    std::vector<std::uint8_t> bytes(std::size_t n) { return r_.bytes(n); }

    bool ok() const { return r_.ok() && !not_a_number_ && !unprintable_; }
    bool done() const { return r_.done() && !not_a_number_ && !unprintable_; }

private:
    Reader r_;
    bool not_a_number_ = false;
    bool unprintable_ = false;
};

// What a reader above takes: a byte outside printable ASCII written as '?'.
std::string shown(std::string text) {
    for (char& c : text) {
        if (c < 0x20 || c > 0x7E) {
            c = '?';
        }
    }
    return text;
}

// Every message begins with its kind.
Writer begin_message(Message kind) {
    Writer w;
    w.u8(static_cast<std::uint8_t>(kind));
    return w;
}

// A reader over `body`, positioned after the kind byte, or a broken reader
// if the body is not this kind.
MessageReader after_kind(std::span<const std::uint8_t> body, Message kind,
                         bool& is_kind) {
    MessageReader r(body);
    is_kind = r.u8() == static_cast<std::uint8_t>(kind) && r.ok();
    return r;
}

// A count that the protocol will accept. A count beyond `most` breaks the
// reader rather than being trimmed, because a sender saying more than this
// protocol allows is not one to guess at.
std::size_t count(MessageReader& r, std::size_t most, bool& ok) {
    const std::uint8_t n = r.u8();
    if (!r.ok() || n > most) {
        ok = false;
        return 0;
    }
    return n;
}

void write_microbursts(Writer& w, const std::vector<Microburst>& m) {
    w.u8(static_cast<std::uint8_t>(m.size()));
    for (const Microburst& b : m) {
        w.f64(b.latitude_deg);
        w.f64(b.longitude_deg);
        w.f64(b.radius_m);
        w.f64(b.downdraught_mps);
        w.f64(b.start_s);
        w.f64(b.duration_s);
    }
}

bool read_microbursts(MessageReader& r, std::vector<Microburst>& out) {
    bool ok = true;
    const std::size_t n = count(r, most_microbursts, ok);
    if (!ok) {
        return false;
    }
    out.clear();
    out.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        Microburst b;
        b.latitude_deg = r.f64();
        b.longitude_deg = r.f64();
        b.radius_m = r.f64();
        b.downdraught_mps = r.f64();
        b.start_s = r.f64();
        b.duration_s = r.f64();
        out.push_back(b);
    }
    return r.ok();
}

} // namespace

bool known_message(std::uint8_t kind) {
    switch (static_cast<Message>(kind)) {
    case Message::lobby:
    case Message::session:
    case Message::weather:
    case Message::aircraft:
    case Message::terrain_dataset:
    case Message::watch:
    case Message::controller_swap:
    case Message::weather_aloft:
    case Message::copilot_route:
    case Message::take_over_refused:
    case Message::learnt_landing_refused:
    case Message::runway_conditions:
    case Message::law_state:
    case Message::traffic_instruction:
    case Message::ask_lesson:
    case Message::lesson:
    case Message::given_state:
        return true;
    }
    return false;
}

bool known_controller(std::uint8_t controller) {
    switch (static_cast<Controller>(controller)) {
    case Controller::nobody:
    case Controller::person:
    case Controller::ai:
        return true;
    case Controller::learnt_landing:
        return false;
    }
    return false;
}

bool known_swap_controller(std::uint8_t controller) {
    return known_controller(controller) ||
           controller == static_cast<std::uint8_t>(Controller::learnt_landing);
}

std::optional<Message> kind_of(std::span<const std::uint8_t> body) {
    if (body.empty() || !known_message(body[0])) {
        return std::nullopt;
    }
    return static_cast<Message>(body[0]);
}

// ---- the lobby ----------------------------------------------------------

std::vector<std::uint8_t> write(const Lobby& m) {
    Writer w = begin_message(Message::lobby);
    w.u8(m.players_allowed);
    w.u8(static_cast<std::uint8_t>(m.slots.size()));
    for (const Lobby::Slot& s : m.slots) {
        w.u8(s.index);
        w.u8(static_cast<std::uint8_t>(s.controller));
        w.text(shown(s.name));
    }
    return w.take();
}

bool read(std::span<const std::uint8_t> body, Lobby& out) {
    bool is_kind = false;
    MessageReader r = after_kind(body, Message::lobby, is_kind);
    if (!is_kind) {
        return false;
    }
    Lobby got;
    got.players_allowed = r.u8();
    bool ok = r.ok();
    const std::size_t n = count(r, most_slots, ok);
    if (!ok) {
        return false;
    }
    got.slots.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        Lobby::Slot s;
        s.index = r.u8();
        if (s.index >= most_slots) {
            return false;
        }
        const std::uint8_t controller = r.u8();
        if (!known_controller(controller)) {
            return false;
        }
        s.controller = static_cast<Controller>(controller);
        s.name = r.text(most_name_bytes);
        got.slots.push_back(std::move(s));
    }
    // A player count this protocol does not allow is not a lobby.
    if (!r.done() || got.players_allowed < 1 || got.players_allowed > most_slots) {
        return false;
    }
    out = std::move(got);
    return true;
}

// ---- the session --------------------------------------------------------

std::vector<std::uint8_t> write(const Session& m) {
    Writer w = begin_message(Message::session);
    w.u64(m.id);
    w.text(shown(m.name));
    w.u64(m.began_unix_ms);
    w.f64(m.simulation_time_s);
    return w.take();
}

bool read(std::span<const std::uint8_t> body, Session& out) {
    bool is_kind = false;
    MessageReader r = after_kind(body, Message::session, is_kind);
    if (!is_kind) {
        return false;
    }
    Session got;
    got.id = r.u64();
    got.name = r.text(most_name_bytes);
    got.began_unix_ms = r.u64();
    got.simulation_time_s = r.f64();
    if (!r.done()) {
        return false;
    }
    out = std::move(got);
    return true;
}

// ---- the weather --------------------------------------------------------

std::vector<std::uint8_t> write(const Weather& m) {
    Writer w = begin_message(Message::weather);
    w.u8(m.station);
    w.f64(m.stations_changed_at_s);
    w.text(shown(m.metar));
    w.f64(m.latitude_deg);
    w.f64(m.longitude_deg);
    w.f64(m.elevation_m);
    w.u8(m.turbulence_severity ? 1u : 0u);
    w.u8(m.turbulence_severity ? *m.turbulence_severity : 0u);
    w.u64(m.air_seed);
    write_microbursts(w, m.microbursts);
    w.f64(m.changed_at_s);
    w.f64(m.blend_s);
    w.u8(m.aloft_follows ? 1u : 0u);
    return w.take();
}

bool read(std::span<const std::uint8_t> body, Weather& out) {
    bool is_kind = false;
    MessageReader r = after_kind(body, Message::weather, is_kind);
    if (!is_kind) {
        return false;
    }
    Weather got;
    got.station = r.u8();
    got.stations_changed_at_s = r.f64();
    got.metar = r.text(most_metar_bytes);
    got.latitude_deg = r.f64();
    got.longitude_deg = r.f64();
    got.elevation_m = r.f64();
    const std::uint8_t has_turbulence = r.u8();
    const std::uint8_t severity = r.u8();
    // **The severity byte is held to nought when the flag says there is
    // none**, because a byte nobody reads is a byte that can carry anything.
    if (!r.ok() || has_turbulence > 1 || severity > 7 ||
        (has_turbulence == 0 && severity != 0)) {
        return false;
    }
    if (has_turbulence == 1) {
        got.turbulence_severity = severity;
    }
    got.air_seed = r.u64();
    if (!read_microbursts(r, got.microbursts)) {
        return false;
    }
    got.changed_at_s = r.f64();
    got.blend_s = r.f64();
    const std::uint8_t aloft = r.u8();
    if (!r.done() || aloft > 1) {
        return false;
    }
    // **A place on the Earth, a moment in the session and a blend of at most
    // a day**: a station past the pole, a change before the session began
    // or a blend that never ends is not a weather.
    if (std::abs(got.latitude_deg) > 90.0 || std::abs(got.longitude_deg) > 180.0 ||
        got.changed_at_s < 0.0 || got.blend_s < 0.0 || got.blend_s > most_blend_s ||
        got.station >= most_weather_stations || !(got.stations_changed_at_s >= 0.0)) {
        return false;
    }
    got.aloft_follows = aloft == 1;
    // **Still air says nothing else**: an empty METAR with a place, a seed,
    // turbulence, a microburst or a forecast to follow is not still air, and
    // a field nobody reads is a field that can carry anything.
    if (got.metar.empty() &&
        (got.latitude_deg != 0.0 || got.longitude_deg != 0.0 || got.elevation_m != 0.0 ||
         got.turbulence_severity || got.air_seed != 0 || !got.microbursts.empty() ||
         got.aloft_follows)) {
        return false;
    }
    out = std::move(got);
    return true;
}

// ---- the runways' conditions --------------------------------------------

namespace {

void write_runway_conditions(Writer& w, const std::vector<RunwayCondition>& all) {
    w.u8(static_cast<std::uint8_t>(all.size()));
    for (const RunwayCondition& c : all) {
        w.f64(c.latitude_deg);
        w.f64(c.longitude_deg);
        w.f64(c.heading_deg);
        w.f64(c.length_m);
        w.u8(c.code);
    }
}

// **A runway on the Earth, of a length a runway has, with a code from 1 to
// 5**: a code of 6 (dry) or 0 (nil) is not a condition laid, and a runway
// past the pole, heading past a full turn, or of no length or longer than
// 20 km is not one.
bool read_runway_conditions(MessageReader& r, std::vector<RunwayCondition>& out) {
    bool ok = true;
    const std::size_t n = count(r, most_runway_conditions, ok);
    if (!ok) {
        return false;
    }
    out.clear();
    for (std::size_t i = 0; i < n; ++i) {
        RunwayCondition c;
        c.latitude_deg = r.f64();
        c.longitude_deg = r.f64();
        c.heading_deg = r.f64();
        c.length_m = r.f64();
        c.code = r.u8();
        if (!r.ok() || std::abs(c.latitude_deg) > 90.0 || std::abs(c.longitude_deg) > 180.0 ||
            c.heading_deg < 0.0 || c.heading_deg > 360.0 || !(c.length_m > 0.0) ||
            c.length_m > most_runway_m || c.code < 1 || c.code > 5) {
            return false;
        }
        out.push_back(c);
    }
    return r.ok();
}

} // namespace

std::vector<std::uint8_t> write(const RunwayConditions& m) {
    Writer w = begin_message(Message::runway_conditions);
    w.u8(m.station);
    w.f64(m.weather_changed_at_s);
    w.u8(m.wet_until_s ? 1u : 0u);
    w.f64(m.wet_until_s.value_or(0.0));
    write_runway_conditions(w, m.now);
    write_runway_conditions(w, m.before);
    return w.take();
}

bool read(std::span<const std::uint8_t> body, RunwayConditions& out) {
    bool is_kind = false;
    MessageReader r = after_kind(body, Message::runway_conditions, is_kind);
    if (!is_kind) {
        return false;
    }
    RunwayConditions got;
    got.station = r.u8();
    got.weather_changed_at_s = r.f64();
    const std::uint8_t has_wet = r.u8();
    const double wet_until = r.f64();
    // The time is held to nought when the flag says there is none.
    if (!r.ok() || got.station >= most_weather_stations || has_wet > 1 ||
        (has_wet == 0 && wet_until != 0.0) ||
        got.weather_changed_at_s < 0.0 || wet_until < 0.0) {
        return false;
    }
    if (has_wet == 1) {
        got.wet_until_s = wet_until;
    }
    if (!read_runway_conditions(r, got.now) || !read_runway_conditions(r, got.before) ||
        !r.done()) {
        return false;
    }
    out = std::move(got);
    return true;
}

// ---- the forecast above the station -------------------------------------

std::vector<std::uint8_t> write(const WeatherAloft& m) {
    Writer w = begin_message(Message::weather_aloft);
    w.u8(m.station);
    w.text(shown(m.time));
    w.u8(static_cast<std::uint8_t>(m.levels.size()));
    for (const AloftLevel& l : m.levels) {
        w.f64(l.pressure_hpa);
        w.f64(l.height_m);
        w.f64(l.wind_north_mps);
        w.f64(l.wind_east_mps);
        w.f64(l.temperature_c);
    }
    w.u8(static_cast<std::uint8_t>(m.near_ground.size()));
    for (const NearGroundWind& g : m.near_ground) {
        w.f64(g.height_m);
        w.f64(g.wind_north_mps);
        w.f64(g.wind_east_mps);
    }
    return w.take();
}

bool read(std::span<const std::uint8_t> body, WeatherAloft& out) {
    bool is_kind = false;
    MessageReader r = after_kind(body, Message::weather_aloft, is_kind);
    if (!is_kind) {
        return false;
    }
    WeatherAloft got;
    got.station = r.u8();
    got.time = r.text(most_time_bytes);
    bool ok = r.ok() && got.station < most_weather_stations;
    const std::size_t levels = count(r, most_levels, ok);
    if (!ok) {
        return false;
    }
    got.levels.reserve(levels);
    for (std::size_t i = 0; i < levels; ++i) {
        AloftLevel l;
        l.pressure_hpa = r.f64();
        l.height_m = r.f64();
        l.wind_north_mps = r.f64();
        l.wind_east_mps = r.f64();
        l.temperature_c = r.f64();
        got.levels.push_back(l);
    }
    const std::size_t near = count(r, most_near_ground, ok);
    if (!ok) {
        return false;
    }
    got.near_ground.reserve(near);
    for (std::size_t i = 0; i < near; ++i) {
        NearGroundWind g;
        g.height_m = r.f64();
        g.wind_north_mps = r.f64();
        g.wind_east_mps = r.f64();
        got.near_ground.push_back(g);
    }
    if (!r.done()) {
        return false;
    }
    out = std::move(got);
    return true;
}

// ---- an aircraft's definition -------------------------------------------

std::vector<std::uint8_t> write(const AircraftDefinition& m) {
    Writer w = begin_message(Message::aircraft);
    w.u8(m.aircraft);
    w.text(shown(m.id));
    w.text(shown(m.model));
    w.text(shown(m.loading));
    // **Cut at the most a reader takes**, as a debrief's lines are, never
    // wrapped: 256 tanks written as a count of 0 would be read as none
    // followed by trailing bytes. A client whose model has more tanks than
    // are said refuses the count as not hers, and keeps the tanks it had.
    const std::size_t tanks = std::min(m.tank_lbs.size(), most_tanks);
    w.u8(static_cast<std::uint8_t>(tanks));
    for (std::size_t i = 0; i < tanks; ++i) {
        w.f64(m.tank_lbs[i]);
    }
    return w.take();
}

bool read(std::span<const std::uint8_t> body, AircraftDefinition& out) {
    bool is_kind = false;
    MessageReader r = after_kind(body, Message::aircraft, is_kind);
    if (!is_kind) {
        return false;
    }
    AircraftDefinition got;
    got.aircraft = r.u8();
    if (!r.ok()) {
        return false;
    }
    got.id = r.text(most_name_bytes);
    got.model = r.text(most_name_bytes);
    got.loading = r.text(most_name_bytes);
    bool ok = r.ok();
    const std::size_t tanks = count(r, most_tanks, ok);
    for (std::size_t i = 0; ok && i < tanks; ++i) {
        // A tank holding less than nothing is no tank's contents: refused,
        // as a NaN is.
        const double lbs = r.f64();
        if (!r.ok() || lbs < 0.0) {
            return false;
        }
        got.tank_lbs.push_back(lbs);
    }
    if (!ok || !r.done()) {
        return false;
    }
    out = std::move(got);
    return true;
}

// ---- the terrain dataset ------------------------------------------------

std::vector<std::uint8_t> write(const TerrainDataset& m) {
    Writer w = begin_message(Message::terrain_dataset);
    w.text(shown(m.name));
    w.text(shown(m.version));
    w.bytes(m.sha256);
    return w.take();
}

bool read(std::span<const std::uint8_t> body, TerrainDataset& out) {
    bool is_kind = false;
    MessageReader r = after_kind(body, Message::terrain_dataset, is_kind);
    if (!is_kind) {
        return false;
    }
    TerrainDataset got;
    got.name = r.text(most_name_bytes);
    got.version = r.text(most_name_bytes);
    got.sha256 = r.bytes(sha256_bytes);
    if (!r.done()) {
        return false;
    }
    out = std::move(got);
    return true;
}

// ---- which aircraft is watched -------------------------------------------

std::vector<std::uint8_t> write(const Watch& m) {
    Writer w = begin_message(Message::watch);
    w.u8(m.aircraft);
    w.u16(m.asking);
    return w.take();
}

bool read(std::span<const std::uint8_t> body, Watch& out) {
    bool is_kind = false;
    MessageReader r = after_kind(body, Message::watch, is_kind);
    if (!is_kind) {
        return false;
    }
    Watch got;
    got.aircraft = r.u8();
    got.asking = r.u16();
    if (!r.done()) {
        return false;
    }
    out = got;
    return true;
}

// ---- a take-over refused ---------------------------------------------------

std::vector<std::uint8_t> write(const TakeOverRefused& m) {
    Writer w = begin_message(Message::take_over_refused);
    w.u8(m.aircraft);
    return w.take();
}

bool read(std::span<const std::uint8_t> body, TakeOverRefused& out) {
    bool is_kind = false;
    MessageReader r = after_kind(body, Message::take_over_refused, is_kind);
    if (!is_kind) {
        return false;
    }
    TakeOverRefused got;
    got.aircraft = r.u8();
    if (!r.done()) {
        return false;
    }
    out = got;
    return true;
}

std::vector<std::uint8_t> write(const LearntLandingRefused& m) {
    Writer w = begin_message(Message::learnt_landing_refused);
    w.u8(m.aircraft);
    // What a reader refuses is never written: past the limit cut, and a
    // byte outside printable ASCII written as '?'.
    std::string why = m.why.substr(0, most_reason_bytes);
    for (char& c : why) {
        if (c < 0x20 || c > 0x7E) {
            c = '?';
        }
    }
    w.text(why);
    return w.take();
}

bool read(std::span<const std::uint8_t> body, LearntLandingRefused& out) {
    bool is_kind = false;
    MessageReader r = after_kind(body, Message::learnt_landing_refused, is_kind);
    if (!is_kind) {
        return false;
    }
    LearntLandingRefused got;
    got.aircraft = r.u8();
    got.why = r.text(most_reason_bytes);
    // **Printable ASCII and nothing else**: it is printed on the player's
    // terminal and drawn on the HUD, and an escape from a hostile server
    // would reach the terminal.
    if (!r.done() || std::any_of(got.why.begin(), got.why.end(),
                                 [](char c) { return c < 0x20 || c > 0x7E; })) {
        return false;
    }
    out = std::move(got);
    return true;
}

std::vector<std::uint8_t> write(const TrafficInstruction& m) {
    Writer w = begin_message(Message::traffic_instruction);
    w.u8(m.aircraft);
    // As a refusal's reason: cut at the limit, and a byte outside printable
    // ASCII written as '?'.
    std::string what = m.what.substr(0, most_reason_bytes);
    for (char& c : what) {
        if (c < 0x20 || c > 0x7E) {
            c = '?';
        }
    }
    w.text(what);
    return w.take();
}

bool read(std::span<const std::uint8_t> body, TrafficInstruction& out) {
    bool is_kind = false;
    MessageReader r = after_kind(body, Message::traffic_instruction, is_kind);
    if (!is_kind) {
        return false;
    }
    TrafficInstruction got;
    got.aircraft = r.u8();
    got.what = r.text(most_reason_bytes);
    // **Printable ASCII and nothing else**, as a refusal's reason: printed
    // on the player's terminal and drawn on the HUD.
    if (!r.done() || std::any_of(got.what.begin(), got.what.end(),
                                 [](char c) { return c < 0x20 || c > 0x7E; })) {
        return false;
    }
    out = std::move(got);
    return true;
}

// ---- a lesson ------------------------------------------------------------

namespace {

// As a refusal's reason: cut at the limit, and a byte outside printable
// ASCII written as '?'.
std::string printable(const std::string& text) {
    std::string out = text.substr(0, most_reason_bytes);
    for (char& c : out) {
        if (c < 0x20 || c > 0x7E) {
            c = '?';
        }
    }
    return out;
}

bool all_printable(const std::string& text) {
    return std::none_of(text.begin(), text.end(), [](char c) { return c < 0x20 || c > 0x7E; });
}

} // namespace

bool lesson_id_readable(const std::string& id) {
    return !id.empty() && id.size() <= most_lesson_id_bytes &&
           std::all_of(id.begin(), id.end(), [](char c) {
               return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
           });
}

std::vector<std::uint8_t> write(const AskLesson& m) {
    Writer w = begin_message(Message::ask_lesson);
    w.u8(m.aircraft);
    w.text(m.lesson.substr(0, most_lesson_id_bytes));
    return w.take();
}

bool read(std::span<const std::uint8_t> body, AskLesson& out) {
    bool is_kind = false;
    MessageReader r = after_kind(body, Message::ask_lesson, is_kind);
    if (!is_kind) {
        return false;
    }
    AskLesson got;
    got.aircraft = r.u8();
    got.lesson = r.text(most_lesson_id_bytes);
    if (!r.done() || !lesson_id_readable(got.lesson)) {
        return false;
    }
    out = std::move(got);
    return true;
}

std::vector<std::uint8_t> write(const LessonTold& m) {
    Writer w = begin_message(Message::lesson);
    w.u8(m.aircraft);
    w.text(m.lesson.substr(0, most_lesson_id_bytes));
    w.u8(static_cast<std::uint8_t>(m.part));
    w.u8(m.stage);
    w.u8(m.stages);
    const std::size_t lines = std::min(m.lines.size(), most_debrief_lines);
    w.u8(static_cast<std::uint8_t>(lines));
    for (std::size_t i = 0; i < lines; ++i) {
        w.text(printable(m.lines[i]));
    }
    return w.take();
}

std::vector<std::string> debrief_ending_with(std::vector<std::string> faults,
                                             const std::string& last) {
    if (faults.size() + 1 > most_debrief_lines) {
        faults.resize(most_debrief_lines - 1);
    }
    faults.push_back(last);
    return faults;
}

bool read(std::span<const std::uint8_t> body, LessonTold& out) {
    bool is_kind = false;
    MessageReader r = after_kind(body, Message::lesson, is_kind);
    if (!is_kind) {
        return false;
    }
    LessonTold got;
    got.aircraft = r.u8();
    got.lesson = r.text(most_lesson_id_bytes);
    const std::uint8_t part = r.u8();
    got.stage = r.u8();
    got.stages = r.u8();
    const std::size_t lines = r.u8();
    if (!r.ok() || lines > most_debrief_lines) {
        return false;
    }
    for (std::size_t i = 0; i < lines; ++i) {
        got.lines.push_back(r.text(most_reason_bytes));
    }
    if (!r.done() || !lesson_id_readable(got.lesson) || part > 6 || (got.stages == 0 && part != 0) ||
        !std::all_of(got.lines.begin(), got.lines.end(), all_printable)) {
        return false;
    }
    got.part = static_cast<LessonPart>(part);
    // **Each part says only what it has**: a stage only while one is flown,
    // a count of those flown only once handed over, a reason only refused.
    bool fits = false;
    switch (got.part) {
    case LessonPart::refused:
    case LessonPart::ended:
        fits = got.stage == 0 && got.lines.size() == 1;
        break;
    case LessonPart::settling:
        fits = got.stage == 0 && got.lines.empty();
        break;
    case LessonPart::demonstrating:
    case LessonPart::flying:
        fits = got.stage < got.stages && got.lines.empty();
        break;
    case LessonPart::handed_over:
    case LessonPart::debriefed:
        fits = got.stage <= got.stages;
        break;
    }
    if (!fits) {
        return false;
    }
    out = std::move(got);
    return true;
}

// ---- a controller swap --------------------------------------------------

std::vector<std::uint8_t> write(const ControllerSwap& m) {
    Writer w = begin_message(Message::controller_swap);
    w.u8(m.aircraft);
    w.u8(static_cast<std::uint8_t>(m.to));
    w.f64(m.at_simulation_time_s);
    return w.take();
}

bool read(std::span<const std::uint8_t> body, ControllerSwap& out) {
    bool is_kind = false;
    MessageReader r = after_kind(body, Message::controller_swap, is_kind);
    if (!is_kind) {
        return false;
    }
    ControllerSwap got;
    got.aircraft = r.u8();
    if (!r.ok()) {
        return false;
    }
    const std::uint8_t to = r.u8();
    if (!r.ok() || !known_swap_controller(to)) {
        return false;
    }
    got.to = static_cast<Controller>(to);
    got.at_simulation_time_s = r.f64();
    if (!r.done()) {
        return false;
    }
    out = std::move(got);
    return true;
}

// ---- a copilot's route --------------------------------------------------

std::vector<std::uint8_t> write(const CopilotRoute& m) {
    Writer w = begin_message(Message::copilot_route);
    w.u8(m.aircraft);
    w.u8(m.glide_kts ? 1u : 0u);
    w.f64(m.glide_kts ? *m.glide_kts : 0.0);
    w.u8(static_cast<std::uint8_t>(m.waypoints.size()));
    for (const RouteWaypoint& p : m.waypoints) {
        w.text(p.name);
        w.f64(p.latitude_deg);
        w.f64(p.longitude_deg);
        w.f64(p.altitude_ft);
        w.f64(p.airspeed_kts);
        // Its kind: 0 flown by, 1 an orbit, 2 flown over.
        w.u8(p.orbit ? 1u : p.fly_over ? 2u : 0u);
        if (p.orbit) {
            w.f64(p.orbit->radius_m);
            w.u8(p.orbit->turns);
            w.u8(p.orbit->right ? 1u : 0u);
        }
    }
    w.u8(m.landing ? 1u : 0u);
    if (m.landing) {
        w.text(m.landing->name);
        w.f64(m.landing->latitude_deg);
        w.f64(m.landing->longitude_deg);
        w.f64(m.landing->elevation_ft);
        w.f64(m.landing->heading_deg);
        w.f64(m.landing->length_m);
    }
    w.u8(m.vertical_landing ? 1u : 0u);
    if (m.vertical_landing) {
        w.text(m.vertical_landing->name);
        w.f64(m.vertical_landing->latitude_deg);
        w.f64(m.vertical_landing->longitude_deg);
        w.f64(m.vertical_landing->hover_s);
    }
    return w.take();
}

namespace {

// **A name is letters, digits and underscores, and something**: it becomes a
// word on a flight plan's line and in the operator's log, so a newline would
// smuggle in lines past the waypoint limit, a `#` would comment out the
// rest, and a control byte would reach the operator's terminal.
bool a_route_name(const std::string& name) {
    return !name.empty() && std::all_of(name.begin(), name.end(), [](char c) {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
               c == '_';
    });
}

} // namespace

bool read(std::span<const std::uint8_t> body, CopilotRoute& out) {
    bool is_kind = false;
    MessageReader r = after_kind(body, Message::copilot_route, is_kind);
    if (!is_kind) {
        return false;
    }
    CopilotRoute got;
    got.aircraft = r.u8();
    const std::uint8_t gliding = r.u8();
    const double glide = r.f64();
    // The glide's airspeed is nought when there is no glide: a field nobody
    // reads is a field that can carry anything.
    if (!r.ok() || gliding > 1 || (gliding == 0 && glide != 0.0)) {
        return false;
    }
    if (gliding == 1) {
        got.glide_kts = glide;
    }
    bool ok = true;
    // None only for a landing alone (since `23`), checked once it is read.
    const std::size_t n = count(r, most_route_waypoints, ok);
    if (!ok) {
        return false;
    }
    for (std::size_t i = 0; i < n; ++i) {
        RouteWaypoint p;
        p.name = r.text(most_waypoint_name_bytes);
        if (!r.ok() || !a_route_name(p.name)) {
            return false;
        }
        p.latitude_deg = r.f64();
        p.longitude_deg = r.f64();
        p.altitude_ft = r.f64();
        p.airspeed_kts = r.f64();
        const std::uint8_t orbit = r.u8();
        if (!r.ok() || orbit > 2) {
            return false;
        }
        p.fly_over = orbit == 2;
        if (orbit == 1) {
            RouteWaypoint::Orbit o;
            o.radius_m = r.f64();
            o.turns = r.u8();
            const std::uint8_t right = r.u8();
            if (!r.ok() || right > 1) {
                return false;
            }
            o.right = right == 1;
            p.orbit = o;
        }
        got.waypoints.push_back(std::move(p));
    }
    const std::uint8_t landing = r.u8();
    if (!r.ok() || landing > 1) {
        return false;
    }
    if (landing == 1) {
        RouteLanding l;
        l.name = r.text(most_waypoint_name_bytes);
        if (!r.ok() || !a_route_name(l.name)) {
            return false;
        }
        l.latitude_deg = r.f64();
        l.longitude_deg = r.f64();
        l.elevation_ft = r.f64();
        l.heading_deg = r.f64();
        l.length_m = r.f64();
        got.landing = std::move(l);
    }
    if (n == 0 && !got.landing) {
        return false;
    }
    // **A vertical landing, never with a landing**: a route ends one way.
    const std::uint8_t vertical = r.u8();
    if (!r.ok() || vertical > 1 || (vertical == 1 && got.landing)) {
        return false;
    }
    if (vertical == 1) {
        RouteVerticalLanding v;
        v.name = r.text(most_waypoint_name_bytes);
        if (!r.ok() || !a_route_name(v.name)) {
            return false;
        }
        v.latitude_deg = r.f64();
        v.longitude_deg = r.f64();
        v.hover_s = r.f64();
        got.vertical_landing = std::move(v);
    }
    if (!r.done()) {
        return false;
    }
    out = std::move(got);
    return true;
}

namespace {

bool an_id_byte(std::uint8_t c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
}

} // namespace

namespace {

bool a_name(const std::string& name) {
    return !name.empty() && name.size() <= most_asked_aircraft_bytes &&
           std::all_of(name.begin(), name.end(),
                       [](char c) { return an_id_byte(static_cast<std::uint8_t>(c)); });
}

// A `u8` length and that many bytes of a name, from `at`; moves `at` past it.
std::optional<std::string> a_name_at(std::span<const std::uint8_t> payload, std::size_t& at) {
    if (at >= payload.size() || payload[at] == 0 || payload[at] > most_asked_aircraft_bytes ||
        payload.size() - at - 1 < payload[at]) {
        return std::nullopt;
    }
    const auto from = payload.begin() + static_cast<std::ptrdiff_t>(at + 1);
    const auto to = from + payload[at];
    if (!std::all_of(from, to, an_id_byte)) {
        return std::nullopt;
    }
    at += 1u + payload[at];
    return std::string(from, to);
}

} // namespace

std::vector<std::uint8_t> write_asked_aircraft(const std::string& id, const std::string& loading) {
    if (!a_name(id) || (!loading.empty() && !a_name(loading))) {
        return {};
    }
    std::vector<std::uint8_t> out{static_cast<std::uint8_t>(id.size())};
    out.insert(out.end(), id.begin(), id.end());
    if (!loading.empty()) {
        out.push_back(static_cast<std::uint8_t>(loading.size()));
        out.insert(out.end(), loading.begin(), loading.end());
    }
    return out;
}

std::optional<AskedAircraft> read_asked_aircraft(std::span<const std::uint8_t> payload) {
    std::size_t at = 0;
    AskedAircraft asked;
    const auto id = a_name_at(payload, at);
    if (!id) {
        return std::nullopt;
    }
    asked.id = *id;
    if (at < payload.size()) {
        const auto loading = a_name_at(payload, at);
        if (!loading || at != payload.size()) {
            return std::nullopt;
        }
        asked.loading = *loading;
    }
    return asked;
}

} // namespace glideslope::net
