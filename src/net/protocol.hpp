#pragma once

// The wire format: the envelope every datagram begins with, and the reading
// and writing of the values inside one.
//
// **Everything that comes off the wire is hostile until it has been read.**
// A `Reader` never runs off the end of its buffer and never throws: it marks
// itself broken and answers zero from then on, so a caller may read a whole
// message and ask once, at the end, whether any of it was real. That is what
// lets the parsers be fuzzed without a crash being the expected outcome.
//
// **Byte order is little-endian**, and every integer is fixed-width. The
// machines this runs on are all little-endian, so nothing is swapped in
// practice; saying so is what lets a third party write a client.
//
// **Floating point is not sent.** A double is sent as its IEEE-754 bits in a
// fixed-width integer, which has one representation rather than a compiler's
// choice of one.
//
// docs/TRANSPORT.md describes all of this byte for byte, including what the
// transport does not claim. This header and that document must agree; a test
// holds them to it.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace glideslope::net {

// **This project's own magic**, so that a gearstick client and a glideslope
// server refuse each other at the first four bytes rather than somewhere
// deeper and less clearly.
inline constexpr std::array<std::uint8_t, 4> magic{'G', 'L', 'D', 'S'};

// The version of the wire format. A datagram of any other version is refused.
//
// **It moves with the collision ground too.** A server and a client predicting
// on different ground drift for a reason nothing measures, so a change to the
// ground under runways - its rules (`world::collision_ground_rules`) or the
// runways it is made from (`assets/runways/strips.csv`) - is a change of
// version, and a test pins the three together. Version 2: the ground under
// runways, rules 1, strips of 2026-10-01. Version 3: the same ground, and a
// server that tells each client the session, the lobby, the ground it
// collides on and the weather it flies (REQUIREMENTS.md 6.3) - a `WEATHER`
// with when it changed, over how long, and whether a forecast follows.
// Version 4: the same ground, rules 1, and the aeroplane a player asks for
// and the engine stopped named. Version 5: the same strips, rules 2 - where
// runways overlap the nearest wins, so that one's shoulder no longer pulls
// another's pavement. Version 6: the same ground, and a watched aircraft's
// speedbrake lever in a state update. Version 7: the same ground, and a
// take-over the server refuses said to the client that asked (`TAKE_OVER_REFUSED`).
// Version 8: the same ground, and `CONTROLLER_SWAP` asking for, and
// announcing, the learnt landing. Version 9: the same ground, and the learnt
// landing refused said to the client that asked, and why
// (`LEARNT_LANDING_REFUSED`). Version 10 (`0A`): the same ground, and a
// copilot's route that may end in a landing (`COPILOT_ROUTE`). Version 11
// (`0B`): the same ground, and the runways the server's weather lays a
// condition on, and until when they stay wet (`RUNWAY_CONDITIONS`). Version
// 12 (`0C`): the same ground, and nineteen controls in an input frame, the
// STOVL mode selector last. Version 13 (`0D`): the same ground, and the
// height her STOVL law holds in a client's own motion. Version 14 (`0E`): the
// same ground, and the loading a player asks for after the aeroplane in the
// initiation's payload, and an aircraft's loading in `AIRCRAFT`. Version 15
// (`0F`): the same ground, the pitch, roll and yaw trim among the watched
// aircraft's controls in a state update, and the roll and yaw trim in an
// input frame, so that a player's client keeps the trim the server held her
// on. Version 16 (`10`): the same ground, and her STOVL law's whole state
// told to a client given her while it flies her (`LAW_STATE`). Version 17
// (`11`): the same ground, and an instruction to a person for other traffic
// (`TRAFFIC_INSTRUCTION`). Version 18 (`12`): the same ground, and the
// weather of several stations, each in a slot: `WEATHER`,
// `WEATHER_ALOFT` and `RUNWAY_CONDITIONS` say which, and `WEATHER` when the
// stations last changed. Version 19 (`13`): the same ground, and every
// input frame names the client's step it was sent at. Version 20 (`14`): the
// same ground, and the initiation's payload begins with the fingerprint of
// the client's controls' layout, so that a client of another layout is
// refused at the handshake by name (`WRONG_LAYOUT`) rather than let in and
// its every input dropped as the wrong length, or flown as another control.
// Version 21 (`15`): the same ground, and every aircraft's control surfaces
// in a state update - its ailerons, elevator and rudder, a byte each - with
// its velocity in sixteenths of a metre a second to make room for them, so
// that another aircraft is drawn with its surfaces moving. Version 22
// (`16`): the same ground, and a lesson asked for its own aircraft by a
// client (`ASK_LESSON`), and what the server's instructor says of it as it
// goes - refused, each stage, and the hand-over with the debrief (`LESSON`).
// Version 23 (`17`): the same ground, and her own flying of the lesson after
// the hand-over told as she flies it - each stage, and her own debrief, apart
// from the demonstration's (`LESSON`'s parts `FLYING` and `DEBRIEFED`).
// Version 24 (`18`): the same ground, and each of her fuel tanks' contents
// in `AIRCRAFT`, sent again when she is given back to a person, so that her
// client predicts her as heavy as the server flies her.
// Version 25 (`19`): the same ground, and where the watched aircraft's
// flaps are, after her levers, so that a client joining her begins her
// flaps there and not at the lever - the S.23's motor winds them for a
// minute.
// Version 26 (`1A`): the same ground and the same bytes, and where her flaps
// are said over their travel - a kinematic's output from its first setting
// to its last (sim::Aircraft::flaps_at) - not as `fcs/flap-pos-norm`, which
// a client cannot put a kinematic's flaps at, and which the 737's normaliser
// bends (20 degrees of her 40 is 0.6875 of it), so that a client taking her
// over or back begins every aeroplane's flaps where the server's are.
// Version 27 (`1B`): the same ground, and `LAW_STATE`'s flag `80`, whether
// she is held in STOVL mode while her selector is held at a take-back or
// over - not, where her law was converting her back - so that her client
// goes on converting her back with the server (2026-12-03).
// Version 28 (`1C`): the same ground, and her engines and flight controls
// told to a client given her (`GIVEN_STATE`), so that a client taking her
// over begins her prediction from the server's, not the aircraft it left's
// (2026-12-05).
// Version 29 (`1D`): the same ground, and her levers in `GIVEN_STATE`'s
// first part, so that a client taking her over or joining her again puts
// its stick and her prediction at them without a `WATCH` answered: never
// answered, its first input sent the stick of the aircraft it left
// (2026-12-06).
// Version 30 (`1E`): the same ground, and what her flight controls'
// integrators, filters and actuators carry from step to step in
// `GIVEN_STATE`'s values, which a client of `1D` would refuse the count of; and the ground beneath
// the air's lift and thermals blended over the lift's lattice, so that both
// ends fly one air (2026-12-08).
// Version 31 (`1F`): the same ground, and all that her STOVL law's wing-borne
// autopilot carries in `LAW_STATE`, not its pitch integral alone, so that a
// client given her wing-borne or converting flies the server's and not one
// engaged afresh (2026-12-09).
// Version 32 (`20`): the same ground, and what her STOVL law's wing-borne
// autopilot's speed capture holds in every state update's own motion, so that
// a capture one end took up and the other did not is put right (2026-12-09).
// Version 33 (`21`): the same ground, and a `COPILOT_ROUTE` that may end in
// a vertical landing on a point, which a server of `20` would refuse to read
// (2026-12-10).
// Version 34 (`22`): the same ground, and a `COPILOT_ROUTE` whose waypoint
// may be flown over rather than by - its kind 2, which a server of `21` would
// refuse to read (2026-12-10).
// Version 35 (`23`): the same ground, and a `COPILOT_ROUTE` of a landing
// alone, no waypoint before it, which a server of `22` would refuse to read
// (2026-12-11).
// Version 36 (`24`): the same ground, and a `GIVEN_STATE` that says her
// brakes and her STOVL selector as the server holds her on them, which a
// client of `23` would refuse to read (2026-12-15).
// Version 37 (`25`): the same ground, and each copy of an initiation
// numbered after its Noise message, and the number of the copy heard first
// in the answer's payload, so that a client whose first copy was lost counts
// the steps owed at its join from the one heard (2026-12-16).
// Version 38 (`26`): the same ground, and a `WATCH` that numbers its asking,
// and the watched aircraft's controls in a state update saying the number of
// the asking they answer, so that a client that asked again counts the round
// trip of the one answered (2026-12-17).
// Version 39 (`27`): the same ground, and what of her flight controls her
// catalogue tells in every own motion - an F-35B's wing-borne pitch law's
// integrator - so that a prediction whose stick once differed from the
// server's is put back to the server's law, not left on its own
// (2026-12-17).
// Version 40 (`28`): the same ground, and the watched controls in a state
// update saying where the asking they answer was read on the server's
// clock, from that word, so that a client joining on her levers beside a
// server behind real time counts what it catches up and lets slip
// (2026-12-18).
// Version 41 (`29`): the same ground, and every own motion saying the steps
// the server let slip while it flew her on her newest input, beside the
// steps it flew, so that a client joining under her law counts what its
// own clock cannot tell from steps flown (2026-12-20).
// Version 42 (`2a`): the same ground, and every state update saying the
// steps the server owed as it sent it and the client's round trip as the
// server last measured it, so that a client joining without asking for her
// levers, begun on a word seconds late, counts what the server flies before
// an input sent now (2026-12-21).
inline constexpr std::uint8_t protocol_version = 42;

// The six bytes every datagram begins with: four of magic, one of version,
// one of type.
inline constexpr std::size_t envelope_size = 6;

enum class Type : std::uint8_t {
    // The two halves of the handshake. Their bodies are the Noise handshake's
    // own and are not read by anything here.
    handshake_initiation = 1,
    handshake_response = 2,
    // A sealed datagram: everything after the envelope is ciphertext.
    sealed = 3,
    // Refused, with a reason. Sent in the clear, because there may be no
    // session to seal it with.
    refusal = 4,
};

// Whether `type` is one this version knows.
bool known_type(std::uint8_t type);

// Why a datagram was refused. Sent as one byte; a reason this version does
// not know reads as `unknown`.
enum class Refusal : std::uint8_t {
    unknown = 0,
    not_this_protocol = 1, // the magic was someone else's
    wrong_version = 2,
    unknown_type = 3,
    too_short = 4,
    server_full = 5,
    bad_handshake = 6,
    dropped = 7, // the operator dropped this key, for the rest of the server's run
    // The client's controls' layout is not the server's, or it said none
    // (net::read_joining), since version 20.
    wrong_layout = 8,
};

// **A refusal by its name**, as docs/TRANSPORT.md gives it: `SERVER_FULL`,
// `WRONG_LAYOUT`. A byte this version does not know is `UNKNOWN`.
Refusal refusal_of(std::uint8_t reason);
const char* refusal_name(Refusal why);

struct Envelope {
    std::uint8_t version = protocol_version;
    Type type = Type::sealed;
};

// **Writes the wire format.** Appends to its own buffer; it cannot fail.
class Writer {
public:
    void u8(std::uint8_t v);
    void u16(std::uint16_t v);
    void u32(std::uint32_t v);
    void u64(std::uint64_t v);
    void i32(std::int32_t v);
    void f64(double v);
    // A float as its IEEE-754 bits, four bytes. Used where a double's range
    // buys nothing - a velocity, an angle - and the bytes are worth saving.
    // Never for a world position, which is double everywhere in this project.
    void f32(float v);
    // A string as a two-byte length and that many bytes. A string longer
    // than 65,535 bytes is cut, because a length that cannot be written is
    // worse than a string that is shorter than asked.
    void text(std::string_view v);
    void bytes(std::span<const std::uint8_t> v);

    const std::vector<std::uint8_t>& out() const { return out_; }
    std::vector<std::uint8_t> take() { return std::move(out_); }
    std::size_t size() const { return out_.size(); }

private:
    std::vector<std::uint8_t> out_;
};

// **Reads the wire format, and never runs off the end.** Every read that
// cannot be satisfied marks the reader broken and returns zero; once broken
// it stays broken. `ok()` at the end is the only thing worth believing.
class Reader {
public:
    explicit Reader(std::span<const std::uint8_t> in) : in_(in) {}

    std::uint8_t u8();
    std::uint16_t u16();
    std::uint32_t u32();
    std::uint64_t u64();
    std::int32_t i32();
    double f64();
    float f32();
    // At most `most` bytes; a longer string breaks the reader rather than
    // being cut, because a caller asking for a bounded string has said what
    // it will accept.
    std::string text(std::size_t most = 4096);
    std::vector<std::uint8_t> bytes(std::size_t count);

    bool ok() const { return ok_; }
    std::size_t left() const { return ok_ ? in_.size() - at_ : 0; }
    // Nothing unread, and nothing went wrong.
    bool done() const { return ok_ && at_ == in_.size(); }

private:
    bool take(std::size_t count);

    std::span<const std::uint8_t> in_;
    std::size_t at_ = 0;
    bool ok_ = true;
};

// Writes the envelope to the front of a new buffer.
Writer begin(Type type);

// **Which copy of an initiation this is** (since version 37): a
// `HANDSHAKE_INITIATION`'s body is the Noise message and then two bytes
// numbering the copy, 0 for the first and one more for each resend, the
// Noise message the same in every copy. The server says in its answer's
// payload the number of the copy that made the session, and counts the
// steps it holds a joining aircraft on (`steps_into_input`) from hearing it:
// so a client whose first copy was lost counts from the copy that was heard,
// not from the first sent (docs/status/
// 2026-12-16-the-steps-owed-at-a-join-count-from-the-copy-heard.md).
inline constexpr std::size_t copy_number_size = 2;
// The initiation datagram `datagram` (envelope, Noise message and its copy's
// number) numbered `copy` instead.
void number_copy(std::vector<std::uint8_t>& datagram, std::uint16_t copy);
// A body read as its Noise message and its copy's number; nothing for one
// too short to carry the number.
struct InitiationCopy {
    std::span<const std::uint8_t> noise;
    std::uint16_t copy = 0;
};
std::optional<InitiationCopy> read_initiation_copy(std::span<const std::uint8_t> body);
// The answer's payload: the number of the copy heard first.
std::vector<std::uint8_t> write_copy_heard(std::uint16_t copy);
std::optional<std::uint16_t> read_copy_heard(std::span<const std::uint8_t> payload);

// Reads an envelope. Returns the reason it is not one on failure; the reader
// is left positioned after the envelope on success.
//
// **The magic is checked before the version**, so that a datagram from
// another protocol is told what it is rather than being told its version is
// wrong.
bool read_envelope(Reader& reader, Envelope& out, Refusal& why);

} // namespace glideslope::net
