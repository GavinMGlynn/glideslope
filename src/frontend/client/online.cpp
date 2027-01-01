#include "online.hpp"

#include "frontend/held_levers.hpp"
#include "frontend/law_told.hpp"
#include "frontend/own_words.hpp"
#include "frontend/same_air.hpp"
#include "frontend/test_pilot.hpp"
#include "platform/paths.hpp"

#include "sim/fixed_step.hpp"
#include "world/geodesy.hpp"

#include <algorithm>
#include <cmath>
#include <span>

namespace glideslope::client {
namespace {

constexpr double inputs_every_s = 1.0 / 30.0;
constexpr double radians = 3.14159265358979323846 / 180.0;

// North-east-down about `origin`: a position less the origin, or a velocity
// as it is.
void to_local(const world::Ecef& origin, double x, double y, double z, bool position,
              double& n, double& e, double& d) {
    const world::Geodetic g = world::to_geodetic(origin);
    const double lat = g.latitude_deg * radians;
    const double lon = g.longitude_deg * radians;
    if (position) {
        x -= origin.x;
        y -= origin.y;
        z -= origin.z;
    }
    n = -std::sin(lat) * std::cos(lon) * x - std::sin(lat) * std::sin(lon) * y +
        std::cos(lat) * z;
    e = -std::sin(lon) * x + std::cos(lon) * y;
    d = -std::cos(lat) * std::cos(lon) * x - std::cos(lat) * std::sin(lon) * y -
        std::sin(lat) * z;
}

world::Ecef from_local(const world::Ecef& origin, double n, double e, double d) {
    const world::Geodetic g = world::to_geodetic(origin);
    const double lat = g.latitude_deg * radians;
    const double lon = g.longitude_deg * radians;
    return {origin.x - std::sin(lat) * std::cos(lon) * n - std::sin(lon) * e -
                std::cos(lat) * std::cos(lon) * d,
            origin.y - std::sin(lat) * std::sin(lon) * n + std::cos(lon) * e -
                std::cos(lat) * std::sin(lon) * d,
            origin.z + std::cos(lat) * n - std::sin(lat) * d};
}

} // namespace

sim::Motion motion_of(const net::OwnMotion& y) {
    sim::Motion m;
    m.location_ecef_m = {y.x_m, y.y_m, y.z_m};
    for (std::size_t i = 0; i < 4; ++i) {
        m.attitude_local[i] = static_cast<double>(y.attitude[i]);
    }
    for (std::size_t i = 0; i < 3; ++i) {
        m.uvw_mps[i] = static_cast<double>(y.uvw_mps[i]);
        m.pqr_radps[i] = static_cast<double>(y.pqr_radps[i]);
    }
    return m;
}

Online::Online(net::ClientSession session, std::function<double()> local_s)
    : session_(std::move(session)), local_s_(std::move(local_s)) {
    polled_s_ = local_s_();
    keeper_ = std::thread([this] { keep_while_away(); });
}

Online::~Online() {
    {
        const auto lock = held();
        stop_ = true;
    }
    stopping_.notify_all();
    keeper_.join();
}

void Online::keep_while_away() {
    auto lock = held();
    while (!stopping_.wait_for(lock, std::chrono::milliseconds(20),
                               [this] { return stop_.load(); })) {
        const double now = local_s_();
        if (now - polled_s_ < kept_after_s) {
            continue;
        }
        // **Kept, and nothing more**: the updates left waiting for the
        // frame loop - the newest five seconds of them, which is what the
        // session holds (net::ClientSession::most_states_kept) - heard in
        // order when it is back.
        session_.poll(now);
        ++times_kept_;
        longest_kept_s_ = std::max(longest_kept_s_, now - polled_s_);
    }
}

double Online::longest_kept_since_asked_s() {
    const auto lock = held();
    const double out = longest_kept_s_;
    longest_kept_s_ = 0.0;
    return out;
}

std::size_t Online::times_kept() const {
    const auto lock = held();
    return times_kept_;
}

void Online::poll_here(double local_s) {
    session_.poll(local_s);
    polled_s_ = local_s;
    noticed();
}

void Online::idle(double local_s) {
    const auto lock = held();
    poll_here(local_s);
    (void)session_.take_states();
}

void Online::leave() {
    const auto lock = held();
    session_.leave();
}

Standing Online::standing() const {
    const auto lock = held();
    return {session_.standing(), session_.let_go(), session_.quiet_when_let_go_s(),
            session_.went_back(), session_.refused_by()};
}

void Online::stall() {
    const auto lock = held();
    session_.stall_until_let_go();
}

std::optional<Joined> Online::joined_by(const net::StatePacket& state) const {
    if (!state.yours || state.your_aircraft == net::no_aircraft) {
        return std::nullopt;
    }
    const auto found = session_.roster().find(state.your_aircraft);
    if (found == session_.roster().end()) {
        return std::nullopt;
    }
    Joined joined;
    joined.number = state.your_aircraft;
    joined.aircraft_id = found->second.id;
    joined.loading = found->second.loading;
    joined.motion = motion_of(*state.yours);
    joined.server_steps = frontend::server_steps_of(state.simulation_time_s);
    // **A law flying her as she is given**: not given until the server has
    // said the whole of it (`LAW_STATE`), and then from its step.
    if (net::stovl_height_asked(*state.yours)) {
        joined.law = fresh_law(state.your_aircraft);
        if (!joined.law) {
            return std::nullopt;
        }
        joined.motion = motion_of(joined.law->motion);
        joined.server_steps = frontend::server_steps_of(joined.law->simulation_time_s);
    }
    // **And, where a person flies her, not until her engines and flight
    // controls are said** (`GIVEN_STATE`), as the server says them: only
    // when it gives her to a person - joined on a key whose aircraft the AI
    // flies, or joined again in her, it says none. Kept with their own step
    // (net::GivenState): a take-over's prediction is flown on from it
    // (client main), and a join's begins at this word's motion with them,
    // their step's. Where the server could not say them, it says so, and she
    // is begun without (Joined::given_unsaid).
    bool person = false;
    for (const net::AircraftState& a : state.aircraft) {
        if (a.index == state.your_aircraft) {
            person = a.controller == net::Controller::person;
        }
    }
    if (person) {
        auto given = fresh_given(state.your_aircraft);
        if (!given) {
            return std::nullopt;
        }
        if (given->none || given_unsaid_) {
            joined.given_unsaid = true;
        } else {
            if (joined.law && joined.law->simulation_time_s != given->simulation_time_s) {
                return std::nullopt;
            }
            joined.given = std::move(given);
        }
    }
    return joined;
}

std::optional<net::GivenState> Online::fresh_given(std::uint8_t number) const {
    const net::Told& told = session_.told();
    if (told.given_states_heard() > givens_used_ && told.given_state() &&
        told.given_state()->aircraft == number) {
        return told.given_state();
    }
    return std::nullopt;
}

std::optional<net::LawState> Online::fresh_law(std::uint8_t number) const {
    const net::Told& told = session_.told();
    if (told.law_states_heard() > laws_used_ && told.law_state() &&
        told.law_state()->aircraft == number) {
        return told.law_state();
    }
    return std::nullopt;
}

sim::Controls Online::fly(double local_s, const sim::Controls& stick, Flight& flight,
                          std::uint64_t steps_owed) {
    const auto lock = held();
    // Anything the keeper heard of the session's standing - joined again -
    // is taken in before an input goes into it.
    noticed();
    if (clock_.known()) {
        session_now_s_ = clock_.now(local_s);
    }
    // For a test, an asking held back (`send_take_overs_late`).
    if (!asking_held_.empty()) {
        if (!asking_held_from_s_) {
            asking_held_from_s_ = local_s;
        } else if (local_s - *asking_held_from_s_ >= 0.3) {
            session_.send_message(
                std::span<const std::uint8_t>(asking_held_.data(), asking_held_.size()));
            asking_held_.clear();
        }
    }
    // **Nothing sent across a take-over**, from its asking until the caller
    // has taken her up (`taken_over`), her levers said and its stick put at
    // them: the server flies the aircraft taken on her own levers until this
    // client's next input (glideslope_server, `Fleet::take_over`), and an
    // input sent meanwhile would be the stick of the aircraft left - her gear
    // lowered as she retracted it. The aircraft left flies on the last input
    // sent, as it would through a lost datagram, until the server gives it
    // to the AI. **Nor across joining again**, from the let-go until the
    // caller has taken the new aircraft up likewise: the server holds her on
    // her start until her first input, and an input sent meanwhile would be
    // the old aircraft's stick - an aircraft started on final with her gear
    // down would have it raised.
    const bool across_take_over = taking_over_ || taken_ || rejoining_;
    // **What is sent is what is flown**: rounded as the wire rounds it, so
    // that this client and the server fly the same numbers.
    if (!across_take_over && local_s - sent_at_s_ >= inputs_every_s) {
        sent_at_s_ = local_s;
        ++sequence_;
        const net::ControlList sent = net::as_sent(
            (test_pilot_ ? frontend::test_pilot(sequence_, test_pilot_gear_.value_or(stick.gear))
                         : stick)
                .as_list());
        sent_ = sim::Controls::from_list(sent);
        // The first, with nothing flown before it, is flown at once, from
        // the step its prediction is at; any other from after the ticks owed.
        // The step it leaves at goes with it (net::InputFrame::step).
        // **And the first since joining again**, the session's first: its
        // prediction begun afresh on the new aircraft has nothing flown
        // before it either. Flown after the ticks owed, as the number it
        // carries on from the old session's said, her prediction flew the
        // old aircraft's stick for them where the server held her on her
        // start (docs/status, 2026-12-05).
        const bool at_once = sequence_ == 1 || first_since_rejoined_;
        first_since_rejoined_ = false;
        const std::uint32_t step = flight.sent(sequence_, at_once ? 0 : steps_owed);
        sending_.add(sequence_, sent, step);
        const std::vector<std::uint8_t> packet = sending_.packet();
        session_.send_inputs(std::span<const std::uint8_t>(packet.data(), packet.size()));
        if (at_once) {
            flown(flight);
            if (sequence_ != 1) {
                std::printf("glideslope: the first input since joining again, %u, flown at "
                            "once\n",
                            static_cast<unsigned>(sequence_));
                std::fflush(stdout);
            }
        }
        // **The first input sent after a take-over or joining again, said**
        // beside the levers she was given on, which the caller said: a test
        // holds each lever the stick carries to hers.
        // **And the first since joining**, with her STOVL selector: until
        // the server applies it, the server flies her on what it holds her
        // on, and this client's prediction on this - a test holds the two
        // lever by lever (client_stovl_join.cmake's lost scene).
        if (sequence_ == 1 && !say_first_after_) {
            const sim::Controls& f = sent_;
            const bool gear = !joined_levers_ || joined_levers_->gear;
            const bool speedbrake = !joined_levers_ || joined_levers_->speedbrake;
            // Her brakes and selector after the levers, as the server says
            // what it holds her on (since protocol 36).
            std::printf("glideslope: the first input after joining: %s %s\n",
                        frontend::levers_said(
                            f.aileron, f.elevator, f.rudder, f.pitch_trim, f.roll_trim,
                            f.yaw_trim, f.throttle, f.flaps, f.mixture, f.propeller,
                            gear ? std::optional<double>(f.gear) : std::nullopt,
                            speedbrake ? std::optional<double>(f.speedbrake) : std::nullopt)
                            .c_str(),
                        frontend::brakes_and_selector_said(f.left_brake, f.right_brake,
                                                           f.stovl)
                            .c_str());
            std::fflush(stdout);
        }
        if (say_first_after_) {
            std::printf("glideslope: the first input after %s: %s\n", say_first_after_,
                        frontend::levers_said(sent_).c_str());
            say_first_after_ = nullptr;
            std::fflush(stdout);
        }
    }
    return flying_;
}

void Online::flown(Flight& flight) {
    // Not behind the lock: `fly` calls it under it, and nothing here is the
    // keeper's.
    flying_ = sent_;
    flight.set_input_sequence(sequence_);
}

void Online::listen(double local_s) {
    const auto lock = held();
    poll_here(local_s);
    for (net::StatePacket& state : session_.take_states()) {
        arrived_.push_back(std::move(state));
    }
    arrived_s_ = local_s;
    arrived_in_ = session_.joined_again();
}

void Online::hear(Flight& flight) {
    {
        const auto lock = held();
        // **Joined again while the ticks were flown** - the keeper heard it -
        // what `listen` read is the old session's, and heard now as the new
        // one's it would name the old aircraft as this client's own, and set
        // the newest word's time from a restarted server's old clock, so
        // that every word of the new one was ignored as older.
        if (session_.joined_again() != arrived_in_) {
            arrived_.clear();
        }
        noticed();
        // For a test, her law told and its words held until there are
        // enough to be heard together (`law_words_together`).
        if (law_words_together_ > 0 && mine_ != net::no_aircraft && fresh_law(mine_)) {
            // **Only the updates that could begin her**: her own, a person
            // flying her, since her law's step. One of the AI's before it
            // counted would leave one alone to begin her, as ever.
            const double told_at_s = fresh_law(mine_)->simulation_time_s;
            const auto hers = static_cast<std::size_t>(std::count_if(
                arrived_.begin(), arrived_.end(), [&](const net::StatePacket& state) {
                    return state.yours && state.your_aircraft == mine_ &&
                           state.simulation_time_s >= told_at_s &&
                           net::stovl_height_asked(*state.yours) &&
                           std::any_of(state.aircraft.begin(), state.aircraft.end(),
                                       [&](const net::AircraftState& a) {
                                           return a.index == mine_ &&
                                                  a.controller == net::Controller::person;
                                       });
                }));
            if (hers < law_words_together_) {
                return;
            }
            std::printf("glideslope: %zu updates of hers heard in one pass, her law told\n",
                        hers);
            std::fflush(stdout);
            law_words_together_ = 0;
        }
        for (const net::StatePacket& state : arrived_) {
            heard(state, arrived_s_, flight);
        }
        arrived_.clear();
        most_own_in_frame_ = std::max(most_own_in_frame_, own_in_frame_);
        own_in_frame_ = 0;
        // **For a test: the last update from before a take-over, heard again
        // just after it**, as the network reorders them - built, not waited
        // for (`--late-update-after-take-over`, as the command-line client's).
        if (hear_again_) {
            const net::StatePacket late = std::move(*hear_again_);
            hear_again_.reset();
            std::printf("glideslope: an update from before the take-over is heard again "
                        "after it\n");
            std::fflush(stdout);
            heard(late, arrived_s_, flight);
        }
        // **What the server says the session is** (REQUIREMENTS.md 6.3): the
        // ground it collides on, held once against this client's, and each
        // weather it flies, flown here in place of any of this client's own.
        const net::Told& told = session_.told();
        // **A session joined again is told afresh**, and what the old one
        // said is not taken for the new one's: each weather is counted with
        // the session it came in, and the ground compared again.
        if (session_.joined_again() != told_in_) {
            told_in_ = session_.joined_again();
            ground_compared_ = false;
            server_air_.reset();
            weathers_told_.clear();
        }
        if (!told.dataset()) {
            ground_compared_ = false;
        } else if (!ground_compared_) {
            ground_compared_ = true;
            const net::TerrainDataset ours =
                frontend::collision_dataset(platform::data_directory());
            if (!frontend::same_ground(*told.dataset(), ours)) {
                other_ground_ = "the server collides on " + frontend::describe(*told.dataset()) +
                                ", and this client's is " + frontend::describe(ours);
            } else {
                std::printf("glideslope: told the collision ground: %s, this client's too\n",
                            frontend::describe(ours).c_str());
                std::fflush(stdout);
            }
        }
        // **Everything the server says of its air, in the order said**
        // (net::ClientSession::take_air), made into one air for the session
        // (frontend::HeardAir::said) - as the headless client makes its own,
        // message by message. A client joining while the server's stations
        // change is told each change still blending, oldest first
        // (frontend::weather_said_on_joining): a slot's weather three times
        // or more, with the runways of each station let go after it. Kept
        // here, not in a flight, so that a flight made since - another
        // aeroplane taken over - flies the same air, and not the newest of
        // each slot. **Not on other ground, nor before the ground is
        // known**: the reliable layer delivers in order and the ground is
        // said first, so a weather is always heard after it.
        for (const net::AirSaid& said : session_.take_air()) {
            if (!ground_compared_ || !other_ground_.empty()) {
                continue;
            }
            if (!server_air_) {
                // Over the collision ground, as the server's is
                // (glideslope_server's Fleet::fly_in), its lift and all; the
                // flight flies it on its own clock.
                air_geoid_ = flight.geoid();
                server_air_ = std::make_shared<frontend::HeardAir>(
                    air_geoid_.get(), flight.air_ground(), [this] { return session_now_s_; },
                    flight.air_water());
            }
            std::string why;
            const bool taken = server_air_->said(said, &why);
            if (!said.weather) {
                continue;
            }
            const unsigned slot = said.weather->station;
            const int count = ++weathers_told_[said.weather->station];
            if (taken) {
                ++weathers_flown_;
                std::printf("glideslope: flying the server's weather (%d, station %u): %s\n",
                            count, slot,
                            said.weather->metar.empty() ? "still air"
                                                        : said.weather->metar.c_str());
            } else {
                std::printf("glideslope: refused the server's weather, and flies the last: %s\n",
                            why.c_str());
            }
            std::fflush(stdout);
        }
        if (server_air_) {
            flight.fly_server_air(server_air_, [this] { return session_now_s_; });
        }
    }
    // **Put right with the session let go**: a correction replays the
    // inputs since over the collision DEM, which may fetch a tile, and a
    // replay in a sanitized build is long by itself. Held across them, the
    // lock kept the keeper waiting on it, and the session silent - what the
    // keeper is for. What follows is the frame loop's alone.
    // **A prediction let go of since last heard** - by a word put right
    // from, or by a take-over's flying on (Flight::adopt) - is begun again
    // from the server's word as a take-back is.
    notice_let_go(flight);
    if (own_word_) {
        const OwnWord word = *own_word_;
        own_word_.reset();
        // **Taken back, or let go of, her flaps where the server says they
        // are**, before her prediction is begun: left where she was handed
        // over, the S.23's motor wound the server's on while the AI flew
        // her; let go of, her prediction's stood where it was lost while the
        // server's ran on. Where they were before: what a client that kept
        // its own would begin her at.
        const std::optional<double> flaps_had = flight.flaps_at();
        if (word.levers) {
            flight.begin_flaps_at(word.levers->flaps_at);
        }
        const std::size_t flown_on = flight.adopt_to_now(word.motion, word.law);
        // **Joining on her levers, the round trip her asking for them took
        // flown on from this word**, on what the server holds her on until
        // her first input (frontend::steps_owed_on_levers, glideslope_cli's
        // rule): this word is read now, after her flight was built. Begun on
        // it and flown no further, her first words were placed some 500 steps
        // off - every step flown before the loop thrown away by this
        // beginning again, and its flight's building and a round trip
        // uncounted (docs/status/
        // 2026-12-17-the-windows-join-on-her-levers-counts-her-levers-round-trip.md).
        // **Placed from the word that began her again**, whatever is flown
        // on from it: the first figure is about this prediction's step
        // nought, not the word she joined on.
        if (join_round_trip_ && !word.law && !word.levers) {
            flight.place_join_from(static_cast<std::int64_t>(word.server_steps));
            long long owed = 0;
            // **Counted from the word begun on**, by glideslope_cli's rule
            // (frontend::JoinLeversCount), at the server's pace as it does
            // (frontend::join_pace): the round trip from the asking
            // it answers to now, and where it says the server read that
            // asking - so the steps owed are this word's, whatever was slow
            // at joining. The round trip counted at joining stands only
            // where the word answers none of this join's askings.
            // **In the server's steps**, at its pace over her flight's
            // building (frontend::join_pace): a server run slower than real
            // time flies fewer in the same round trip.
            const double pace =
                frontend::join_pace(join_newest_steps_, join_levers_read_s_,
                                    static_cast<long long>(word.server_steps), arrived_s_);
            const bool from_word = word.join_asked_s.has_value();
            if (joined_levers_) {
                owed = from_word
                           ? frontend::steps_owed_from_word(
                                 *word.join_asked_s, arrived_s_, word.asked_due_on, pace,
                                 static_cast<long long>(sim::most_owed_at_a_join))
                           : *join_round_trip_;
                flight.fly_held_on_law(static_cast<std::size_t>(owed),
                                       frontend::held_as_told(*joined_levers_));
            }
            // And how long after her levers were read this word was, in
            // steps: her flight's building, which begun again on this word
            // and flown no further she would have been placed behind by.
            const auto built = static_cast<long long>(std::llround(
                (arrived_s_ - join_levers_read_s_) * static_cast<double>(sim::steps_per_second)));
            std::printf("glideslope: joined: begun on the word at %.3f s, %lld steps flown on "
                        "from it on her held levers, her levers' round trip; read %lld steps "
                        "after her levers were\n",
                        static_cast<double>(word.server_steps) /
                            static_cast<double>(sim::steps_per_second),
                        owed, built);
            // **How they were counted**, and the round trip at joining that
            // was flown before, for a test to hold the two apart.
            if (from_word) {
                std::printf("glideslope: joined: counted from the word begun on, the server "
                            "reading her asking %d steps from it, at %.3f of this client's "
                            "pace; her levers' round trip at joining %lld steps\n",
                            static_cast<int>(word.asked_due_on), pace, *join_round_trip_);
            } else {
                std::printf("glideslope: joined: counted from her levers' round trip at "
                            "joining, %lld steps: the word begun on answers no asking\n",
                            *join_round_trip_);
            }
            std::fflush(stdout);
            // **Her first correction after joining, said**, as a take-over's
            // is: how far her prediction, begun and flown on, was from the
            // server's at its first word after.
            say_first_correction_ = "joining";
        }
        join_round_trip_.reset();
        // Begun: her levers watched no longer (`join_watching_`).
        if (join_watching_) {
            join_watching_ = false;
            watch(net::no_aircraft);
        }
        if (word.law) {
            std::printf("glideslope: her prediction begun on the server's LAW_STATE at %.3f s: "
                        "stage %u, %zu steps flown on to now\n",
                        word.law->simulation_time_s, static_cast<unsigned>(word.law->stage),
                        flown_on);
            std::fflush(stdout);
        }
        if (word.levers) {
            if (const auto at = flight.flaps_at()) {
                std::printf("glideslope: %s, her prediction's flaps begun at %.4f, "
                            "told %.4f where they are and %.4f the lever; they had been "
                            "%.4f\n",
                            word.let_go ? "let go of" : "taken back", *at,
                            word.levers->flaps_at, word.levers->flaps,
                            flaps_had.value_or(0.0));
                std::fflush(stdout);
            }
        }
        // Started again from it: no word held for the prediction before
        // has a step coming.
        words_.drop("started again");
        return;
    }
    // **Put right once, from the newest word compared** - or read before
    // any could be placed - with every word held and now flown compared
    // first (frontend::OwnWords). A frame whose words are all past the steps
    // flown is put right by none: the next frame, once it has flown them.
    const std::size_t let_go_before = flight.let_go();
    const auto settled = words_.settle(flight.steps_flown(), arrived_s_,
                                       [&](const Words::Placed& p) {
                                           return flight.compare(p.word.motion, *p.at_step, p.word.server_steps);
                                       });
    if (!settled) {
        return;
    }
    const OwnWord& word = settled->word;
    const bool known = flight.clocks_known();
    const auto placed_before = flight.placed_under();
    const auto c =
        flight.reconcile(word.motion, word.last_applied, settled->at_step, word.engine_stopped,
                         word.wrecked, word.stovl_height_asked_ft, word.stovl_carried, word.told);
    if (flight.let_go() != let_go_before) {
        // **Let go of, not finite** (Flight::let_go_if_lost), and started
        // again from the server's word: what was held for it is dropped,
        // and her levers asked, to begin it where her flaps are.
        words_.drop("let go of, not finite");
        notice_let_go(flight);
    }
    ++corrections_;
    // **The first correction since a take-over or a joining again**, said:
    // how far her prediction, begun from her given state and flown on her
    // levers, was from the server's at its first word after.
    // **And how far the clocks' difference moved between the two**: each step
    // is a step's flight in the correction, 0.89 m at a Learjet's 200 knots,
    // and not her prediction's (docs/status, 2026-12-08).
    if (say_first_correction_) {
        if (const auto placed_now = flight.placed_under(); placed_before && placed_now) {
            std::printf("glideslope: the clocks' difference moved %lld steps from %s to the "
                        "first correction after it\n",
                        static_cast<long long>(*placed_now - *placed_before),
                        say_first_correction_);
        }
        std::printf("glideslope: the first correction after %s: %.6f m%s\n",
                    say_first_correction_, c.moved_m, c.snapped ? ", snapped" : "");
        std::fflush(stdout);
        say_first_correction_ = nullptr;
    }
    ++frames_heard_own_;
    // **Across a machine's stall, apart** (frontend::MachineStalls).
    const bool across = stalls_.word(
        static_cast<double>(word.server_steps) / static_cast<double>(sim::steps_per_second));
    if (across) {
        stalls_.corrected(c.moved_m, c.snapped);
    } else {
        double& worst = known ? worst_known_m_ : worst_learning_m_;
        worst = std::max(worst, c.moved_m);
        worst_correction_m_ = std::max(worst_correction_m_, c.moved_m);
        snapped_ += c.snapped ? 1 : 0;
    }
    if (!c.snapped) {
        corrected_ = true;
    }
}

void Online::notice_let_go(const Flight& flight) {
    if (flight.let_go() == let_go_seen_) {
        return;
    }
    const auto lock = held();
    let_go_seen_ = flight.let_go();
    // **Begun again as a take-back is**: from the first word that says her
    // levers, her flaps put where they say. Let go of, her prediction kept
    // the flaps it had - stood where it was lost, while the server's ran on
    // - and would be begun again with them (Flight::let_go_if_lost).
    if (mine_ == net::no_aircraft || own_ai_flying_) {
        return;
    }
    resuming_ = true;
    let_go_resuming_ = true;
    own_word_.reset();
    if (!levers_asked_first_s_) {
        ask_levers(arrived_s_);
    }
}

void Online::frame_took(double local_s, double between_s, double own_s) {
    const auto lock = held();
    stalls_.frame(local_s, between_s, own_s,
                  clock_.known() ? std::optional<double>(clock_.now(local_s)) : std::nullopt);
}

void Online::noticed() {
    // **The learnt landing refused** its own, and why.
    for (net::LearntLandingRefused& refused : session_.take_learnt_refusals()) {
        if (refused.aircraft == mine_) {
            learnt_refused_.push_back(std::move(refused.why));
        }
    }
    // **An instruction for its own aircraft**, as a tower gives one.
    for (net::TrafficInstruction& instruction : session_.take_instructions()) {
        if (instruction.aircraft == mine_) {
            instructions_.push_back(std::move(instruction.what));
        }
    }
    // **What the server's instructor says of its own aircraft's lesson.**
    for (net::LessonTold& lesson : session_.take_lessons()) {
        if (lesson.aircraft == mine_) {
            lessons_.push_back(std::move(lesson));
        }
    }
    // **A take-over refused** is answered: its own is the one it had.
    for (const std::uint8_t refused : session_.take_refusals()) {
        refused_.push_back(refused);
        if (taking_over_ == refused) {
            taking_over_.reset();
        }
    }
    // **Gone back to the old session**: nothing to start again - the same
    // keys, the same aircraft, the server's count of this client's inputs
    // where it was - only the input sent last, for `flown_since_going_back`.
    if (session_.went_back() != went_back_seen_) {
        went_back_seen_ = session_.went_back();
        back_at_ = sequence_;
    }
    if (session_.joined_again() == joined_again_seen_) {
        return;
    }
    joined_again_seen_ = session_.joined_again();
    rejoining_ = true;
    // **What the new session has told, counted from nought**: it is told
    // afresh (net::Told), and a count kept from the old one waited for
    // more `GIVEN_STATE`s than the new had said - the client never took
    // the new aircraft up.
    laws_used_ = 0;
    givens_used_ = 0;
    // **The old session's inputs are not sent into the new one**: each
    // packet carries the last few frames, oldest first, and the new
    // server, given them with the first input after joining again, flew
    // the old aircraft's stick first - her gear, started down on final,
    // raised.
    sending_ = net::InputSender{};
    mine_ = net::no_aircraft;
    taken_.reset();
    // A take-over asked of the old session is lost with it, and the levers
    // asked at a swap.
    taking_over_.reset();
    levers_asked_first_s_.reset();
    taken_at_.reset();
    applied_ = 0;
    own_ai_flying_ = false;
    resuming_ = false;
    let_go_resuming_ = false;
    // The server forgot what the old session rode along in.
    watching_ = net::no_aircraft;
    watched_.clear();
    // **And its clock may have started again**: a server restarted with the
    // same key (`--store`) lets every session go, and counts simulated time
    // from nought. Nothing old is kept to compare with - no update of the
    // old session can open under the new one's keys to be reordered past
    // it - so the clock, the newest word and everything drawn start afresh.
    old_session_s_ = newest_heard_s_;
    newest_heard_s_.reset();
    reconciled_s_.reset();
    let_go_own_word();
    clock_ = net::SessionClock{};
    drawn_at_ = net::ShownClock{};
    origin_.reset();
    shown_.clear();
    wrecked_.clear();
    ai_.clear();
}

void Online::heard(const net::StatePacket& state, double local_s, Flight& flight) {
    // The last update naming the aircraft that is its own, kept for a test
    // that hears it again after a take-over.
    if (late_after_take_over_ && state.yours && mine_ != net::no_aircraft &&
        state.your_aircraft == mine_ &&
        (!reconciled_s_ || state.simulation_time_s > *reconciled_s_)) {
        before_take_over_ = state;
    }
    clock_.heard(state.simulation_time_s, local_s);
    // **Her levers, asked at a swap, asked again once a second until said**:
    // a request past the server's rate is acknowledged and ignored
    // (net/budget.hpp). **Across a take-over or joining again, never given
    // up on**: nothing is sent until they are (`fly`, while `taken_`), and
    // the server holds her on her own levers meanwhile. Given up on after a
    // minute, as it was, she was taken up with the stick of the aircraft
    // left, and its first input lowered the gear of an aircraft taken over
    // as she retracted it (docs/status, 2026-12-06); said once at a minute,
    // for whoever reads why nothing is flown. **Taken back, or resuming
    // after a let-go, given up on after a minute as before**: the stick is
    // already this aircraft's and is sent throughout, and her prediction,
    // waiting on them, begins again with the flaps this client has.
    if (levers_asked_first_s_ && !says_own_levers(state)) {
        const double asked_for_s = local_s - *levers_asked_first_s_;
        if (!taken_ && asked_for_s >= swap_levers_long_after_s) {
            std::printf("glideslope: the server did not say aircraft %u's levers at the "
                        "swap; her flaps begun where this client had them\n",
                        static_cast<unsigned>(mine_));
            std::fflush(stdout);
            levers_said();
        } else {
            if (taken_ && !levers_long_said_ && asked_for_s >= swap_levers_long_after_s) {
                std::printf("glideslope: the server has not said aircraft %u's levers in a "
                            "minute of asking; nothing is sent until it does\n",
                            static_cast<unsigned>(mine_));
                std::fflush(stdout);
                levers_long_said_ = true;
            }
            if (local_s - levers_asked_s_ >= 1.0) {
                send_wire_watch(mine_);
                levers_asked_s_ = local_s;
                ++levers_asks_;
            }
        }
    }
    if (!newest_heard_s_ || state.simulation_time_s > *newest_heard_s_) {
        newest_heard_s_ = state.simulation_time_s;
    }
    // Its own aircraft as this update has it, for its copilot to be told.
    if (!own_heard_ || state.simulation_time_s > own_heard_->first) {
        for (const net::AircraftState& a : state.aircraft) {
            if (a.index == mine_) {
                own_heard_ = std::pair{state.simulation_time_s, a};
            }
        }
    }
    // The watched aircraft's controls, by the time they were true.
    if (state.watched && state.watched->aircraft == watching_) {
        watched_[state.simulation_time_s] = *state.watched;
        ++watched_heard_;
        while (watched_.size() > 64) {
            watched_.erase(watched_.begin());
        }
    }
    // **Joined again, its own is whatever the server now says it is**, the
    // old number or another: made by the caller from this update's motion,
    // as a take-over is. Until the server has said, nothing is put right.
    if (rejoining_ && state.yours && state.your_aircraft != net::no_aircraft &&
        (!reconciled_s_ || state.simulation_time_s > *reconciled_s_)) {
        if (auto joined = joined_by(state)) {
            rejoining_ = false;
            mine_ = state.your_aircraft;
            joined->again = true;
            taken_ = std::move(joined);
            if (taken_->law) {
                laws_used_ = session_.told().law_states_heard();
            }
            taken_at_ = sequence_;
            taken_back_ = false;
            rejoined_ = true;
            resuming_ = false;
            let_go_resuming_ = false;
            reconciled_s_ = state.simulation_time_s;
            let_go_own_word();
            // **And her levers asked**, as at a take-over: where her flaps
            // are on the server, which the flight this client kept from the
            // old session says nothing of. The server forgot what the old
            // session rode along in, so this update cannot say them.
            // **Unless her given state says them** (since protocol 29),
            // as at a take-over: nothing asked.
            if (!levers_given(*taken_)) {
                if (says_own_levers(state)) {
                    taken_->levers = state.watched;
                } else {
                    ask_levers(local_s);
                }
            }
            for (const net::AircraftState& a : state.aircraft) {
                if (a.index == mine_) {
                    own_ai_flying_ = a.controller == net::Controller::ai;
                }
            }
            take_in_everybody(state);
            return;
        }
    }
    // **Another aircraft is this client's own now**: one it took over. The
    // flight is not put right by it - it is another aircraft - but made it,
    // by the caller, from this update's motion. Only by the newest word: one
    // the network held back from before the take-over names the aircraft
    // given up, and would take that over again (the command-line client did,
    // through 200 ms of jitter, 2026-09-26).
    if (state.yours && mine_ != net::no_aircraft && state.your_aircraft != mine_ &&
        state.your_aircraft != net::no_aircraft &&
        (!reconciled_s_ || state.simulation_time_s > *reconciled_s_)) {
        if (auto joined = joined_by(state)) {
            mine_ = state.your_aircraft;
            taken_ = std::move(joined);
            if (taken_->law) {
                laws_used_ = session_.told().law_states_heard();
            }
            taken_at_ = sequence_;
            taken_back_ = false;
            rejoined_ = false;
            taking_over_.reset();
            resuming_ = false;
            let_go_resuming_ = false;
            reconciled_s_ = state.simulation_time_s;
            let_go_own_word();
            // **Riding along in nothing, and her levers asked** - where her
            // flaps are, an AI's S.23 with her motor winding them - unless
            // this update says them already, riding along in her. The
            // caller is not given her until they are said (`taken_over`).
            // **Her given state says them** (since protocol 29), at
            // the step it gives her: nothing is asked, and riding along in
            // nothing is said. Asked by a `WATCH` alone, a client whose
            // asking went unanswered gave up after a minute, and sent the
            // stick of the aircraft it left (docs/status, 2026-12-06).
            const bool riding = state.watched.has_value();
            watching_ = net::no_aircraft;
            watched_.clear();
            // An asking still out - a take-back's - is answered by it too:
            // left out, it would hold her from the caller (`taken_over`).
            if (levers_given(*taken_)) {
                if (levers_asked_first_s_) {
                    levers_said();
                } else if (riding) {
                    send_wire_watch(net::no_aircraft);
                }
            } else if (says_own_levers(state)) {
                taken_->levers = state.watched;
                send_wire_watch(net::no_aircraft);
            } else {
                ask_levers(local_s);
            }
            if (late_after_take_over_ && before_take_over_) {
                hear_again_ = std::move(before_take_over_);
                before_take_over_.reset();
            }
            for (const net::AircraftState& a : state.aircraft) {
                if (a.index == mine_) {
                    own_ai_flying_ = a.controller == net::Controller::ai;
                }
            }
            take_in_everybody(state);
            return;
        }
    }
    // **Its own, from the newest word only**: an update older than one
    // already used would put it back to where the newer one had moved it
    // from, with the inputs since already let go.
    // **A take-over or a join not yet taken up by the caller takes the newest
    // word** - the flight is still the aircraft left behind, and put right by
    // the one taken it snapped by the distance between them, 433 m in a
    // pass of 250 ms (PROJECT_STATUS.md, 2026-09-30); and the caller builds
    // it from the motion given here, which the newest word says best.
    // **Her levers said with the word they are true at**: a newer word
    // without them is not taken over one with them, whose flaps would be
    // begun where they were a word before - the clocks' difference it says
    // is still heard.
    const bool keeps_levers = taken_ && taken_->levers && !says_own_levers(state);
    if (keeps_levers && state.yours && state.your_aircraft == mine_ &&
        state.simulation_time_s > *reconciled_s_) {
        flight.hear_clock(state.last_input_applied, state.yours->steps_into_input,
                          frontend::server_steps_of(state.simulation_time_s));
    } else if (taken_ && state.yours && state.your_aircraft == mine_ &&
        state.simulation_time_s > *reconciled_s_) {
        if (auto newer = joined_by(state)) {
            newer->again = taken_->again;
            if (says_own_levers(state)) {
                newer->levers = state.watched;
                if (levers_asked_first_s_) {
                    levers_said();
                }
            }
            taken_ = std::move(newer);
            if (taken_->law) {
                laws_used_ = session_.told().law_states_heard();
            }
            reconciled_s_ = state.simulation_time_s;
            let_go_own_word();
            // Who flies it, as the word that gave it was read; and what it
            // says of the clocks' difference, which is the connection's and
            // not the aircraft's, as every older word of a frame's does.
            for (const net::AircraftState& a : state.aircraft) {
                if (a.index == mine_) {
                    own_ai_flying_ = a.controller == net::Controller::ai;
                }
            }
            flight.hear_clock(state.last_input_applied, state.yours->steps_into_input,
                              frontend::server_steps_of(state.simulation_time_s));
        }
    } else if (state.yours && state.your_aircraft == mine_ &&
        (!reconciled_s_ || state.simulation_time_s > *reconciled_s_)) {
        // **Who flies it**, by the same newest word: handed to the AI, it is
        // no longer predicted; taken back, it is put where this update says
        // and predicted from there, as at a take-over.
        for (const net::AircraftState& a : state.aircraft) {
            if (a.index != mine_) {
                continue;
            }
            const bool ai = a.controller == net::Controller::ai;
            if (ai != own_ai_flying_) {
                own_ai_flying_ = ai;
                switched_ = true;
                if (!ai) {
                    // Taken back from the AI: begun again from the server's
                    // word, not on the levers she was held on at joining.
                    flight.forget_held();
                    resuming_ = true;
                    let_go_resuming_ = false;
                    taken_back_ = true;
                    rejoined_ = false;
                    taken_at_ = sequence_;
                    // **And her levers asked**, unless this update says
                    // them - riding along in her while the AI flew her -
                    // where her flaps are now: the S.23's motor may have
                    // wound them while the AI had her, and this client's
                    // own were left where she was handed over.
                    if (!says_own_levers(state)) {
                        ask_levers(local_s);
                    }
                }
            }
        }
        // **The first word since joining is where it is**, not a correction:
        // a machine slow to build its flight after joining heard nothing of
        // it for seconds while the server flew it on, and was then put right
        // by the whole way flown - 46 m, too far to hide.
        if (own_ai_flying_) {
            // The AI's: drawn from the updates, below, and not predicted.
            reconciled_s_ = state.simulation_time_s;
            let_go_own_word();
        } else if (own_word_ && own_word_->law && !fresh_law(mine_)) {
            // **Begun from her law already, by a word heard in this pass**:
            // kept. Her law is told once, so a newer word of the same pass
            // has none to begin her with, and letting hers go for it left
            // her never begun again - predicted from where she was handed
            // over, kilometres behind (docs/status/
            // 2027-01-02-taken-back-on-a-law-a-slow-frame-loses-it-no-more.md).
            reconciled_s_ = state.simulation_time_s;
        } else if ((!reconciled_s_ || resuming_ || own_word_) &&
                   net::stovl_height_asked(*state.yours) && !fresh_law(mine_)) {
            // **Taken back with a law flying her**: not predicted until the
            // server's `LAW_STATE` says the whole of it; the next word after
            // it begins her there.
            reconciled_s_ = state.simulation_time_s;
            let_go_own_word();
        } else if (resuming_ && sim::first_not_finite(flight.as_heard(motion_of(*state.yours)))) {
            // **A word not finite is no start**: the next is waited for, as
            // Flight::let_go_if_lost waits, her levers still asked.
            reconciled_s_ = state.simulation_time_s;
            let_go_own_word();
        } else if (resuming_ && levers_asked_first_s_ && !says_own_levers(state)) {
            // **Taken back, and her levers not yet said**: begun from the
            // first word that says them, her flaps where they are then.
            reconciled_s_ = state.simulation_time_s;
            let_go_own_word();
        } else if (own_word_ && own_word_->levers && !says_own_levers(state)) {
            // A newer word without her levers is not taken over the one
            // with them, as at a take-over.
            reconciled_s_ = state.simulation_time_s;
        } else if (!reconciled_s_ || resuming_ || own_word_) {
            // Put there by `hear` from the newest word, when the words
            // heard together are those waiting since it joined.
            reconciled_s_ = state.simulation_time_s;
            OwnWord word;
            if ((resuming_ || own_word_) && (taken_back_ || let_go_resuming_) &&
                says_own_levers(state)) {
                word.levers = state.watched;
                word.let_go = let_go_resuming_;
                if (levers_asked_first_s_) {
                    levers_said();
                }
            }
            resuming_ = false;
            let_go_resuming_ = false;
            // A take-back's `GIVEN_STATE` is not begun from here (its word
            // is the motion), and not left to begin a later take-over of her.
            givens_used_ = session_.told().given_states_heard();
            word.motion = motion_of(*state.yours);
            word.server_steps = frontend::server_steps_of(state.simulation_time_s);
            // **Joining, where it says the server read her asking**: her
            // levers still watched until she is begun (`join_watching_`).
            if (join_watching_) {
                if (const auto asked =
                        frontend::join_levers_asked_s(state.watched, mine_, join_askings_)) {
                    word.join_asked_s = *asked;
                    word.asked_due_on = state.watched->asked_due_on;
                }
            }
            let_go_own_word();
            if (net::stovl_height_asked(*state.yours)) {
                word.law = fresh_law(mine_);
                word.motion = motion_of(word.law->motion);
                laws_used_ = session_.told().law_states_heard();
            }
            own_word_ = word;
        } else {
            // **Put right from the newest of the words heard together**, by
            // `hear`, once they are all heard; each older one says only the
            // clocks' difference.
            reconciled_s_ = state.simulation_time_s;
            const std::uint64_t server_steps = frontend::server_steps_of(state.simulation_time_s);
            const auto own = std::find_if(
                state.aircraft.begin(), state.aircraft.end(),
                [&](const net::AircraftState& a) { return a.index == state.your_aircraft; });
            OwnWord word;
            word.motion = motion_of(*state.yours);
            word.last_applied = state.last_input_applied;
            word.steps_into = state.yours->steps_into_input;
            word.server_steps = server_steps;
            word.stovl_height_asked_ft = net::stovl_height_asked(*state.yours);
            word.stovl_carried = frontend::carried_told(*state.yours);
            word.told = frontend::told_heard(*state.yours);
            if (own != state.aircraft.end() &&
                own->condition == net::Condition::engine_stopped) {
                word.engine_stopped = static_cast<int>(own->stopped_engine);
            }
            word.wrecked =
                own != state.aircraft.end() && own->condition == net::Condition::wrecked;
            own_wrecked_words_ += word.wrecked ? 1 : 0;
            // **Every word read is placed, steers the pace, and is held
            // against where this client had flown by its own step** - at
            // once, or once that step is flown (frontend::OwnWords) - as
            // glideslope_cli's are; the newest compared puts it right, in
            // `hear`.
            const auto at = flight.place(word.last_applied, word.steps_into, word.server_steps);
            flight.pace_by_clocks(arrived_s_, clock_.known()
                                                  ? std::optional<double>(clock_.rate())
                                                  : std::nullopt);
            words_.read(word, at, flight.steps_flown(), arrived_s_,
                        [&](const Words::Placed& p) {
                            return flight.compare(p.word.motion, *p.at_step, p.word.server_steps);
                        });
            if (own_words_ == 0) {
                first_own_word_s_ = state.simulation_time_s;
            }
            last_own_word_s_ = state.simulation_time_s;
            ++own_words_;
            ++own_in_frame_;
        }
    }
    if (state.yours && state.your_aircraft == mine_) {
        applied_ = std::max(applied_, state.last_input_applied);
    }
    take_in_everybody(state);
}

// **Everybody else, to be drawn behind the clock**, and what the server says
// of this client's own - kept whoever flies it, so that handed to the AI it
// is drawn from the updates at once, not from two updates on. Every update
// heard is taken in here, the one that gives this client another aircraft
// too: it is the first to have the aircraft left in it, under the AI's
// number, and the first without the number it had. Skipped, the aircraft
// left was missing and the old number kept until the next update, and W
// pressed in between rode along in an aircraft the server no longer had
// (CI, 2026-10-22).
static_assert(std::tuple_size_v<decltype(net::RemoteState::surfaces_rad)> ==
                  net::carried_surfaces,
              "an interpolated aircraft holds every surface a state update carries");

void Online::take_in_everybody(const net::StatePacket& state) {
    for (const net::AircraftState& a : state.aircraft) {
        if (!origin_) {
            origin_ = world::Ecef{a.x_m, a.y_m, a.z_m};
        }
        net::RemoteState r;
        r.time_s = state.simulation_time_s;
        to_local(*origin_, a.x_m, a.y_m, a.z_m, true, r.north_m, r.east_m, r.down_m);
        to_local(*origin_, static_cast<double>(a.vx_mps), static_cast<double>(a.vy_mps),
                 static_cast<double>(a.vz_mps), false, r.north_mps, r.east_mps, r.down_mps);
        r.heading_deg = static_cast<double>(a.heading_deg);
        r.pitch_deg = static_cast<double>(a.pitch_deg);
        r.roll_deg = static_cast<double>(a.roll_deg);
        for (std::size_t i = 0; i < net::carried_surfaces; ++i) {
            r.surfaces_rad[i] = net::surface_off_the_wire(a.surfaces[i]);
        }
        r.wrecked = a.condition == net::Condition::wrecked;
        shown_[a.index].received(r);
        wrecked_[a.index] = a.condition == net::Condition::wrecked;
        ai_[a.index] = a.controller == net::Controller::ai;
    }
    // One no longer in the updates is no longer in the sky.
    for (auto it = shown_.begin(); it != shown_.end();) {
        const bool still = std::any_of(state.aircraft.begin(), state.aircraft.end(),
                                       [&](const net::AircraftState& a) {
                                           return a.index == it->first;
                                       });
        it = still ? std::next(it) : shown_.erase(it);
    }
}

std::vector<Other> Online::others(double local_s) {
    const auto lock = held();
    std::vector<Other> out;
    if (!clock_.known() || !origin_) {
        return out;
    }
    // **Drawn at a clock that does not step** under long, uneven passes,
    // and the path's velocity at the pace that clock goes (net::ShownClock).
    const double now = drawn_at_.at(local_s, clock_);
    const double drawn_rate = drawn_at_.rate();
    for (auto& [number, shown] : shown_) {
        // Its own is drawn as any other only while the AI flies it.
        if (!shown.known() || (number == mine_ && !own_ai_flying_)) {
            continue;
        }
        const net::RemoteState at = shown.at(now);
        Other o;
        o.number = number;
        const auto found = session_.roster().find(number);
        if (found != session_.roster().end()) {
            o.aircraft_id = found->second.id;
        }
        o.centre = from_local(*origin_, at.north_m, at.east_m, at.down_m);
        o.heading_deg = at.heading_deg;
        o.pitch_deg = at.pitch_deg;
        o.roll_deg = at.roll_deg;
        o.surfaces_rad = at.surfaces_rad;
        o.north_mps = at.north_mps;
        o.east_mps = at.east_mps;
        o.down_mps = at.down_mps;
        // How its path moves, per second of this machine's clock.
        const std::array<double, 3> path = shown.path_velocity();
        const world::Ecef v = world::ned_to_ecef(world::to_geodetic(*origin_), path[0], path[1],
                                                 path[2]);
        o.path_mps = {v.x * drawn_rate, v.y * drawn_rate, v.z * drawn_rate};
        o.ai_flying = ai_[number];
        o.wrecked = wrecked_[number];
        out.push_back(o);
    }
    return out;
}

void Online::watch(std::uint8_t number) {
    const auto lock = held();
    send_watch(number);
}

void Online::send_watch(std::uint8_t number) {
    watching_ = number;
    watched_.clear();
    // While her levers are asked at a swap, the wire rides in her, and in
    // this once they are said (`levers_said`).
    if (!levers_asked_first_s_) {
        send_wire_watch(number);
    }
}

void Online::ask_own_levers_numbered(double local_s) {
    watching_ = mine_;
    watched_.clear();
    join_asked_ = static_cast<std::uint16_t>(join_asked_ == 65535 ? 1 : join_asked_ + 1);
    join_askings_[join_asked_] = local_s;
    send_wire_watch(mine_, join_asked_);
}

void Online::send_wire_watch(std::uint8_t number, std::uint16_t asking) {
    net::Watch w;
    w.aircraft = number;
    w.asking = asking;
    const std::vector<std::uint8_t> body = net::write(w);
    session_.send_message(std::span<const std::uint8_t>(body.data(), body.size()));
}

void Online::ask_levers(double local_s) {
    levers_asked_first_s_ = local_s;
    levers_asked_s_ = local_s;
    levers_asks_ = 1;
    levers_long_said_ = false;
    send_wire_watch(mine_);
}

bool Online::levers_given(Joined& joined) {
    if (!joined.given) {
        return false;
    }
    joined.levers = joined.given->levers;
    std::printf("glideslope: aircraft %u's levers said by her given state at %.3f s\n",
                static_cast<unsigned>(joined.number), joined.given->simulation_time_s);
    std::fflush(stdout);
    return true;
}

void Online::levers_said() {
    if (levers_unsaid_asks_ > 0 && levers_asked_first_s_) {
        std::printf("glideslope: aircraft %u's levers said by a WATCH, asked %u times\n",
                    static_cast<unsigned>(mine_), levers_asks_);
        std::fflush(stdout);
    }
    levers_asked_first_s_.reset();
    send_wire_watch(watching_);
}

std::optional<net::Watched> Online::watched_controls(double local_s) const {
    if (!clock_.known() || watched_.empty()) {
        return std::nullopt;
    }
    // At the clock the aircraft watched is drawn at, so that its gauges
    // move with it.
    const double at = drawn_at_.peek(local_s, clock_) - net::shown_behind_s;
    const auto after = watched_.lower_bound(at);
    if (after == watched_.end()) {
        // Past the newest: held where it was, as a gauge would be.
        return watched_.rbegin()->second;
    }
    if (after == watched_.begin()) {
        // **Before the oldest kept: held there**, as past the newest. A client
        // whose clock runs more than the 64 kept behind them - a slow debug
        // build on a Windows runner did - would otherwise show no controls at
        // all, for as long as it ran.
        return watched_.begin()->second;
    }
    const auto before = std::prev(after);
    const double span = after->first - before->first;
    const double k = span > 0.0 ? (at - before->first) / span : 0.0;
    const auto mix = [k](double a, double b) { return a + k * (b - a); };
    net::Watched out = before->second;
    out.aileron = mix(before->second.aileron, after->second.aileron);
    out.elevator = mix(before->second.elevator, after->second.elevator);
    out.rudder = mix(before->second.rudder, after->second.rudder);
    out.throttle = mix(before->second.throttle, after->second.throttle);
    out.flaps = mix(before->second.flaps, after->second.flaps);
    out.flaps_at = mix(before->second.flaps_at, after->second.flaps_at);
    out.pitch_trim = mix(before->second.pitch_trim, after->second.pitch_trim);
    out.roll_trim = mix(before->second.roll_trim, after->second.roll_trim);
    out.yaw_trim = mix(before->second.yaw_trim, after->second.yaw_trim);
    if (before->second.speedbrake && after->second.speedbrake) {
        out.speedbrake = mix(*before->second.speedbrake, *after->second.speedbrake);
    }
    return out;
}

bool Online::take_over(std::uint8_t number) {
    const auto lock = held();
    if (number == mine_) {
        return false;
    }
    net::ControllerSwap swap;
    swap.aircraft = number;
    swap.to = net::Controller::person;
    const std::vector<std::uint8_t> body = net::write(swap);
    if (take_overs_late_) {
        asking_held_ = body;
        asking_held_from_s_.reset();
    } else if (!session_.send_message(
                   std::span<const std::uint8_t>(body.data(), body.size()))) {
        return false;
    }
    taking_over_ = number;
    return true;
}

void Online::send_route(net::CopilotRoute route) {
    const auto lock = held();
    route.aircraft = mine_;
    const std::vector<std::uint8_t> body = net::write(route);
    session_.send_message(std::span<const std::uint8_t>(body.data(), body.size()));
}

void Online::hand_over(bool to_ai) {
    const auto lock = held();
    net::ControllerSwap swap;
    swap.aircraft = mine_;
    swap.to = to_ai ? net::Controller::ai : net::Controller::person;
    const std::vector<std::uint8_t> body = net::write(swap);
    session_.send_message(std::span<const std::uint8_t>(body.data(), body.size()));
}

void Online::ask_lesson(const std::string& id) {
    const auto lock = held();
    net::AskLesson ask;
    ask.aircraft = mine_;
    ask.lesson = id;
    const std::vector<std::uint8_t> body = net::write(ask);
    session_.send_message(std::span<const std::uint8_t>(body.data(), body.size()));
}

std::vector<net::LessonTold> Online::lessons() {
    const auto lock = held();
    std::vector<net::LessonTold> out;
    out.swap(lessons_);
    return out;
}

void Online::hand_to_learnt() {
    const auto lock = held();
    net::ControllerSwap swap;
    swap.aircraft = mine_;
    swap.to = net::Controller::learnt_landing;
    const std::vector<std::uint8_t> body = net::write(swap);
    session_.send_message(std::span<const std::uint8_t>(body.data(), body.size()));
}

bool Online::own_learnt_landing() {
    const auto lock = held();
    return own_ai_flying_ && session_.last_swap(mine_) == net::Controller::learnt_landing;
}

std::optional<Online::OwnLoading> Online::own_loading() const {
    const auto lock = held();
    if (mine_ == net::no_aircraft || taken_ || rejoining_) {
        return std::nullopt;
    }
    const auto found = session_.roster().find(mine_);
    if (found == session_.roster().end()) {
        return std::nullopt;
    }
    return OwnLoading{found->second.id, found->second.loading,
                      session_.introductions(mine_), found->second.tank_lbs};
}

std::optional<Joined> Online::taken_over() {
    const auto lock = held();
    // **Not until her levers are said**, asked at a take-over or at joining
    // again: never given up on (`heard`).
    if (taken_ && levers_asked_first_s_) {
        return std::nullopt;
    }
    std::optional<Joined> out;
    out.swap(taken_);
    if (out) {
        givens_used_ = session_.told().given_states_heard();
        first_since_rejoined_ = out->again;
        say_first_after_ = out->again ? "joining again" : "the take-over";
        say_first_correction_ = say_first_after_;
    }
    return out;
}

} // namespace glideslope::client
