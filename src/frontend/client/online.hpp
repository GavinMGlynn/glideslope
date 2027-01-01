#pragma once

// The client with the window, flown on a server.
//
// **The server owns the aircraft; this client predicts it.** It joins, waits
// to be told which aircraft is its own and what aeroplane that is (`AIRCRAFT`),
// and the flight is built there and set to the server's motion. From then on
// every frame: the stick is sent thirty times a second, rounded as the wire
// rounds it, and the flight flies exactly what was sent under the sequence it
// was sent with; every state update is read, the newest put the flight right
// (sim::Prediction), and every other aircraft is kept to be drawn 100 ms
// behind the session's clock (net::Interpolated, net::SessionClock).
//
// **It draws nothing.** It says where every other aircraft is to be drawn;
// what they look like is the caller's.

#include "flight.hpp"
#include "frontend/law_told.hpp"
#include "frontend/machine_stalls.hpp"
#include "frontend/own_words.hpp"
#include "net/budget.hpp"
#include "net/inputs.hpp"
#include "net/interpolation.hpp"
#include "net/messages.hpp"
#include "net/session.hpp"
#include "net/state.hpp"
#include "sim/aircraft.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <functional>
#include <cstdio>
#include <mutex>
#include <cstdint>
#include <map>
#include <optional>
#include <utility>
#include <string>
#include <thread>
#include <vector>

namespace glideslope::client {

// What the server gave this client: its aircraft's number, what aeroplane it
// is, and where it is.
struct Joined {
    std::uint8_t number = net::no_aircraft;
    std::string aircraft_id;
    // What the server loaded her as (`AIRCRAFT`, since protocol 14), by its
    // name in her figures file; empty, her model's own.
    std::string loading;
    sim::Motion motion;
    // The server's step the motion was true at: what a take-over flies it on
    // from (Flight::adopt).
    std::uint64_t server_steps = 0;
    // **The server's step she was first heard at as this client's own** -
    // when the server gave her, to a network's delay - which `server_steps`
    // moves on from while her levers are asked: what "seconds after joining"
    // counts from on the session's clock (glideslope's `--press-after`).
    std::uint64_t given_steps = 0;
    // Given by joining again after the server let this client go, not by a
    // take-over.
    bool again = false;
    // **The levers the server's aircraft holds**, asked for at joining
    // (`WATCH` of its own, until an update says them): a client that began
    // with its own - the flaps up - sent them with its first input, and ran
    // in the landing flap of an aircraft started on final. None if the server
    // said nothing of them in the time joining had left.
    std::optional<net::Watched> levers;
    // **Her STOVL law's whole state**, given her while a law flies her
    // (`LAW_STATE`): the motion above is its, and her prediction is begun on
    // it (Flight::adopt). Until it has been told, she is not given.
    std::optional<net::LawState> law;
    // **Her engines and flight controls as the server had them**
    // (`GIVEN_STATE`), with their own step and motion: her prediction is
    // begun from them, not from the aircraft left's (Flight::adopt). Where a
    // person flies her she is not given until they have been told - or the
    // server has said it could not say them (`given_unsaid`).
    std::optional<net::GivenState> given;
    bool given_unsaid = false;
    // **The round trip her asking for her levers took**, on this client's
    // clock: the `WATCH` they answer, by its number (protocol 38), and only
    // one this join sent (`levers_asked_s`), and when that word was read
    // (`levers_read_s`). After the server's giving of her aircraft, however
    // long that took and whether it caught it up or let it slip, so that the
    // steps owed at her join on her levers are counted from them
    // (frontend::steps_owed_on_levers).
    double levers_asked_s = 0.0;
    double levers_read_s = 0.0;
};

// Another aircraft, where it is to be drawn now.
struct Other {
    std::uint8_t number = 0;
    std::string aircraft_id; // empty until the server has said
    world::Ecef centre;
    double heading_deg = 0.0;
    double pitch_deg = 0.0;
    double roll_deg = 0.0;
    // Its control surfaces, radians, as the updates move them, in the order
    // they carry them (net::carried_surface_properties).
    std::array<double, net::carried_surfaces> surfaces_rad{};
    // Its velocity over the Earth, north, east and down, metres a second.
    double north_mps = 0.0;
    double east_mps = 0.0;
    double down_mps = 0.0;
    // **How fast where it is drawn moves**, in the Earth-centred frame, per
    // second of this machine's clock: the interpolation's own path, not the
    // velocity an update reports, which in a turn or with jitter is not where
    // it is drawn next (net::Interpolated::path_velocity).
    std::array<double, 3> path_mps{};
    bool ai_flying = false;
    bool wrecked = false;
};

// **How the session stands**, as last read: what the frame loop says and
// stops on (net::ClientSession::standing and its counts).
struct Standing {
    net::ClientSession::Standing standing = net::ClientSession::Standing::joined;
    int let_go = 0;
    double quiet_when_let_go_s = 0.0;
    int went_back = 0;
    // Why it was refused, standing `refused` (net::ClientSession::refused_by).
    std::optional<net::Refusal> refused_by;
};

// **The session is kept whatever this thread is doing.** The frame loop
// polls it once a pass; a pass, or the building of a flight, can take longer
// than the server waits for a client that says nothing - a debug build under
// load was silent for more than five seconds just after it was given its
// aircraft, and let go. So a thread of its own polls the session whenever
// nothing else has for `kept_after_s`: the server's knocks answered, what
// must arrive acknowledged, and the updates left waiting, oldest first - the
// newest five seconds of them, which is what the session holds - to be heard
// by the frame loop when it is back, and put right from. It touches the
// session and nothing else, and the frame loop lets go of it while it puts
// the flight right (`hear`), which may fetch a DEM tile: the flight,
// and everything this class keeps of it, are the frame loop's alone
// (sim::Aircraft is single-threaded).
class Online {
public:
    // `local_s` reads this machine's clock, from both threads.
    Online(net::ClientSession session, std::function<double()> local_s);
    ~Online();
    Online(const Online&) = delete;
    Online& operator=(const Online&) = delete;
    Online(Online&&) = delete;
    Online& operator=(Online&&) = delete;

    // How long the frame loop may be away before the session is kept for it:
    // a fifth of a second, well inside the server's knock a second and any
    // timeout worth having, and longer than a pass at a playable frame rate.
    static constexpr double kept_after_s = 0.2;
    // **The longest the frame loop was away while the session was kept for
    // it, since last asked**, in seconds of this machine's clock, and how
    // many times it was kept in all: what a test of a slow build reads, to
    // know that what kept it was this.
    double longest_kept_since_asked_s();
    std::size_t times_kept() const;

    // **Waits to be given an aircraft**: until a state update carries this
    // client's own motion and the server has said what aeroplane it is, or
    // `give_up_after_s` passes. `local_s` reads this machine's clock.
    // `waiting`, if given, is called on every pass while the server has
    // given it no aircraft yet, with the newest reason it said (empty until
    // it says one): what the window shows while she waits her turn. It
    // returns false to stop waiting - the window closed - and then this
    // returns nothing.
    template <typename Clock>
    std::optional<Joined> join(double give_up_after_s, Clock local_s,
                               const std::function<bool(const std::string&)>& waiting = {});

    // **One frame, before its ticks are flown.** Sends the stick if an input
    // is due, and returns the controls to fly the ticks on: the input sent
    // before, which the server flew over the same time - the ticks are the
    // frame gone by, before the stick was read. The first input, with none
    // before it, is flown at once.
    // **And stamps the input sent** (Flight::sent) with `steps_owed`, the
    // ticks this frame owes and has not flown - those the frame loop is about
    // to fly, and any its clock has moved on since it reckoned them.
    sim::Controls fly(double local_s, const sim::Controls& stick, Flight& flight,
                      std::uint64_t steps_owed = 0);
    // **The same frame, once its ticks are flown**: the input sent this
    // frame is flown from the next tick - here, as on the server, from where
    // it was sent. Flown on the ticks before it was sent, an input sent at
    // the end of a long frame was flown here from that frame's beginning and
    // on the server a frame later: it said the clocks differ by the frame
    // more than they do, and while the difference was being learnt that put
    // the aircraft right by the way flown in the frame - 22.6 to 31.0 m on
    // CI (PROJECT_STATUS.md, 2026-10-02).
    void flown(Flight& flight);

    // **The same frame, after its ticks are flown.** Hears what `listen`
    // read, and puts `flight` right once, from the newest word on it; the older
    // ones give the clocks' difference alone. After the ticks and not
    // before: a word heard at the end of a long frame is about a moment its
    // ticks have not yet reached, and heard before them it put the
    // prediction where the server was, with nothing to replay, for the ticks
    // to fly it on past. And once: put right from every word in turn, each
    // replaying the inputs since, a long frame made the next one longer.
    // Together, 26.8 m on CI at a frame of 1.7 s, and 33 m here at frames
    // held 0.7 s (PROJECT_STATUS.md, 2026-09-30). Heard as of the time
    // `listen` read it; and if the session was joined again since, by the
    // keeper while the ticks were flown, not heard at all - it is the old
    // session's.
    void hear(Flight& flight);
    // **What has arrived by the time the frame's clock was read**, kept for
    // `hear`: read before the ticks, as they fly to that time, and heard
    // after them. Read after them, a word that came while they were flown
    // was about a moment past the last of them - in a sanitized build,
    // tens of milliseconds - and the prediction was put forward to it with
    // nothing to replay, and back again by the next (PROJECT_STATUS.md,
    // 2026-10-02).
    void listen(double local_s);

    // **Kept in the session and nothing more**, for a client the server gave
    // no aircraft: its knocking answered, what arrives read and let go.
    void idle(double local_s);

    // **Leaving the session**: goodbye said to the server, which lets this
    // client go at once. Nothing is sent or read after it. The session says
    // it by itself as it goes, if this was never called.
    void leave();

    // **The session, as it stands**: let go and joined again, or ended by
    // the server's operator (net::ClientSession::standing).
    Standing standing() const;
    // A test's stall (`--stall-after`): net::ClientSession::stall_until_let_go.
    void stall();
    // **For a test, the network's reordering built**
    // (`--late-update-after-take-over`): the last update naming the aircraft
    // given up at a take-over is heard again just after it.
    void hear_late_update_after_take_over() { late_after_take_over_ = true; }
    // For a test: **a take-over asked is sent 0.3 s late**, as one lost and
    // sent again is, no input being sent meanwhile.
    void send_take_overs_late() { take_overs_late_ = true; }
    // **For a test, the first asking for her levers ignored**
    // (`--test-spend-requests-first`): the server's whole second of requests
    // spent on nothing just before it, as glideslope_cli's
    // `--spend-requests-first` does.
    void spend_requests_first() { spend_requests_first_ = true; }
    // **For a test, her levers never said by a `WATCH` of her own**
    // (`--test-levers-unsaid`): no update's watched controls are taken for
    // her own aircraft's after a take-over or a joining again, as from a
    // server whose every answer is lost - riding along in her, or asked.
    // Her levers are then hers only as her given state says them.
    void levers_unsaid() { levers_unsaid_ = true; }
    // **For a test, her levers said only once asked `asks` times**
    // (`--test-levers-unsaid-asks N`): every update's word on them before
    // is dropped, riding along in her or asked, as from a server whose
    // first answers are lost - joining, a take-over or joining again.
    void levers_unsaid_asks(unsigned asks) { levers_unsaid_asks_ = asks; }
    // **For a test, her given state taken as none** (`--test-given-unsaid`),
    // as from a server that could not write or queue hers: her levers are
    // then known only when asked.
    void given_unsaid() { given_unsaid_ = true; }
    // **For a test, `n` updates heard in one pass once a law flying its
    // aircraft is told** (`--test-law-words-together N`), as a slow frame
    // hears them: held from the law's telling until there are as many.
    void law_words_together(std::size_t n) { law_words_together_ = n; }
    // **For a test, nothing read at joining until `s` after her levers were
    // first asked** (`--test-levers-read-late MS`), as a machine busy as it
    // joins reads them: her levers' round trip at joining is that much long.
    void levers_read_late(double s) { levers_read_late_s_ = s; }
    // **For a test, a pilot whose controls keep changing** (`--test-pilot`):
    // each input sent is frontend::test_pilot's, as glideslope_cli's are, in
    // place of the stick - so that how many steps of each input are flown
    // here and on the server matters. **Her gear the stick's**: where her
    // levers put it as she joined - her start's, as the server held her on
    // it (frontend::keep_held) - or where her person's gear key has put it;
    // or `gear`, where the test says it (`--test-pilot-gear`).
    void fly_test_pilot(std::optional<double> gear) {
        test_pilot_ = true;
        test_pilot_gear_ = gear;
    }
    // **Joined again, the newest word the old session had**, on its clock:
    // a server started again counts from nought, under it.
    std::optional<double> old_session_s() const { return old_session_s_; }

    // Every other aircraft, where it is to be drawn at `local_s`. **Called
    // once a frame**: it moves on the clock they are drawn at
    // (net::ShownClock), which never steps.
    std::vector<Other> others(double local_s);

    // **Riding along** in the aircraft numbered `number` (`WATCH`), or in
    // none with `net::no_aircraft`: told its controls from then on.
    void watch(std::uint8_t number);
    std::uint8_t watching() const { return watching_; }
    // **Taking over** the aircraft numbered `number`, an AI's: asked of the
    // server, which may refuse. When it is done, the next update gives this
    // client that aircraft as its own, and `taken_over` says which.
    // False, and nothing asked, for its own aircraft - which is not a
    // take-over, and the server would answer it with nothing - or outside a
    // session.
    bool take_over(std::uint8_t number);
    // **A take-over unanswered for too long is given up** (the caller counts
    // the simulated steps): the server answers every one it reads, but an
    // answer can be lost with a session let go, or never queued.
    void give_up_take_over() {
        const auto lock = held();
        taking_over_.reset();
    }
    // **A take-over asked for and not yet answered**: the aircraft asked
    // for, until the server has given it (`taken_over`) or refused it
    // (`TAKE_OVER_REFUSED`, `refused_take_overs`) - or the session was let
    // go, which loses the question. While one is, which aircraft is this
    // client's own is not known, and nothing asked of its own is sent.
    std::optional<std::uint8_t> taking_over() const {
        const auto lock = held();
        return taking_over_;
    }
    // The take-overs the server has refused since last asked, by the
    // aircraft each asked for.
    std::vector<std::uint8_t> refused_take_overs() {
        const auto lock = held();
        std::vector<std::uint8_t> out;
        out.swap(refused_);
        return out;
    }
    // The aircraft taken over since last asked - or given by joining again,
    // which may be under its old number - and what it is, or nothing:
    // the caller's flight becomes it (Flight::adopt, or a new Flight where it
    // is another aeroplane).
    std::optional<Joined> taken_over();
    // **Her levers asked at a swap and not yet said** (or given up on).
    bool asking_levers() const {
        const auto lock = held();
        return levers_asked_first_s_.has_value();
    }
    // **Handing its own aircraft to the AI pilot, or taking it back**
    // (`CONTROLLER_SWAP` for its own number): asked of the server, which
    // decides. Handed over, its own is no longer predicted - nothing sent
    // flies it - and is among `others`, drawn from the updates as any other
    // is; taken back, the flight is put where the next update says and
    // predicted again from there.
    void hand_over(bool to_ai);
    // Asks for its own aircraft to be handed to the learnt landing, which
    // the server does only where it has one and the aircraft is at its gate.
    void hand_to_learnt();
    // **Asks for its own aircraft to be taught a lesson** (`ASK_LESSON`), by
    // its id: the server's instructor flies it first and hands her over, or
    // the server refuses it, and says which (`lessons`).
    void ask_lesson(const std::string& id);
    // **What the server has said of its own aircraft's lesson**, each time
    // since last asked, oldest first (`LESSON`).
    std::vector<net::LessonTold> lessons();
    // **Whether the learnt landing has its own aircraft**: the AI flies it,
    // and the last swap the server announced for it was to the learnt
    // landing.
    bool own_learnt_landing();
    // **Why the server refused it the learnt landing**, each time since last
    // asked, oldest first (`LEARNT_LANDING_REFUSED`).
    std::vector<std::string> refused_learnt_landings() {
        const auto lock = held();
        std::vector<std::string> out;
        out.swap(learnt_refused_);
        return out;
    }
    // **The session's clock as last heard**: the newest update's
    // simulation time, or none before one.
    std::optional<double> newest_heard_s() const {
        const auto lock = held();
        return newest_heard_s_;
    }
    // **What the server has told it to do for other traffic**, each time
    // since last asked, oldest first (`TRAFFIC_INSTRUCTION`).
    std::vector<std::string> instructions() {
        const auto lock = held();
        std::vector<std::string> out;
        out.swap(instructions_);
        return out;
    }
    // **Its copilot's route** (`COPILOT_ROUTE`) for its own aircraft: the
    // model was asked on this machine, with the player's key; only the route
    // goes. The server checks it, and flies it with its AI - handing the
    // aircraft over first if the player was flying it - or refuses it.
    void send_route(net::CopilotRoute route);
    // Its own aircraft as the newest update had it, and that update's time
    // on the session's clock: what its copilot is told.
    const std::optional<std::pair<double, net::AircraftState>>& own_heard() const {
        return own_heard_;
    }
    // Who the server said flies it changed since last asked: the caller draws
    // a frame of the switch, and says so.
    bool switched() {
        const bool out = switched_;
        switched_ = false;
        return out;
    }
    std::uint8_t mine() const { return mine_; }
    // **What the server says its own is loaded as** (`AIRCRAFT`'s loading),
    // with the aeroplane that is, and how many times it has said so: told
    // again each time it loads her again, as a lesson does as it begins and
    // where it puts her back, and where it gives her back to a person. With
    // her tanks as it said them then (`AIRCRAFT`'s since version 24).
    // Nothing while it has none, or while one taken over or joined again is
    // still to be taken up (`taken_over`), whose `Joined` carries its own.
    struct OwnLoading {
        std::string aircraft_id;
        std::string loading;
        std::uint32_t told = 0;
        std::vector<double> tank_lbs;
    };
    std::optional<OwnLoading> own_loading() const;
    // The session's clock as of this frame, which the server's air is on.
    double session_now_s() const { return session_now_s_; }
    // **What the server last said of this client's own aircraft**: whether
    // the AI is flying it, and whether, since it was taken over, the server
    // has applied an input this client sent - which it does only if it is
    // flying it by them.
    bool own_ai_flying() const { return own_ai_flying_; }
    // The last input sent.
    std::uint32_t sequence() const { return sequence_; }
    // **The input sent last**, as sent: what the server flies the controls
    // her levers do not say on, an aircraft taken over (`Fleet::take_over`).
    const sim::Controls& last_sent() const { return sent_; }
    // Whether it was last had by taking it back from the AI (rather than
    // taking another over): what `flown_since_taken_over` counts from.
    bool taken_back() const { return taken_back_; }
    // Whether it was last had by joining again.
    bool had_by_joining_again() const { return rejoined_; }
    bool flown_since_taken_over() const {
        return taken_at_ && applied_ > *taken_at_;
    }
    // **Gone back to its old session** after a refusal it believed - forged,
    // or a blip - and whether the server has since applied an input sent
    // after it went back: the same session, flown on from here.
    bool gone_back() const { return back_at_.has_value(); }
    // The last input the server has said it applied, and the last sent
    // when it went back: what a test that fails is shown.
    std::uint32_t applied() const { return applied_; }
    std::uint32_t back_at() const { return back_at_ ? *back_at_ : 0; }
    bool flown_since_going_back() const { return back_at_ && applied_ > *back_at_; }

    // Its controls at `local_s`, 100 ms behind the clock as its position is,
    // or nothing before two updates of them either side have come.
    std::optional<net::Watched> watched_controls(double local_s) const;
    // How many updates have carried the watched aircraft's controls.
    std::size_t watched_heard() const { return watched_heard_; }

    // **Put right since last asked** by a correction small enough to hide
    // (sim::snap_beyond_m): what is shown takes it up over the next frames.
    bool corrected() {
        const bool out = corrected_;
        corrected_ = false;
        return out;
    }
    std::size_t corrections() const { return corrections_; }
    // **What it heard of its own, predicted**: how many words, over how long
    // of the server's time from the first to the last, and how many frames
    // were put right from them - one correction each, from the newest; a
    // frame whose words ended with the aircraft handed to the AI is not
    // counted. A test holds the words to the server's rate, whatever the
    // frame rate.
    std::size_t own_words_heard() const { return own_words_; }
    // **Of them, how many said its own aircraft was a wreck**: a test of
    // its prediction must fly, not sit as a wreck - whose error is nought -
    // nor be put right by the way to its start when the wreck flies again
    // from there (docs/status, 2026-11-22: 7,064 m on CI).
    std::size_t own_wrecked_words() const { return own_wrecked_words_; }
    double own_words_span_s() const {
        return own_words_ > 0 ? last_own_word_s_ - first_own_word_s_ : 0.0;
    }
    std::size_t frames_that_heard_own() const { return frames_heard_own_; }
    // **Every word read is compared** (frontend/own_words.hpp): held
    // against where it had flown by its own step - at once, or once that
    // step is flown - or named: before its clocks' difference could place
    // it, not finite, or dropped with the prediction held for, by why. And
    // the most read in one frame, which says whether a frame read several.
    // (`own_words`, below.)
    std::size_t most_own_words_in_a_frame() const {
        return std::max(most_own_in_frame_, own_in_frame_);
    }
    // How many were too large to hide, and the worst - of those not across
    // a machine's stall (`frame_took`), which are counted apart.
    std::size_t snapped() const { return snapped_; }
    double worst_correction_m() const { return worst_correction_m_; }
    // **A frame, `between_s` since the last and `own_s` of it this
    // client's**: one the machine mostly took has the corrections across it
    // counted apart (frontend::MachineStalls).
    void frame_took(double local_s, double between_s, double own_s);
    std::vector<std::string> stalls_said() const { return stalls_.said(); }
    // The same, split by whether the clocks' difference was known yet
    // (sim::Prediction::settled): a correction while it is learnt is the
    // estimate coming down, and one after is the prediction.
    double worst_learning_m() const { return worst_learning_m_; }
    double worst_known_m() const { return worst_known_m_; }

    // **The server's ground, if it is not this client's**: what it collides
    // on and what this client has, as a line to say, once the server has
    // said and they differ; empty until then, and while they agree. A client
    // on other ground leaves (REQUIREMENTS.md 6.3).
    std::string other_ground() const { return other_ground_; }
    // How many of the server's weathers its flight has flown.
    int weathers_flown() const { return weathers_flown_; }

private:
    // **The session is behind this lock**, which the frame loop holds while
    // it uses it and the keeper while it keeps it.
    std::unique_lock<std::mutex> held() const { return std::unique_lock(mutex_); }
    // Polled by the frame loop, now: the keeper counts from here.
    void poll_here(double local_s);
    void keep_while_away();
    void send_watch(std::uint8_t number);
    void heard(const net::StatePacket& state, double local_s, Flight& flight);
    void take_in_everybody(const net::StatePacket& state);
    std::optional<Joined> joined_by(const net::StatePacket& state) const;
    // **A session joined again is a new start**: nothing it said of this
    // client's own aircraft holds, and the next word of one is taken as a
    // take-over is, even under the old number.
    void noticed();

    net::ClientSession session_;
    std::function<double()> local_s_;
    mutable std::mutex mutex_;
    // When the frame loop last polled the session, and for how long the
    // keeper has kept it since; both behind the lock.
    double polled_s_ = 0.0;
    double longest_kept_s_ = 0.0;
    std::size_t times_kept_ = 0;
    std::atomic<bool> stop_{false};
    std::condition_variable stopping_;
    // Started at the end of the constructor, once everything it reads is
    // made, and stopped first thing in the destructor.
    std::thread keeper_;
    net::InputSender sending_;
    std::uint32_t sequence_ = 0;
    double sent_at_s_ = -1.0;
    sim::Controls flying_;
    // The input sent last, flown from the end of the frame it was sent in.
    sim::Controls sent_;
    std::uint8_t mine_ = net::no_aircraft;
    std::optional<Joined> taken_;
    // A take-over or a joining again taken up by the caller, its first
    // input not yet sent: which, as said, or none.
    const char* say_first_after_ = nullptr;
    // The levers it was given at joining (`join`): which of a gear and a
    // speedbrake they say, for the first input after joining to be said as
    // the server says what it holds her on.
    std::optional<net::Watched> joined_levers_;
    // **The round trip her asking for her levers took at joining**, in
    // steps (frontend::steps_owed_on_levers), until her prediction is begun
    // on the first word heard since (`hear`): flown on from it, on her held
    // levers, as glideslope_cli flies it - that word read now, it left the
    // server a one-way trip ago, and an input sent now arrives a one-way trip
    // on. Under her law, none: her law's step is begun on before the loop
    // (client main), and the first word does not begin her again.
    std::optional<long long> join_round_trip_;
    // **Her own levers still watched from joining until she is begun on the
    // first word heard since** (`hear`), so that that word says where the
    // server read her asking, as glideslope_cli watches them until her
    // prediction begins (levers_still_watched). Watched no longer from
    // joining, the round trip counted then was flown on from a word read
    // seconds later: a macOS runner, its join's round trip 11 steps where
    // the word begun on owed about none, was put right 23.5 m (docs/status/
    // 2026-12-20-away-6-s-before-joining-the-window-counts-from-the-word-begun-on.md).
    bool join_watching_ = false;
    // When, on this client's clock, the word that said her levers at joining
    // was read: the span from there to the word her prediction is begun again
    // on is her flight's building, said with it for a test to hold.
    double join_levers_read_s_ = 0.0;
    // And the newest word's step read then, for the server's pace over her
    // flight's building (frontend::join_pace).
    long long join_newest_steps_ = 0;
    // And its first correction since, as said, or none.
    const char* say_first_correction_ = nullptr;
    // Whether the next input sent is the first since joining again, taken
    // up by the caller (`taken_over`): flown at once, as a session's first.
    bool first_since_rejoined_ = false;
    // **How many `LAW_STATE`s were heard when one was last begun on**: a
    // law told is begun on once, and a newer one waited for after that.
    int laws_used_ = 0;
    // A `LAW_STATE` heard since the last begun on, for aircraft `number`.
    std::optional<net::LawState> fresh_law(std::uint8_t number) const;
    // **How many `GIVEN_STATE`s were heard when one was last taken up**, by
    // the caller (`taken_over`, joining) or by a take-back's word; and one
    // heard since, for aircraft `number`.
    int givens_used_ = 0;
    std::optional<net::GivenState> fresh_given(std::uint8_t number) const;
    std::optional<std::uint8_t> taking_over_;
    // `send_take_overs_late`: the asking held back, and since when.
    bool take_overs_late_ = false;
    std::vector<std::uint8_t> asking_held_;
    std::optional<double> asking_held_from_s_;
    std::vector<std::uint8_t> refused_;
    std::vector<std::string> learnt_refused_;
    std::vector<std::string> instructions_;
    std::vector<net::LessonTold> lessons_;
    // The input sent last when the take-over was heard, and the last the
    // server has applied.
    std::optional<std::uint32_t> taken_at_;
    std::uint32_t applied_ = 0;
    bool own_ai_flying_ = false;
    bool switched_ = false;
    bool taken_back_ = false;
    bool rejoined_ = false;
    // Joined again, and not yet told which aircraft is its own.
    bool rejoining_ = false;
    int joined_again_seen_ = 0;
    // How many times the session went back, as last noticed, and the last
    // input sent when it was.
    int went_back_seen_ = 0;
    std::optional<std::uint32_t> back_at_;
    // Taken back, or its prediction let go of, and not yet put where the
    // server says it is.
    bool resuming_ = false;
    // **Its prediction let go of, not finite** (Flight::let_go_if_lost),
    // and begun again from the server's word as a take-back is: her levers
    // asked, and her flaps put where they say. The count of let-gos last
    // seen, and whether the prediction to be begun is one let go of.
    std::size_t let_go_seen_ = 0;
    bool let_go_resuming_ = false;
    // **Her levers asked again at a swap** - a take-over, a take-back, a
    // prediction let go of, joining again - as
    // at joining (`join`): where her flaps are then, which an AI's S.23 has
    // her motor winding, and which no motion carries. The local time they
    // were first asked and last asked, while they are; a `WATCH` of its own
    // on the wire meanwhile, whatever it rides along in (`watching_`, sent
    // once they are said). **Across a take-over or joining again never
    // given up on** (`heard`), said once at a minute; taken back or
    // resuming, given up on at a minute.
    std::optional<double> levers_asked_first_s_;
    double levers_asked_s_ = 0.0;
    unsigned levers_asks_ = 0;
    bool levers_long_said_ = false;
    static constexpr double swap_levers_long_after_s = 60.0;
    void ask_levers(double local_s);
    void levers_said();
    // **Her levers as her given state says them** (since protocol 29), put
    // in `joined` and said; false where it has no given state, and they are
    // asked.
    bool levers_given(Joined& joined);
    // Takes in a prediction let go of since last seen (`let_go_seen_`).
    void notice_let_go(const Flight& flight);
    void send_wire_watch(std::uint8_t number, std::uint16_t asking = 0);
    // **Her levers asked at joining, each asking numbered** (net::Watch::
    // asking, protocol 38) and when it was sent, so that her round trip is
    // counted from the asking her levers answer (frontend::join_levers_asked_s):
    // an older asking answered after one sent again was counted from the
    // newer, up to a second short; an answer numbered with none sent is not
    // taken at all.
    void ask_own_levers_numbered(double local_s);
    std::map<std::uint16_t, double> join_askings_;
    std::uint16_t join_asked_ = 0;
    // Whether this update says its own aircraft's levers.
    bool says_own_levers(const net::StatePacket& state) const {
        return !levers_unsaid_ && levers_asks_ >= levers_unsaid_asks_ && state.watched &&
               state.watched->aircraft == mine_;
    }
    std::optional<double> reconciled_s_;
    // **The newest word on its own aircraft this frame has heard**, to be put
    // right from once all of them are (`hear`).
    struct OwnWord {
        sim::Motion motion;
        std::uint32_t last_applied = 0;
        std::size_t steps_into = 0;
        std::uint64_t server_steps = 0;
        // The height the server's STOVL law was asked to hold, where one
        // flies her (net::OwnMotion, sim::Prediction::reconcile).
        std::optional<double> stovl_height_asked_ft;
        // And its autopilot's pitch integral and speed held
        // (sim::Transition::Carried).
        sim::Transition::Carried stovl_carried;
        // And what of her flight controls it tells (sim::Aircraft::told).
        std::vector<double> told;
        // The server's word that one of its engines has stopped, and which.
        std::optional<int> engine_stopped;
        // And that it is a wreck (sim::Prediction::hear_wrecked).
        bool wrecked = false;
        // Adopted with a law flying her: the law told (`LAW_STATE`).
        std::optional<net::LawState> law;
        // **Taken back, or let go of, her levers as the server says them**
        // in the same update (`WATCH` of its own): where her flaps are,
        // which her prediction is begun at (Flight::begin_flaps_at).
        std::optional<net::Watched> levers;
        // Why it is begun again: taken back, or its prediction let go of.
        bool let_go = false;
        // **Joining, where it says the server read her asking**: when this
        // join sent the asking its watched levers answer, on this client's
        // clock, and the word's `asked_due_on` (net::Watched, since protocol
        // 40). None where it answers none of this join's askings.
        std::optional<double> join_asked_s;
        std::int16_t asked_due_on = 0;
    };
    // Now only a word to put it where the server says (`hear`): the first
    // since joining, or since it was taken back.
    std::optional<OwnWord> own_word_;
    // Every other word on its own aircraft, read, compared and put right
    // from (frontend::OwnWords).
    using Words = frontend::OwnWords<OwnWord>;
    Words words_;

public:
    const Words& own_words() const { return words_; }

private:
    // What `listen` read, for `hear`: when, and in which session - the
    // count of joinings again it was read under.
    std::vector<net::StatePacket> arrived_;
    double arrived_s_ = 0.0;
    int arrived_in_ = 0;
    net::SessionClock clock_;
    // The clock the others - and its own while the AI flies it - are drawn
    // at: the session's, slewed and never stepped (net::ShownClock), moved
    // on by `others` and read by `watched_controls`. The session's own,
    // `clock_`, still says `session_now_s_` - the time the server's air and
    // the prediction are on, which must be the fit's, not what is drawn:
    // the two are apart by no more than the longest pass (256 ms at most in
    // the unit test's passes of up to 700 ms), and never past 0.5 s, where
    // the clock drawn at snaps to the fit.
    net::ShownClock drawn_at_;
    // The session's clock as of this frame (`fly`), which the server's air
    // is on, and how much of what the server has said has been taken in:
    // the weathers flown, and whether its ground was compared.
    double session_now_s_ = 0.0;
    int weathers_flown_ = 0;
    // **The server's air**, made of all it has said this session
    // (Flight::fly_server_air), with the geoid it stands on; null before
    // any weather. And how many weathers each slot has been told.
    std::shared_ptr<const world::Geoid> air_geoid_;
    std::shared_ptr<frontend::HeardAir> server_air_;
    std::map<std::uint8_t, int> weathers_told_;
    bool ground_compared_ = false;
    // Which session what it was told came in: net::ClientSession::joined_again.
    int told_in_ = 0;
    std::string other_ground_;
    // A local frame to interpolate in: north-east-down about where this
    // client joined.
    std::optional<world::Ecef> origin_;
    std::map<std::uint8_t, net::Interpolated> shown_;
    std::map<std::uint8_t, bool> wrecked_;
    std::map<std::uint8_t, bool> ai_;
    std::uint8_t watching_ = net::no_aircraft;
    std::map<double, net::Watched> watched_;
    std::size_t watched_heard_ = 0;
    std::size_t corrections_ = 0;
    std::size_t own_words_ = 0;
    std::size_t own_wrecked_words_ = 0;
    double first_own_word_s_ = 0.0;
    double last_own_word_s_ = 0.0;
    std::size_t frames_heard_own_ = 0;
    std::size_t own_in_frame_ = 0;
    std::size_t most_own_in_frame_ = 0;
    // At a switch - a take-over, a take-back, the AI's, joining again - the
    // word to be put where the server says is let go, and every word held
    // for the prediction left behind is dropped, by why.
    void let_go_own_word() {
        own_word_.reset();
        words_.drop("a switch");
    }
    bool corrected_ = false;
    std::size_t snapped_ = 0;
    double worst_correction_m_ = 0.0;
    frontend::MachineStalls stalls_;
    double worst_learning_m_ = 0.0;
    double worst_known_m_ = 0.0;
    std::optional<std::pair<double, net::AircraftState>> own_heard_;
    bool late_after_take_over_ = false;
    bool spend_requests_first_ = false;
    bool levers_unsaid_ = false;
    unsigned levers_unsaid_asks_ = 0;
    bool given_unsaid_ = false;
    double levers_read_late_s_ = 0.0;
    std::size_t law_words_together_ = 0;
    bool test_pilot_ = false;
    std::optional<double> test_pilot_gear_;
    // The newest update's time on the session's clock, and the old
    // session's newest when it joined again.
    std::optional<double> newest_heard_s_;
    std::optional<double> old_session_s_;
    std::optional<net::StatePacket> before_take_over_;
    std::optional<net::StatePacket> hear_again_;
};

// A state update's own motion, as the simulation takes it.
sim::Motion motion_of(const net::OwnMotion& yours);

template <typename Clock>
std::optional<Joined> Online::join(double give_up_after_s, Clock local_s,
                                   const std::function<bool(const std::string&)>& waiting) {
    // **Given up on `give_up_after_s` after the server was last heard**, not
    // after joining began: a server that admits a player and gives her no
    // aircraft yet - her turn on final not come (`--players-on-final`) -
    // says so in every update (`no_aircraft`), and she waits as long as it
    // goes on saying it.
    double heard_last = local_s();
    bool said_waiting = false;
    std::string reason;
    std::optional<net::StatePacket> newest;
    while (local_s() - heard_last < give_up_after_s) {
        {
            const auto lock = held();
            poll_here(local_s());
            for (net::StatePacket& state : session_.take_states()) {
                heard_last = local_s();
                if (state.yours) {
                    newest = std::move(state);
                } else if (state.your_aircraft == net::no_aircraft && !said_waiting) {
                    said_waiting = true;
                    std::printf("glideslope: the server has given it no aircraft yet: "
                                "waiting for one\n");
                    std::fflush(stdout);
                }
            }
            // **Why it waits**, as the server says it: an instruction to
            // `no_aircraft`, which its own is until it is given one - her
            // turn on final not come (noticed() keeps it, as it keeps one to
            // its own aircraft). Said here, while it waits, not after - and
            // **after saying it has none**, which a reason to wait says as
            // surely as an update does: the reason is sent with an update,
            // and heard on its own when that update is late or lost (CI run
            // 43513776356, a slow runner; --test-first-update-lost builds it).
            for (const std::string& told : instructions_) {
                if (!said_waiting && mine_ == net::no_aircraft) {
                    said_waiting = true;
                    std::printf("glideslope: the server has given it no aircraft yet: "
                                "waiting for one\n");
                }
                std::printf("glideslope: the server says: %s\n", told.c_str());
                std::fflush(stdout);
                reason = told;
            }
            instructions_.clear();
            if (newest) {
                if (auto joined = joined_by(*newest)) {
                    joined->given_steps = joined->server_steps;
                    mine_ = joined->number;
                    laws_used_ = session_.told().law_states_heard();
                    // Its levers, before any input of this client's has
                    // moved them: asked by riding along in its own, and
                    // riding in nothing again once said.
                    if (spend_requests_first_) {
                        for (int spent = 0;
                             spent < static_cast<int>(net::session_requests_per_second);
                             ++spent) {
                            send_watch(net::no_aircraft);
                        }
                    }
                    join_askings_.clear();
                    ask_own_levers_numbered(local_s());
                    newest.reset();
                    // **Asked again once a second until they are said, for
                    // as long as the server is heard**, as glideslope_cli
                    // asks: a request past the server's rate is
                    // acknowledged and ignored (net/budget.hpp). Asked once,
                    // and given up on with the time joining had left, this
                    // client made her prediction's controller from nothing
                    // - a STOVL law made on her first input flew her on a
                    // pitch trim of nought where the server's flew the trim
                    // it had held her on (docs/status, 2026-10-29).
                    // **Never given up on while the server is heard**: a
                    // minute of askings unanswered was once given up on,
                    // and she was flown on this client's own levers - an
                    // aircraft given on final, gear down, had its first
                    // input raise them (docs/status, 2026-12-06). Nothing
                    // is sent until this returns.
                    double asked_s = local_s();
                    double heard_s = local_s();
                    unsigned asks = 1;
                    const double first_asked_s = asked_s;
                    while (local_s() - heard_s < give_up_after_s && !joined->levers) {
                        // For a test, nothing read until a while after the
                        // first asking (`levers_read_late`): the session
                        // polled, so that the asking leaves and the words
                        // after it arrive, and none of them taken.
                        if (local_s() - first_asked_s < levers_read_late_s_) {
                            poll_here(local_s());
                            std::this_thread::sleep_for(std::chrono::milliseconds(5));
                            continue;
                        }
                        poll_here(local_s());
                        for (net::StatePacket& state : session_.take_states()) {
                            heard_s = local_s();
                            // For a test, dropped until asked enough
                            // (`levers_unsaid_asks`).
                            // **From the asking answered, by its number, and
                            // only one this join sent**
                            // (frontend::join_levers_asked_s): an answer
                            // numbered 0 or with a number not sent is not
                            // taken, and the window waits for a numbered
                            // one, asking again each second.
                            const auto answered = frontend::join_levers_asked_s(
                                state.watched, mine_, join_askings_);
                            if (answered && asks >= levers_unsaid_asks_) {
                                joined->levers = state.watched;
                                joined->levers_asked_s = *answered;
                                joined->levers_read_s = local_s();
                            }
                            // Where it is, from the newest word, not the
                            // first: the flight starts there.
                            if (auto newer = joined_by(state);
                                newer && newer->number == mine_) {
                                joined->motion = newer->motion;
                                joined->server_steps = newer->server_steps;
                                joined->law = newer->law;
                                joined->given = newer->given;
                                joined->given_unsaid = newer->given_unsaid;
                            }
                        }
                        if (!joined->levers && local_s() - asked_s >= 1.0) {
                            ask_own_levers_numbered(local_s());
                            asked_s = local_s();
                            ++asks;
                        }
                        if (!joined->levers) {
                            std::this_thread::sleep_for(std::chrono::milliseconds(5));
                        }
                    }
                    // **The server gone quiet before saying them** is a
                    // join that did not happen, not one flown on this
                    // client's own levers.
                    if (!joined->levers) {
                        send_watch(net::no_aircraft);
                        std::printf("glideslope: the server went quiet before it said aircraft "
                                    "%u's levers; not joined\n",
                                    static_cast<unsigned>(mine_));
                        std::fflush(stdout);
                        return std::nullopt;
                    }
                    if (levers_unsaid_asks_ > 0) {
                        std::printf("glideslope: aircraft %u's levers said by a WATCH, asked %u "
                                    "times\n",
                                    static_cast<unsigned>(mine_), asks);
                        std::fflush(stdout);
                    }
                    // **Under her law, on what the server holds her on**
                    // (`GIVEN_STATE`'s levers, the input of the client
                    // before), not her model's, which the `WATCH` says and
                    // her law writes its own commands into: the server
                    // flies her on that input until this client's first
                    // arrives, and this client's prediction flies those
                    // steps on its first input, begun from these levers.
                    // Begun from the `WATCH`'s, its first input flew her
                    // on her law's elevator 0.41 and throttle 0.18 where
                    // the server held her on 0 and 0.70 (docs/status/
                    // 2026-12-14-the-f35b-window-join-measured.md).
                    if (joined->law && joined->given) {
                        joined->levers = joined->given->levers;
                        std::printf("glideslope: aircraft %u's levers, her STOVL law flying "
                                    "her, as her given state says them\n",
                                    static_cast<unsigned>(mine_));
                        std::fflush(stdout);
                    }
                    joined_levers_ = joined->levers;
                    join_round_trip_.reset();
                    if (!joined->law) {
                        const auto step_of = [](double at_s) {
                            return static_cast<long long>(std::llround(
                                at_s * static_cast<double>(sim::steps_per_second)));
                        };
                        join_levers_read_s_ = joined->levers_read_s;
                        join_newest_steps_ = static_cast<long long>(joined->server_steps);
                        // Where the server read the asking is not counted:
                        // she is begun again on a later word (`hear`), which
                        // says no levers, this client having stopped
                        // watching; the loaded-server plan item names it.
                        join_round_trip_ = frontend::steps_owed_on_levers(
                            step_of(joined->levers_asked_s), step_of(joined->levers_read_s), 0,
                            static_cast<long long>(sim::most_owed_at_a_join));
                    }
                    // **Still watching her own until she is begun**, where
                    // her round trip is counted from the word begun on
                    // (`hear`). Under her law none is counted, and nothing
                    // is watched from here.
                    if (join_round_trip_) {
                        join_watching_ = true;
                    } else {
                        // Never begun from here: left set, a later begin
                        // would look for an asking this join never kept.
                        join_watching_ = false;
                        send_watch(net::no_aircraft);
                    }
                    givens_used_ = session_.told().given_states_heard();
                    return joined;
                }
            }
        }
        if (said_waiting && waiting && !waiting(reason)) {
            return std::nullopt;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return std::nullopt;
}

} // namespace glideslope::client
