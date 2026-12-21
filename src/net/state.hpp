#pragma once

// **What the server sends back**: where every aircraft is, and how far it has
// got through this client's inputs.
//
// **This is the answer to the inputs, and it is why the server is
// authoritative.** A client sends inputs and predicts its own aircraft from
// them; the server flies every aircraft for real and says, at 20 to 30 Hz,
// where they all are. The client reconciles its prediction against its own
// aircraft's line and interpolates everybody else's.
//
// **It is not reliable and must not be.** A state update is worth nothing
// once a newer one exists, so repeating a lost one would deliver stale
// positions late. Each is sent once and rides inside a `SEALED` datagram as
// `Inside::state`; the sealing's replay window throws away an old one that
// arrives late.
//
// **Positions are Earth-centred, Earth-fixed and double precision**, which is
// the project's rule and not a choice made here: the whole world is in play,
// so there is no session origin to be near, and a float's 24 bits of mantissa
// would give half-metre steps at Earth's radius. Velocities and angles are
// floats, because a float holds a velocity in metres a second and an angle in
// degrees to far better than anything can measure them, and 20 aircraft
// twenty times a second is worth the bytes.
//
// **The count is bounded so that a packet always fits one datagram**, and a
// test fills one to its limits and holds it to that.

#include "net/messages.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <span>
#include <string_view>
#include <vector>

namespace glideslope::net {

// Four players and sixteen AI aircraft is what a server may run: `--players`
// is 1 to 4 and `--ai` is 0 to 16.
inline constexpr std::size_t most_aircraft_in_a_state = 20;

// What `your_aircraft` holds when this client has none.
inline constexpr std::uint8_t no_aircraft = 255;

// **The control surfaces a state update carries** (version 15, `0x15`),
// by the JSBSim property each is the deflection of, in the order they are
// written: every property a surfaces file names (data/models/<id>.surfaces,
// gfx/parts.hpp) is one of these four, which a test holds every aircraft's
// files to. Another aircraft is drawn with its surfaces where these put
// them; a model without one of them is sent nought for it.
inline constexpr std::size_t carried_surfaces = 4;
inline constexpr std::array<std::string_view, carried_surfaces> carried_surface_properties = {
    "fcs/left-aileron-pos-rad", "fcs/right-aileron-pos-rad", "fcs/elevator-pos-rad",
    "fcs/rudder-pos-rad"};
// Which of them `property` is, or none.
std::optional<std::size_t> carried_surface(std::string_view property);

// **A surface's deflection on the wire: whole half-degrees, a signed byte**,
// -64 to 63.5 degrees, rounded to the nearest and held at the ends - past
// any surface's travel, and a quarter of a degree at most from what was
// flown, which at a metre of chord is 4 mm. A byte each, because twenty
// aircraft's must fit a datagram beside everything else (below).
std::int8_t surface_on_the_wire(double rad);
double surface_off_the_wire(std::int8_t half_degrees);

// **An aircraft's surfaces as a state update carries them**: each carried
// property's deflection, radians, as `deflection` gives it - none where the
// model has no such property, which is sent as nought. What the server
// writes, and what a test writes the same way.
std::array<std::int8_t, carried_surfaces> surfaces_on_the_wire(
    const std::function<std::optional<double>(const std::string& property)>& deflection);

// **A velocity on the wire: sixteenths of a metre a second, a signed 16-bit
// number**, -2,048 to 2,047.94 m/s, rounded to the nearest and held at the
// ends (version 15; a float before). Six bytes an aircraft are what makes
// room for its surfaces in a full packet; 3 cm/s is a millimetre over the
// 40 ms between updates, and no aircraft in the catalogue flies a third of
// the range.
inline constexpr double velocity_steps_per_mps = 16.0;
std::int16_t velocity_on_the_wire(float mps);

// The kind byte, the clock, the input sequence, the steps owed and the
// round trip (since version 42), this client's own aircraft and the count; then an index, a controller, a condition, the engine
// stopped, three doubles, three sixteenths, three floats and the surfaces'
// four bytes per aircraft. Named so that nothing has to count bytes twice.
inline constexpr std::size_t state_header_bytes = 1 + 8 + 4 + 2 + 2 + 1 + 1;
// What `StatePacket::round_trip_steps` holds before the server has measured one.
inline constexpr std::uint16_t no_round_trip = 0xFFFF;
inline constexpr std::size_t state_per_aircraft_bytes =
    1 + 1 + 1 + 1 + 3 * 8 + 3 * 2 + 3 * 4 + carried_surfaces;

// What `stopped_engine` holds when no engine has stopped.
inline constexpr std::uint8_t no_engine = 255;

// **Whether an aircraft is flying or a wreck.** Collisions are the server's
// to decide (sim/crash.hpp), and every client is told: a wreck stays where it
// hit for a few seconds, then flies again from the start. **And whether its
// engines run** (2026-09-30): flying with an engine stopped is said, so that
// a player's copilot, on the player's machine, knows to glide.
enum class Condition : std::uint8_t {
    flying = 0,
    wrecked = 1,
    engine_stopped = 2,
};
bool known_condition(std::uint8_t value);

// One aircraft, as the wire carries it.
struct AircraftState {
    // The server's own number for this aircraft, steady for as long as it
    // flies. Not a slot: an AI aircraft has no slot.
    std::uint8_t index = 0;
    Controller controller = Controller::nobody;
    Condition condition = Condition::flying;
    // **Which engine has stopped** (version 04): the first, by its number
    // from 0, when `condition` is `engine_stopped`, and `no_engine` exactly
    // when it is not - so that a predicting client stops the one the server
    // did, not a guess.
    std::uint8_t stopped_engine = no_engine;
    // Earth-centred, Earth-fixed, metres.
    double x_m = 0.0;
    double y_m = 0.0;
    double z_m = 0.0;
    // The same frame, metres a second: in sixteenths of one on the wire.
    float vx_mps = 0.0F;
    float vy_mps = 0.0F;
    float vz_mps = 0.0F;
    // Local, degrees.
    float heading_deg = 0.0F;
    float pitch_deg = 0.0F;
    float roll_deg = 0.0F;
    // **Its control surfaces' deflections, as the wire has them**: half
    // degrees, in `carried_surface_properties`' order (version 15) - so
    // that another aircraft is drawn with its surfaces where its flight
    // model has them, not still.
    std::array<std::int8_t, carried_surfaces> surfaces{};

    bool operator==(const AircraftState&) const = default;
};

// **The client's own aircraft's motion**, which only its own state update
// carries - the rest of the packet says where every aircraft is for drawing
// it; this is what the client's prediction is put right by (sim::Motion,
// sim::Prediction). Metres, the quaternion from north-east-down to the body,
// metres a second and radians a second along the body's axes.
//
// **And how far into its newest input the server had flown it**: the server
// flies an input from when it arrives, so an input the network made late is
// flown late and for however long it is until the next one - not for as long
// as it was flown on the client's screen. With the clock, it says at which
// step of the server's the input began, and so how far the server's clock is
// from the client's: what the client places this motion on its own clock by,
// to fly forward again from there (sim::Prediction). Saturates at 65,535,
// which is nine minutes of one input.
//
// What `OwnMotion::stovl_height_asked_ft` is when no law flies her lift
// system; any other value below nought is refused.
inline constexpr float no_stovl_law = -1.0F;

struct OwnMotion {
    double x_m = 0.0; // Earth-centred, Earth-fixed
    double y_m = 0.0;
    double z_m = 0.0;
    std::array<float, 4> attitude{};
    std::array<float, 3> uvw_mps{};
    std::array<float, 3> pqr_radps{};
    // Steps of 1/120 s flown on `last_input_applied` when this was taken.
    std::uint16_t steps_into_input = 0;
    // **And the steps the server let slip while it flew them** (since
    // version 41): steps that came due on its clock and that it never flew,
    // behind real time past what it catches up. A client counting the steps
    // owed at a join on its own clock from her initiation counts these as
    // flown, and flew them: 179 and 180 steps too far with a giving held 600
    // steps and 180 let slip (docs/status/
    // 2026-12-20-the-server-says-what-it-let-slip-and-a-join-counts-it.md).
    // Saturates at 65,535, as the steps do.
    std::uint16_t slipped_into_input = 0;
    // **The height above the ground her STOVL transition law is asked to
    // hold**, ft, when this was taken - or `no_stovl_law` when no law flies
    // her lift system (since version 13). Each end seeds it from her height
    // as it sees her at the selector and the stick moves both alike from
    // there, so a prediction that was off then held the difference for as
    // long as the law flew her: told this, it is put right with the motion
    // (sim::Prediction).
    float stovl_height_asked_ft = no_stovl_law;
    // **And her wing-borne autopilot's pitch integral**, degrees, while that
    // law flies her with an autopilot (sim::Transition::Carried); none
    // otherwise, and always none with no law. Seeded on each side when the
    // law is made, a step apart when her selector reached the server a step
    // off, and kept apart by the same motion put back at every word: 21 mm
    // at the median, nearly 3 degrees of pitch (PROJECT_STATUS.md,
    // 2026-10-16). Since version 13.
    std::optional<float> stovl_pitch_integral_deg;
    // **And what that autopilot's speed capture holds**
    // (sim::Autopilot::SpeedHeld), told with the pitch integral and only with
    // it: whether it holds the speed, whether early, the climb it holds back
    // to, ft/min, and its throttle integral. Latched on a hair of her speed's
    // trend, one end's held and the other's not, and nothing put them
    // together again. Since version 32.
    struct SpeedHeld {
        bool holding = false;
        bool early = false;
        float climb_limit_fpm = 0.0F;
        float throttle_integral = 0.0F;
        bool operator==(const SpeedHeld&) const = default;
    };
    SpeedHeld stovl_speed_held;
    // **And what of her flight controls her catalogue tells**
    // (sim::Aircraft::told): the state of a law in her model that her
    // prediction cannot work out from her motion - an F-35B's pitch law's
    // integrator, its path's angle a step before, its weight fading in -
    // in her catalogue's order, at most `most_told`; none for most models.
    // Flown on from the prediction's own, the two ends' integrators stayed
    // apart once their sticks had differed: her pitch 0.16 degree off
    // (docs/status, 2026-12-17). Since version 39.
    std::vector<float> told;

    bool operator==(const OwnMotion&) const = default;
};

// The most values of her flight controls an own motion tells
// (sim::most_told, which a test holds to this).
inline constexpr std::size_t most_told = 6;

// The height asked of her STOVL law, or none where no law flies her, as a
// prediction takes it (sim::Prediction::reconcile).
inline std::optional<double> stovl_height_asked(const OwnMotion& m) {
    if (m.stovl_height_asked_ft == no_stovl_law) {
        return std::nullopt;
    }
    return static_cast<double>(m.stovl_height_asked_ft);
}

// The pitch integral, as a prediction takes it.
inline std::optional<double> stovl_pitch_integral(const OwnMotion& m) {
    if (!m.stovl_pitch_integral_deg) {
        return std::nullopt;
    }
    return static_cast<double>(*m.stovl_pitch_integral_deg);
}

// The flag and the motion after it: three doubles, ten floats, the steps
// and the steps let slip, the height asked, the pitch integral's flag and value, and the speed held:
// its two flags in a byte, and two floats; and the told values' count in a
// byte, and `most_told` floats, nought past the count.
inline constexpr std::size_t own_motion_bytes =
    1 + 3 * 8 + 10 * 4 + 2 + 2 + 4 + 1 + 4 + 1 + 2 * 4 + 1 + most_told * 4;

// **The controls of the aircraft this client is watching** (`WATCH`), which
// only its own state update carries: riding along in another aircraft shows
// what its pilot, a person's or the AI's, is doing with the controls. There is
// no room for every aircraft's in a full packet, so one client is told of the
// one it watches. Each control is a 16-bit fraction, as inputs are
// (net/inputs.hpp): the aileron and rudder (right positive) and elevator (back
// positive) from -1 to 1, the throttle and flaps from 0 to 1, the gear -
// down at 1 - or none where it does not retract, the speedbrake lever -
// out at 1 - or none where it has no speedbrakes (since version 06), and the
// pitch trim, nose up positive, and the roll and yaw trim, as the aileron
// and rudder, each from -1 to 1 (since version 0F): what a player's client
// keeps of the trim the server held her on until her first input
// (frontend::keep_held); and last her held trim, -1 to 1, or none where her
// model has none (since version 0F): the deflection after a fly-by-wire pitch
// loop the server holds her at (tools/make_f22.py, "The held trim"), which no
// control sets, and which her client's prediction is put at
// (sim::Prediction::held_by_server).
struct Watched {
    std::uint8_t aircraft = 0;
    double aileron = 0.0;
    double elevator = 0.0;
    double rudder = 0.0;
    double throttle = 0.0;
    double flaps = 0.0;
    std::optional<double> gear;
    std::optional<double> speedbrake;
    double pitch_trim = 0.0;
    double roll_trim = 0.0;
    double yaw_trim = 0.0;
    std::optional<double> held_trim;
    // Her mixture and propeller levers (since 0F, after the held trim): an
    // airborne start sets them as her book flies there.
    double mixture = 1.0;
    double propeller = 1.0;
    // **Where her flaps are**, 0 up to 1 fully down over their travel
    // (since 19, last; over a kinematic's travel since 1A -
    // sim::Aircraft::flaps_at): not
    // the lever, which `flaps` says. They part while her flaps move - for
    // a minute in the S.23, whose motor winds them - and a client joining
    // her begins its prediction with her flaps here, then runs them to the
    // lever as the server does.
    double flaps_at = 0.0;
    // **The number of the `WATCH` these answer** (since 38, last): the
    // newest asking the server took from this client (net::Watch::asking).
    // Not in a `GIVEN_STATE`'s levers, which no asking answers: 0 there.
    std::uint16_t asking = 0;
    // **Where that asking was read, on the server's clock, from this word**
    // (since 40, last): the step an input read with it was due at
    // (net::HeldInputs), less every step the server has let slip since,
    // less this word's step. An input sent a round trip after the asking
    // lands that round trip on from that step, however much the server was
    // behind real time when it sent this word, catching up after it, or
    // letting slip before it: so a client joining on her levers places her
    // first words from it, not from this word's step alone. Beside 40 busy
    // loops the server was hundreds of steps behind as it answered, and her
    // first words were placed up to 382 steps off (docs/status/
    // 2026-12-18-a-joins-steps-owed-counted-beside-a-loaded-server.md).
    // Not in a `GIVEN_STATE`'s levers: 0 there.
    std::int16_t asked_due_on = 0;

    bool operator==(const Watched&) const = default;
};

// Her levers alone: ten controls, the held trim, the mixture and propeller
// levers, and where her flaps are.
inline constexpr std::size_t watched_levers_bytes = 14 * 2;
// The flag, the aircraft's number, her levers, the asking answered, and
// where it was read.
inline constexpr std::size_t watched_bytes = 1 + 1 + watched_levers_bytes + 2 + 2;
// What the gear is written as where it does not retract, and the speedbrake
// lever where there are no speedbrakes, and the held trim where there is none.
inline constexpr std::int16_t gear_fixed = -32768;
inline constexpr std::int16_t no_speedbrakes = gear_fixed;
inline constexpr std::int16_t no_held_trim = gear_fixed;

// **The steps owed as a state update says them** (`StatePacket::steps_owed`):
// none below nought, and 65,535 for that many or more.
std::uint16_t steps_owed_said(std::int64_t owed);
// **And the round trip** (`StatePacket::round_trip_steps`): a ping's
// seconds in the simulation's steps (`steps_per_second`, sim's), rounded, to at most `no_round_trip` less one;
// `no_round_trip` where none has been measured (below nought, or not a
// number).
std::uint16_t round_trip_said(double ping_s, double steps_per_second);

struct StatePacket {
    // The simulation's clock, seconds since the session began. What the
    // client interpolates against.
    double simulation_time_s = 0.0;
    // The newest input sequence from *this* client that the server has
    // applied. A client reconciles everything it has predicted after this.
    std::uint32_t last_input_applied = 0;
    // **The steps the server owed as it sent this** (since version 42):
    // due on its clock and not yet flown, which it flies after this word and
    // before any input read now - so a client joining without asking for
    // her levers, begun on this word, counts them as hers to fly. Beside 40
    // busy loops they were 0 to 321, and a plain join that did not count
    // them was placed -306 to +182 steps off (docs/status/
    // 2026-12-21-a-plain-predict-join-counts-what-the-server-owes-at-her-word.md).
    // Saturates at 65,535.
    std::uint16_t steps_owed = 0;
    // **And this client's round trip, as the server last measured it**, in
    // steps of 1/120 s (since version 42): its ping answered, at the
    // server's end, so with the server's own delay in reading it.
    // `no_round_trip` before it has measured one; saturates one short.
    std::uint16_t round_trip_steps = no_round_trip;
    // **Which of the aircraft below is this client's own**, by index, or
    // `no_aircraft`. A client cannot reconcile its prediction without knowing
    // which line is its own, and it is here rather than in a `SESSION`
    // message because this packet is already sealed to one client and already
    // carries one thing meant only for them - `last_input_applied`.
    std::uint8_t your_aircraft = no_aircraft;
    std::vector<AircraftState> aircraft;
    // This client's own aircraft's motion, when it has one.
    std::optional<OwnMotion> yours;
    // The controls of the aircraft this client is watching, when it is.
    std::optional<Watched> watched;

    bool operator==(const StatePacket&) const = default;
};

// The bytes of a state packet, `Inside::state` first. Nothing if it holds
// more than `most_aircraft_in_a_state` aircraft, or a number that is not one
// - a lever of the watched aircraft's among them.
std::optional<std::vector<std::uint8_t>> write_state(const StatePacket& state);

// A state packet out of a sealed body's plaintext. Nothing if it is not one:
// too short, too long, the wrong kind, too many aircraft, anything left over
// at the end, a controller or a condition this version does not know, or a
// non-finite
// number.
std::optional<StatePacket> read_state(std::span<const std::uint8_t> body);

// **Her STOVL law as it flies her, for a client given her while it does**
// (`LAW_STATE`, protocol version 10): sent by the server, reliably, to the
// client it gives an aircraft to - joining, joining again on its key, or
// taking her over - when its first state update for her says a law flies
// her lift system (`OwnMotion::stovl_height_asked_ft` not `no_stovl_law`),
// and to no other. **Self-contained**: the server's step, the client's newest
// input applied and her own motion as a state update carries them, and the
// law's whole state at that step, so that a client puts its prediction there
// and flies its own inputs since forward from it, as from a correction,
// without pairing it with any state update. Until it arrives such a client
// does not predict her. A client's prediction begun on a model just loaded
// has the fan's doors shut, so its own law was made wing-borne whatever the
// server's was, and level where the server's held her pilot's bank: through
// a server, PROJECT_STATUS.md, 2026-10-22.
//
// The law's numbers are the simulation's (sim::Controller::LawState), as
// `f64`: what she is commanded and holds is sent exactly, once.
struct LawState {
    std::uint8_t aircraft = 0;
    double simulation_time_s = 0.0;
    std::uint32_t last_input_applied = 0;
    OwnMotion motion;
    // The law's stage: 0 wing-borne, 1 converting, 2 jet-borne, 3 hovering.
    std::uint8_t stage = 0;
    // Whether a wing-borne autopilot flies her (wing-borne, or converting
    // forward); and which way it was last asked, if it has been.
    bool autopilot = false;
    std::optional<bool> last_asked_hover;
    double height_asked_ft = 0.0;
    double heading_deg = 0.0;
    double bank_held_deg = 0.0;
    double hover_base_ft = 0.0;
    double speed_asked_kt = 0.0;
    double pitch_from_deg = 0.0;
    double speed_from_kt = 0.0;
    double back_pitch_from_deg = 0.0;
    double throttle_integral = 0.0;
    double angle_integral_deg = 0.0;
    double elevator_integral = 0.0;
    double fan_integral = 0.0;
    double post_integral = 0.0;
    double pitch_integral_deg = 0.0;
    // **The rest her wing-borne autopilot carries**, with one: its numbers and
    // flags, in sim::Autopilot::Carried's order.
    static constexpr std::size_t autopilot_numbers = 31;
    static constexpr std::size_t autopilot_flags = 11;
    // Of those numbers, the most bank she sustains: what it asks is held
    // between this and its negative, so it is never under nought.
    static constexpr std::size_t autopilot_most_bank = 6;
    struct AutopilotCarries {
        std::array<double, autopilot_numbers> numbers{};
        std::array<bool, autopilot_flags> flags{};
        bool operator==(const AutopilotCarries&) const = default;
    };
    AutopilotCarries autopilot_carries;
    // The lever latched at the selection, until it moves; and taken back or
    // over in STOVL mode, the selector then, held until it moves, and
    // whether she is selected while it is (false where none is held).
    std::optional<double> lever_at_selection;
    std::optional<double> selector_at_take_back;
    bool selected_at_take_back = false;
    // **The controls the law last gave her**: the elevator, aileron, rudder,
    // throttle, flaps, gear, and pitch, roll and yaw trim.
    std::array<double, 9> controls{};
    // **And her lift system's commands**: STOVL mode, the nozzle, the fan's
    // vanes, the fan's share, the roll posts, the nozzle's swivel, the
    // thrust's split; and where it stands - the doors' travel, the nozzle,
    // the vanes.
    std::array<double, 7> lift{};
    std::array<double, 3> positions{};
    // **The hover law, hovering**: where it stood, its heading and point,
    // its integrals, and whether it is flying a ground speed asked.
    struct Hovering {
        double standing_ft = 0.0;
        double heading_deg = 0.0;
        double latitude_deg = 0.0;
        double longitude_deg = 0.0;
        double throttle_integral = 0.0;
        double fan_integral = 0.0;
        double post_integral = 0.0;
        bool translating = false;
        bool operator==(const Hovering&) const = default;
    };
    std::optional<Hovering> hover;

    bool operator==(const LawState&) const = default;
};
inline constexpr std::uint8_t law_stages = 4;
inline constexpr std::uint8_t law_stage_converting = 1;
inline constexpr std::uint8_t law_stage_hovering = 3;

// Its bytes, `LAW_STATE` first; nothing for a number that is not one, a
// stage past hovering, or a hover law where she is not hovering or none
// where she is.
std::optional<std::vector<std::uint8_t>> write_law_state(const LawState& m);
// Read whole, as the reliable messages are: `out` untouched unless true.
bool read(std::span<const std::uint8_t> body, LawState& out);

// **Her engines and flight controls as the server flies her, for a client
// given her** (`GIVEN_STATE`, protocol version 28; her levers since 29): sent by the server,
// reliably, to the client it gives an aircraft to - joining, joining again
// on its key, taking her over or taking her back - with the state update
// that first carries her motion, and to no other. **Self-contained**, as
// `LAW_STATE` is: the server's step, the client's newest input applied and
// her own motion as that update carries them, and what a replay begins from
// besides the motion at that step (sim::ReplayState) - each engine's
// propeller or rotor rpm, a turbine's N1 and N2 and phase, a piston's
// manifold pressure; every readable and writable value of her flight
// controls, in her model's order; and each tank's contents. A client taking
// her over begins its prediction there, not from the aircraft it left's
// engines and actuators: through a take-over a C172P's prediction was put
// right at the first word after by 24 mm with her levers apart from the
// stick left, 0.3 mm with this (docs/status, 2026-12-05).
//
// **Said in parts**, each a message of its own: an S.23's 160 flight-control
// values do not fit one. Every part carries the aircraft, the step, its
// number and how many there are, and a run of the flight controls; the
// first carries the rest. A client takes her up once it has every part of
// one step's (net::Told).
struct GivenState {
    std::uint8_t aircraft = 0;
    double simulation_time_s = 0.0;
    std::uint32_t last_input_applied = 0;
    OwnMotion motion;
    struct Engine {
        double rpm = 0.0;
        // Where her engine has one: a spool's N1 and N2, percent; a piston's
        // manifold pressure, pascals; a turbine's phase as JSBSim numbers it.
        std::optional<double> n1;
        std::optional<double> n2;
        std::optional<double> manifold_pa;
        std::optional<std::uint8_t> phase;
        bool operator==(const Engine&) const = default;
    };
    std::vector<Engine> engines;
    std::vector<double> controls;
    std::vector<double> tank_lbs;
    // **Her levers at that step** (since protocol 29), as `WATCH` says them
    // (frontend::levers_of) - or, while a STOVL law flies her, the input
    // the server holds her on (frontend::levers_held) - the aircraft's
    // number the header's: what the server holds her on until her person's
    // first input. Her client puts
    // its stick and her prediction's held controls at them, asking nothing:
    // asked by a `WATCH` of her own, and never said, the client's first
    // input sent the stick of the aircraft it left, and its prediction flew
    // that stick where the server held her on hers (docs/status, 2026-12-06).
    Watched levers;
    // **Her brakes and her STOVL selector as the server holds her on them**
    // until her person's first input (since protocol 36), each 0 to 1:
    // `held`'s, for every aircraft. Her levers do not say them. Joined again
    // on her key while her law flew her, her client flew its first steps on
    // brakes off and on a selector worked out from `LAW_STATE`, where the
    // server flew the brakes and selector of the client before
    // (docs/status/2026-12-15-an-f35b-joined-on-her-key-is-told-her-brakes-
    // and-selector.md).
    double left_brake = 0.0;
    double right_brake = 0.0;
    double selector = 0.0;
    // **None to say**: the server could not write hers (a number not one,
    // a count past its limit) or send it, and says so, so that her client
    // begins her without it rather than waiting for ever. Nothing but the
    // aircraft and the step is said with it.
    bool none = false;

    bool operator==(const GivenState&) const = default;
};
inline constexpr std::size_t most_given_engines = 8;
inline constexpr std::size_t most_given_controls = 1024;
inline constexpr std::size_t most_given_parts = 16;
// The highest phase JSBSim numbers an engine's (a turbine's trim, 6); a
// turboprop's highest is 4, which her client's model judges, as the reader
// knows no engine's kind (sim::Aircraft::set_replay_state).
inline constexpr std::uint8_t most_given_phase = 6;
// **The most a part is**, bytes: well inside `most_message_bytes` (1,193),
// what a sealed datagram has room for once its envelope, sealing, inside
// byte and reliable header are paid. That limit once counted no sealing
// (1,218), and an S.23's first part written to it was refused by the socket
// and sent again for ever, her client never given her (docs/status,
// 2026-12-05).
inline constexpr std::size_t most_given_part_bytes = 1024;

// Its parts' bytes, `GIVEN_STATE` first, each within `most_given_part_bytes`;
// nothing for a number that is not one (her levers' too), a tank below nought, or more
// engines, values or tanks than it may carry.
std::optional<std::vector<std::vector<std::uint8_t>>> write_given_state(const GivenState& m);
// **That there is none to say**, for `aircraft` at that step: one part of
// none (its count of parts nought), and nothing after its header.
std::vector<std::uint8_t> write_given_none(std::uint8_t aircraft, double simulation_time_s);
// **One part, read**: what it carries of the whole, put in `out` - the
// header and its run of controls always, the rest where it is the first -
// and which part it is of how many, and where its run begins. Nothing is
// put unless it is read whole.
struct GivenPart {
    std::uint8_t part = 0;
    std::uint8_t parts = 0;
    std::uint16_t controls = 0;
    std::uint16_t first = 0;
    GivenState state;
};
bool read(std::span<const std::uint8_t> body, GivenPart& out);

// How many bytes a packet carrying `count` aircraft takes.
std::size_t state_bytes(std::size_t count, bool with_yours = false,
                        bool with_watched = false);

} // namespace glideslope::net
