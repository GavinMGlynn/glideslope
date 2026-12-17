#pragma once

// **Joining again, as a client the server has let go**: one piece both
// clients use - `net::ClientSession` and `glideslope_cli connect` - so that
// a rule here is kept by both, rather than fixed in one and not the other.
// With it, the two rules before it: when a refusal is believed (`lets_go`),
// and what a knock is (`sealed_knock`).
//
// A fresh initiation under the same static key - a new ephemeral key, so not
// a copy of the one the server took from this address, which it drops - is
// resent until it is answered. **The old session is knocked on meanwhile**,
// under its own keys, with a token of this attempt's own: a server that still
// has it answers `PONG` with that token, and the client goes back to it - the
// refusal that ended it was forged, or a blip, and the server drops the new
// initiation from that address without a word.
//
// **Only that answer is a reason to go back.** Anything else that opens under
// the old keys may have been sealed before the server let the session go and
// held on the way: going back on it went back to a session already gone,
// while the server admitted the new initiation - a ghost session holding a
// slot and an aircraft until its timeout, and the client lost for about 13 s.
// A `PONG` carrying a token first sent after the refusal was believed was
// sealed by a server that had the session after that, which nothing held from
// before can be. What opens otherwise is counted (`stale()`) and dropped.
//
// Refusals from the server's address: `SERVER_FULL`, `DROPPED` and
// `WRONG_LAYOUT` (a server started again on another build) end it.
// `BAD_HANDSHAKE` does not - sealed datagrams sent under the old session,
// knocks among them, may still be on their way to be refused.

#include "net/handshake.hpp"
#include "net/keys.hpp"
#include "net/protocol.hpp"
#include "net/sealing.hpp"
#include "platform/socket.hpp"

#include <chrono>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace glideslope::net {

// **Whether a datagram is the server's refusal, and for what**: only from the
// server's own address, and only a refusal's shape. Anything else is nothing.
std::optional<Refusal> refusal_from(const platform::Address& server,
                                    const platform::Address& from,
                                    std::span<const std::uint8_t> datagram);

// **How long a session may go without anything opening under it before a
// refusal is believed**: the server knocks once a second and a client once a
// second after one of nothing, so three of the server's knocks and two of the
// client's own gone unanswered - a session that is not working, whatever the
// refusal says. A forged one while it works moves nothing.
inline constexpr double quiet_before_believing_s = 3.0;

// **Whether a datagram lets the session go** - the one rule both clients keep:
// the server's own `BAD_HANDSHAKE` ("no session here"), from its address, after
// `quiet_s` of nothing opening under the session (at least
// `quiet_before_believing_s`). It is sent in the clear, so anybody can forge
// one; heard while the session works, it is nothing.
bool lets_go(const platform::Address& server, const platform::Address& from,
             std::span<const std::uint8_t> datagram, double quiet_s);

// **A knock on a session**: a sealed `PING` carrying `token`, sealed under
// `sealing` - the whole datagram, envelope and all, ready to send.
std::vector<std::uint8_t> sealed_knock(Sealer& sealing, std::uint64_t token);

class Rejoin {
public:
    // The old session's keys are the caller's, and must outlive this.
    // `payload` goes in the initiation, as the first one's did: the layout
    // and the aeroplane asked for (net::write_joining).
    Rejoin(const KeyPair& mine, const PublicKey& theirs, Sealer& old_sealing,
           Unsealer& old_opening, std::span<const std::uint8_t> payload = {});

    // **What to send now**: the initiation and a knock under the old session,
    // every `every_s` from the first call. Nothing between.
    std::vector<std::vector<std::uint8_t>> due(double now_s);
    static constexpr double every_s = 0.25;

    enum class Heard { nothing, old_session_answers, joined, server_full, dropped, wrong_layout };
    // **What one datagram says.** `joined`: `keys()` are the new session's.
    Heard hear(const platform::Address& server, const platform::Address& from,
               std::span<const std::uint8_t> datagram);

    const SessionKeys& keys() const { return *keys_; }
    // The initiation, envelope and all: what the new session was begun by,
    // as its first copy; each sent after is numbered one more.
    const std::vector<std::uint8_t>& initiation() const { return initiation_; }
    // How many datagrams opened under the old session that were not its
    // answer: held from before, or sent before the knock arrived.
    int stale() const { return stale_; }
    std::uint64_t token() const { return token_; }
    // **When the copy the server heard first was sent**, joined, on this
    // machine's steady clock: its answer says which (net::read_copy_heard),
    // as a first session's does (net::ClientSession::initiated_at), and the
    // server counts the steps it holds her on from hearing it. One past any
    // sent is taken as the newest.
    std::chrono::steady_clock::time_point initiated_at() const { return initiated_; }
    std::size_t copy_heard() const { return copy_heard_; }

private:
    Initiator initiator_;
    std::vector<std::uint8_t> initiation_;
    std::uint16_t copies_ = 0; // sent so far
    Sealer& old_sealing_;
    Unsealer& old_opening_;
    std::uint64_t token_ = 0;
    std::optional<double> sent_s_;
    std::optional<SessionKeys> keys_;
    int stale_ = 0;
    // When each copy went, by its number; and the one heard first, joined.
    std::vector<std::chrono::steady_clock::time_point> copies_sent_;
    std::chrono::steady_clock::time_point initiated_{};
    std::size_t copy_heard_ = 0;
};

} // namespace glideslope::net
