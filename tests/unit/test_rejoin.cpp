#include "harness.hpp"

#include "net/handshake.hpp"
#include "net/inside.hpp"
#include "net/keys.hpp"
#include "net/protocol.hpp"
#include "net/rejoin.hpp"
#include "net/sealing.hpp"
#include "platform/socket.hpp"

#include <algorithm>
#include <chrono>
#include <thread>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

using glideslope::net::Rejoin;
using glideslope::test::check;

namespace {

std::span<const std::uint8_t> all_of(const std::vector<std::uint8_t>& v) {
    return std::span<const std::uint8_t>(v.data(), v.size());
}

// A whole `SEALED` datagram of `plain`, as the server sends one.
std::vector<std::uint8_t> sealed(glideslope::net::Sealer& sealer,
                                 const std::vector<std::uint8_t>& plain) {
    glideslope::net::Writer w = glideslope::net::begin(glideslope::net::Type::sealed);
    w.bytes(sealer.seal(all_of(plain)));
    return w.take();
}

} // namespace

// **A client joining again goes back to its old session only on that
// session's answer to a knock of this attempt's own.** An update the server
// sealed before it let the session go opens under the old keys as well as a
// live one, and going back on it went back to a dead session while the
// server admitted the new initiation: a ghost holding a slot and an aircraft
// for its timeout. So: an update, a `PONG` to some other knock, and garbage
// are each heard as nothing; the `PONG` carrying the token the knock sent
// under the old keys is the old session answering; and the server's answer
// to the initiation is a new session. Every arm of `Rejoin::hear` but the
// two refusals, which session_over_a_socket's tests reach.
GLIDESLOPE_TEST(joining_again_goes_back_only_on_the_old_sessions_answer_to_its_own_knock) {
    const glideslope::net::KeyPair server_key = glideslope::net::mint_key_pair();
    const glideslope::net::KeyPair client_key = glideslope::net::mint_key_pair();
    // The old session: one key each way.
    glideslope::net::TrafficKey down, up;
    down.bytes.fill(7);
    up.bytes.fill(9);
    glideslope::net::Sealer server_sealing(down);
    glideslope::net::Unsealer server_opening(up);
    glideslope::net::Sealer old_sealing(up);
    glideslope::net::Unsealer old_opening(down);
    // Ahead of the client, as a server's numbering is when it lets go.
    for (int i = 0; i < 5; ++i) {
        (void)server_sealing.seal(all_of(std::vector<std::uint8_t>{0}));
    }
    const auto server = glideslope::platform::address_of("192.0.2.1:9");
    check(server.has_value(), "an address for the server");

    Rejoin rejoin(client_key, server_key.publik, old_sealing, old_opening);
    const auto first = rejoin.due(0.0);
    check(first.size() == 2, "the first call sends the initiation and a knock");
    check(rejoin.due(0.1).empty(), "nothing again before a quarter of a second");
    const auto second = rejoin.due(0.25);
    check(second.size() == 2, "both again after a quarter of a second");
    // **The same Noise message, numbered one more** (net::number_copy): the
    // server says which copy it heard first.
    const auto copy_0 = glideslope::net::read_initiation_copy(
        all_of(first[0]).subspan(glideslope::net::envelope_size));
    const auto copy_1 = glideslope::net::read_initiation_copy(
        all_of(second[0]).subspan(glideslope::net::envelope_size));
    check(copy_0 && copy_1 && copy_0->copy == 0 && copy_1->copy == 1 &&
              std::equal(copy_0->noise.begin(), copy_0->noise.end(), copy_1->noise.begin(),
                         copy_1->noise.end()),
          "a resent copy is the same Noise message, numbered one more");
    check(first[0] == rejoin.initiation(), "the initiation is the one it began with");

    // The knock opens under the old session as a `PING` carrying its token.
    const auto knocked = server_opening.open(all_of(first[1]).subspan(glideslope::net::envelope_size));
    check(knocked.has_value(), "the knock is sealed under the old session");
    const auto token = glideslope::net::knock_token(glideslope::net::Inside::ping, all_of(*knocked));
    check(token == rejoin.token(), "the knock carries this attempt's token");

    // An update held from before the let-go: opens, and is not the answer.
    const std::vector<std::uint8_t> update{static_cast<std::uint8_t>(0x10), 1, 2, 3, 4};
    check(rejoin.hear(*server, *server, all_of(sealed(server_sealing, update))) ==
              Rejoin::Heard::nothing,
          "an update under the old session is not a reason to go back");
    const std::vector<std::uint8_t> other_pong =
        glideslope::net::knock(glideslope::net::Inside::pong, rejoin.token() + 1);
    check(rejoin.hear(*server, *server, all_of(sealed(server_sealing, other_pong))) ==
              Rejoin::Heard::nothing,
          "a PONG to another knock is not a reason to go back");
    check(rejoin.stale() == 2, "both were counted as opened and not gone back for");
    const std::vector<std::uint8_t> garbage(40, 0);
    check(rejoin.hear(*server, *server, all_of(garbage)) == Rejoin::Heard::nothing,
          "what opens under nothing is nothing");

    // The old session's own answer: back to it.
    const std::vector<std::uint8_t> pong =
        glideslope::net::knock(glideslope::net::Inside::pong, rejoin.token());
    check(rejoin.hear(*server, *server, all_of(sealed(server_sealing, pong))) ==
              Rejoin::Heard::old_session_answers,
          "the PONG to this attempt's knock is the old session answering");

    // Another attempt, answered by a server that let the old session go.
    Rejoin again(client_key, server_key.publik, old_sealing, old_opening);
    check(again.token() != rejoin.token(), "each attempt knocks with a token of its own");
    const auto sent = again.due(0.0);
    glideslope::net::Responder responder(server_key);
    const auto copy =
        glideslope::net::read_initiation_copy(all_of(sent[0]).subspan(glideslope::net::envelope_size));
    check(copy && copy->copy == 0, "the first copy sent is numbered 0");
    const auto answer = responder.answer(copy->noise, all_of(glideslope::net::write_copy_heard(0)));
    check(answer.has_value(), "the server answers the new initiation");
    glideslope::net::Writer w = glideslope::net::begin(glideslope::net::Type::handshake_response);
    w.bytes(answer->message);
    check(again.hear(*server, *server, all_of(w.take())) == Rejoin::Heard::joined,
          "the answer to the initiation is a new session");
    check(again.keys().receiving == answer->session.sending,
          "the new session's keys are the server's");
}

// **A session joined again keeps when the copy of its initiation the server
// heard first was sent** (net::Rejoin::initiated_at), by the number the
// server's answer says, as a first session does: the server counts the
// steps it holds her on from hearing it, and a client that counted a
// rejoined F-35B's from its new stay's start began a round trip and more
// behind (docs/status/
// 2026-12-17-the-command-line-client-counts-its-joins-from-the-asking-answered.md).
// The space: three copies sent, each heard first - and a number past any
// sent, taken as the newest's. Each copy's sending is bracketed by the clock
// read either side of it, the brackets apart.
GLIDESLOPE_TEST(a_session_joined_again_keeps_when_the_copy_the_server_heard_first_was_sent) {
    using clock = std::chrono::steady_clock;
    const glideslope::net::KeyPair server_key = glideslope::net::mint_key_pair();
    const glideslope::net::KeyPair client_key = glideslope::net::mint_key_pair();
    glideslope::net::TrafficKey down, up;
    down.bytes.fill(7);
    up.bytes.fill(9);
    glideslope::net::Sealer old_sealing(up);
    glideslope::net::Unsealer old_opening(down);
    const auto server = glideslope::platform::address_of("192.0.2.1:9");
    check(server.has_value(), "an address for the server");
    const std::vector<std::uint16_t> heards{0, 1, 2, 7};
    std::size_t walked = 0;
    for (const std::uint16_t heard : heards) {
        Rejoin rejoin(client_key, server_key.publik, old_sealing, old_opening);
        std::vector<std::pair<clock::time_point, clock::time_point>> sent_within;
        std::vector<std::vector<std::uint8_t>> copies;
        for (int copy = 0; copy < 3; ++copy) {
            const clock::time_point before = clock::now();
            const auto due = rejoin.due(0.25 * copy);
            const clock::time_point after = clock::now();
            check(due.size() == 2, "a copy and a knock each quarter of a second");
            copies.push_back(due[0]);
            sent_within.emplace_back(before, after);
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
        }
        const std::size_t expected = std::min<std::size_t>(heard, 2);
        glideslope::net::Responder responder(server_key);
        const auto read = glideslope::net::read_initiation_copy(
            all_of(copies[expected]).subspan(glideslope::net::envelope_size));
        check(read.has_value() && read->copy == expected, "each copy numbered as sent");
        const auto answer = responder.answer(read->noise, all_of(glideslope::net::write_copy_heard(heard)));
        check(answer.has_value(), "the server answers");
        glideslope::net::Writer w = glideslope::net::begin(glideslope::net::Type::handshake_response);
        w.bytes(answer->message);
        check(rejoin.hear(*server, *server, all_of(w.take())) == Rejoin::Heard::joined,
              "the answer is a new session");
        check(rejoin.copy_heard() == expected,
              "copy " + std::to_string(expected) + " taken as heard for " + std::to_string(heard) +
                  ", not " + std::to_string(rejoin.copy_heard()));
        for (std::size_t c = 0; c < sent_within.size(); ++c) {
            const bool within = rejoin.initiated_at() >= sent_within[c].first &&
                                rejoin.initiated_at() <= sent_within[c].second;
            check(within == (c == expected),
                  "heard " + std::to_string(heard) + ": the time kept is copy " +
                      std::to_string(expected) + "'s sending, and not copy " + std::to_string(c) +
                      "'s");
        }
        ++walked;
    }
    check(walked == heards.size(), "every copy heard, and one past them: " +
                                       std::to_string(walked) + " of " +
                                       std::to_string(heards.size()));
}

// **A refusal is believed only of a session gone quiet, only from the server,
// and only for "no session here"** (net::lets_go), and a knock is a sealed
// `PING` carrying its token (net::sealed_knock): the two rules both clients
// keep, from this one piece. The space: the one believed, and the six that
// differ from it by one thing - a tenth of a second too soon, another
// address, `SERVER_FULL`, `DROPPED`, a datagram that is not a refusal, and a
// refusal a byte too long.
GLIDESLOPE_TEST(a_refusal_lets_a_session_go_only_from_the_server_for_no_session_after_three_quiet_seconds) {
    const auto server = glideslope::platform::address_of("192.0.2.1:9");
    const auto other = glideslope::platform::address_of("192.0.2.2:9");
    check(server.has_value() && other.has_value(), "addresses for the server and another");
    const auto refusal = [](glideslope::net::Refusal why) {
        glideslope::net::Writer w = glideslope::net::begin(glideslope::net::Type::refusal);
        w.u8(static_cast<std::uint8_t>(why));
        return w.take();
    };
    const std::vector<std::uint8_t> no_session = refusal(glideslope::net::Refusal::bad_handshake);
    check(glideslope::net::lets_go(*server, *server, all_of(no_session), 3.0),
          "the server's BAD_HANDSHAKE after three quiet seconds lets the session go");
    std::vector<std::uint8_t> longer = no_session;
    longer.push_back(0);
    const std::vector<std::uint8_t> full = refusal(glideslope::net::Refusal::server_full);
    const std::vector<std::uint8_t> dropped = refusal(glideslope::net::Refusal::dropped);
    const std::vector<std::uint8_t> sealed_one(40, 0);
    const std::vector<std::pair<std::string, bool>> not_believed{
        {"after 2.9 quiet seconds", glideslope::net::lets_go(*server, *server, all_of(no_session), 2.9)},
        {"from another address", glideslope::net::lets_go(*server, *other, all_of(no_session), 9.0)},
        {"for SERVER_FULL", glideslope::net::lets_go(*server, *server, all_of(full), 9.0)},
        {"for DROPPED", glideslope::net::lets_go(*server, *server, all_of(dropped), 9.0)},
        {"in a datagram that is none", glideslope::net::lets_go(*server, *server, all_of(sealed_one), 9.0)},
        {"a byte too long", glideslope::net::lets_go(*server, *server, all_of(longer), 9.0)},
    };
    std::size_t walked = 0;
    for (const auto& [what, believed] : not_believed) {
        check(!believed, "a refusal is not believed " + what);
        ++walked;
    }
    check(walked == 6 && not_believed.size() == 6, "all six were tried");

    glideslope::net::TrafficKey key;
    key.bytes.fill(3);
    glideslope::net::Sealer sealing(key);
    glideslope::net::Unsealer opening(key);
    const std::vector<std::uint8_t> knock = glideslope::net::sealed_knock(sealing, 42);
    const auto opened = opening.open(all_of(knock).subspan(glideslope::net::envelope_size));
    check(opened.has_value(), "a knock opens under the session it was sealed for");
    check(opened && glideslope::net::knock_token(glideslope::net::Inside::ping, all_of(*opened)) ==
                        std::optional<std::uint64_t>(42),
          "and is a PING carrying its token");
}
