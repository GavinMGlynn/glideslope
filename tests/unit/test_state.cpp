#include "harness.hpp"

#include "frontend/law_told.hpp"

#include "net/asking_read.hpp"
#include "net/inputs.hpp"
#include "net/inside.hpp"
#include "net/protocol.hpp"
#include "net/reliable.hpp"
#include "net/sealing.hpp"
#include "net/state.hpp"
#include "net/told.hpp"
#include "platform/socket.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <span>
#include <tuple>
#include <utility>
#include <vector>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

using glideslope::net::AircraftState;
using glideslope::net::Controller;
using glideslope::net::StatePacket;
using glideslope::net::read_state;
using glideslope::net::write_state;
using glideslope::test::check;

namespace {

// The told values' count and slots, last in an own motion (since version 39).
constexpr std::size_t told_bytes = 1 + 4 * glideslope::net::most_told;

// An aircraft whose every field is different from every other, so that a
// field written or read in the wrong order shows up rather than cancelling.
// Nothing here is zero: a flipped sign bit on a zero gives a value that
// compares equal to it, which would weaken the byte-change test below.
AircraftState an_aircraft(int n) {
    const double d = 1.0 + n;
    AircraftState a;
    a.index = static_cast<std::uint8_t>(n + 1);
    a.controller = n % 2 == 0 ? Controller::person : Controller::ai;
    // Earth's radius is about 6,378,137 m, so these are the size a real one is.
    a.x_m = 6378137.0 + d;
    a.y_m = -4517590.25 - d;
    a.z_m = 1234567.5 + d * 2.0;
    a.vx_mps = static_cast<float>(120.5 + d);
    a.vy_mps = static_cast<float>(-85.25 - d);
    a.vz_mps = static_cast<float>(3.125 + d);
    a.heading_deg = static_cast<float>(37.5 + d);
    a.pitch_deg = static_cast<float>(-4.25 - d);
    a.roll_deg = static_cast<float>(12.75 + d);
    // Its surfaces, half-degrees, each different and none nought.
    a.surfaces = {static_cast<std::int8_t>(n + 1), static_cast<std::int8_t>(-n - 2),
                  static_cast<std::int8_t>(n + 30), static_cast<std::int8_t>(-n - 40)};
    return a;
}

StatePacket a_packet(std::size_t count) {
    StatePacket s;
    s.simulation_time_s = 1234.5;
    s.last_input_applied = 0xDEADBEEF;
    // Named, so the round trip carries it; `no_aircraft` when there is none
    // to name, which is the other thing it can hold.
    s.your_aircraft = count > 0 ? static_cast<std::uint8_t>(1)
                                : glideslope::net::no_aircraft;
    for (std::size_t i = 0; i < count; ++i) {
        s.aircraft.push_back(an_aircraft(static_cast<int>(i)));
    }
    return s;
}

std::span<const std::uint8_t> all_of(const std::vector<std::uint8_t>& v) {
    return std::span<const std::uint8_t>(v.data(), v.size());
}

} // namespace

// **A state packet written and read back is the same packet**, for every
// number of aircraft one can hold - nought to twenty, all twenty-one walked -
// and it is the size the code says it is.
GLIDESLOPE_TEST(a_state_packet_written_and_read_back_is_the_same_packet) {
    std::size_t walked = 0;
    for (std::size_t count = 0; count <= glideslope::net::most_aircraft_in_a_state;
         ++count) {
        const StatePacket sent = a_packet(count);
        const auto bytes = write_state(sent);
        check(bytes.has_value(), std::to_string(count) + " aircraft can be written");
        check(bytes->size() == glideslope::net::state_bytes(count),
              "and takes the " + std::to_string(glideslope::net::state_bytes(count)) +
                  " bytes it says, not " + std::to_string(bytes->size()));
        check((*bytes)[0] == static_cast<std::uint8_t>(glideslope::net::Inside::state),
              "and begins with its kind");
        const auto back = read_state(all_of(*bytes));
        check(back.has_value(), "and reads back");
        check(*back == sent, "as the same packet");
        ++walked;
    }
    check(walked == glideslope::net::most_aircraft_in_a_state + 1,
          "all 21 counts from nought to twenty were walked, not " +
              std::to_string(walked));

    // One more than it holds is not a packet, and is refused before any bytes
    // are written rather than making one nothing can read.
    check(!write_state(a_packet(glideslope::net::most_aircraft_in_a_state + 1))
               .has_value(),
          "twenty-one aircraft is refused");
}

// **A state update says the steps the server owed and the round trip in its
// head** (since protocol 42, docs/TRANSPORT.md "State updates"): after the
// input applied, each a `u16`, least byte first, and read back as written -
// none measured, `FFFF`, too.
GLIDESLOPE_TEST(a_state_update_says_the_steps_owed_and_the_round_trip_after_the_input_applied) {
    for (const std::uint16_t trip : {std::uint16_t{0x0056}, glideslope::net::no_round_trip}) {
        StatePacket sent = a_packet(1);
        sent.last_input_applied = 7;
        sent.steps_owed = 0x1234;
        sent.round_trip_steps = trip;
        const auto bytes = write_state(sent);
        check(bytes.has_value(), "it can be written");
        check((*bytes)[13] == 0x34 && (*bytes)[14] == 0x12,
              "the steps owed follow the input applied, least first");
        check((*bytes)[15] == static_cast<std::uint8_t>(trip & 0xFF) &&
                  (*bytes)[16] == static_cast<std::uint8_t>(trip >> 8),
              "and the round trip them");
        const auto back = read_state(all_of(*bytes));
        check(back && back->steps_owed == 0x1234 && back->round_trip_steps == trip,
              "and both read back as written");
    }
    check(StatePacket{}.round_trip_steps == glideslope::net::no_round_trip,
          "a packet says none measured until it is set");
}

// **The server's two figures at their edges** (net::steps_owed_said,
// net::round_trip_said, since protocol 42): the steps owed none below
// nought and 65,535 from there up; the round trip in rounded steps, at most
// `FFFE`, and `FFFF` before any ping is answered (the server's -1) or for a
// time that is not a number. Every case named, all walked.
GLIDESLOPE_TEST(the_servers_steps_owed_and_round_trip_are_said_within_their_edges) {
    using glideslope::net::no_round_trip;
    using glideslope::net::round_trip_said;
    using glideslope::net::steps_owed_said;
    const double per_s = static_cast<double>(glideslope::sim::steps_per_second);
    const std::pair<std::int64_t, std::uint16_t> owed[] = {
        {-5, 0}, {0, 0}, {1, 1}, {321, 321}, {65534, 65534}, {65535, 65535},
        {65536, 65535}, {10000000, 65535}};
    for (const auto& [in, out] : owed) {
        check(steps_owed_said(in) == out, std::to_string(in) + " owed is said " +
                                              std::to_string(steps_owed_said(in)) + ", not " +
                                              std::to_string(out));
    }
    const std::pair<double, std::uint16_t> trips[] = {
        {-1.0, no_round_trip},
        {std::numeric_limits<double>::quiet_NaN(), no_round_trip},
        {0.0, 0},
        {0.2, 24},
        {0.2083, 25},
        {65533.0 / 120.0, 65533},
        {65534.0 / 120.0, 65534},
        {65535.0 / 120.0, 65534},
        {1.0e6, 65534}};
    for (const auto& [in, out] : trips) {
        check(round_trip_said(in, per_s) == out,
              "a ping of " + std::to_string(in) + " s is said " +
                  std::to_string(round_trip_said(in, per_s)) + ", not " + std::to_string(out));
    }
}

// **A plain join flies her own count only where the server owed nothing
// and the two agree within 12 steps** (frontend::plain_join_counts_the_servers):
// owing nothing, hers within 12 either way is flown and 13 either way is
// not; owing anything, the server's is, however near hers is. Each named.
GLIDESLOPE_TEST(a_plain_join_flies_her_own_count_only_owing_nothing_and_within_twelve_steps) {
    using glideslope::frontend::plain_join_counts_the_servers;
    struct Case {
        std::size_t own;
        std::uint16_t owed;
        std::uint16_t trip;
        bool servers;
        const char* what;
    };
    const Case cases[] = {
        {24, 0, 24, false, "owing nothing, the two the same"},
        {36, 0, 24, false, "owing nothing, hers 12 over"},
        {12, 0, 24, false, "owing nothing, hers 12 under"},
        {37, 0, 24, true, "owing nothing, hers 13 over"},
        {11, 0, 24, true, "owing nothing, hers 13 under"},
        {300, 0, 25, true, "owing nothing, hers hundreds over (begun late)"},
        {275, 250, 25, true, "owing 250, the two the same"},
        {1, 1, 0, true, "owing 1, the two the same"},
        {163, 315, 30, true, "owing 315, hers far under"},
        {24, 0, glideslope::net::no_round_trip, false, "her round trip not yet measured"},
        {300, 250, glideslope::net::no_round_trip, false,
         "owing 250, her round trip not yet measured"},
    };
    for (const Case& c : cases) {
        check(plain_join_counts_the_servers(c.own, c.owed, c.trip) == c.servers,
              std::string(c.what) + ": " + (c.servers ? "the server's" : "hers") +
                  " should be flown");
    }
}

// **A packet filled to its limits fits in one datagram**, with the envelope
// and the sealing in front of it. If it did not, the server would silently
// stop being able to say where everybody is on a full session.
GLIDESLOPE_TEST(a_state_packet_filled_to_its_limits_fits_in_one_datagram) {
    auto full = a_packet(glideslope::net::most_aircraft_in_a_state);
    full.yours = glideslope::net::OwnMotion{};
    const auto bytes = write_state(full);
    check(bytes.has_value(), "a full packet can be written");
    const std::size_t on_the_wire = glideslope::net::envelope_size +
                                    glideslope::net::sealing_overhead + bytes->size();
    check(on_the_wire <= glideslope::platform::largest_datagram,
          "twenty aircraft, sealed and enveloped, is " + std::to_string(on_the_wire) +
              " bytes, and a datagram holds " +
              std::to_string(glideslope::platform::largest_datagram));
    std::printf("a full state packet is %zu bytes on the wire, of %zu\n", on_the_wire,
                glideslope::platform::largest_datagram);
}

// **Every truncation of a state packet is refused** - every length from
// nothing to one byte short - and the reader never runs off the end.
GLIDESLOPE_TEST(every_truncation_of_a_state_packet_is_refused) {
    std::size_t walked = 0;
    for (std::size_t count : {std::size_t{0}, std::size_t{1}, std::size_t{7},
                              glideslope::net::most_aircraft_in_a_state}) {
        const auto whole = write_state(a_packet(count));
        check(whole.has_value(), "the packet can be written");
        for (std::size_t length = 0; length < whole->size(); ++length) {
            const std::vector<std::uint8_t> cut(whole->begin(),
                                                whole->begin() +
                                                    static_cast<std::ptrdiff_t>(length));
            check(!read_state(all_of(cut)).has_value(),
                  "a packet cut to " + std::to_string(length) + " of " +
                      std::to_string(whole->size()) + " bytes is refused");
            ++walked;
        }
        // And one byte too many is refused as well: a packet is exactly its
        // own length.
        std::vector<std::uint8_t> extra = *whole;
        extra.push_back(0);
        check(!read_state(all_of(extra)).has_value(),
              "and a packet with a byte after it is refused");
    }
    check(walked > 0, "truncations were walked");
    std::printf("%zu truncations refused\n", walked);
}

// **Every single-byte change to a state packet is read exactly or refused.**
// Not "does not crash": if the reader takes it, what it read must write back
// to the very bytes it was given, so nothing is lost and nothing invented.
GLIDESLOPE_TEST(every_single_byte_change_to_a_state_packet_is_read_or_refused) {
    const auto whole = write_state(a_packet(3));
    check(whole.has_value(), "the packet can be written");
    std::size_t refused = 0;
    std::size_t read_back = 0;
    for (std::size_t at = 0; at < whole->size(); ++at) {
        for (int bit = 0; bit < 8; ++bit) {
            std::vector<std::uint8_t> changed = *whole;
            changed[at] = static_cast<std::uint8_t>(changed[at] ^ (1u << bit));
            const auto got = read_state(all_of(changed));
            if (!got) {
                ++refused;
                continue;
            }
            const auto again = write_state(*got);
            check(again.has_value(), "what was read can be written again");
            check(*again == changed,
                  "a change at byte " + std::to_string(at) + " bit " +
                      std::to_string(bit) +
                      " was read as something other than what was there");
            ++read_back;
        }
    }
    check(refused + read_back == whole->size() * 8,
          "every bit of every byte was walked");
    std::printf("%zu one-bit changes: %zu refused, %zu read exactly\n",
                whole->size() * 8, refused, read_back);
}

// **A number that is not one is refused, in every field that holds one.** The
// clock, the nine numbers of an aircraft, and the seventeen of the client's own
// motion - twenty-seven fields - against a NaN and both infinities:
// eighty-one cases, counted. Each is refused by the writer; a reader given
// one anyway refuses it too, in every field but an aircraft's three
// velocities, which since version 15 are sixteenths of a metre a second on
// the wire and cannot hold one: 72 of the 81 read, the 9 named.
GLIDESLOPE_TEST(a_state_packet_refuses_a_nan_and_an_infinity_in_every_field) {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double up = std::numeric_limits<double>::infinity();
    const std::vector<double> wrong = {nan, up, -up};

    // A packet with two aircraft and this client's own motion, so that every
    // numeric field there is can be set.
    const auto a_full_packet = [] {
        StatePacket s = a_packet(2);
        glideslope::net::OwnMotion m;
        m.x_m = -4646000.5;
        m.y_m = 2553000.25;
        m.z_m = -3534000.75;
        m.attitude = {0.5F, 0.5F, 0.5F, 0.5F};
        m.uvw_mps = {55.0F, 1.5F, -2.0F};
        m.pqr_radps = {0.01F, -0.02F, 0.03F};
        m.stovl_height_asked_ft = 450.0F;
        m.stovl_pitch_integral_deg = 2.5F;
        m.stovl_speed_held = {true, true, 20.5F, 0.375F};
        s.yours = m;
        return s;
    };

    // Setting one field of a packet, by number, so the walk can say how many
    // fields there are and check it covered them.
    const std::size_t fields = 27; // the clock; an aircraft's three positions,
                                   // three velocities and three angles; and the
                                   // own motion's three positions, four
                                   // quaternion terms, three velocities, three
                                   // rates, the height its STOVL law asks,
                                   // its autopilot's pitch integral, and its
                                   // speed held's climb and throttle integral
    std::size_t walked = 0;
    std::size_t not_on_the_wire = 0;
    for (const double bad : wrong) {
        for (std::size_t field = 0; field < fields; ++field) {
            StatePacket s = a_full_packet();
            AircraftState& a = s.aircraft[1];
            glideslope::net::OwnMotion& m = *s.yours;
            const auto f = static_cast<float>(bad);
            switch (field) {
            case 0: s.simulation_time_s = bad; break;
            case 1: a.x_m = bad; break;
            case 2: a.y_m = bad; break;
            case 3: a.z_m = bad; break;
            case 4: a.vx_mps = f; break;
            case 5: a.vy_mps = f; break;
            case 6: a.vz_mps = f; break;
            case 7: a.heading_deg = f; break;
            case 8: a.pitch_deg = f; break;
            case 9: a.roll_deg = f; break;
            case 10: m.x_m = bad; break;
            case 11: m.y_m = bad; break;
            case 12: m.z_m = bad; break;
            case 13: case 14: case 15: case 16: m.attitude[field - 13] = f; break;
            case 17: case 18: case 19: m.uvw_mps[field - 17] = f; break;
            case 20: case 21: case 22: m.pqr_radps[field - 20] = f; break;
            case 23: m.stovl_height_asked_ft = f; break;
            case 24: m.stovl_pitch_integral_deg = f; break;
            case 25: m.stovl_speed_held.climb_limit_fpm = f; break;
            case 26: m.stovl_speed_held.throttle_integral = f; break;
            default: check(false, "a field that is not one of the twenty-seven"); break;
            }
            check(!write_state(s).has_value(),
                  "field " + std::to_string(field) + " refuses being written");

            // And a reader given those bytes anyway refuses them: a writer
            // that will not make one is not a defence against one arriving.
            auto bytes = *write_state(a_full_packet());
            const std::size_t header = glideslope::net::state_header_bytes;
            const std::size_t per = glideslope::net::state_per_aircraft_bytes;
            std::size_t at = 0;
            bool is_float = false;
            if (field == 0) {
                at = 1;
            } else if (field <= 9) {
                // The second aircraft, past its index, controller, condition
                // and engine stopped.
                at = header + per + 4;
                if (field <= 3) {
                    at += (field - 1) * 8;
                } else if (field <= 6) {
                    // A velocity: sixteenths on the wire, no NaN to write.
                    ++not_on_the_wire;
                    ++walked;
                    continue;
                } else {
                    // Past the three velocities' sixteenths.
                    at += 3 * 8 + 3 * 2 + (field - 7) * 4;
                    is_float = true;
                }
            } else {
                // The own motion, past both aircraft and its flag.
                at = header + 2 * per + 1;
                if (field <= 12) {
                    at += (field - 10) * 8;
                } else if (field == 23) {
                    // Past the ten floats, the steps into the input and
                    // the steps let slip (since version 41).
                    at += 3 * 8 + 10 * 4 + 2 + 2;
                    is_float = true;
                } else if (field == 24) {
                    // Past the height asked and the pitch integral's flag.
                    at += 3 * 8 + 10 * 4 + 2 + 2 + 4 + 1;
                    is_float = true;
                } else if (field >= 25) {
                    // Past the pitch integral and the speed held's flags.
                    at += 3 * 8 + 10 * 4 + 2 + 2 + 4 + 1 + 4 + 1 + (field - 25) * 4;
                    is_float = true;
                } else {
                    at += 3 * 8 + (field - 13) * 4;
                    is_float = true;
                }
            }
            if (is_float) {
                std::uint32_t bits = 0;
                const auto v = static_cast<float>(bad);
                std::memcpy(&bits, &v, sizeof(bits));
                for (std::size_t i = 0; i < 4; ++i) {
                    bytes[at + i] = static_cast<std::uint8_t>((bits >> (8 * i)) & 0xFFu);
                }
            } else {
                std::uint64_t bits = 0;
                std::memcpy(&bits, &bad, sizeof(bits));
                for (std::size_t i = 0; i < 8; ++i) {
                    bytes[at + i] = static_cast<std::uint8_t>((bits >> (8 * i)) & 0xFFu);
                }
            }
            check(!read_state(all_of(bytes)).has_value(),
                  "field " + std::to_string(field) +
                      " refuses being read as a number that is not one");
            ++walked;
        }
    }
    check(walked == wrong.size() * fields,
          "all " + std::to_string(wrong.size() * fields) + " cases were walked");
    check(walked == 81, "eighty-one cases, not " + std::to_string(walked));
    check(not_on_the_wire == 9,
          "the reader was given 72 of them: the velocities' 9 cannot be written, not " +
              std::to_string(not_on_the_wire));
}

// **A state packet carries this client's own motion, and nothing but a flag
// when there is none**: written and read back the same, the size the code says,
// and a flag other than nought or one refused.
GLIDESLOPE_TEST(a_state_packet_carries_the_clients_own_motion) {
    StatePacket s = a_packet(3);
    glideslope::net::OwnMotion m;
    m.x_m = -4646000.5;
    m.y_m = 2553000.25;
    m.z_m = -3534000.75;
    m.attitude = {0.9F, 0.1F, -0.2F, 0.3F};
    m.uvw_mps = {55.0F, 1.5F, -2.0F};
    m.pqr_radps = {0.01F, -0.02F, 0.03F};
    m.steps_into_input = 0x1234;
    m.slipped_into_input = 0x5678;
    m.stovl_height_asked_ft = 1.5F; // 3F C0 00 00
    s.yours = m;
    const auto with = write_state(s);
    check(with.has_value(), "a packet with the client's motion is written");
    check(with->size() == glideslope::net::state_bytes(3, true),
          "and is " + std::to_string(glideslope::net::state_bytes(3, true)) + " bytes, not " +
              std::to_string(with->size()));
    // How far into its newest input the server had flown it, little-endian;
    // then the height its STOVL law asks, an f32; then the pitch
    // integral's flag and value, nought with none (since version 13); and
    // last the speed held, nought with none (since version 32) - just before
    // the watched controls' flag.
    check((*with)[with->size() - told_bytes - 23] == 0x34 && (*with)[with->size() - told_bytes - 22] == 0x12,
          "the steps into the input follow the rates, least first");
    // Then the steps let slip while it flew them (since version 41).
    check((*with)[with->size() - told_bytes - 21] == 0x78 && (*with)[with->size() - told_bytes - 20] == 0x56,
          "the steps let slip follow them, least first");
    check((*with)[with->size() - told_bytes - 19] == 0x00 && (*with)[with->size() - told_bytes - 18] == 0x00 &&
              (*with)[with->size() - told_bytes - 17] == 0xC0 && (*with)[with->size() - told_bytes - 16] == 0x3F,
          "the height asked follows them, an f32, least first");
    check((*with)[with->size() - told_bytes - 15] == 0x00 && (*with)[with->size() - told_bytes - 14] == 0x00 &&
              (*with)[with->size() - told_bytes - 13] == 0x00 && (*with)[with->size() - told_bytes - 12] == 0x00 &&
              (*with)[with->size() - told_bytes - 11] == 0x00,
          "and no pitch integral is its flag, 00, and four bytes of nought");
    check(std::all_of(with->end() - told_bytes - 10, with->end() - told_bytes - 1,
                      [](std::uint8_t b) { return b == 0x00; }),
          "and no speed held is nine bytes of nought");
    check(std::all_of(with->end() - told_bytes - 1, with->end() - 1,
                      [](std::uint8_t b) { return b == 0x00; }),
          "and no told values are a count of nought and six slots of nought");
    const auto back = read_state(all_of(*with));
    check(back.has_value() && *back == s, "and is read back the same");

    const auto without = write_state(a_packet(3));
    check(without.has_value() && without->size() == glideslope::net::state_bytes(3),
          "a packet without it carries its flag alone");
    std::size_t refused = 0;
    for (int flag = 2; flag < 256; ++flag) {
        auto bytes = *without;
        // The own motion's flag, before the watched controls' (which is last).
        bytes[glideslope::net::state_bytes(3) - 2] = static_cast<std::uint8_t>(flag);
        if (!read_state(all_of(bytes))) {
            ++refused;
        }
    }
    check(refused == 254, "every flag but nought and one is refused: " +
                              std::to_string(refused) + " of 254");
    check(glideslope::net::state_bytes(20, true) <= 1218,
          "a full packet with the client's motion fits a datagram: " +
              std::to_string(glideslope::net::state_bytes(20, true)) + " bytes");
}

// **The height a client's STOVL law is asked to hold is none at exactly -1,
// and refused below nought otherwise** (since version 13): every value here,
// written and read back, or refused by the writer and, put in the bytes
// anyway, by the reader. Seven kept and six refused, thirteen cases, counted.
GLIDESLOPE_TEST(a_state_packets_stovl_height_asked_is_none_at_minus_one_and_refused_below_nought) {
    const auto with = [](float ft) {
        StatePacket s = a_packet(1);
        glideslope::net::OwnMotion m;
        m.attitude = {1.0F, 0.0F, 0.0F, 0.0F};
        m.stovl_height_asked_ft = ft;
        s.yours = m;
        return s;
    };
    const std::vector<float> kept = {-1.0F, 0.0F, -0.0F, 1.0e-30F, 100.0F, 450.25F,
                                     std::numeric_limits<float>::max()};
    const std::vector<float> refused = {
        std::nextafter(-1.0F, 0.0F), std::nextafter(-1.0F, -2.0F), -0.5F, -2.0F,
        -std::numeric_limits<float>::denorm_min(), -std::numeric_limits<float>::max()};
    std::size_t walked = 0;
    for (const float ft : kept) {
        const auto bytes = write_state(with(ft));
        check(bytes.has_value(), "a height asked of " + std::to_string(ft) + " is written");
        const auto back = read_state(all_of(*bytes));
        check(back && back->yours && *back == with(ft),
              "and read back the same: " + std::to_string(ft));
        const std::optional<double> asked = glideslope::net::stovl_height_asked(*back->yours);
        check(ft == -1.0F ? !asked : (asked && *asked == static_cast<double>(ft)),
              "and -1 alone is no law: " + std::to_string(ft));
        ++walked;
    }
    // The height asked is the four bytes before the pitch integral's five, the
    // speed held's nine, and the watched controls' flag. A good height put
    // there is read, so what is refused below is the height and not the place.
    const auto good = *write_state(with(450.25F));
    {
        auto bytes = good;
        const float ft = 100.0F;
        std::uint32_t bits = 0;
        std::memcpy(&bits, &ft, sizeof(bits));
        for (std::size_t i = 0; i < 4; ++i) {
            bytes[bytes.size() - told_bytes - 19 + i] = static_cast<std::uint8_t>((bits >> (8 * i)) & 0xFFu);
        }
        const auto back = read_state(all_of(bytes));
        check(back && *back == with(ft), "a good height put in the bytes is read as that height");
    }
    for (const float ft : refused) {
        check(!write_state(with(ft)).has_value(),
              "a height asked of " + std::to_string(ft) + " refuses being written");
        auto bytes = good;
        std::uint32_t bits = 0;
        std::memcpy(&bits, &ft, sizeof(bits));
        for (std::size_t i = 0; i < 4; ++i) {
            bytes[bytes.size() - told_bytes - 19 + i] = static_cast<std::uint8_t>((bits >> (8 * i)) & 0xFFu);
        }
        check(!read_state(all_of(bytes)).has_value(),
              "and being read: " + std::to_string(ft));
        ++walked;
    }
    check(walked == kept.size() + refused.size() && walked == 13,
          "thirteen cases, not " + std::to_string(walked));
}

// **Her STOVL law's pitch integral rides with a flag, and is read exactly
// or refused** (since version 13): present and absent each written and read
// back the same, absent as `00` and four bytes of nought; every flag but 00
// and 01 refused (254); anything but nought after a 00 refused (-0, 1 and a
// NaN's bits: 3); and a pitch integral with no law - a height of -1 -
// refused by the writer and the reader (1, counted twice). 259 refusals.
GLIDESLOPE_TEST(a_state_packets_stovl_pitch_integral_rides_with_a_flag_and_is_read_exactly_or_refused) {
    const auto with = [](float height_ft, std::optional<float> integral) {
        StatePacket s = a_packet(1);
        glideslope::net::OwnMotion m;
        m.attitude = {1.0F, 0.0F, 0.0F, 0.0F};
        m.stovl_height_asked_ft = height_ft;
        m.stovl_pitch_integral_deg = integral;
        s.yours = m;
        return s;
    };
    std::size_t kept = 0;
    for (const std::optional<float> integral :
         {std::optional<float>{}, std::optional<float>{0.0F}, std::optional<float>{-10.0F},
          std::optional<float>{13.13F}}) {
        const auto bytes = write_state(with(450.0F, integral));
        check(bytes.has_value(), "a pitch integral is written");
        const auto back = read_state(all_of(*bytes));
        check(back && *back == with(450.0F, integral), "and read back the same");
        const std::optional<double> taken = glideslope::net::stovl_pitch_integral(*back->yours);
        check(taken.has_value() == integral.has_value() &&
                  (!taken || *taken == static_cast<double>(*integral)),
              "and taken as it went");
        ++kept;
    }
    std::size_t refused = 0;
    const auto none = *write_state(with(450.0F, std::nullopt));
    // The flag, its value's four bytes, the speed held's nine, and the watched
    // controls' flag.
    const std::size_t flag_at = none.size() - told_bytes - 15;
    check(none[flag_at] == 0x00, "with none the flag is 00");
    for (int flag = 2; flag < 256; ++flag) {
        auto bytes = none;
        bytes[flag_at] = static_cast<std::uint8_t>(flag);
        if (!read_state(all_of(bytes))) {
            ++refused;
        }
    }
    check(refused == 254, "every flag but 00 and 01 is refused: " + std::to_string(refused));
    for (const float v : {-0.0F, 1.0F, std::numeric_limits<float>::quiet_NaN()}) {
        auto bytes = none;
        std::uint32_t bits = 0;
        std::memcpy(&bits, &v, sizeof bits);
        for (std::size_t i = 0; i < 4; ++i) {
            bytes[flag_at + 1 + i] = static_cast<std::uint8_t>((bits >> (8 * i)) & 0xFFu);
        }
        check(!read_state(all_of(bytes)), "anything but nought after 00 is refused");
        ++refused;
    }
    check(!write_state(with(-1.0F, 2.5F)), "a pitch integral with no law is not written");
    ++refused;
    {
        auto bytes = *write_state(with(-1.0F, std::nullopt));
        bytes[flag_at] = 0x01;
        check(!read_state(all_of(bytes)), "nor read");
        ++refused;
    }
    check(kept == 4 && refused == 259,
          "four kept and 259 refused, not " + std::to_string(kept) + " and " +
              std::to_string(refused));
}

// **A state packet carries the controls of the aircraft its client watches**,
// and reads them back as they went, to the wire's 16-bit fraction: gear that
// retracts and gear that does not, speedbrakes and none (since version 06),
// the pitch, roll and yaw trim and the mixture and propeller levers (since
// 0F), where her flaps are (since 19), the flag walked, and the value that means
// "fixed" refused in every control but the gear and the speedbrake lever.
GLIDESLOPE_TEST(a_state_packet_carries_the_controls_of_the_aircraft_its_client_watches) {
    StatePacket s = a_packet(3);
    glideslope::net::Watched w;
    w.aircraft = 5;
    w.aileron = 0.25;
    w.elevator = -0.5;
    w.rudder = 1.0;
    w.throttle = 0.75;
    w.flaps = 0.33;
    w.gear = 1.0;
    w.speedbrake = 0.5;
    w.pitch_trim = -0.125;
    w.roll_trim = 0.0625;
    w.yaw_trim = -0.03125;
    w.held_trim = 0.0692;
    w.mixture = 0.7123;
    w.propeller = 0.0;
    w.flaps_at = 0.6125;
    w.asking = 40961;
    w.asked_due_on = -382;
    s.watched = w;
    const auto with = write_state(s);
    check(with.has_value() && with->size() == glideslope::net::state_bytes(3, false, true),
          "a packet with the watched controls is " +
              std::to_string(glideslope::net::state_bytes(3, false, true)) + " bytes");
    const auto back = read_state(all_of(*with));
    check(back.has_value() && back->watched && back->watched->aircraft == 5,
          "and is read back, the aircraft with it");
    // **And the number of the asking they answer** (since protocol 38),
    // after her levers: a number past 32,767, so that it is read unsigned.
    check(back.has_value() && back->watched && back->watched->asking == 40961,
          "and the number of the asking they answer");
    // **And where the server read it** (since protocol 40), signed.
    check(back.has_value() && back->watched && back->watched->asked_due_on == -382,
          "and where the server read that asking, from the word's step, signed");
    const auto near = [](double a, double b) { return std::abs(a - b) <= 1.0 / 32767.0; };
    const glideslope::net::Watched& got = *back->watched;
    check(near(got.aileron, 0.25) && near(got.elevator, -0.5) && near(got.rudder, 1.0) &&
              near(got.throttle, 0.75) && near(got.flaps, 0.33) && got.gear &&
              near(*got.gear, 1.0) && got.speedbrake && near(*got.speedbrake, 0.5) &&
              near(got.pitch_trim, -0.125) && near(got.roll_trim, 0.0625) &&
              near(got.yaw_trim, -0.03125) && got.held_trim && near(*got.held_trim, 0.0692) &&
              near(got.mixture, 0.7123) && near(got.propeller, 0.0) &&
              near(got.flaps_at, 0.6125),
          "every control to the wire's fraction, the speedbrake lever, the pitch, roll "
          "and yaw trim, the held trim, the mixture and propeller levers, and where her "
          "flaps are with them");

    // An aircraft with no held trim is said to have none, and read back so.
    s.watched->held_trim.reset();
    const auto unheld = read_state(all_of(*write_state(s)));
    check(unheld && unheld->watched && !unheld->watched->held_trim,
          "no held trim is read back as none");
    s.watched->held_trim = 0.0692;

    // Gear that does not retract is said to, and read back as none.
    s.watched->gear.reset();
    const auto fixed = read_state(all_of(*write_state(s)));
    check(fixed && fixed->watched && !fixed->watched->gear, "fixed gear is read back as none");
    // And an aircraft without speedbrakes is said to have none, and read
    // back so: not as a lever stowed.
    s.watched->speedbrake.reset();
    const auto unbraked = read_state(all_of(*write_state(s)));
    check(unbraked && unbraked->watched && !unbraked->watched->speedbrake &&
              !unbraked->watched->gear,
          "no speedbrakes are read back as none");
    s.watched->speedbrake = 0.0;
    const auto stowed = read_state(all_of(*write_state(s)));
    check(stowed && stowed->watched && stowed->watched->speedbrake &&
              *stowed->watched->speedbrake == 0.0,
          "and speedbrakes stowed as stowed");

    // The flag: nought and one, and nothing else.
    const auto without = write_state(a_packet(3));
    std::size_t refused = 0;
    for (int flag = 2; flag < 256; ++flag) {
        auto bytes = *without;
        bytes[glideslope::net::state_bytes(3) - 1] = static_cast<std::uint8_t>(flag);
        if (!read_state(all_of(bytes))) {
            ++refused;
        }
    }
    check(refused == 254, "every watched flag but nought and one is refused: " +
                              std::to_string(refused) + " of 254");

    // "Fixed" in any of the eleven fields that are not the gear, the
    // speedbrake lever or the held trim: the five before them, the three
    // trims after, the mixture and propeller levers after the held trim
    // (which may be none), and where her flaps are, last.
    // Her levers' 28 bytes come before the asking's number and where it was
    // read (since protocol 40), last.
    const std::size_t first = glideslope::net::state_bytes(3, false, true) - 28 - 2 - 2;
    std::size_t controls = 0;
    for (const std::size_t i : {std::size_t{0}, std::size_t{1}, std::size_t{2}, std::size_t{3},
                                std::size_t{4}, std::size_t{7}, std::size_t{8}, std::size_t{9},
                                std::size_t{11}, std::size_t{12}, std::size_t{13}}) {
        auto bytes = *with;
        bytes[first + 2 * i] = 0x00;
        bytes[first + 2 * i + 1] = 0x80; // -32768, little-endian
        check(!read_state(all_of(bytes)), "\"fixed\" as control " + std::to_string(i) +
                                              " is refused");
        ++controls;
    }
    check(controls == 11, "all eleven fields were tried");
    check(glideslope::net::state_bytes(20, true, true) + glideslope::net::envelope_size +
                  glideslope::net::sealing_overhead <=
              glideslope::platform::largest_datagram,
          "a full packet with both fits a datagram");
}

// **A controller this version does not know is not a packet.** All 256 bytes
// walked: three are controllers and 253 are not.
GLIDESLOPE_TEST(a_state_packet_with_a_controller_that_is_not_one_is_refused) {
    const auto whole = write_state(a_packet(1));
    check(whole.has_value(), "the packet can be written");
    // The controller is the second byte of the aircraft, which follows the
    // header and its index.
    const std::size_t at = glideslope::net::state_header_bytes + 1;
    std::size_t taken = 0;
    std::size_t refused = 0;
    for (int byte = 0; byte <= 255; ++byte) {
        std::vector<std::uint8_t> changed = *whole;
        changed[at] = static_cast<std::uint8_t>(byte);
        if (read_state(all_of(changed)).has_value()) {
            ++taken;
        } else {
            ++refused;
        }
    }
    check(taken == 3, "three bytes are controllers, not " + std::to_string(taken));
    check(refused == 253, "and 253 are not, not " + std::to_string(refused));
}

// **Every byte a condition could be, walked**: flying, wrecked and flying
// with an engine stopped are read, and the other 253 make the whole packet
// unreadable rather than being taken for one of them. A wreck is said and
// read back as a wreck, and an engine stopped as one.
GLIDESLOPE_TEST(a_state_packet_carries_a_wreck_and_refuses_a_condition_it_does_not_know) {
    StatePacket wreck = a_packet(2);
    wreck.aircraft[1].condition = glideslope::net::Condition::wrecked;
    const auto said = write_state(wreck);
    check(said.has_value(), "a packet with a wreck in it is written");
    const auto heard = read_state(*said);
    check(heard.has_value() && *heard == wreck, "and read back the same, the wreck a wreck");
    StatePacket stopped = a_packet(2);
    stopped.aircraft[0].condition = glideslope::net::Condition::engine_stopped;
    stopped.aircraft[0].stopped_engine = 1;
    const auto stopped_heard = read_state(*write_state(stopped));
    check(stopped_heard.has_value() && *stopped_heard == stopped,
          "and an engine stopped is read back as one, and which");
    StatePacket unnamed = a_packet(2);
    unnamed.aircraft[0].condition = glideslope::net::Condition::engine_stopped;
    check(!write_state(unnamed), "an engine stopped is not written without which");

    const std::size_t at = glideslope::net::state_header_bytes + 2; // the first aircraft's
    std::size_t taken = 0;
    std::size_t refused = 0;
    for (int value = 0; value < 256; ++value) {
        auto bytes = *write_state(a_packet(1));
        bytes[at] = static_cast<std::uint8_t>(value);
        // The engine stopped named for `02`, and none for any other.
        bytes[at + 1] = value == 2 ? 0 : glideslope::net::no_engine;
        if (read_state(bytes)) {
            ++taken;
        } else {
            ++refused;
        }
    }
    check(taken == 3, "three bytes are conditions, not " + std::to_string(taken));
    check(refused == 253, "and 253 are not, not " + std::to_string(refused));
    check(taken + refused == 256, "every byte was tried");

    // **Every byte the engine stopped could be, under each condition**: any
    // but `FF` names one under `02`, and only `FF` is read under the others.
    std::size_t engines_read = 0;
    for (int condition = 0; condition < 3; ++condition) {
        for (int value = 0; value < 256; ++value) {
            auto bytes = *write_state(a_packet(1));
            bytes[at] = static_cast<std::uint8_t>(condition);
            bytes[at + 1] = static_cast<std::uint8_t>(value);
            const bool read = read_state(bytes).has_value();
            const bool should = condition == 2 ? value != glideslope::net::no_engine
                                               : value == glideslope::net::no_engine;
            check(read == should, "condition " + std::to_string(condition) + ", engine " +
                                      std::to_string(value) + " read as it should be");
            ++engines_read;
        }
    }
    check(engines_read == 3 * 256, "every engine byte under every condition was tried");
}

// **The document and the code agree about the state packet**, field for
// field, so that a client written from `TRANSPORT.md` reads what this writes.
GLIDESLOPE_TEST(the_transport_document_and_the_code_agree_about_the_state_packet) {
    const std::filesystem::path doc =
        std::filesystem::path(GLIDESLOPE_TEST_PROJECT_DIR) / "docs" / "TRANSPORT.md";
    std::ifstream in(doc);
    check(in.good(), "docs/TRANSPORT.md is there");
    const std::string text((std::istreambuf_iterator<char>(in)),
                           std::istreambuf_iterator<char>());
    const auto says = [&](const std::string& what) {
        return text.find(what) != std::string::npos;
    };

    check(says("### State updates"), "the document has a section for it");
    check(says("| `f32` | 4 | its IEEE-754 bits, written as a `u32`"),
          "and says how a float goes on the wire");
    const std::vector<std::string> fields = {
        "the simulation's clock, seconds since the session began",
        "the newest input sequence from this client the server has applied",
        "the number, as below, of this client's own aircraft",
        "how many aircraft follow",
        "the server's number for this aircraft",
        "who is flying it",
        "whether it is flying or a wreck",
        "its position, Earth-centred and Earth-fixed, metres",
        "its velocity in the same frame, metres a second",
        "its heading, degrees",
        "its pitch, degrees",
        "its roll, degrees",
        "its left aileron's deflection",
        "its right aileron's deflection",
        "its elevator's deflection",
        "its rudder's deflection",
    };
    std::size_t said = 0;
    for (const std::string& field : fields) {
        check(says(field), "the document names '" + field + "'");
        ++said;
    }
    check(said == fields.size(), "every field was looked for");
    check(says(std::to_string(glideslope::net::most_aircraft_in_a_state) +
               " aircraft"),
          "and says how many aircraft one can hold");
    // **And how big a full one is**, with the client's own motion: the
    // figures the document gives, from the code, with their thousands
    // separated as the document writes them.
    const auto with_commas = [](std::size_t n) {
        std::string digits = std::to_string(n);
        for (auto at = static_cast<std::ptrdiff_t>(digits.size()) - 3; at > 0; at -= 3) {
            digits.insert(static_cast<std::size_t>(at), ",");
        }
        return digits;
    };
    const std::size_t full =
        glideslope::net::state_bytes(glideslope::net::most_aircraft_in_a_state, true, true);
    const std::size_t sealed =
        glideslope::net::envelope_size + glideslope::net::sealing_overhead + full;
    check(says(with_commas(full) + " bytes, and " + with_commas(sealed) + " with the"),
          "the document says a full packet is " + with_commas(full) + " bytes, and " +
              with_commas(sealed) + " sealed");
    const std::vector<std::string> own = {
        "`01` if the motion follows, `00` if this client has no aircraft",
        "its attitude, a unit quaternion from north-east-down to the body, scalar first",
        "its velocity relative to the Earth along its own axes",
        "its rotation rates about those axes",
        "the height above the ground beneath her that her STOVL transition law is asked "
        "to hold, feet",
        "or exactly -1 when no such law flies her lift system (since `0D`)",
        "`01` if her STOVL law's wing-borne autopilot's pitch integral follows",
        "that pitch integral, degrees - or `00 00 00 00`, every bit nought",
    };
    for (const std::string& field : own) {
        check(says(field), "the document names '" + field + "'");
    }
}

namespace {

// A STOVL law's state with every field set, as test_messages.cpp's example.
glideslope::net::LawState law_example(bool hovering) {
    glideslope::net::LawState m;
    m.aircraft = 2;
    m.simulation_time_s = 125.25;
    m.last_input_applied = 4000;
    m.motion.x_m = -4646000.5;
    m.motion.y_m = 2553000.25;
    m.motion.z_m = -3534000.75;
    m.motion.attitude = {0.5F, 0.5F, -0.5F, 0.5F};
    m.motion.uvw_mps = {30.0F, 1.0F, -0.5F};
    m.motion.pqr_radps = {0.01F, -0.02F, 0.03F};
    m.motion.steps_into_input = 3;
    m.motion.stovl_height_asked_ft = 150.0F;
    m.stage = hovering ? 3 : 2;
    m.last_asked_hover = true;
    m.height_asked_ft = 150.5;
    m.heading_deg = 71.25;
    m.bank_held_deg = 20.0;
    m.speed_asked_kt = 42.5;
    m.throttle_integral = 0.75;
    m.lever_at_selection = 0.25;
    m.controls = {0.1, -0.2, 0.3, 0.8, 0.5, 1.0, 0.05, -0.01, 0.02};
    m.lift = {1.0, 90.0, 92.5, 0.1, -0.2, 0.3, 0.0};
    m.positions = {1.0, 89.5, 92.0};
    if (hovering) {
        glideslope::net::LawState::Hovering h;
        h.latitude_deg = -33.95;
        h.longitude_deg = 151.18;
        h.translating = true;
        m.hover = h;
    }
    return m;
}

// Converting, a wing-borne autopilot flying her: each of its numbers its own,
// and every other flag set.
glideslope::net::LawState law_converting() {
    glideslope::net::LawState m = law_example(false);
    m.stage = 1;
    m.autopilot = true;
    m.pitch_integral_deg = 2.5;
    for (std::size_t i = 0; i < m.autopilot_carries.numbers.size(); ++i) {
        m.autopilot_carries.numbers[i] = 0.5 + static_cast<double>(i);
    }
    for (std::size_t i = 0; i < m.autopilot_carries.flags.size(); ++i) {
        m.autopilot_carries.flags[i] = i % 2 == 0;
    }
    return m;
}

} // namespace

// **A `LAW_STATE` is read exactly as written, or refused** (docs/TRANSPORT.md,
// `LAW_STATE`): jet-borne, hovering and converting on a wing-borne autopilot,
// each read back equal, at 407, 463 and 657 bytes, and held selected (`80`). Then every refusal the document names, each built: a stage past
// `03`; `80` without `40` (every bit of the flags is a flag); `04`
// without `02`; `20` without `10`; a hover law where she is jet-borne and
// none where she hovers; a value after an unset lever or selector flag
// that is not nought, and -0; a height asked of -1; each of the autopilot's
// five bits that are no flag; its part cut off, after no autopilot, and jet-borne; a most bank under
// nought; and a
// NaN and an infinity in every one of its 73
// `f64` numbers past the clock (35 of the law, 7 of the hover law, 31 of the
// autopilot) and the clock itself, and in each of the own motion's 20 floats
// (since version 39 its six told values with them) - counted, every
// one refused, and the space walked stated.
GLIDESLOPE_TEST(a_law_states_every_number_is_read_exactly_or_refused) {
    using glideslope::net::LawState;
    const auto bytes = [](const LawState& m) { return *glideslope::net::write_law_state(m); };
    const auto refused = [](std::vector<std::uint8_t> b) {
        LawState got;
        return !glideslope::net::read(b, got);
    };
    for (const bool hovering : {false, true}) {
        const LawState m = law_example(hovering);
        const std::vector<std::uint8_t> b = bytes(m);
        LawState got;
        check(glideslope::net::read(b, got) && got == m,
              std::string(hovering ? "hovering" : "jet-borne") + " reads back as written");
        check(b.size() == (hovering ? 463u : 407u),
              "its size is " + std::to_string(b.size()));
    }
    const LawState converting = law_converting();
    const std::vector<std::uint8_t> conv = bytes(converting);
    {
        LawState got;
        check(glideslope::net::read(conv, got) && got == converting,
              "converting reads back as written, its autopilot with it");
        check(conv.size() == 657u, "its size converting is " + std::to_string(conv.size()));
        // Each flag alone, so that none is read as another.
        for (std::size_t i = 0; i < LawState::autopilot_flags; ++i) {
            LawState one = converting;
            one.autopilot_carries.flags = {};
            one.autopilot_carries.flags[i] = true;
            check(glideslope::net::read(bytes(one), got) && got == one,
                  "the autopilot's flag " + std::to_string(i) + " alone reads back");
        }
        LawState none = converting;
        none.autopilot = false;
        check(!glideslope::net::write_law_state(none).has_value(),
              "an autopilot's numbers without one are not written");
    }
    const std::vector<std::uint8_t> jet = bytes(law_example(false));
    const std::vector<std::uint8_t> hover = bytes(law_example(true));
    constexpr std::size_t stage_at = 125;
    constexpr std::size_t flags_at = 126;
    constexpr std::size_t numbers_at = 127;
    std::size_t cases = 0;
    const auto refuse = [&](std::vector<std::uint8_t> b, const std::string& what) {
        check(refused(std::move(b)), what + " is refused");
        ++cases;
    };
    {
        auto b = jet;
        b[stage_at] = 4;
        refuse(b, "a stage past 03");
    }
    // Held selected (`80`), as the selector is held: read back equal.
    {
        LawState m = law_example(false);
        m.selector_at_take_back = 0.0;
        m.selected_at_take_back = true;
        const std::vector<std::uint8_t> b = bytes(m);
        LawState got;
        check((b[flags_at] & 0x80) != 0 && glideslope::net::read(b, got) && got == m &&
                  got.selected_at_take_back,
              "held selected reads back as written");
    }
    {
        LawState m = law_example(false);
        m.selector_at_take_back.reset();
        auto b = bytes(m);
        b[flags_at] = static_cast<std::uint8_t>(b[flags_at] | 0x80);
        refuse(b, "80 without 40");
    }
    {
        auto b = jet;
        b[flags_at] = static_cast<std::uint8_t>((b[flags_at] & ~0x02) | 0x04);
        refuse(b, "04 without 02");
    }
    {
        auto b = jet;
        b[flags_at] = static_cast<std::uint8_t>(b[flags_at] | 0x20);
        refuse(b, "20 without 10");
    }
    {
        auto b = hover;
        b[stage_at] = 2;
        refuse(b, "a hover law where she is jet-borne");
    }
    {
        auto b = jet;
        b[stage_at] = 3;
        refuse(b, "no hover law where she hovers");
    }
    // The lever's and the selector's values, after their flags unset.
    const std::size_t lever_at = numbers_at + 33 * 8;
    const std::size_t selector_at = lever_at + 8;
    for (const auto& [at, flag, name] :
         {std::tuple{lever_at, std::uint8_t{0x08}, "lever"},
          std::tuple{selector_at, std::uint8_t{0x40}, "selector"}}) {
        LawState m = law_example(false);
        m.lever_at_selection.reset();
        m.selector_at_take_back.reset();
        const std::vector<std::uint8_t> none = bytes(m);
        LawState got;
        check(glideslope::net::read(none, got) && got == m,
              std::string("no ") + name + " reads back");
        check((none[flags_at] & flag) == 0, std::string("its flag unset: ") + name);
        auto b = none;
        b[at + 7] = 0x3F; // 1.0 as written, little-endian, top byte
        b[at + 6] = 0xF0;
        refuse(b, std::string("a ") + name + " value without its flag");
        auto z = none;
        z[at + 7] = 0x80; // -0
        refuse(z, std::string("a -0 ") + name + " without its flag");
    }
    {
        LawState m = law_example(false);
        m.motion.stovl_height_asked_ft = glideslope::net::no_stovl_law;
        check(!glideslope::net::write_law_state(m).has_value(), "no law is not written");
        auto b = jet;
        const float minus_one = -1.0F;
        std::memcpy(&b[82], &minus_one, 4);
        refuse(b, "a height asked of -1");
    }
    // The autopilot's part: after the law's 35 numbers, its 31 and its flags.
    const std::size_t autopilot_at = numbers_at + 35 * 8;
    const std::size_t autopilot_flags_at = autopilot_at + LawState::autopilot_numbers * 8;
    for (std::size_t bit = LawState::autopilot_flags; bit < 16; ++bit) {
        auto b = conv;
        b[autopilot_flags_at + bit / 8] =
            static_cast<std::uint8_t>(b[autopilot_flags_at + bit / 8] | (1U << (bit % 8)));
        refuse(b, "the autopilot's bit " + std::to_string(bit) + ", no flag,");
    }
    refuse(std::vector<std::uint8_t>(conv.begin(),
                                     conv.begin() + static_cast<std::ptrdiff_t>(autopilot_at)),
           "an autopilot whose part is missing");
    {
        auto b = conv;
        b[flags_at] = static_cast<std::uint8_t>(b[flags_at] & ~0x01);
        refuse(b, "an autopilot's part without 01");
    }
    {
        auto b = conv;
        b[stage_at] = 2;
        refuse(b, "an autopilot flying her jet-borne");
    }
    {
        LawState m = converting;
        m.autopilot_carries.numbers[LawState::autopilot_most_bank] = -1.0;
        check(!glideslope::net::write_law_state(m).has_value(),
              "a most bank under nought is not written");
        auto b = conv;
        const double under = -1.0;
        std::memcpy(&b[autopilot_at + 8 * LawState::autopilot_most_bank], &under, 8);
        refuse(b, "a most bank under nought");
    }
    // Every f64: the clock, and the law's and the hover law's numbers.
    std::size_t numbers = 0;
    std::vector<std::size_t> f64_at{2};
    for (std::size_t i = 0; i < 42; ++i) f64_at.push_back(numbers_at + 8 * i);
    for (const std::size_t at : f64_at) {
        for (const std::uint64_t bits : {0x7FF8000000000000ull, 0x7FF0000000000000ull}) {
            auto b = hover;
            std::memcpy(&b[at], &bits, 8);
            refuse(b, "a NaN or infinity at byte " + std::to_string(at));
        }
        ++numbers;
    }
    for (std::size_t i = 0; i < LawState::autopilot_numbers; ++i) {
        for (const std::uint64_t bits : {0x7FF8000000000000ull, 0x7FF0000000000000ull}) {
            auto b = conv;
            std::memcpy(&b[autopilot_at + 8 * i], &bits, 8);
            refuse(b, "a NaN or infinity in the autopilot's number " + std::to_string(i));
        }
        ++numbers;
    }
    // Every float of the own motion: ten, the height asked, the pitch
    // integral (written with its flag set, so that it is read), the speed
    // held's two, and six told values (all six slots counted, so read).
    LawState with_integral = law_example(true);
    with_integral.motion.stovl_pitch_integral_deg = 2.0F;
    with_integral.motion.told = {0.5F, -0.25F, 1.0F, 0.125F, -1.0F, 2.0F};
    const std::vector<std::uint8_t> withi = bytes(with_integral);
    std::vector<std::size_t> f32_at;
    for (std::size_t i = 0; i < 10; ++i) f32_at.push_back(38 + 4 * i);
    // Past the steps into the input and the steps let slip (since 41).
    f32_at.push_back(82);
    f32_at.push_back(87);
    f32_at.push_back(92);
    f32_at.push_back(96);
    for (std::size_t i = 0; i < glideslope::net::most_told; ++i) f32_at.push_back(101 + 4 * i);
    for (const std::size_t at : f32_at) {
        for (const std::uint32_t bits : {0x7FC00000u, 0x7F800000u}) {
            auto b = withi;
            std::memcpy(&b[at], &bits, 4);
            refuse(b, "a NaN or infinity in the motion at byte " + std::to_string(at));
        }
        ++numbers;
    }
    std::printf("  %zu refusals built, over %zu numbers (74 f64, 20 f32)\n", cases, numbers);
    check(numbers == 94, "every number walked: " + std::to_string(numbers));
    check(cases == 6 + 4 + 1 + 5 + 4 + 94 * 2, "every refusal built: " + std::to_string(cases));
}

// **What her autopilot's speed capture holds rides with its pitch integral,
// read exactly or refused** (docs/TRANSPORT.md, "State updates"; since `20`).
// Each of its two flags' four settings, with numbers either side of nought,
// read back equal (4); every byte but those four refused (252); and, with no
// pitch integral, any of it not nought refused by the reader - its three
// other flags, and 1 and -0 in each number (7) - and by the writer (4).
GLIDESLOPE_TEST(a_state_packets_stovl_speed_held_rides_with_the_pitch_integral_and_is_read_exactly_or_refused) {
    using SpeedHeld = glideslope::net::OwnMotion::SpeedHeld;
    const auto with = [](std::optional<float> integral, const SpeedHeld& held) {
        StatePacket s = a_packet(1);
        glideslope::net::OwnMotion m;
        m.attitude = {1.0F, 0.0F, 0.0F, 0.0F};
        m.stovl_height_asked_ft = 450.0F;
        m.stovl_pitch_integral_deg = integral;
        m.stovl_speed_held = held;
        s.yours = m;
        return s;
    };
    std::size_t kept = 0;
    for (const bool holding : {false, true}) {
        for (const bool early : {false, true}) {
            const StatePacket s = with(
                2.5F, {holding, early, holding ? 45.59F : -1200.25F, early ? 0.3785F : 0.0F});
            const auto bytes = write_state(s);
            check(bytes.has_value(), "a speed held is written");
            const auto back = read_state(all_of(*bytes));
            check(back && *back == s, "and read back the same");
            ++kept;
        }
    }
    // Its byte, two floats, and the watched controls' flag.
    const auto put = [](std::vector<std::uint8_t> bytes, std::size_t at, float v) {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &v, sizeof bits);
        for (std::size_t i = 0; i < 4; ++i) {
            bytes[at + i] = static_cast<std::uint8_t>((bits >> (8 * i)) & 0xFFu);
        }
        return bytes;
    };
    const std::vector<std::uint8_t> some = *write_state(with(2.5F, {}));
    const std::size_t held_at = some.size() - told_bytes - 10;
    std::size_t refused = 0;
    for (int flags = 4; flags < 256; ++flags) {
        auto bytes = some;
        bytes[held_at] = static_cast<std::uint8_t>(flags);
        refused += read_state(all_of(bytes)) ? 0u : 1u;
    }
    check(refused == 252, "every byte past 03 is refused: " + std::to_string(refused));
    const std::vector<std::uint8_t> none = *write_state(with(std::nullopt, {}));
    for (int flags = 1; flags < 4; ++flags) {
        auto bytes = none;
        bytes[held_at] = static_cast<std::uint8_t>(flags);
        check(!read_state(all_of(bytes)), "a flag with no pitch integral is refused");
        ++refused;
    }
    for (const std::size_t at : {held_at + 1, held_at + 5}) {
        for (const float v : {1.0F, -0.0F}) {
            check(!read_state(all_of(put(none, at, v))),
                  "a number with no pitch integral is refused");
            ++refused;
        }
    }
    for (const SpeedHeld& held : {SpeedHeld{true, false, 0.0F, 0.0F},
                                  SpeedHeld{false, true, 0.0F, 0.0F},
                                  SpeedHeld{false, false, 1.0F, 0.0F},
                                  SpeedHeld{false, false, 0.0F, 1.0F}}) {
        check(!write_state(with(std::nullopt, held)), "nor is it written");
        ++refused;
    }
    check(kept == 4 && refused == 263,
          "four kept and 263 refused, not " + std::to_string(kept) + " and " +
              std::to_string(refused));
}

// **What of her flight controls her catalogue tells rides with a count, and
// is read exactly or refused** (docs/TRANSPORT.md, "State updates"; since
// `27`). Every count from none to six, with values either side of nought,
// written, read back equal and to the same bytes (7); every count past six
// refused (249); in each slot past the count, 1 and -0 refused (6 counts
// with slots past them, 21 slots, 42); a NaN and an infinity in a counted
// slot refused by the reader (2) and by the writer (2), and seven values by
// the writer (1). 7 kept and 296 refused.
GLIDESLOPE_TEST(a_state_packets_told_values_ride_with_a_count_and_are_read_exactly_or_refused) {
    constexpr std::size_t most = glideslope::net::most_told;
    const auto with = [](std::vector<float> told) {
        StatePacket s = a_packet(1);
        glideslope::net::OwnMotion m;
        m.attitude = {1.0F, 0.0F, 0.0F, 0.0F};
        m.told = std::move(told);
        s.yours = m;
        return s;
    };
    const auto put = [](std::vector<std::uint8_t> bytes, std::size_t at, float v) {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &v, sizeof bits);
        for (std::size_t i = 0; i < 4; ++i) {
            bytes[at + i] = static_cast<std::uint8_t>((bits >> (8 * i)) & 0xFFu);
        }
        return bytes;
    };
    const std::vector<float> values = {0.8125F, -1.0F, 0.00390625F, 1.0F, -0.375F, 3.5e-5F};
    std::size_t kept = 0;
    std::size_t refused = 0;
    std::size_t slots_walked = 0;
    for (std::size_t count = 0; count <= most; ++count) {
        const StatePacket s =
            with(std::vector<float>(values.begin(), values.begin() + static_cast<long>(count)));
        const auto bytes = write_state(s);
        check(bytes.has_value(), std::to_string(count) + " told values are written");
        const std::size_t count_at = bytes->size() - told_bytes - 1;
        check((*bytes)[count_at] == count, "their count is written before them");
        const auto back = read_state(all_of(*bytes));
        check(back && *back == s, std::to_string(count) + " told values are read back the same");
        check(back && *write_state(*back) == *bytes, "and write back to the same bytes");
        ++kept;
        for (std::size_t slot = count; slot < most; ++slot) {
            for (const float v : {1.0F, -0.0F}) {
                check(!read_state(all_of(put(*bytes, count_at + 1 + 4 * slot, v))),
                      "a slot past the count not nought is refused");
                ++refused;
            }
            ++slots_walked;
        }
    }
    const auto none = *write_state(with({}));
    const std::size_t count_at = none.size() - told_bytes - 1;
    for (int count = static_cast<int>(most) + 1; count < 256; ++count) {
        auto bytes = none;
        bytes[count_at] = static_cast<std::uint8_t>(count);
        refused += read_state(all_of(bytes)) ? 0u : 1u;
    }
    const auto one = *write_state(with({0.5F}));
    for (const float v : {std::numeric_limits<float>::quiet_NaN(),
                          std::numeric_limits<float>::infinity()}) {
        check(!read_state(all_of(put(one, count_at + 1, v))), "a counted slot not a number is refused");
        ++refused;
        check(!write_state(with({v})), "nor is it written");
        ++refused;
    }
    check(!write_state(with(std::vector<float>(most + 1, 0.5F))),
          "more values than the slots are not written");
    ++refused;
    check(slots_walked == 21, "21 slots past a count, not " + std::to_string(slots_walked));
    check(kept == most + 1 && refused == 296,
          "7 kept and 296 refused, not " + std::to_string(kept) + " and " +
              std::to_string(refused));
}

// **A surface's deflection goes on the wire to the nearest half degree, and
// every byte reads back as itself.** All 256 bytes walked, each read and
// written again to the same byte; and every deflection from -1.2 to 1.2 rad
// by a thousandth (2,401 of them) sent within a quarter of a degree of
// itself inside -64 to 63.5 degrees, held at the end outside it.
GLIDESLOPE_TEST(a_surfaces_deflection_goes_on_the_wire_to_the_nearest_half_degree) {
    using glideslope::net::surface_off_the_wire;
    using glideslope::net::surface_on_the_wire;
    std::size_t bytes = 0;
    for (int b = -128; b <= 127; ++b) {
        const auto v = static_cast<std::int8_t>(b);
        check(surface_on_the_wire(surface_off_the_wire(v)) == v,
              "the byte " + std::to_string(b) + " does not read back as itself");
        ++bytes;
    }
    check(bytes == 256, "every byte was walked, not " + std::to_string(bytes));
    constexpr double rad_per_deg = 3.14159265358979323846 / 180.0;
    std::size_t deflections = 0;
    for (int k = -1200; k <= 1200; ++k) {
        const double rad = k / 1000.0;
        const double sent = surface_off_the_wire(surface_on_the_wire(rad));
        const double want = std::clamp(rad, -64.0 * rad_per_deg, 63.5 * rad_per_deg);
        check(std::abs(sent - want) <= 0.25 * rad_per_deg + 1e-12,
              std::to_string(rad) + " rad was sent as " + std::to_string(sent));
        ++deflections;
    }
    check(deflections == 2401, "2,401 deflections, not " + std::to_string(deflections));
    check(surface_on_the_wire(std::numeric_limits<double>::quiet_NaN()) == 0,
          "a deflection that is not a number is sent as nought");
}

// **A velocity goes on the wire to the nearest sixteenth of a metre a
// second**: all 65,536 values read back as themselves, and every velocity
// from -2,100 to 2,100 m/s by an eighth of a metre a second (33,601 of them)
// sent within a thirty-second of itself inside the range, held at its end
// outside it.
GLIDESLOPE_TEST(a_velocity_goes_on_the_wire_to_the_nearest_sixteenth_of_a_metre_a_second) {
    using glideslope::net::velocity_on_the_wire;
    using glideslope::net::velocity_steps_per_mps;
    std::size_t values = 0;
    for (int v = -32768; v <= 32767; ++v) {
        const auto mps = static_cast<float>(v / velocity_steps_per_mps);
        check(velocity_on_the_wire(mps) == v, "the sixteenths " + std::to_string(v) +
                                                  " do not read back as themselves");
        ++values;
    }
    check(values == 65536, "every value was walked, not " + std::to_string(values));
    std::size_t walked = 0;
    for (int k = -16800; k <= 16800; ++k) {
        const double mps = k / 8.0 + 0.01;
        const double sent =
            velocity_on_the_wire(static_cast<float>(mps)) / velocity_steps_per_mps;
        const double want = std::clamp(mps, -2048.0, 32767.0 / velocity_steps_per_mps);
        check(std::abs(sent - want) <= 1.0 / 32.0 + 1e-6,
              std::to_string(mps) + " m/s was sent as " + std::to_string(sent));
        ++walked;
    }
    check(walked == 33601, "33,601 velocities, not " + std::to_string(walked));
}

// **The surfaces a state update carries are the four properties named, in
// their order**, and nothing else is one of them; and what the server
// writes of a model is each one's deflection, nought for one it has not got.
GLIDESLOPE_TEST(a_state_update_carries_the_ailerons_elevator_and_rudder_by_their_properties) {
    std::size_t found = 0;
    for (std::size_t i = 0; i < glideslope::net::carried_surfaces; ++i) {
        const auto slot = glideslope::net::carried_surface(
            std::string(glideslope::net::carried_surface_properties[i]));
        check(slot && *slot == i,
              "the carried property " + std::to_string(i) + " is not found where it is");
        ++found;
    }
    check(found == 4, "four carried, not " + std::to_string(found));
    check(!glideslope::net::carried_surface("fcs/flap-pos-rad"),
          "a property not carried is not one of them");
    const auto sent = glideslope::net::surfaces_on_the_wire(
        [](const std::string& property) -> std::optional<double> {
            if (property == "fcs/right-aileron-pos-rad") {
                return std::nullopt;
            }
            return property == "fcs/rudder-pos-rad" ? -0.1 : 0.2;
        });
    check(sent[0] == 23 && sent[1] == 0 && sent[2] == 23 && sent[3] == -11,
          "the surfaces were written as " + std::to_string(sent[0]) + " " +
              std::to_string(sent[1]) + " " + std::to_string(sent[2]) + " " +
              std::to_string(sent[3]));
}

// **A prediction begun on a law told catches up to its present**, from the
// step its server's last applied input began here and as far into it as the
// server had flown (frontend::steps_owed_on_law) - and **not from a count
// the wire has saturated**: two bytes stop at 65,535 steps, 546 s, and the AI
// flying her that long, a client caught up from it flew up to its four
// seconds more than the server had (the review of #502). Every case of the
// count's edge built: below it, at it, and the clamps either side.
GLIDESLOPE_TEST(a_prediction_begun_on_a_law_told_catches_up_to_now_and_not_from_a_saturated_count) {
    using glideslope::frontend::steps_owed_on_law;
    constexpr long long most = 480;
    const auto owed = [](std::uint16_t into, long long now) {
        return steps_owed_on_law(now, 1000, into, 0, most);
    };
    check(owed(0, 1024) == 24, "24 steps on from the input's own step");
    check(owed(10, 1024) == 14, "as far into it as the server had flown, less");
    check(owed(30, 1024) == 0, "never fewer than none");
    check(owed(0, 5000) == most, "never more than the steps kept");
    check(owed(65534, 1000 + 65534 + 24) == 24, "one short of saturated, still counted");
    check(!owed(65535, 1000 + 65535 + 24).has_value(),
          "a saturated count says nothing: caught up from it, the steps owed are unknown");
    check(!owed(65535, 1000 + 200000).has_value(), "nor when the AI flew her far longer");
}

// **A join under her law flies none of the steps the server let slip**
// (frontend::steps_owed_on_law, net::OwnMotion::slipped_into_input, since
// protocol 41). **Kept minimal: the evidence is the two scenes** that join
// an F-35B with her giving held 600 steps (server_stovl_join.cmake and
// client_stovl_join.cmake, GIVING), red at -180 and -179 without the slip.
// Here each case's figures are written out on a stated clock - her client's
// initiation sent at step 1000 of its own, a relay of 12 steps each way, so
// a round trip of 24 owed - not worked out by the sum under test:
//   quiet:    flown 420, none let slip, now 1000 + 12 + 420 + 12 = 1444;
//   giving:   held 600, 420 caught up, 180 let slip, then flown on to 900 in
//             all: now 1000 + 12 + 900 + 180 + 12 = 2104 - 204 counted
//             without the slip;
//   too much: 30 let slip where only 10 had passed unflown: none owed;
//   one short of saturated, 65,534 let slip, counted; saturated, nothing.
GLIDESLOPE_TEST(a_join_under_her_law_flies_none_of_the_steps_the_server_let_slip) {
    using glideslope::frontend::steps_owed_on_law;
    constexpr long long most = 480;
    struct Case {
        const char* what;
        long long now;
        std::uint16_t into;
        std::uint16_t slipped;
        std::optional<long long> owed;
    };
    const std::vector<Case> cases{
        {"quiet", 1444, 420, 0, 24},
        {"the giving held, 180 let slip", 2104, 900, 180, 24},
        {"more let slip than passed unflown", 1100, 90, 30, 0},
        {"one short of saturated", 1000 + 12 + 0 + 65534 + 12, 0, 65534, 24},
        {"saturated", 1000 + 12 + 0 + 65535 + 12, 0, 65535, std::nullopt},
    };
    std::size_t checked = 0;
    for (const Case& c : cases) {
        const auto owed = steps_owed_on_law(c.now, 1000, c.into, c.slipped, most);
        check(owed == c.owed, std::string(c.what) + ": owed " +
                                  (owed ? std::to_string(*owed) : "nothing"));
        ++checked;
    }
    check(checked == 5, "the five cases written out were checked, not " +
                            std::to_string(checked));
}

// **A join's first words are placed within -12 to +7 steps when her client
// counts the round trip her asking for her levers took, from the word she
// begins on, with where that word says the server read the asking**
// (frontend::steps_owed_on_levers, net::Watched::asked_due_on, since protocol
// 40) - however long the server's giving of her aircraft took and whether it
// caught that time up or let it slip, and however far behind real time the
// server was as it sent the word, and however much it let slip between the
// asking and the word. And not when she counts from her stay, begun after the
// giving, nor, the giving let slip, from her initiation, nor, the server
// behind as it sent the word, from the word's step alone (docs/status/
// 2026-12-17-a-joins-steps-owed-count-from-her-levers-asked.md and
// 2026-12-18-a-joins-steps-owed-counted-beside-a-loaded-server.md).
//
// **Built on a stated clock**, in steps of the wall's. The client sends its
// initiation at 0; it reaches the server `out` later, and the server gives
// her the aircraft for `giving` steps, catching that time up or letting it
// slip, then answers, `in` back. Her stay begins `prep` after the answer, and
// she asks for her levers `pass` into it. The asking takes `out`; the server
// reads it up to `read` late, and it is due at the step due then - the
// server's clock, the wall's less what it let slip (net::HeldInputs). Just
// after, it lets `slip_after` more slip (0 or 100). It says her levers on the
// next twenty-fifth, `wait` on (0 to 5). That word takes `in`, and she reads
// it `levers_late` late (0 to 4). The word she begins on is `later` steps
// after it, sent `owed` short of the server's clock (0, 120 or 382: a server
// behind real time, catching them up after it), and read `word_late` late
// (0 to 4). Her round trip is counted on a clock that rounds each end down
// (`round_asked`, `round_read`, 0 or 1), and the clocks' difference she is
// placed by is a whole step either way (`round_placed`, -1 to 1). Her input
// takes `out` and is due up to `poll` late. **Every part of the bound is
// built at both its ends**: the server's read of the asking 0 to -1, the
// rounding -2 to +2, the poll 0 to +1 - and the waits, the late reads, the
// trips unequal each way, the giving, the owed and the slip, which cancel,
// so that every placement is the identity `poll - read + round_read -
// round_asked + round_placed`, asserted for every one. Every combination is
// built and counted, and so are the distinct placements.
//
// **Not built, and why the bound does not claim them**: a server letting
// slip after the word she begins on, before her input is read, which no
// count at her join can see; a server reading her input or her asking later
// than a pass, which moves her placement by the difference (a busy
// machine's, measured in the scenes); a path whose way out changes between
// her asking and her input, which moves her placement by as much (the
// network's, not the count's); and an asking answered after it was sent
// again (the test below).
GLIDESLOPE_TEST(a_joins_first_words_are_placed_within_the_bound_counted_from_her_levers_asked_and_not_from_her_stay_or_initiation) {
    using glideslope::frontend::steps_owed_on_levers;
    constexpr long long most = 1920;
    std::size_t built = 0;
    std::size_t levers_within = 0;
    std::size_t stay_out = 0;
    std::size_t initiation_out = 0;
    std::size_t initiation_out_expected = 0;
    std::size_t word_out = 0;
    std::size_t word_out_expected = 0;
    std::size_t not_the_identity = 0;
    std::set<long long> placements;
    for (const long long giving : {0LL, 312LL, 600LL}) {
     for (const bool slip : {false, true}) {
      for (const long long out : {12LL, 60LL}) {
       for (const long long in : {12LL, 60LL}) {
        for (const long long prep : {0LL, 480LL}) {
         for (const long long pass : {0LL, 4LL}) {
          for (const long long read : {0LL, 1LL}) {
           for (const long long owed : {0LL, 120LL, 382LL}) {
           for (const long long slip_after : {0LL, 100LL}) {
            for (const long long wait : {0LL, 1LL, 2LL, 3LL, 4LL, 5LL}) {
             for (const long long levers_late : {0LL, 4LL}) {
              for (const long long later : {0LL, 120LL}) {
               for (const long long word_late : {0LL, 4LL}) {
                for (const long long round_asked : {0LL, 1LL}) {
                 for (const long long round_read : {0LL, 1LL}) {
                  for (const long long round_placed : {-1LL, 0LL, 1LL}) {
                   for (const long long poll : {0LL, 1LL}) {
                    ++built;
                    const long long heard = out;
                    const long long given = heard + giving;
                    const long long asked = given + in + prep + pass;
                    const long long asking_read = asked + out + read;
                    const long long said = asking_read + wait;
                    const long long levers_read = said + in + levers_late;
                    const long long begun_said = said + later;
                    // **Let slip between the asking and the word**: only
                    // where the word is sent in a later pass than the one
                    // that read the asking. A slip after the word is not
                    // built (above).
                    const long long slipped = begun_said > asking_read ? slip_after : 0;
                    // The step due at wall time t, on the server's clock:
                    // the wall's since it heard her, less the giving let
                    // slip, less what it let slip after reading her asking.
                    const auto due = [&](long long t) {
                        return t - heard - (slip ? giving : 0) - (t > asking_read ? slipped : 0);
                    };
                    const long long now = begun_said + in + word_late;
                    // The word's step: `owed` short of the step due.
                    const long long word = due(begun_said) - owed;
                    // What that word says (net::Watched::asked_due_on): the
                    // asking's step, less what slipped since, less its own.
                    const long long asked_due_on = due(asking_read) - slipped - word;
                    // Her input is flown from the step due when it is read.
                    const long long applied = due(now + out + poll);
                    const auto placed = [&](long long flown) {
                        return applied - flown - word + round_placed;
                    };
                    const long long by_levers = placed(steps_owed_on_levers(
                        asked - round_asked, now - round_read, asked_due_on, most));
                    placements.insert(by_levers);
                    if (by_levers >= -12 && by_levers <= 7) {
                        ++levers_within;
                    }
                    if (by_levers != poll - read + round_read - round_asked + round_placed) {
                        ++not_the_identity;
                    }
                    // **Counted from the word's step alone** (as before
                    // protocol 40): her levers' round trip, nothing said of
                    // where the asking was read. Out of the bound wherever
                    // the server sent the word short.
                    const long long by_word = placed(steps_owed_on_levers(
                        asked - round_asked, levers_read - round_read, 0, most));
                    if (owed > 0) {
                        ++word_out_expected;
                        if (by_word < -12 || by_word > 7) {
                            ++word_out;
                        }
                    }
                    // Steps flown since hearing her (`steps_into_input`):
                    // the server's step, from nought as it heard her - less
                    // the giving where it let that slip.
                    const long long into = word;
                    const long long stay = given + in + prep;
                    const long long by_stay =
                        placed(std::clamp(now - stay - into, 0LL, most));
                    if (by_stay < -12 || by_stay > 7) {
                        ++stay_out;
                    }
                    const long long by_initiation =
                        placed(std::clamp(now - into, 0LL, most));
                    if (slip && giving > 0) {
                        ++initiation_out_expected;
                        if (by_initiation < -12 || by_initiation > 7) {
                            ++initiation_out;
                        }
                    }
                   }
                  }
                 }
                }
               }
              }
             }
            }
           }
           }
          }
         }
        }
       }
      }
     }
    }
    const std::size_t space = 3 * 2 * 2 * 2 * 2 * 2 * 2 * 3 * 2 * 6 * 2 * 2 * 2 * 2 * 2 * 3 * 2;
    check(built == space, "every combination built: " + std::to_string(built) + " of " +
                              std::to_string(space));
    check(levers_within == space,
          "counted from her levers asked, every one within -12 to +7: " +
              std::to_string(levers_within) + " of " + std::to_string(space));
    check(not_the_identity == 0,
          "every placement the identity of the server's read, the poll and the roundings: " +
              std::to_string(not_the_identity) + " not");
    check(placements.size() == 7 && *placements.begin() == -3 && *placements.rbegin() == 3,
          "every placement from -3 to +3 reached, within -12 to +7: " +
              std::to_string(placements.size()) + " distinct, from " +
              std::to_string(*placements.begin()) + " to " +
              std::to_string(*placements.rbegin()));
    check(word_out == word_out_expected && word_out_expected == space * 2 / 3,
          "counted from the word's step alone, every word sent short out of it: " +
              std::to_string(word_out) + " of " + std::to_string(word_out_expected));
    check(stay_out == space, "counted from her stay, every one out of it: " +
                                 std::to_string(stay_out) + " of " + std::to_string(space));
    check(initiation_out == initiation_out_expected && initiation_out_expected == space / 3,
          "counted from her initiation, every giving let slip out of it: " +
              std::to_string(initiation_out) + " of " + std::to_string(initiation_out_expected));
    // **And the clamp reached**: a round trip past sim::most_owed_at_a_join
    // (16 s) is flown only to it, and her first words are placed the rest
    // behind - the cap the windowed law path has too, out of the bound.
    check(steps_owed_on_levers(0, most + 80, 0, most) == most,
          "a round trip past the most is flown only to the most");
    check(steps_owed_on_levers(0, most - 80, 100, most) == most,
          "and one the asking's step puts past it");
    check(steps_owed_on_levers(10, 5, 0, most) == 0, "and a read before the asking flies none");
    check(steps_owed_on_levers(0, 24, -30, most) == 0,
          "nor one whose asking the server read further back than the trip");
}

// **A window join counted from the word she is begun on flies the server's
// steps, at its pace** (frontend::join_pace, frontend::steps_owed_from_word):
// her asking sent at 0.1 s, read 0.05 s on, and the word she is begun on,
// 8.3 s later, read 0.05 s after it was sent. A server at real time and one
// at 0.6 of it each owe her the 0.05 s back and the 0.05 s on to its read,
// in its own steps; counted on this client's clock alone, the slow one owed
// 400 more (run 50627786682). Every pace tried, 0.25 to 1, and one catching
// up (past 1), which is counted at 1; and read less than a second apart, 1.
GLIDESLOPE_TEST(a_window_join_counted_from_the_word_begun_on_flies_the_servers_steps_at_its_pace) {
    using glideslope::frontend::join_pace;
    using glideslope::frontend::steps_owed_from_word;
    constexpr long long most = 1920;
    const double asked_s = 0.1;
    const double one_way_s = 0.05;
    const double built_s = 8.3;
    std::size_t tried = 0;
    for (const double pace : {0.25, 0.5, 0.6, 0.8, 1.0}) {
        // The server's step reading the asking, and the word begun on's,
        // each one way after it was sent.
        const auto server = [&](double at_s) {
            return static_cast<long long>(std::llround(at_s * pace * 120.0));
        };
        const double asking_read_s = asked_s + one_way_s;
        const long long joined_steps = server(asking_read_s + 0.04);
        const double joined_s = asking_read_s + 0.04 + one_way_s;
        const double word_sent_s = joined_s + built_s;
        const long long word_steps = server(word_sent_s);
        const double word_read_s = word_sent_s + one_way_s;
        const double measured = join_pace(joined_steps, joined_s, word_steps, word_read_s);
        check(std::abs(measured - pace) < 0.01,
              "her server's pace measured over her flight's building: " +
                  std::to_string(measured) + " for " + std::to_string(pace));
        const long long asked_due_on = server(asking_read_s) - word_steps;
        const long long owed =
            steps_owed_from_word(asked_s, word_read_s, asked_due_on, measured, most);
        // What is owed: the word's age and an input's way out, in its steps.
        const long long due = server(word_read_s + one_way_s) - word_steps;
        check(std::llabs(owed - due) <= 1, "at " + std::to_string(pace) + ", " +
                                               std::to_string(owed) + " steps flown on where " +
                                               std::to_string(due) + " are owed");
        ++tried;
    }
    check(tried == 5, "five paces tried: " + std::to_string(tried));
    check(join_pace(0, 0.0, 130, 1.0) == 1.0, "a server catching up is counted at 1");
    check(join_pace(0, 0.0, 50, 0.5) == 1.0, "read less than a second apart, at 1");
    check(join_pace(600, 0.0, 600, 2.0) == 0.0, "a server that flew nothing is at 0");
    check(join_pace(600, 0.0, 300, 2.0) == 0.0,
          "and one whose word begun on is older than the one at joining at 0, not below");
    check(join_pace(0, 2.0, 600, 0.0) == 1.0, "read out of order, at 1");
    check(steps_owed_from_word(0.0, 8.3, -30, 0.0, most) == 0,
          "at a pace of 0 no round trip is flown, nor less than none");
    check(steps_owed_from_word(0.0, 8.3, 40, 0.0, most) == 40,
          "and only what the word says is owed past the asking's read");
    check(steps_owed_from_word(0.0, 1.0, -60, 0.5, most) == 0,
          "and nothing owed where the server read the asking a slow round trip back");
}

// **glideslope_cli's join counts at the pace the word says over her asking's
// own span** (frontend::join_pace_over_asking, join_pace_answered, and the
// pace given to JoinLeversCount::word): a server at 0.6 flew 576 steps
// between reading her asking and the word, over a trip of 1,000 of this
// client's steps less the first answer's 30, so its pace is 576 / 970, and the
// count is that pace times the trip, less the 576, which is the round trip's
// own steps: 18 here, however many seconds the flight was held. Counted at
// pace 1 it was 424 (red, -395 placed in the scene). **Built**: a span under
// a second (1), a negative span (1), an `asked_due_on` of 0 or more (1), a
// word that says more flown than the span (clamped to 1), none flown (0), and
// an asking not sent (1; one answering a number not sent counts from the
// newest, and none asked at all is 1).
GLIDESLOPE_TEST(a_clis_join_pace_is_the_steps_the_word_says_flown_over_her_askings_own_span) {
    using glideslope::frontend::join_pace_answered;
    using glideslope::frontend::join_pace_over_asking;
    using glideslope::frontend::JoinLeversCount;
    constexpr long long most = 1920;
    const double pace = join_pace_over_asking(-576, 1000, 30);
    check(std::abs(pace - 576.0 / 970.0) < 1e-12, "576 flown over 970 steps: " + std::to_string(pace));
    JoinLeversCount paced;
    const std::map<std::uint16_t, long long> asked{{1, 0}};
    paced.word(asked, 1, 1000, -576, most, pace);
    check(paced.owed() == std::optional<long long>(18),
          "counted at that pace, her round trip's own 18 steps, not " +
              std::to_string(paced.owed().value_or(-1)));
    JoinLeversCount unpaced;
    unpaced.word(asked, 1, 1000, -576, most);
    check(unpaced.owed() == std::optional<long long>(424),
          "and counted at 1, the 424 that placed her -395: " +
              std::to_string(unpaced.owed().value_or(-1)));
    check(std::abs(join_pace_over_asking(-100, 150, 30) - 100.0 / 120.0) < 1e-12,
          "a span of exactly a second is measured");
    check(join_pace_over_asking(-100, 149, 30) == 1.0, "one step under a second, at 1");
    check(join_pace_over_asking(-576, 20, 30) == 1.0, "a negative span, at 1");
    check(join_pace_over_asking(0, 1000, 30) == 1.0, "a word saying none flown, at 1");
    check(join_pace_over_asking(40, 1000, 30) == 1.0, "and one saying the asking read after it, at 1");
    check(join_pace_over_asking(-2000, 1000, 30) == 1.0, "more flown than the span, clamped to 1");
    check(join_pace_over_asking(-1, 1000, 30) < 0.002, "and almost none flown, almost 0");
    check(join_pace_answered({}, 1, 1000, -576, 30) == 1.0, "nothing asked, at 1");
    check(join_pace_answered(asked, 1, 1000, -576, 30) == pace, "an asking sent, its own span");
    check(join_pace_answered(asked, 9, 1000, -576, 30) == pace,
          "one answering a number not sent counts from the newest asking");
    check(join_pace_answered(asked, 0, 1000, -576, 30) == pace,
          "and one answering 0 likewise");
}

// **What a server's word says of where it read her asking**
// (net::AskingRead, net::Watched::asked_due_on, since protocol 40): the step
// an input read with it was due at, less what was let slip since, less the
// word's step - held to an `i16` - and **0 for an asking not stamped**: one
// never read, or one read whose pass has not stamped it yet, never the step
// of the asking before it against the new asking's number. The server's own
// arithmetic, pinned: the scenes see it only through her placement.
//
// **Built**: an asking stamped before or none (`before`); this asking read
// and stamped, or read and not yet (`stamped`); its due step (0, 504 and
// 40,000, past an `i16`); the slips in all at its stamp (0, 2,865) and since
// (0, 100, 200); the word's step (0, 452, 40,000); and a stamp called again
// with no asking read (`again`), which changes nothing. 432 combinations and
// 14 distinct outcomes, both ends of the `i16` among them, asserted.
GLIDESLOPE_TEST(a_servers_word_says_where_it_read_her_asking_less_what_slipped_since_and_nothing_for_an_asking_not_stamped) {
    using glideslope::net::AskingRead;
    const auto held = [](long long v) { return std::clamp(v, -32768LL, 32767LL); };
    std::size_t built = 0;
    std::size_t right = 0;
    std::size_t unstamped_zero = 0;
    std::set<long long> outcomes;
    for (const bool before : {false, true}) {
     for (const bool stamped : {false, true}) {
      for (const long long due : {0LL, 504LL, 40000LL}) {
       for (const long long at : {0LL, 2865LL}) {
        for (const long long since : {0LL, 100LL, 200LL}) {
         for (const long long step : {0LL, 452LL, 40000LL}) {
          for (const bool again : {false, true}) {
           ++built;
           AskingRead read;
           if (before) {
               read.read();
               read.stamp(900, 0);
           }
           read.read();
           if (stamped) {
               read.stamp(due, at);
               if (again) {
                   read.stamp(due + 77, at + 5);
               }
           }
           const long long said = read.said(step, at + since);
           outcomes.insert(said);
           const long long expected = stamped ? held(due - since - step) : 0;
           if (said == expected) {
               ++right;
           }
           if (!stamped && said == 0) {
               ++unstamped_zero;
           }
          }
         }
        }
       }
      }
     }
    }
    const std::size_t space = 2 * 2 * 3 * 2 * 3 * 3 * 2;
    check(built == space, "every combination built: " + std::to_string(built) + " of " +
                              std::to_string(space));
    check(right == space, "every word says the asking's step less what slipped since, less its "
                          "own, or 0 unstamped: " +
                              std::to_string(right) + " of " + std::to_string(space));
    check(unstamped_zero == space / 2,
          "an asking read and not yet stamped says 0, the one before it stamped or not: " +
              std::to_string(unstamped_zero) + " of " + std::to_string(space / 2));
    check(outcomes.size() == 14 && *outcomes.begin() == -32768 && *outcomes.rbegin() == 32767,
          "14 distinct outcomes, held at both ends of an i16: " +
              std::to_string(outcomes.size()));
    AskingRead never;
    check(never.said(452, 0) == 0, "an asking never read says 0");
}

// **The window's join takes her levers only from an answer to an asking it
// sent** (frontend::join_levers_asked_s, the whole of Online::join's take
// or skip on each word): her own watched controls answering an asking this
// join sent are taken, from that asking's sending; an answer numbered 0,
// or with a number this join never sent - one of a join before - is not
// taken as her levers nor as the round trip, and the window waits for a
// numbered one. Taken and counted from the newest asking sent, such an
// answer read just after an asking was a round trip of 1 step instead of
// about 24.
//
// **Built**: a join before sent askings 1 to 6; this join sent 7, 8 and 9,
// at 10, 11 and 12 s, for her aircraft, number 3. Every number a word's
// watched controls can carry, all 65,536 of a u16, is built twice - the
// controls hers and another aircraft's (4) - and a word with no watched
// controls once: 131,073 words. Taken are exactly hers answering 7, 8 and
// 9, each from its own sending; the other 131,070 are not. A join that has
// sent nothing takes no word at all, every number hers asked again.
GLIDESLOPE_TEST(the_windows_join_takes_her_levers_only_from_an_answer_to_an_asking_it_sent) {
    using glideslope::frontend::join_levers_asked_s;
    constexpr std::uint8_t mine = 3;
    constexpr std::uint8_t other = 4;
    const std::map<std::uint16_t, double> asked{{7, 10.0}, {8, 11.0}, {9, 12.0}};
    constexpr std::size_t numbers = 65536;
    constexpr std::size_t space = numbers * 2 + 1;
    std::size_t built = 0;
    std::size_t sent = 0;
    std::size_t sent_taken_own = 0;
    std::size_t not_sent = 0;
    std::size_t not_sent_skipped = 0;
    std::size_t nothing_asked_skipped = 0;
    const auto word = [](std::uint8_t aircraft, std::uint16_t asking) {
        glideslope::net::Watched w;
        w.aircraft = aircraft;
        w.asking = asking;
        return std::optional<glideslope::net::Watched>(w);
    };
    for (std::size_t n = 0; n < numbers; ++n) {
        const auto number = static_cast<std::uint16_t>(n);
        for (const std::uint8_t aircraft : {mine, other}) {
            ++built;
            const auto taken = join_levers_asked_s(word(aircraft, number), mine, asked);
            const auto asking = asked.find(number);
            if (aircraft == mine && asking != asked.end()) {
                ++sent;
                if (taken && *taken == asking->second) {
                    ++sent_taken_own;
                }
            } else {
                ++not_sent;
                if (!taken) {
                    ++not_sent_skipped;
                }
            }
        }
        if (!join_levers_asked_s(word(mine, number), mine, {})) {
            ++nothing_asked_skipped;
        }
    }
    ++built;
    ++not_sent;
    if (!join_levers_asked_s(std::nullopt, mine, asked)) {
        ++not_sent_skipped;
    }
    check(built == space,
          "every word built: " + std::to_string(built) + " of " + std::to_string(space));
    check(sent == 3 && sent_taken_own == 3,
          "her answers to askings sent taken, each from its own sending: " +
              std::to_string(sent_taken_own) + " of " + std::to_string(sent));
    check(not_sent == space - 3 && not_sent_skipped == not_sent,
          "and no other word taken as her levers: " + std::to_string(not_sent_skipped) + " of " +
              std::to_string(not_sent));
    check(nothing_asked_skipped == numbers,
          "nothing sent, no word taken: " + std::to_string(nothing_asked_skipped) + " of " +
              std::to_string(numbers));
}

// **A join's count on her levers is made again from every word read, each
// from its own asking** (frontend::JoinLeversCount): glideslope_cli asks for
// her levers again once a second while unanswered, and through a relay
// slower than that, the words after her levers' first come to answer the
// newer asking. Counted only from words answering the asking her levers
// first answered, she kept an older word's count and began on a later word
// with it (the review of #561; the count that placed her -96 off).
//
// **Built**: askings sent at steps 0, 120 and 240 (numbers 1 to 3); her
// levers first said by a word answering asking 1 or 2, read at step 300;
// the word she begins on answering the same asking or the next, read at
// 300, 420 or 600, each word saying where the server read its asking (-200,
// 0 or 300 steps on). Every combination, 36, is counted: the count is the
// begun word's own - its read step less its own asking's step, plus its own
// `asked_due_on` - and the 18 whose begun word answers a newer asking are
// asserted to count a round trip apart from the first asking's.
GLIDESLOPE_TEST(a_joins_count_on_her_levers_is_made_again_from_every_word_each_from_its_own_asking) {
    using glideslope::frontend::JoinLeversCount;
    constexpr long long most = 1920;
    const std::map<std::uint16_t, long long> asked{{1, 0}, {2, 120}, {3, 240}};
    std::size_t built = 0;
    std::size_t right = 0;
    std::size_t newer = 0;
    std::size_t newer_differs = 0;
    for (const std::uint16_t first : {std::uint16_t{1}, std::uint16_t{2}}) {
     for (const std::uint16_t step_on : {std::uint16_t{0}, std::uint16_t{1}}) {
      for (const long long read : {300LL, 420LL, 600LL}) {
       for (const long long due_on : {-200LL, 0LL, 300LL}) {
        ++built;
        const auto begun_on = static_cast<std::uint16_t>(first + step_on);
        JoinLeversCount count;
        count.word(asked, first, 300, 50, most);
        count.word(asked, begun_on, read, due_on, most);
        const long long own = std::clamp(read - asked.at(begun_on) + due_on, 0LL, most);
        if (count.owed() == own && count.asked_due_on() == due_on &&
            count.trip() == read - asked.at(begun_on)) {
            ++right;
        }
        if (step_on == 1) {
            ++newer;
            // Its round trip, unclamped: the first asking's is 120 longer.
            if (count.trip() != read - asked.at(first)) {
                ++newer_differs;
            }
        }
       }
      }
     }
    }
    check(built == 36, "every combination built: " + std::to_string(built) + " of 36");
    check(right == 36, "every count the begun word's own: " + std::to_string(right) + " of 36");
    check(newer == 18 && newer_differs == 18,
          "and every begun word answering a newer asking counted apart from the first's: " +
              std::to_string(newer_differs) + " of " + std::to_string(newer));
    JoinLeversCount none;
    none.word({}, 1, 300, 0, most);
    check(!none.owed().has_value(), "nothing asked, nothing counted");
}

// **A join's round trip is counted from the asking its answer answers, by
// that asking's number, and not from the newest asking sent**
// (frontend::asked_step_answered): glideslope_cli asks for her levers again
// once a second while unanswered (`WATCH`, numbered since protocol 38), and
// an older asking answered more than a second late, counted from the
// newest, was up to 120 steps short (docs/status/
// 2026-12-17-the-command-line-client-counts-its-joins-from-the-asking-answered.md).
//
// **Built on a stated clock**, in steps, as the test above builds hers, the
// server's clock the wall's (its giving and catching up are the test
// above's; they move every count alike). She asks at 0 and again every 120
// steps until the answer is read; the server ignores the first `ignored`
// (past its rate of requests, for a `WATCH`) and answers the next, read
// `read` late, at the next twenty-fifth (`wait`, 0 to 5). The trips each way are 12, 60 or 90 steps, so a round trip may
// pass a second (to 180 steps). The answer is read `levers_late` late; the
// word she begins on is `later` on and read `word_late` late; the rounding
// at each end of the count and in her clocks' difference, and the poll, as
// above. **Every part of the bound is built at both its ends**: -12 to +7,
// each placement in it reached.
// Counted from the newest asking sent instead, every combination whose
// answer came after an asking again is out of the bound, and those are
// counted too: their space is stated, not believed.
//
// **What is built and what is argued.** Counted from the asking answered,
// the asking ignored, the trips and the word begun on later cancel: her
// placement is poll - read + round_read - round_asked + round_placed (the
// answer's wait and the late reads cancel too, since protocol 40's
// `asked_due_on`), an identity of the roundings and lates built, asserted
// for every combination - so the bound is that sum's range, and the 41,472
// combinations hold 1,152 distinct terms and 7 outcomes, both asserted. What the space builds beyond the identity is the other
// half: which asking is answered, and the newest-sent count it is set
// against, which those cancelling terms move by 120 steps an asking.
GLIDESLOPE_TEST(a_joins_round_trip_is_counted_from_the_asking_its_answer_answers_and_not_from_the_newest_sent) {
    using glideslope::frontend::asked_step_answered;
    using glideslope::frontend::steps_owed_on_levers;
    constexpr long long most = 1920;
    std::size_t built = 0;
    std::size_t within = 0;
    std::size_t asked_again = 0;
    std::size_t newest_out = 0;
    std::size_t space = 0;
    std::size_t not_the_identity = 0;
    std::set<std::array<long long, 8>> terms;
    {
        constexpr long long waits = 6;
        constexpr long long least = -12;
        std::set<long long> placements;
        std::size_t built_here = 0;
        for (const long long ignored : {0LL, 1LL}) {
         for (const long long out : {12LL, 60LL, 90LL}) {
          for (const long long in : {12LL, 60LL, 90LL}) {
           for (const long long read : {0LL, 1LL}) {
            for (long long wait = 0; wait < waits; ++wait) {
             for (const long long levers_late : {0LL, 4LL}) {
              for (const long long later : {0LL, 120LL}) {
               for (const long long word_late : {0LL, 4LL}) {
                for (const long long round_asked : {0LL, 1LL}) {
                 for (const long long round_read : {0LL, 1LL}) {
                  for (const long long round_placed : {-1LL, 0LL, 1LL}) {
                   for (const long long poll : {0LL, 1LL}) {
                    ++built;
                    ++built_here;
                    const auto asked_at = [](long long number) { return 120 * (number - 1); };
                    const long long answered = ignored + 1;
                    const long long said = asked_at(answered) + out + read + wait;
                    const long long levers_read = said + in + levers_late;
                    // Every asking sent before the answer was read, each
                    // by its number, on the clock that rounds it down.
                    std::map<std::uint16_t, long long> asked;
                    long long newest = 0;
                    for (long long n = 1; asked_at(n) < levers_read; ++n) {
                        asked[static_cast<std::uint16_t>(n)] = asked_at(n) - round_asked;
                        newest = n;
                    }
                    const long long begun_said = said + later;
                    const long long now = begun_said + in + word_late;
                    const long long applied = now + out + poll;
                    const auto placed = [&](long long owed) {
                        return applied - owed - begun_said + round_placed;
                    };
                    const auto from = asked_step_answered(asked, static_cast<std::uint16_t>(answered));
                    check(from.has_value(), "the asking answered was sent");
                    // Where the word begun on says the asking was read
                    // (since protocol 40): the server's clock the wall's.
                    const long long asked_due_on = asked_at(answered) + out + read - begun_said;
                    const long long by_answer = placed(steps_owed_on_levers(
                        from.value_or(0), now - round_read, asked_due_on, most));
                    placements.insert(by_answer);
                    if (by_answer != poll - read + round_read - round_asked + round_placed) {
                        ++not_the_identity;
                    }
                    terms.insert({read, wait, levers_late, word_late, round_asked, round_read,
                                  round_placed, poll});
                    if (by_answer >= least && by_answer <= 7) {
                        ++within;
                    }
                    if (newest > answered) {
                        ++asked_again;
                        const long long by_newest = placed(steps_owed_on_levers(
                            asked[static_cast<std::uint16_t>(newest)], now - round_read,
                            asked_due_on, most));
                        if (by_newest < least || by_newest > 7) {
                            ++newest_out;
                        }
                    }
                   }
                  }
                 }
                }
               }
              }
             }
            }
           }
          }
         }
        }
        const std::size_t here = 2 * 3 * 3 * 2 * static_cast<std::size_t>(waits) * 2 * 2 * 2 *
                                 2 * 2 * 3 * 2;
        check(built_here == here, std::string("every combination built, ") +
                                      std::to_string(built_here) + " of " + std::to_string(here));
        space += here;
        // Within -12 to +7, and the identity's whole range, -3 to +3, reached.
        check(placements.size() == 7 && *placements.begin() == -3 && *placements.rbegin() == 3,
              std::string("every placement from -3 to +3 reached: ") +
                  std::to_string(placements.size()) +
                  " distinct, from " + std::to_string(*placements.begin()) + " to " +
                  std::to_string(*placements.rbegin()));
    }
    check(not_the_identity == 0 && terms.size() == 2 * 6 * 2 * 2 * 2 * 2 * 3 * 2,
          "every placement the identity of its roundings and lates, over 1,152 distinct terms: " +
              std::to_string(not_the_identity) + " not, " + std::to_string(terms.size()) +
              " distinct");
    check(built == space, "the space built: " + std::to_string(built) + " of " +
                              std::to_string(space));
    check(within == space, "counted from the asking answered, every one within its bound: " +
                               std::to_string(within) + " of " + std::to_string(space));
    // An answer after an asking again is built in a good share of the space,
    // not by chance - every trip past 120 steps - and answers before one too.
    check(asked_again > space / 4 && asked_again < space,
          "answers after an asking again built, and answers before one: " +
              std::to_string(asked_again) + " of " + std::to_string(space));
    check(newest_out == asked_again,
          "counted from the newest asking, every answer after an asking again out of the "
          "bound: " +
              std::to_string(newest_out) + " of " + std::to_string(asked_again));
    // **The lookup by number**: an asking sent is found by it, the first
    // as the second; an answer carrying 0 (unnumbered) or a number not sent
    // counts from the newest asking, as before protocol 38, not from none;
    // and nothing asked counts nothing.
    const std::map<std::uint16_t, long long> two{{1, 0}, {2, 120}};
    check(asked_step_answered(two, 1) == 0 && asked_step_answered(two, 2) == 120,
          "each asking found by its number");
    check(asked_step_answered(two, 0) == 120 && asked_step_answered(two, 3) == 120,
          "an unnumbered answer, or one to an asking not sent, counts from the newest");
    check(!asked_step_answered({}, 0).has_value() && !asked_step_answered({}, 1).has_value(),
          "nothing asked counts nothing");
}

namespace {

// **Her engines and flight controls as given** (`GIVEN_STATE`), every
// number distinct, so that each is at one place in its bytes: a piston
// engine and a turbine, each saying what it has, and `controls` values.
glideslope::net::GivenState given_example(std::size_t engines, std::size_t controls,
                                          std::size_t tanks) {
    glideslope::net::GivenState m;
    m.aircraft = 3;
    m.simulation_time_s = 131.0625;
    m.last_input_applied = 777;
    m.motion.x_m = -4646001.5;
    m.motion.y_m = 2553001.25;
    m.motion.z_m = -3534001.75;
    m.motion.attitude = {0.5F, 0.5F, -0.5F, 0.5F};
    m.motion.uvw_mps = {31.0F, 1.5F, -0.75F};
    m.motion.pqr_radps = {0.01F, -0.02F, 0.03F};
    m.motion.steps_into_input = 2;
    for (std::size_t i = 0; i < engines; ++i) {
        glideslope::net::GivenState::Engine e;
        const double d = static_cast<double>(i);
        e.rpm = 2001.125 + d;
        if (i % 2 == 0) {
            e.manifold_pa = 60001.5 + d;
        } else {
            e.n1 = 81.375 + d;
            e.n2 = 91.625 + d;
            e.phase = 1;
        }
        m.engines.push_back(e);
    }
    for (std::size_t i = 0; i < controls; ++i) {
        m.controls.push_back(0.001953125 * static_cast<double>(i + 1) - 0.7);
    }
    for (std::size_t i = 0; i < tanks; ++i) {
        m.tank_lbs.push_back(50.5 + static_cast<double>(i));
    }
    // Her levers, every one said and none a default, each as the wire
    // rounds it so that it reads back equal.
    const auto as_sent = [](double v) {
        return glideslope::net::unquantise(glideslope::net::quantise(v));
    };
    m.levers.aircraft = m.aircraft;
    m.levers.aileron = as_sent(-0.125);
    m.levers.elevator = as_sent(0.0625);
    m.levers.rudder = as_sent(0.03125);
    m.levers.throttle = as_sent(0.8);
    m.levers.flaps = as_sent(0.5);
    m.levers.gear = as_sent(0.25);
    m.levers.speedbrake = as_sent(0.375);
    m.levers.pitch_trim = as_sent(-0.1);
    m.levers.roll_trim = as_sent(0.01);
    m.levers.yaw_trim = as_sent(-0.02);
    m.levers.held_trim = as_sent(0.2);
    m.levers.mixture = as_sent(0.9);
    m.levers.propeller = as_sent(0.95);
    m.levers.flaps_at = as_sent(0.4);
    // And her brakes and selector held (since protocol 36), none a default.
    m.left_brake = as_sent(0.6);
    m.right_brake = as_sent(0.55);
    m.selector = as_sent(1.0);
    return m;
}

std::vector<std::size_t> f64_at(const std::vector<std::uint8_t>& bytes, double v) {
    std::uint64_t bits = 0;
    std::memcpy(&bits, &v, sizeof bits);
    std::vector<std::size_t> out;
    for (std::size_t at = 0; at + 8 <= bytes.size(); ++at) {
        std::uint64_t here = 0;
        for (std::size_t b = 0; b < 8; ++b) {
            here |= static_cast<std::uint64_t>(bytes[at + b]) << (8 * b);
        }
        if (here == bits) {
            out.push_back(at);
        }
    }
    return out;
}

} // namespace

// **A `GIVEN_STATE` is read exactly as written, or refused**
// (docs/TRANSPORT.md, `GIVEN_STATE`): a piston and a turbine, five values
// and two tanks in one part, read back equal; and every `f64` of it - the
// clock, the three of the own motion's position, each engine's four (a
// value not said is nought, and anything else there refused: the piston's
// two, the turbine's three), five values and two tanks: 16 - set to a NaN and to an infinity, each refused; a
// tank below nought refused; and every flag and count past its limit.
GLIDESLOPE_TEST(a_given_states_every_number_is_read_exactly_or_refused) {
    using glideslope::net::GivenPart;
    const glideslope::net::GivenState m = given_example(2, 5, 2);
    const auto parts = glideslope::net::write_given_state(m);
    check(parts.has_value() && parts->size() == 1, "five values go in one part");
    const std::vector<std::uint8_t>& bytes = parts->front();
    GivenPart got;
    check(glideslope::net::read(all_of(bytes), got) && got.state == m && got.parts == 1,
          "it reads back exactly as written");
    std::vector<double> numbers{m.simulation_time_s, m.motion.x_m, m.motion.y_m, m.motion.z_m};
    for (const auto& e : m.engines) {
        numbers.push_back(e.rpm);
        for (const auto& v : {e.n1, e.n2, e.manifold_pa}) {
            if (v) numbers.push_back(*v);
        }
    }
    numbers.insert(numbers.end(), m.controls.begin(), m.controls.end());
    numbers.insert(numbers.end(), m.tank_lbs.begin(), m.tank_lbs.end());
    std::size_t walked = 0;
    for (const double v : numbers) {
        const std::vector<std::size_t> at = f64_at(bytes, v);
        check(at.size() == 1, std::to_string(v) + " is at one place in its bytes");
        for (const double bad : {std::numeric_limits<double>::quiet_NaN(),
                                 std::numeric_limits<double>::infinity()}) {
            std::vector<std::uint8_t> changed = bytes;
            std::uint64_t bits = 0;
            std::memcpy(&bits, &bad, sizeof bits);
            for (std::size_t b = 0; b < 8; ++b) {
                changed[at[0] + b] = static_cast<std::uint8_t>(bits >> (8 * b));
            }
            GivenPart refused;
            check(!glideslope::net::read(all_of(changed), refused),
                  "a " + std::to_string(bad) + " in place of " + std::to_string(v) +
                      " is refused");
        }
        ++walked;
    }
    // The clock, three, the piston's two, the turbine's three, five, two.
    check(walked == 16, "every f64 walked: " + std::to_string(walked) + " of 16");
    {
        glideslope::net::GivenState below = m;
        below.tank_lbs[0] = -0.5;
        check(!glideslope::net::write_given_state(below), "a tank below nought is not written");
        const auto at = f64_at(bytes, m.tank_lbs[0]);
        std::vector<std::uint8_t> changed = bytes;
        const double v = -0.5;
        std::uint64_t bits = 0;
        std::memcpy(&bits, &v, sizeof bits);
        for (std::size_t b = 0; b < 8; ++b) {
            changed[at[0] + b] = static_cast<std::uint8_t>(bits >> (8 * b));
        }
        GivenPart refused;
        check(!glideslope::net::read(all_of(changed), refused), "a tank below nought is refused");
    }
    {
        // The piston's N1, not said, written as anything but nought.
        std::vector<std::uint8_t> changed = bytes;
        const std::size_t piston_n1 = f64_at(bytes, m.engines[0].rpm)[0] + 8;
        changed[piston_n1] = 1;
        GivenPart refused;
        check(!glideslope::net::read(all_of(changed), refused),
              "a value not said that is not nought is refused");
    }
    {
        glideslope::net::GivenState over = m;
        over.engines.assign(glideslope::net::most_given_engines + 1, m.engines[0]);
        check(!glideslope::net::write_given_state(over), "nine engines are not written");
        over = m;
        over.tank_lbs.assign(glideslope::net::most_tanks + 1, 1.0);
        check(!glideslope::net::write_given_state(over), "33 tanks are not written");
        over = m;
        over.controls.assign(glideslope::net::most_given_controls + 1, 0.5);
        check(!glideslope::net::write_given_state(over), "1025 values are not written");
    }
}

// **Her engines and flight controls said in parts are gathered whole, and
// only whole** (net::Told): an S.23's - four engines, 160 values, twelve
// tanks - goes in more than one part, each within a message; heard in
// order, or the other way round, they are her whole state, once; all but
// one is nothing; a part of another step among them starts the gathering
// again, so that hers is not made of two steps'.
GLIDESLOPE_TEST(her_engines_and_flight_controls_said_in_parts_are_gathered_whole_and_only_whole) {
    const glideslope::net::GivenState m = given_example(4, 160, 12);
    const auto parts = glideslope::net::write_given_state(m);
    check(parts.has_value() && parts->size() > 1,
          "an S.23's goes in more than one part: " +
              std::to_string(parts ? parts->size() : 0));
    // Each part, sealed as a reliable message is sent - the envelope, the
    // sealing, the inside byte and the reliable header before it - fits a
    // datagram the socket will send.
    for (const std::vector<std::uint8_t>& part : *parts) {
        const std::size_t datagram = glideslope::net::envelope_size +
                                     glideslope::net::sealing_overhead + 1 +
                                     glideslope::net::reliable_header_size + part.size();
        check(part.size() <= glideslope::net::most_given_part_bytes &&
                  datagram <= glideslope::platform::largest_datagram,
              "each part fits a sealed datagram: " + std::to_string(part.size()) +
                  " bytes, " + std::to_string(datagram) + " sealed");
    }
    {
        glideslope::net::Told told;
        for (std::size_t i = 0; i < parts->size(); ++i) {
            const auto heard = told.hear(all_of((*parts)[i]));
            check((heard == glideslope::net::Told::Heard::given_state) ==
                      (i + 1 == parts->size()),
                  "whole at the last part only");
        }
        check(told.given_states_heard() == 1 && told.given_state() == m,
              "in order, her whole state, once");
    }
    {
        glideslope::net::Told told;
        for (std::size_t i = parts->size(); i-- > 0;) {
            (void)told.hear(all_of((*parts)[i]));
        }
        check(told.given_states_heard() == 1 && told.given_state() == m,
              "the other way round, her whole state");
    }
    {
        glideslope::net::Told told;
        for (std::size_t i = 0; i + 1 < parts->size(); ++i) {
            (void)told.hear(all_of((*parts)[i]));
        }
        check(told.given_states_heard() == 0, "all but one part is nothing");
    }
    {
        glideslope::net::GivenState later = m;
        later.simulation_time_s += 1.0;
        const auto others = glideslope::net::write_given_state(later);
        glideslope::net::Told told;
        (void)told.hear(all_of((*parts)[0]));
        (void)told.hear(all_of((*others)[1]));
        for (std::size_t i = 1; i < parts->size(); ++i) {
            (void)told.hear(all_of((*parts)[i]));
        }
        check(told.given_states_heard() == 0,
              "a part of another step among them is not made into hers");
    }
}

// **Every refusal the document lists for a `GIVEN_STATE`, one crafted part
// each** (docs/TRANSPORT.md, `GIVEN_STATE`, "A reader refuses"): each part
// below is one good part with one thing made wrong, and each is refused.
// The space is the document's list: its count is read from the document
// and must be the count crafted here, so that a refusal listed and not
// tried, or tried and not listed, fails.
GLIDESLOPE_TEST(every_refusal_the_document_lists_for_a_given_state_is_refused) {
    using glideslope::net::GivenPart;
    const glideslope::net::GivenState m = given_example(2, 5, 2);
    const std::vector<std::uint8_t> good = glideslope::net::write_given_state(m)->front();
    GivenPart read_good;
    check(glideslope::net::read(all_of(good), read_good), "the good part reads");
    // Where things are: the header's, then the first block's.
    constexpr std::size_t part_at = 10, parts_at = 11, controls_at = 12, first_at = 14;
    constexpr std::size_t motion_at = 22, motion_flag_at = motion_at + 24 + 40 + 2 + 4;
    const std::size_t piston_rpm = f64_at(good, m.engines[0].rpm)[0];
    const std::size_t engines_at = piston_rpm - 3;
    const std::size_t piston_flags = piston_rpm - 2;
    const std::size_t turbine_rpm = f64_at(good, m.engines[1].rpm)[0];
    const std::size_t tank_at = f64_at(good, m.tank_lbs[0])[0];
    // Her levers after the two tanks: the stick's aileron first.
    const std::size_t levers_at = tank_at + 2 * 8;
    const auto put_u16 = [](std::vector<std::uint8_t>& b, std::size_t at, std::uint16_t v) {
        b[at] = static_cast<std::uint8_t>(v & 0xFF);
        b[at + 1] = static_cast<std::uint8_t>(v >> 8);
    };
    const auto put_f64 = [](std::vector<std::uint8_t>& b, std::size_t at, double v) {
        std::uint64_t bits = 0;
        std::memcpy(&bits, &v, sizeof bits);
        for (std::size_t i = 0; i < 8; ++i) b[at + i] = static_cast<std::uint8_t>(bits >> (8 * i));
    };
    const auto later = glideslope::net::write_given_state(given_example(4, 160, 12));
    std::vector<std::pair<std::string, std::vector<std::uint8_t>>> crafted;
    const auto craft = [&](const std::string& what, auto&& change) {
        std::vector<std::uint8_t> b = good;
        change(b);
        crafted.emplace_back(what, std::move(b));
    };
    craft("a part number not below the count", [&](auto& b) { b[part_at] = 1; });
    craft("more than 16 parts", [&](auto& b) { b[parts_at] = 17; });
    craft("none to say with a count after it", [&](auto& b) { b[parts_at] = 0; });
    craft("more than 1024 values", [&](auto& b) { put_u16(b, controls_at, 1025); });
    craft("a run past the count", [&](auto& b) { put_u16(b, controls_at, 4); });
    craft("a first part whose run does not begin at 0", [&](auto& b) {
        put_u16(b, controls_at, 6);
        put_u16(b, first_at, 1);
    });
    {
        std::vector<std::uint8_t> b = (*later)[1];
        put_u16(b, first_at, 0);
        crafted.emplace_back("a later part whose run begins at 0", std::move(b));
    }
    craft("more than 8 engines", [&](auto& b) { b[engines_at] = 9; });
    craft("more than 32 tanks", [&](auto& b) { b[tank_at - 1] = 33; });
    craft("a flag past 08", [&](auto& b) { b[piston_flags] |= 0x10; });
    craft("a phase without its flag", [&](auto& b) { b[piston_rpm - 1] = 1; });
    craft("a phase past 06", [&](auto& b) { b[turbine_rpm - 1] = 7; });
    craft("a value after an unset flag not 0", [&](auto& b) { b[piston_rpm + 8] = 1; });
    craft("a tank below nought", [&](auto& b) { put_f64(b, tank_at, -0.5); });
    craft("an own motion the state update refuses", [&](auto& b) { b[motion_flag_at] = 1; });
    craft("a NaN", [&](auto& b) { put_f64(b, 2, std::numeric_limits<double>::quiet_NaN()); });
    craft("levers the state update refuses", [&](auto& b) { put_u16(b, levers_at, 0x8000); });
    for (const auto& [what, bytes] : crafted) {
        GivenPart got;
        check(!glideslope::net::read(all_of(bytes), got), what + " is refused");
    }
    // **Her levers' "fixed" value, in each of their fourteen slots**: refused
    // in the eleven that are controls - the stick, rudder, throttle and flaps,
    // the three trims, the mixture and propeller, and where her flaps are -
    // and read in the three where it means something: her gear fixed, no
    // speedbrakes, no held trim (WATCH's layout, net::read_levers). **And in
    // the three after them** (since protocol 36), her brakes and selector
    // held: controls, refused.
    {
        constexpr std::size_t slots = 17;
        const std::size_t means[] = {5, 6, 10};
        std::size_t refused = 0;
        std::size_t read_as_meant = 0;
        for (std::size_t slot = 0; slot < slots; ++slot) {
            std::vector<std::uint8_t> b = good;
            put_u16(b, levers_at + 2 * slot, 0x8000);
            GivenPart got;
            const bool read = glideslope::net::read(all_of(b), got);
            if (std::find(std::begin(means), std::end(means), slot) != std::end(means)) {
                check(read, "\"fixed\" in her levers' slot " + std::to_string(slot) +
                                " is read, as what it means there");
                read_as_meant += read ? 1 : 0;
            } else {
                check(!read, "\"fixed\" in her levers' slot " + std::to_string(slot) +
                                 " is refused");
                refused += read ? 0 : 1;
            }
        }
        std::printf("  her levers' fixed value: refused in %zu slots, read in %zu, of %zu\n",
                    refused, read_as_meant, slots);
        check(refused == 14 && read_as_meant == 3,
              "every slot of her levers, brakes and selector was tried: " +
                  std::to_string(refused) + " refused and " + std::to_string(read_as_meant) +
                  " read, of 17");
    }
    // The document's list, counted.
    std::ifstream in(std::filesystem::path(GLIDESLOPE_TEST_PROJECT_DIR) / "docs" / "TRANSPORT.md");
    const std::string text{std::istreambuf_iterator<char>(in), {}};
    const std::size_t from = text.find("### `GIVEN_STATE`");
    const std::size_t list = text.find("A reader refuses, besides", from);
    check(from != std::string::npos && list != std::string::npos, "the document lists them");
    std::size_t listed = 0;
    for (std::size_t at = text.find('\n', list); at != std::string::npos && at + 1 < text.size();
         at = text.find('\n', at + 1)) {
        if (text.compare(at + 1, 2, "- ") == 0) {
            ++listed;
        } else if (listed > 0) {
            break;
        }
    }
    std::printf("  %zu refusals listed, %zu crafted\n", listed, crafted.size());
    check(listed == crafted.size() && listed == 17,
          "every refusal listed was crafted: " + std::to_string(crafted.size()) + " of " +
              std::to_string(listed));
}

// **None to say is read, and taken whole** (`GIVEN_STATE` of no parts):
// read as none for her aircraft and step, heard by net::Told as her given
// state, once; and a none with anything after its header refused.
GLIDESLOPE_TEST(a_given_state_of_none_to_say_is_heard_as_none) {
    const std::vector<std::uint8_t> none = glideslope::net::write_given_none(3, 12.5);
    glideslope::net::GivenPart got;
    check(glideslope::net::read(all_of(none), got) && got.state.none &&
              got.state.aircraft == 3 && got.state.simulation_time_s == 12.5,
          "none is read as none, for her aircraft and step");
    glideslope::net::Told told;
    check(told.hear(all_of(none)) == glideslope::net::Told::Heard::given_state &&
              told.given_states_heard() == 1 && told.given_state()->none,
          "heard as her given state, none");
    std::vector<std::uint8_t> longer = none;
    longer.push_back(0);
    check(!glideslope::net::read(all_of(longer), got), "anything after it is refused");
    glideslope::net::GivenState as_none = given_example(1, 1, 1);
    as_none.none = true;
    check(!glideslope::net::write_given_state(as_none), "none is not written as parts");
}

// **A lever that is not a number is refused by the writer**, in a state
// update's watched controls (`WATCH`'s) and a given state's alike: quantising
// one is undefined (`std::lround` of a NaN). Every lever - the fourteen 16-bit
// slots, the gear, speedbrake and held trim set so that they are written -
// against a NaN and both infinities: 42 cases each, counted. The same levers
// as numbers are written by both.
GLIDESLOPE_TEST(a_lever_that_is_not_a_number_is_refused_by_the_writer_in_a_watch_and_a_given_state) {
    using glideslope::net::Watched;
    const glideslope::net::GivenState given = given_example(1, 1, 1);
    StatePacket packet = a_packet(2);
    packet.watched = given.levers;
    check(glideslope::net::write_state(packet).has_value(), "the levers as numbers are written");
    check(glideslope::net::write_given_state(given).has_value(),
          "her given state with them as numbers is written");
    const std::size_t levers = 14;
    const auto set = [](Watched& c, std::size_t lever, double v) {
        switch (lever) {
        case 0: c.aileron = v; break;
        case 1: c.elevator = v; break;
        case 2: c.rudder = v; break;
        case 3: c.throttle = v; break;
        case 4: c.flaps = v; break;
        case 5: c.gear = v; break;
        case 6: c.speedbrake = v; break;
        case 7: c.pitch_trim = v; break;
        case 8: c.roll_trim = v; break;
        case 9: c.yaw_trim = v; break;
        case 10: c.held_trim = v; break;
        case 11: c.mixture = v; break;
        case 12: c.propeller = v; break;
        case 13: c.flaps_at = v; break;
        default: check(false, "a lever that is not one of the fourteen"); break;
        }
    };
    std::size_t walked = 0;
    const double up = std::numeric_limits<double>::infinity();
    for (const double bad : {std::numeric_limits<double>::quiet_NaN(), up, -up}) {
        for (std::size_t lever = 0; lever < levers; ++lever) {
            StatePacket s = packet;
            set(*s.watched, lever, bad);
            check(!glideslope::net::write_state(s).has_value(),
                  "a state update with lever " + std::to_string(lever) + " " +
                      std::to_string(bad) + " is not written");
            glideslope::net::GivenState g = given;
            set(g.levers, lever, bad);
            check(!glideslope::net::write_given_state(g).has_value(),
                  "a given state with lever " + std::to_string(lever) + " " +
                      std::to_string(bad) + " is not written");
            ++walked;
        }
    }
    check(walked == 3 * levers,
          "every lever walked: " + std::to_string(walked) + " of " + std::to_string(3 * levers));
    std::printf("a lever not a number: %zu of %zu cases refused by both writers\n", walked,
                3 * levers);
}
