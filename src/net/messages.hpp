#pragma once

// The messages that go through the reliable layer.
//
// **Nine things must each arrive, exactly once, in order**: the lobby, the
// session, the weather, an aircraft's definition, the terrain dataset, a
// controller swap, which aircraft a client watches, a copilot's route and a
// take-over refused. They go as **ten kinds of message**, because the
// weather is two of them - see below. `net/reliable.hpp` makes delivery true
// of an opaque body; this says what those bodies are.
//
// **Every message begins with one byte saying which kind it is**, and the
// rest is that kind's own fields in the order given here. `docs/TRANSPORT.md`
// writes them out byte for byte, and a test holds the document and this code
// to each other.
//
// **These structures are the wire's, not the simulation's.** `src/net/`
// includes nothing but the standard library and, for the handshake's keys,
// libsodium - no socket, no terrain tile and no flight model, which is what
// lets the whole transport be tested without a network.
// Turning a `world::WeatherReport` into a `Weather` is the server's job and
// turning it back is the client's; neither belongs here.
//
// **The weather is sent as what it was made from, not as what it became.**
// A METAR is a line of text with twenty optional fields; re-encoding them is
// twenty chances to disagree. The raw report goes on the wire and the
// receiver parses it with the same code the sender did, so the two cannot
// read it differently. The forecast above it has no such text, so its levels
// are sent as numbers.
//
// **The weather is two messages, because it does not fit in one datagram.**
// A datagram is 1232 bytes and the forecast alone is most of that: the
// nineteen pressure levels this project fetches are 760 bytes alone, and a
// report with them, a METAR and a single microburst comes to 1,235 - over
// the 1,218 left after the envelope and the reliable header. So the report
// goes as `WEATHER` and the forecast above it as `WEATHER_ALOFT`, and each
// fits with room. Nothing here fragments, so a message that does not fit
// cannot be sent at all: `UdpSocket::send` refuses it and the reliable layer
// would retransmit it for ever.

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "net/protocol.hpp"

namespace glideslope::net {

// Which message this is. The value is the first byte of every reliable body.
enum class Message : std::uint8_t {
    lobby = 1,
    session = 2,
    weather = 3,
    aircraft = 4,
    terrain_dataset = 5,
    controller_swap = 6,
    weather_aloft = 7,
    watch = 8,
    copilot_route = 9,
    take_over_refused = 10,
    learnt_landing_refused = 11,
    runway_conditions = 12,
    law_state = 13,
    traffic_instruction = 14,
    ask_lesson = 15,
    lesson = 16,
    given_state = 17,
};

// Whether `kind` is one this version knows.
bool known_message(std::uint8_t kind);

// Who is flying an aircraft. A slot with `nobody` is open.
//
// **`learnt_landing` is said only in a `CONTROLLER_SWAP`** (since version 8):
// asked for, an aircraft is handed to the landing learnt by reinforcement
// learning, if it has one and is at its gate; announced, it has been. It is
// the AI flying it, and everywhere else - a state update, the lobby - it is
// `ai`, and a `learnt_landing` there makes the message unreadable.
enum class Controller : std::uint8_t {
    nobody = 0,
    person = 1,
    ai = 2,
    learnt_landing = 3,
};

// Whether `controller` is one a state update or the lobby may carry.
bool known_controller(std::uint8_t controller);
// Whether it is one a `CONTROLLER_SWAP` may carry: those and `learnt_landing`.
bool known_swap_controller(std::uint8_t controller);

// **The lobby**: every slot the server has, and who is in it. Sent whole
// rather than as changes, because it is small and a whole one cannot be
// misapplied to a state the receiver did not have.
struct Lobby {
    struct Slot {
        std::uint8_t index = 0;
        Controller controller = Controller::nobody;
        std::string name; // the player's, or the AI pilot's; empty if nobody
    };
    // 1 to 4, as REQUIREMENTS.md has it.
    std::uint8_t players_allowed = 1;
    std::vector<Slot> slots;
};

// **The session**: what this one is and when it began.
struct Session {
    std::uint64_t id = 0;
    std::string name;
    // Milliseconds since the Unix epoch, UTC, so that two machines in
    // different places agree what time the session started.
    std::uint64_t began_unix_ms = 0;
    // The simulation's own clock, seconds since the session began.
    double simulation_time_s = 0.0;
};

// The forecast's wind and temperature at a pressure level.
struct AloftLevel {
    double pressure_hpa = 0.0;
    double height_m = 0.0; // above mean sea level
    double wind_north_mps = 0.0;
    double wind_east_mps = 0.0;
    double temperature_c = 0.0;
};

// The forecast's wind a fixed height above the ground.
struct NearGroundWind {
    double height_m = 0.0; // above the ground
    double wind_north_mps = 0.0;
    double wind_east_mps = 0.0;
};

// Sinking air placed by whoever set the weather.
struct Microburst {
    double latitude_deg = 0.0;
    double longitude_deg = 0.0;
    double radius_m = 0.0;
    double downdraught_mps = 0.0;
    double start_s = 0.0;
    double duration_s = 0.0;
};

// **The weather at the station**, as its source rather than its effect.
//
// **An empty METAR is still air**: the standard atmosphere, with no wind -
// what a server given no weather flies - and every other field must then be
// nought or absent. It is sent all the same, so that a client is told the
// server flies no weather rather than left to fly its own.
struct Weather {
    // **Which of the server's stations this is** (world::StationSlots), 0 to
    // most_weather_stations - 1: a server flies the weather of several, each
    // in its slot, and an empty METAR empties its slot. Every client fills
    // its slots as told, so that it flies the stations the server does.
    std::uint8_t station = 0;
    // **When the server's stations last changed**, on the session's clock:
    // a slot told another station, or emptied, or filled, changes them then,
    // and the stations before blend into those after over `blend_s` from it.
    double stations_changed_at_s = 0.0;
    std::string metar; // the raw report, parsed by the receiver; empty, still air
    double latitude_deg = 0.0;
    double longitude_deg = 0.0;
    double elevation_m = 0.0;
    // 0 to 7, or absent to let the METAR's gusts decide.
    std::optional<std::uint8_t> turbulence_severity;
    // The same report and seed give the same air on every machine.
    std::uint64_t air_seed = 0;
    std::vector<Microburst> microbursts;
    // **When it took over from the weather before it**, on the session's
    // clock, and over how long it is blended in from that: every value moving
    // linearly from what the old report gave to what this one gives
    // (world::ReportedWeather). Both ends blend from the same moment, so the
    // air they fly is the same air while it changes too. A first weather has
    // nothing to blend from, and is flown whole from the start; a blend of
    // nought is no blend, the new weather flown whole at once. A blend below
    // nought or over `most_blend_s`, or a change before the session began, is
    // refused.
    double changed_at_s = 0.0;
    double blend_s = 0.0;
    // **Whether a `WEATHER_ALOFT` follows**, which completes this one: until
    // it has arrived the weather is not flown, so that a report is never
    // flown for a moment without the forecast above it.
    bool aloft_follows = false;
};

// **A runway the server's weather lays a condition on**: the end it is
// measured from - its threshold, true heading and length - and its runway
// condition code, 1 (ice) to 5 (wet), as world::ContaminatedRunway.
struct RunwayCondition {
    double latitude_deg = 0.0;
    double longitude_deg = 0.0;
    double heading_deg = 0.0;
    double length_m = 0.0;
    std::uint8_t code = 5;
};

// **The runways the server's weather lays a condition on, and until when the
// runways near its station stay wet** from rain it flew before - what a
// client cannot know from the METAR alone: the runways a state lies on are
// the server's to fetch, and rain that stopped before a client joined it
// never heard. Sent after every `WEATHER` (and its `WEATHER_ALOFT`), and
// again when the server's runways come; for the weather that took over at
// `weather_changed_at_s`, and dropped by a client flying another.
struct RunwayConditions {
    std::uint8_t station = 0; // the slot of the weather they are for
    double weather_changed_at_s = 0.0;
    std::optional<double> wet_until_s;
    std::vector<RunwayCondition> now;    // the newest weather's runways
    std::vector<RunwayCondition> before; // those of the one it blends from
};

// **The forecast above the station.** Sent after a `WEATHER`, and only where
// there is a forecast: a station with none simply has no `WEATHER_ALOFT`,
// which is how its absence is said.
struct WeatherAloft {
    std::uint8_t station = 0; // the slot of the WEATHER it completes
    std::string time; // "2026-09-17T16:00", UTC
    std::vector<AloftLevel> levels;
    std::vector<NearGroundWind> near_ground;
};

// **An aircraft's definition**: which aeroplane an aircraft is, by the
// server's number for it - the number state updates carry. Not a slot: an AI
// aircraft has none, and a client must know what it is to draw it.
struct AircraftDefinition {
    std::uint8_t aircraft = 0;
    std::string id;    // the catalogue's, "c172p"
    std::string model; // the JSBSim model's directory
    // **What she is loaded as** (since version 14): a loading her figures
    // file names, "vertical_landing", or empty for her model's own. A
    // client predicting her flies her at it, as the server does.
    std::string loading;
    // **What each of her fuel tanks holds** (since version 24), pounds, by
    // JSBSim's index, as the server has them when it sends this: what a
    // client predicting her puts on her, so that she weighs what the
    // server's does - the fuel burned while it did not predict her (an
    // instructor flying a lesson begun in the air, the AI flying her) told.
    // Each finite and not below nought, at most `most_tanks` of them; empty
    // for a model with no tanks. Whether a tank holds more than it can is
    // the client's to judge, from her model: this reader knows no capacity.
    std::vector<double> tank_lbs;
};

// **The terrain dataset** both ends must agree on, because the collision
// terrain decides where the ground is and a client predicting against a
// different one would drift against the server for a reason no measurement
// would explain.
struct TerrainDataset {
    std::string name;
    std::string version;
    // The dataset's pinned SHA-256, as 32 bytes.
    std::vector<std::uint8_t> sha256;
};

// **A controller swap**: an aircraft handed between a person and an AI pilot,
// by the server's number for it. A client asks for its own with one, and the
// server says it has happened with another, to every client.
struct ControllerSwap {
    std::uint8_t aircraft = 0;
    Controller to = Controller::nobody;
    // When it takes effect, on the simulation's clock.
    double at_simulation_time_s = 0.0;
};

// **Which aircraft a client is watching**, by the server's number for it, or
// `no_aircraft` for none: riding along in it, and told its controls.
// **Each asking numbered** (since protocol 38): a client asks again while
// unanswered - a request past the server's rate is acknowledged and ignored -
// and the controls the server then says carry the number of the asking they
// answer (net::Watched::asking), so that a client counts the round trip of
// that one and not of the newest it sent.
struct Watch {
    std::uint8_t aircraft = 0;
    std::uint16_t asking = 0;
};

// **A take-over refused** (protocol version 7), sent by the server to the
// client that asked and to no other: the aircraft it asked for, as it asked.
// Without it a client could not tell a take-over still on its way from one
// the server had refused, and a hand-over asked for meanwhile went for the
// aircraft it was about to leave (PROJECT_STATUS.md, 2026-10-07).
struct TakeOverRefused {
    std::uint8_t aircraft = 0;
};

// **The learnt landing refused** (protocol version 9), sent by the server to
// the client that asked for it for its own aircraft and to no other: the
// aircraft, and why, in the words the server's log says it in - "not at the
// learnt landing's gate: YSSY 16R: 2.9 miles out; the gate is 1.7 to 2.4
// miles out". Without it a player pressing L heard nothing, and only the
// server's operator knew why (PROJECT_STATUS.md, 2026-10-08).
struct LearntLandingRefused {
    std::uint8_t aircraft = 0;
    std::string why; // up to most_reason_bytes; cut there by whoever writes it
};

// **An instruction to a person, as a tower gives one** (protocol version
// 17), sent by the server to the client flying `aircraft` and to no other:
// what it is to do for another aircraft, in words - "leave the circuit on
// the dead side, heading 205 true; rejoin when aircraft 3 (737-300), with
// priority, has landed on 16R". An AI aircraft with nowhere to divert asks for
// her runway's circuit to be cleared of a person (sim::Controller::
// asks_the_circuit_cleared); nothing makes the person do it. Its wording is
// for a person to read, not a program to parse.
struct TrafficInstruction {
    std::uint8_t aircraft = 0;
    std::string what; // up to most_reason_bytes; cut there by whoever writes it
};

// **A lesson asked for** (protocol version 22): a client asks for its own
// aircraft to be taught a lesson, by the lesson's id - its file's name in
// the data's `lessons/`, which both ends carry. The server's instructor puts
// her where the lesson begins and flies it first, as the AI, and then hands
// her over (sim::Instructor); or the server refuses it, and says why
// (`LESSON`). A client asks only for its own: the server lets any other
// go, refused.
struct AskLesson {
    std::uint8_t aircraft = 0;
    std::string lesson; // 1 to most_lesson_id_bytes of `a`-`z`, `0`-`9` and `-`
};

// **How far a lesson has got**, as `LESSON` says it.
enum class LessonPart : std::uint8_t {
    refused = 0,       // not begun: `lines` is why, one line
    settling = 1,      // in the air, the instructor settling her before the lesson
    demonstrating = 2, // the instructor flying `stage`, of `stages`
    handed_over = 3,   // handed to its pilot: `lines` is the debrief
    ended = 4,         // ended before the hand-over: `lines` is why, one line
    // Since protocol version 23, her own flying after the hand-over:
    flying = 5,    // she flies `stage`, of `stages`, herself
    debriefed = 6, // her own flying over: `stage` is how many she flew, `lines` her debrief
};

// **A lesson, as it goes** (protocol version 22), sent by the server to the
// client flying `aircraft` and to no other: the lesson asked for, refused
// or begun, each stage the instructor flies as it begins, and the hand-over
// with the demonstration's debrief; then (version 23) each stage as she
// flies it herself, and her own debrief. A client draws the stage's words from its own copy of
// the lesson; the debrief is the server's alone, because only the server
// flew it. The debrief is what to do differently, a line a fault, in the
// order it happened; none is a lesson flown to the book.
struct LessonTold {
    std::uint8_t aircraft = 0;
    std::string lesson; // its id, as asked
    LessonPart part = LessonPart::refused;
    // Demonstrating or flying: the stage being flown, from 0, below
    // `stages`. Handed over or debriefed: how many stages were flown, at
    // most `stages`. Otherwise 0.
    std::uint8_t stage = 0;
    std::uint8_t stages = 0; // how many the lesson has, 1 or more; refused, 0 or more:
                             // 0 where the server did not look it up
    // Refused or ended: why, one line. Handed over: the demonstration's
    // debrief; debriefed, hers: 0 to most_debrief_lines. Otherwise none. Each up to most_reason_bytes of
    // printable ASCII, cut there by whoever writes it.
    std::vector<std::string> lines;
};

// **A copilot's route for a client's own aircraft** (REQUIREMENTS.md section
// 5, decided 2026-09-30): the player's own client asks the language model,
// with the player's key, which never leaves it, and sends only what came of
// it - the route and the glide, as a plan the AI is to fly. The server takes
// it as an input and nothing more: it reads it as a flight plan, checks it
// against its own aircraft as it is, refuses what cannot be flown, and flies
// the rest with its own AI - handing the aircraft to the AI if the player was
// flying it.
struct RouteWaypoint {
    std::string name;
    double latitude_deg = 0.0;
    double longitude_deg = 0.0;
    double altitude_ft = 0.0; // above sea level
    double airspeed_kts = 0.0;
    struct Orbit {
        double radius_m = 0.0;
        std::uint8_t turns = 0; // 0: for ever
        bool right = false;
    };
    std::optional<Orbit> orbit;
    // Flown over rather than by (protocol version 34): flown to and over, and
    // only then turned from - a plan's `flyover`. Never an orbit's.
    bool fly_over = false;
};

// **The runway a route ends on** (protocol version 10), landed on after
// its last waypoint as a plan's `land` is: the landing threshold, and the
// runway from it. The server lands only on a runway of its own collision
// ground's that this one names (frontend/server, fly_route_on).
struct RouteLanding {
    std::string name; // letters, digits and underscores, as a waypoint's
    double latitude_deg = 0.0;
    double longitude_deg = 0.0;
    double elevation_ft = 0.0; // above sea level
    double heading_deg = 0.0;  // true, the direction of landing
    double length_m = 0.0;
};

// **The point a route ends on landing vertically** (protocol version 33),
// as a plan's `land_vertically` is: flown on to after the last waypoint, a
// hover over it `hover_s` seconds, and let down onto it. The server flies it
// only for an aircraft with a lift system at a weight she hovers at
// (copilot::vertical_landing_refusal), and never with a `RouteLanding` too.
struct RouteVerticalLanding {
    std::string name; // letters, digits and underscores, as a waypoint's
    double latitude_deg = 0.0;
    double longitude_deg = 0.0;
    double hover_s = 0.0; // 0 to 600, as a plan's (sim::parse_flight_plan)
};

struct CopilotRoute {
    std::uint8_t aircraft = 0;
    // The airspeed to glide at, for an engine that has stopped; none flies
    // the route's heights and airspeeds.
    std::optional<double> glide_kts;
    std::vector<RouteWaypoint> waypoints; // 1 to most_route_waypoints
    // Landed on after the last waypoint, or none.
    std::optional<RouteLanding> landing;
    // Or landed on vertically after it, or none; never both.
    std::optional<RouteVerticalLanding> vertical_landing;
};

// **The most of each variable-length thing a message may carry.** A reader
// that trusted a count could be told to hold four billion slots by six
// bytes; these are what this protocol will accept, and anything more breaks
// the reader rather than being trimmed.
//
// **Every one of these is chosen so that its message fits in one datagram**,
// and a test holds them to it. They are not generous guesses: the forecast
// this project fetches is nineteen pressure levels and four near-ground
// winds, and a METAR runs to about a hundred characters.
inline constexpr std::size_t most_slots = 4;
inline constexpr std::size_t most_levels = 24;
inline constexpr std::size_t most_near_ground = 4;
inline constexpr std::size_t most_microbursts = 16;
inline constexpr std::size_t most_metar_bytes = 256;
inline constexpr std::size_t most_name_bytes = 64;
// The most fuel tanks an `AIRCRAFT` says the contents of.
inline constexpr std::size_t most_tanks = 32;
inline constexpr std::size_t most_time_bytes = 32;
inline constexpr std::size_t sha256_bytes = 32;
inline constexpr std::size_t most_route_waypoints = 12;
// The longest a weather may blend in over, seconds: a day.
inline constexpr double most_blend_s = 86400.0;
inline constexpr std::size_t most_waypoint_name_bytes = 32;
// The longest reason a refusal gives.
inline constexpr std::size_t most_reason_bytes = 160;
// The most stations a server's weather is made of: world::most_stations.
inline constexpr std::size_t most_weather_stations = 32;
// The longest lesson id an `ASK_LESSON` or a `LESSON` carries.
inline constexpr std::size_t most_lesson_id_bytes = 64;
// The most debrief lines a `LESSON` carries; a longer debrief is cut there.
inline constexpr std::size_t most_debrief_lines = 6;
// The most runways a `RUNWAY_CONDITIONS` carries for each weather.
inline constexpr std::size_t most_runway_conditions = 16;
// The longest runway a `RUNWAY_CONDITIONS` may carry, metres.
inline constexpr double most_runway_m = 20000.0;

// **The most a message body may be**: a datagram (1,232 bytes), less the
// envelope in front of it (6), the sealing - its sequence number and tag
// (8 + 16) - the inside byte saying it is a reliable message (1), and the
// reliable layer's number and acknowledgement (8): 1,193. Nothing fragments,
// so a body larger than this cannot be sent at all. Each figure is held to
// its own constant by `static_assert` in messages.cpp, which may include what
// this header may not.
inline constexpr std::size_t envelope_sealing_and_reliable_header = 6 + 8 + 16 + 1 + 8;
inline constexpr std::size_t most_message_bytes = 1232 - envelope_sealing_and_reliable_header;

// **Writing.** Each returns a body beginning with its message byte, ready
// for `Reliable::send`. None can fail.
//
// **A number that is not one is refused on reading, not on writing.** A NaN
// or an infinity in any floating-point field makes the far end refuse the
// whole message - a NaN position would spread through the floating origin
// and the terrain query, and an infinite duration would never end - and
// `docs/TRANSPORT.md` says so where it says what a reader must refuse. So
// whoever fills one of these in, from a weather report with a field missing
// or from anywhere else, must not put one there: the message would be sent,
// repeated until acknowledged, and thrown away at the other end.
std::vector<std::uint8_t> write(const Lobby& m);
std::vector<std::uint8_t> write(const Session& m);
std::vector<std::uint8_t> write(const Weather& m);
std::vector<std::uint8_t> write(const WeatherAloft& m);
std::vector<std::uint8_t> write(const AircraftDefinition& m);
std::vector<std::uint8_t> write(const TerrainDataset& m);
std::vector<std::uint8_t> write(const ControllerSwap& m);
std::vector<std::uint8_t> write(const Watch& m);
std::vector<std::uint8_t> write(const CopilotRoute& m);
std::vector<std::uint8_t> write(const TakeOverRefused& m);
std::vector<std::uint8_t> write(const LearntLandingRefused& m);
std::vector<std::uint8_t> write(const TrafficInstruction& m);
std::vector<std::uint8_t> write(const RunwayConditions& m);
std::vector<std::uint8_t> write(const AskLesson& m);
std::vector<std::uint8_t> write(const LessonTold& m);
// **A debrief that ends with a line it must keep** - a wreck said last - cut
// to fit `most_debrief_lines` with that line kept, the faults before it
// cut from the end rather than it: the writer cuts at the limit, and would
// cut the last line first.
std::vector<std::string> debrief_ending_with(std::vector<std::string> faults,
                                             const std::string& last);

// Which kind a body is, or nothing if it is empty or a kind this version
// does not know.
std::optional<Message> kind_of(std::span<const std::uint8_t> body);

// **Reading.** Each takes a whole body, message byte and all, and answers
// whether it read as that kind with nothing left over - nothing missing,
// nothing trailing, and no count beyond the limits above. **`out` is
// untouched unless the answer is true**, so a caller cannot act on half a
// message it has been told not to trust.
bool read(std::span<const std::uint8_t> body, Lobby& out);
bool read(std::span<const std::uint8_t> body, Session& out);
bool read(std::span<const std::uint8_t> body, Weather& out);
bool read(std::span<const std::uint8_t> body, WeatherAloft& out);
bool read(std::span<const std::uint8_t> body, AircraftDefinition& out);
bool read(std::span<const std::uint8_t> body, TerrainDataset& out);
bool read(std::span<const std::uint8_t> body, ControllerSwap& out);
bool read(std::span<const std::uint8_t> body, Watch& out);
bool read(std::span<const std::uint8_t> body, TakeOverRefused& out);
bool read(std::span<const std::uint8_t> body, LearntLandingRefused& out);
bool read(std::span<const std::uint8_t> body, TrafficInstruction& out);
bool read(std::span<const std::uint8_t> body, RunwayConditions& out);
bool read(std::span<const std::uint8_t> body, CopilotRoute& out);
bool read(std::span<const std::uint8_t> body, AskLesson& out);
bool read(std::span<const std::uint8_t> body, LessonTold& out);

// Whether `id` is one a lesson may be asked by: 1 to most_lesson_id_bytes
// of `a`-`z`, `0`-`9` and `-`.
bool lesson_id_readable(const std::string& id);

// **The aeroplane a player asks for when joining** (REQUIREMENTS 4.2, decided
// 2026-10-06): the handshake initiation's payload, sealed with it - no
// message of its own, because a server gives a player an aircraft as it
// admits them. Empty: none asked, the server's plan's. Otherwise a `u8`
// length, 1 to `most_asked_aircraft_bytes`, and that many bytes of a
// catalogue id - lower-case letters, digits, `-` and `_` - and then, since
// version 14, either nothing or **the loading asked for**: a `u8` length, 1
// to `most_asked_aircraft_bytes`, and that many bytes of a loading's name
// in her figures file, in the same letters; nothing after.
inline constexpr std::size_t most_asked_aircraft_bytes = 32;
struct AskedAircraft {
    std::string id;
    // Empty: her model's own loading.
    std::string loading;
    bool operator==(const AskedAircraft&) const = default;
};
// Empty for an id that is not one, or a loading that is not one.
std::vector<std::uint8_t> write_asked_aircraft(const std::string& id,
                                               const std::string& loading = "");
// The id asked for, and the loading; nothing for an empty payload or one
// that does not read.
std::optional<AskedAircraft> read_asked_aircraft(std::span<const std::uint8_t> payload);

} // namespace glideslope::net
