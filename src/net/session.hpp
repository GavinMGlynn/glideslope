#pragma once

// **A client's session with a server**: the handshake, the keys, and what
// arrives afterwards.
//
// This is the client half of the transport, in one place so that both
// frontends use the same one. It was written inside `glideslope_cli` first,
// which meant the client with the window could not connect to anything at
// all; a session belongs to the network, not to one program's `main`. And
// then `glideslope_cli connect` kept a copy of its own beside this one, and a
// bug was found in one and not the other: **both clients now join, read, stall
// and say goodbye through this one** - the window client by `poll()` and
// `take_states()`, the command-line client by `read_one()`, `tend()` and
// `take_arrived()`, which hand it what arrived one datagram at a time and in
// the order it came, as its measurements need.
//
// **It owns its socket and nothing else.** It does not step an aircraft, does
// not draw and does not sleep: `poll()` is called as often as the caller
// likes and does what has arrived since the last one.
//
// **A handshake over UDP has to expect its first datagram to be lost**, and a
// server that is not listening yet answers nothing at all, so `connect()`
// resends the same initiation until it is answered or it gives up. The same
// initiation each time - `Noise_IK` makes one, and a second would be a second
// handshake, which a server treats as a duplicate.
//
// **A session the server has let go is joined again**, by itself, on the
// rules `glideslope_cli connect` keeps (docs/TRANSPORT.md): knocked on from
// this end when nothing has opened for a second; a `BAD_HANDSHAKE` believed
// only from the server's address after `quiet_before_believing_s` of
// nothing; then a fresh initiation with the same static key, the old
// session's keys kept to go back to if anything opens under them. The
// operator's drop - the server's sealed `LEAVING`, or `DROPPED` - ends it,
// and so does `SERVER_FULL`: `standing()` says which, and nothing more is
// sent.

#include "net/handshake.hpp"
#include "net/keys.hpp"
#include "net/messages.hpp"
#include "net/rejoin.hpp"
#include "net/reliable.hpp"
#include "net/sealing.hpp"
#include "net/state.hpp"
#include "net/told.hpp"
#include "platform/socket.hpp"

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace glideslope::net {

class ClientSession {
public:
    // **How a handshake came to no session** (`join`): no socket could be
    // opened, the initiation could not be sent, the caller's
    // `before_sending` said not to, the server refused (and why is said),
    // its answer did not open, or nothing answered in time.
    enum class NotJoined { no_socket, cannot_send, held_back, refused, did_not_open, no_answer };

    // **What a handshake asks**: the initiation's payload
    // (net::write_joining - the layout, then the aeroplane), how long to
    // wait for an answer and how often to send the initiation again.
    struct Asking {
        std::vector<std::uint8_t> payload;
        double give_up_after_s = 5.0;
        double resend_every_s = 0.25;
        // **A test flag's work** (`glideslope_cli connect
        // --first-from-elsewhere`): told the initiation before it is first
        // sent, as a replayer who saw it would; false, and none is.
        std::function<bool(std::span<const std::uint8_t>)> before_sending;
    };

    // **The handshake** with the server at `server`, whose key is `theirs`,
    // as `mine`: the one both clients make. `why`, given, says how it came
    // to nothing, and `refused` why the server refused.
    static std::optional<ClientSession> join(const platform::Address& server,
                                             const PublicKey& theirs, const KeyPair& mine,
                                             const Asking& asking, NotJoined* why = nullptr,
                                             std::optional<Refusal>* refused = nullptr);

    // **Completes a handshake with the server at `where`.** Nothing if the
    // address is not one, the key is not one, no socket can be opened, the
    // server refuses, or nothing answers within `give_up_after_s`.
    //
    // `layout` is the fingerprint of the controls this client sends
    // (`sim::control_layout`), said first in the initiation and every one
    // joining again (net::write_joining); the network does not know what it
    // means, and a server whose own is another refuses `WRONG_LAYOUT`.
    //
    // `resend_every_s` is how often the initiation goes out again while
    // nothing has come back.
    //
    // `aircraft` is the aeroplane asked for, by its catalogue id, in the
    // initiation (net::write_asked_aircraft) and every one joining again;
    // empty, the server's plan's. And `loading`, the loading asked for with
    // it, by its name in her figures file (net::AskedAircraft); empty, her
    // model's own. `refused`, given, is told the server's reason when it
    // refuses - `WRONG_LAYOUT` for a client of another control layout
    // (net::write_joining) - so that a client can say it by name.
    static std::optional<ClientSession> connect(const std::string& where,
                                                const std::string& key_hex,
                                                std::uint32_t layout,
                                                double give_up_after_s = 5.0,
                                                double resend_every_s = 0.25,
                                                const std::string& aircraft = "",
                                                const std::string& loading = "",
                                                const std::string& secret_hex = "",
                                                std::optional<Refusal>* refused = nullptr);

    // Read whatever has arrived: answer the server's knocking, and take in
    // any state update. `now_s` is the client's own clock, in seconds.
    // Knocks when the session has gone quiet, and, let go, joins again.
    // `read_one()` until the socket is dry, then `tend()`; joining again,
    // the rejoin's own.
    void poll(double now_s);

    // **One datagram read and dealt with**, at most: true if there was one.
    // Answers a knock, takes in an update or what must arrive, and believes
    // a refusal or the server's goodbye (`standing()` then says so). Only
    // joined; joining again is `poll()`'s.
    bool read_one(double now_s);
    // **What is due to be sent**, joined: the knocks of a session gone quiet
    // or not yet heard, the acknowledgements owed and what must arrive
    // again; stalled, only a knock a second once the server's have stopped.
    void tend(double now_s);

    // **What arrived, in the order it came**, for a caller that reads one
    // datagram at a time (`keep_in_order()`): each state update, each
    // message that must arrive as it is delivered, and each `PONG`'s token.
    // Kept in order, a state update is here and not in `take_states()`, and
    // a message is here and not in `told()`, `take_air()`, `take_refusals()`,
    // `take_learnt_refusals()` or `take_instructions()`: the caller hears
    // them itself. `roster()` and `last_swap()` are still kept.
    struct Arrived {
        enum class What { state, message, pong };
        What what = What::state;
        StatePacket state;
        std::vector<std::uint8_t> message;
        std::uint64_t token = 0;
    };
    void keep_in_order() { in_order_ = true; }
    std::vector<Arrived> take_arrived() {
        std::vector<Arrived> out;
        out.swap(arrived_);
        return out;
    }
    // **A session about to leave believes no refusal**: it has no use for
    // another, and joining again only to leave would leave a session on the
    // server until its timeout.
    void leaving_soon() { leaving_soon_ = true; }
    // How many messages that must arrive are not yet acknowledged.
    std::size_t messages_in_flight() const { return reliable_.in_flight(); }

    // **How the session stands.** `joined` is in one (the first, or one
    // joined again); `joining_again` has been let go and is asking for a new
    // one; the rest are ends, and nothing is sent after them: `dropped` - the
    // server's `LEAVING`, which is its operator's drop or a newer session for
    // this key taking over, or `DROPPED` when joining again, `refused` (`SERVER_FULL`, or `WRONG_LAYOUT` from a server started again on another build), `gave_up` (a minute unanswered).
    enum class Standing { joined, joining_again, dropped, refused, gave_up };
    Standing standing() const { return standing_; }
    // **Why it was refused**, when it stands `refused`: `SERVER_FULL`, or
    // `WRONG_LAYOUT` from a server started again on another build - for a
    // client to say by name.
    std::optional<Refusal> refused_by() const { return refused_by_; }
    // How many times the server has let it go, and it has joined again; how
    // long nothing had opened when the last refusal was believed; how many
    // times it went back to the old session, which was not gone after all.
    int let_go() const { return let_go_; }
    int joined_again() const { return joined_again_; }
    double quiet_when_let_go_s() const { return quiet_when_let_go_s_; }
    int went_back() const { return went_back_; }
    // How many datagrams opened under the old session while joining again
    // that were not its answer to a knock - held from before it was let go,
    // and not gone back for (net::Rejoin).
    int stale_while_joining_again() const { return stale_; }

    // **How long a session may go without anything opening under it before
    // a refusal is believed** (net::lets_go, the rule both clients keep).
    static constexpr double quiet_before_believing_s = net::quiet_before_believing_s;
    static constexpr double knock_after_quiet_s = 1.0;
    // Initiations again every quarter of a second, for a minute at most.
    static constexpr double join_again_every_s = Rejoin::every_s;
    static constexpr double give_up_joining_again_s = 60.0;

    // **A test flag's work** (`glideslope --stall-after`): from now, as a
    // process stopped or a laptop shut, it sends nothing and answers
    // nothing, and what arrives is read and thrown away, until nothing has
    // come for three seconds - the server's knocks have stopped. Then it
    // knocks once a second; the server's refusal is the let-go, believed as
    // any other, and anything else heard stalls it again.
    void stall_until_let_go() { stalling_ = true; stall_heard_s_.reset(); }
    bool stalling() const { return stalling_; }

    // The server's key, which is who this session is with.
    const PublicKey& theirs() const { return theirs_; }
    // How many of the server's knocks have been answered, and how many state
    // updates have arrived. What a client shows to say it is connected.
    int answered() const { return answered_; }
    int heard() const { return heard_; }

    // Where every aircraft was in the newest state update, and which of them
    // is this client's own - `no_aircraft` until the server says.
    const std::vector<AircraftState>& aircraft() const { return aircraft_; }
    // **Every state update since the last time this was asked**, oldest
    // first - at most `most_states_kept` of them, which is a few seconds; the
    // newest, when more came.
    std::vector<StatePacket> take_states();
    static constexpr std::size_t most_states_kept = 128;
    // **What each aircraft is**, by its number, as the server's `AIRCRAFT`
    // messages said. An aircraft said to be somewhere before it has been
    // introduced is not in here yet.
    const std::map<std::uint8_t, AircraftDefinition>& roster() const { return roster_; }
    // **How many `AIRCRAFT` messages have named each number**, in this
    // session: one more for each time the server loaded her again, though
    // the definition be the same (TRANSPORT.md, `AIRCRAFT`).
    std::uint32_t introductions(std::uint8_t aircraft) const {
        const auto found = introductions_.find(aircraft);
        return found == introductions_.end() ? 0 : found->second;
    }
    // **Who the last `CONTROLLER_SWAP` for an aircraft handed it to**, by its
    // number, or `nobody` if none has been heard: what says the learnt
    // landing has it, which a state update gives only as the AI.
    Controller last_swap(std::uint8_t aircraft) const {
        const auto it = swaps_.find(aircraft);
        return it == swaps_.end() ? Controller::nobody : it->second;
    }
    // **What the server has said the session is** (net::Told): the ground
    // it collides on, the session, the lobby and the weather it flies. A
    // session joined again is told afresh.
    const Told& told() const { return told_; }
    // **Everything the server has said of its air since last asked**, in
    // the order said (net::AirSaid): each whole weather and each slot's
    // runways. A client makes its air of these, one after another, and not
    // of what `told()` keeps of each slot - a client joining while the
    // stations change is told a slot's weather more than twice. A session
    // joined again starts them afresh.
    std::vector<AirSaid> take_air() {
        std::vector<AirSaid> out;
        out.swap(air_said_);
        return out;
    }
    // **The take-overs the server has refused since last asked**, by the
    // aircraft each asked for (`TAKE_OVER_REFUSED`), oldest first.
    std::vector<std::uint8_t> take_refusals() {
        std::vector<std::uint8_t> out;
        out.swap(refusals_);
        return out;
    }
    // **The learnt landings the server has refused since last asked**, and
    // why (`LEARNT_LANDING_REFUSED`), oldest first.
    std::vector<LearntLandingRefused> take_learnt_refusals() {
        std::vector<LearntLandingRefused> out;
        out.swap(learnt_refusals_);
        return out;
    }
    // **The instructions the server has given since last asked**
    // (`TRAFFIC_INSTRUCTION`), oldest first.
    std::vector<TrafficInstruction> take_instructions() {
        std::vector<TrafficInstruction> out;
        out.swap(instructions_);
        return out;
    }
    // **What the server has said of a lesson since last asked** (`LESSON`),
    // oldest first.
    std::vector<LessonTold> take_lessons() {
        std::vector<LessonTold> out;
        out.swap(lessons_);
        return out;
    }
    std::uint8_t your_aircraft() const { return mine_; }
    double simulation_time_s() const { return clock_s_; }

    // Send this client's inputs, already packed by `InputSender::packet()`.
    void send_inputs(std::span<const std::uint8_t> packet);
    // Send a message that must arrive (`net::write` of one), repeated until it
    // has. **Only in a session**: false, and nothing queued, while joining
    // again or after an end - a session joined again is a new reliable
    // stream, and a message queued for the old one would never arrive.
    // Messages the old session had not yet had acknowledged when it was let
    // go are lost with it; the caller asks again if it still wants them.
    bool send_message(std::span<const std::uint8_t> body) {
        return standing_ == Standing::joined && sealing_ && reliable_.send(body);
    }

    // **Says goodbye** (`LEAVING`, `leaving_copies` times, each sealed
    // afresh), so that the server lets the session go at once rather than
    // after its `--timeout` of silence, and ends the session here: nothing
    // is sent or read after it. A session that has already left, or never
    // began, sends nothing.
    void leave();
    // **Ends the session saying nothing** - a test flag's work
    // (`glideslope_cli connect --no-goodbye`, `--again-when-let-go`), as a
    // client that crashed would: the server's timeout lets it go.
    void end_without_goodbye() {
        sealing_.reset();
        opening_.reset();
    }
    // **A session going away says goodbye**, whatever way its owner goes -
    // the window closed, a flight finished, an error returned - so that no
    // clean exit leaves a server waiting on the silence. A crash does not
    // run this, and the server's timeout is for that.
    ~ClientSession() { leave(); }
    ClientSession(ClientSession&&) noexcept = default;
    // Not assigned over: the session assigned over would have to say
    // goodbye first, and nothing needs it.
    ClientSession& operator=(ClientSession&&) = delete;
    ClientSession(const ClientSession&) = delete;
    ClientSession& operator=(const ClientSession&) = delete;

    // Send the initiation once more, as a network that duplicates a datagram
    // would. A test flag's work; a server answers it with what it already
    // said.
    void send_the_initiation_again();

    // **A test's forger's tools** (`glideslope_cli connect --forge-leaving`):
    // a whole `SEALED` datagram of `plaintext` under this session's keys,
    // not sent; and any datagram sent from this session's address. Together
    // they make one session's goodbye arrive from another's address.
    std::vector<std::uint8_t> sealed(std::span<const std::uint8_t> plaintext);
    void send_from_here(std::span<const std::uint8_t> datagram);
    // **More of a test's tools**: the initiation the session was joined by,
    // and the server's answer to the first; the size of the sealed datagram
    // that proved the session (`prove_at_once`); where the server is; and
    // the socket, for a test that goes quiet and listens to it raw
    // (`--again-when-let-go`), polling nothing meanwhile.
    std::span<const std::uint8_t> initiation() const {
        return std::span<const std::uint8_t>(initiation_.data(), initiation_.size());
    }
    // **When the copy of its initiation the server heard first was sent**,
    // on this machine's steady clock: the server counts the steps it holds
    // a joining client's aircraft on (`steps_into_input`) from hearing it,
    // and an input sent a moment after it arrives that same moment after -
    // so a client counts the steps it owes from here, not from the answer,
    // which comes back a round trip and the server's pass later
    // (client/main.cpp; docs/status/
    // 2026-12-15-the-window-counts-the-steps-owed-at-a-join-from-its-initiation.md).
    // **Not the first copy's, unless that was heard**: the server's answer
    // says which copy it heard first (net::read_copy_heard, since version
    // 37). Counted from the first, with it lost, a client flew the 0.25 s
    // (`resend_every_s`, some 30 steps) or more until the copy heard too
    // many (docs/status/
    // 2026-12-16-the-steps-owed-at-a-join-count-from-the-copy-heard.md).
    // The session's own: joining again sends another, and this says nothing
    // of it.
    std::chrono::steady_clock::time_point initiated_at() const { return initiated_; }
    // When the first copy was sent, and the number of the copy heard first:
    // 0 when the first was heard.
    std::chrono::steady_clock::time_point first_initiated_at() const {
        return first_initiated_;
    }
    std::size_t copy_heard() const { return copy_heard_; }
    // **And when the copy of the newest session joined again's initiation
    // the server heard first was sent** (net::Rejoin::initiated_at), and
    // its number: nothing until one is. A client counts the steps owed at
    // that join from here, as at its first from `initiated_at()`; counted
    // from its stay's start, a rejoined F-35B's prediction began a round
    // trip and more behind (docs/status/
    // 2026-12-17-the-command-line-client-counts-its-joins-from-the-asking-answered.md).
    std::optional<std::chrono::steady_clock::time_point> joined_again_initiated_at() const {
        return joined_again_initiated_;
    }
    std::size_t joined_again_copy_heard() const { return joined_again_copy_heard_; }
    std::span<const std::uint8_t> first_answer() const {
        return std::span<const std::uint8_t>(answer_.data(), answer_.size());
    }
    std::size_t proof_size() const { return proof_size_; }
    const platform::Address& server() const { return server_; }
    platform::UdpSocket& socket_for_a_test() { return *socket_; }

private:
    ClientSession() = default;

    std::unique_ptr<platform::UdpSocket> socket_;
    platform::Address server_;
    PublicKey theirs_;
    // This end's static key, which a session joined again is under too, and
    // the initiation's payload, which it asks with too.
    KeyPair mine_key_;
    std::vector<std::uint8_t> asked_;
    Standing standing_ = Standing::joined;
    std::optional<Refusal> refused_by_;
    // By this end's clock: when anything last opened, and it last knocked.
    std::optional<double> last_opened_s_;
    double knocked_s_ = -1.0e9;
    std::uint64_t knock_token_ = 0; // counted up from 1
    int let_go_ = 0;
    int joined_again_ = 0;
    int went_back_ = 0;
    double quiet_when_let_go_s_ = 0.0;
    // Joining again (net::Rejoin): when it began, and the old session's
    // keys, to go back to if the old session answers.
    std::unique_ptr<Rejoin> rejoin_;
    double again_began_s_ = 0.0;
    int stale_ = 0;
    std::unique_ptr<Sealer> old_sealing_;
    std::unique_ptr<Unsealer> old_opening_;
    bool stalling_ = false;
    std::optional<double> stall_heard_s_;
    std::unique_ptr<Sealer> sealing_;
    std::unique_ptr<Unsealer> opening_;
    std::vector<std::uint8_t> initiation_;
    std::chrono::steady_clock::time_point initiated_{};
    std::chrono::steady_clock::time_point first_initiated_{};
    std::size_t copy_heard_ = 0;
    std::optional<std::chrono::steady_clock::time_point> joined_again_initiated_;
    std::size_t joined_again_copy_heard_ = 0;
    std::vector<std::uint8_t> answer_;
    std::size_t proof_size_ = 0;
    bool in_order_ = false;
    bool leaving_soon_ = false;
    std::vector<Arrived> arrived_;
    std::vector<std::uint8_t> into_ = std::vector<std::uint8_t>(platform::largest_datagram);
    int answered_ = 0;
    int heard_ = 0;
    std::uint8_t mine_ = no_aircraft;
    double clock_s_ = 0.0;
    std::uint32_t applied_ = 0;
    std::vector<AircraftState> aircraft_;
    std::vector<StatePacket> fresh_;
    Reliable reliable_;
    std::map<std::uint8_t, AircraftDefinition> roster_;
    std::map<std::uint8_t, std::uint32_t> introductions_;
    std::map<std::uint8_t, Controller> swaps_;
    Told told_;
    std::vector<AirSaid> air_said_;
    std::vector<std::uint8_t> refusals_;
    std::vector<LearntLandingRefused> learnt_refusals_;
    std::vector<TrafficInstruction> instructions_;
    std::vector<LessonTold> lessons_;
    // **Until anything has opened under this session, it knocks**: a sealed
    // `PING` every `prove_every_s` from the first `poll()`. A server sends a
    // session nothing but its handshake answer until something sealed under
    // it has opened (TRANSPORT.md), so a lost first datagram would otherwise
    // leave both ends waiting on the other.
    static constexpr double prove_every_s = 0.25;
    bool opened_any_ = false;
    std::optional<double> proved_at_s_;
    std::uint64_t proving_token_ = 0;

    void read_what_arrived(double now_s);
    bool read_datagram(double now_s);
    void knock_on(std::uint64_t token);
    void prove_at_once();
    void let_go_at(double now_s);
    void keep_joining_again(double now_s);
};

} // namespace glideslope::net
