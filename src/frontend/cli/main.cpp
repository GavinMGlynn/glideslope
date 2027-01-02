// glideslope_cli - the simulation with no window.
//
// It links the simulation and nothing presentational, which is what makes it
// the proof that the simulation can run where there is no window: in CI, in a
// test, and inside the server.

#include "copilot/planner.hpp"
#include "frontend/cli/fly_copilot.hpp"
#include "frontend/after_a_slip.hpp"
#include "frontend/briefs.hpp"
#include "frontend/held_levers.hpp"
#include "frontend/law_told.hpp"
#include "frontend/taken_over.hpp"
#include "net/budget.hpp"
#include "frontend/players_copilot.hpp"
#include "frontend/route_file.hpp"
#include "frontend/fetchers_left.hpp"
#include "frontend/same_air.hpp"
#include "frontend/machine_stalls.hpp"
#include "frontend/steps_counted.hpp"
#include "frontend/own_words.hpp"
#include "frontend/sent_stamp.hpp"
#include "frontend/shown.hpp"
#include "frontend/test_pilot.hpp"
#include "net/told.hpp"
#include "copilot/provider.hpp"
#include "net/handshake.hpp"
#include "platform/end_process.hpp"
#include "platform/closed_pipes.hpp"
#include "platform/whole_lines.hpp"
#include "platform/cpu_time.hpp"
#include "platform/nan_trap.hpp"
#include "platform/no_crash_dialogs.hpp"
#include "net/inputs.hpp"
#include "net/interpolation.hpp"
#include "sim/terrain.hpp"
#include "sim/pacing.hpp"
#include "sim/prediction.hpp"
#include "net/inside.hpp"
#include "net/keys.hpp"
#include "net/messages.hpp"
#include "net/protocol.hpp"
#include "net/reliable.hpp"
#include "net/sealing.hpp"
#include "net/session.hpp"
#include "net/state.hpp"
#include "platform/http.hpp"
#include "platform/socket.hpp"
#include "platform/paths.hpp"
#include "sim/aircraft.hpp"
#include "sim/catalogue.hpp"
#include "sim/controller.hpp"
#include "sim/crash.hpp"
#include "sim/departure.hpp"
#include "sim/figures.hpp"
#include "sim/fixed_step.hpp"
#include "sim/instructor.hpp"
#include "sim/lander.hpp"
#include "sim/learnt.hpp"
#include "sim/orbit_trial.hpp"
#include "sim/takeoff_trial.hpp"
#include "sim/weather.hpp"
#include "sim/selftest.hpp"
#include "sim/version.hpp"
#include "world/dem.hpp"
#include "world/geodesy.hpp"
#include "world/download.hpp"
#include "world/metar.hpp"
#include "world/runway_ground.hpp"
#include "world/runways.hpp"
#include "world/sky.hpp"
#include "world/weather.hpp"
#include "world/winds_aloft.hpp"

#include <algorithm>
#include <cctype>
#include <atomic>
#include <optional>
#include <memory>
#include <array>
#include <chrono>
#include <cinttypes>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <future>
#include <mutex>
#include <condition_variable>
#include <iterator>
#include <limits>
#include <deque>
#include <functional>
#include <map>
#include <set>
#include <span>
#include <stdexcept>
#include <thread>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

// **A player's copilot, asked by this client** (`connect ... --copilot`):
// the model asked here, with the player's key, and only the route it answers
// sent to the server (`COPILOT_ROUTE`). Set from the command line; the
// connection it rides is in `stay`.
struct ConnectCopilot {
    std::optional<glideslope::frontend::PlayersCopilotOptions> options;
    double at_s = 0.0;   // asked when the session's clock reaches this
    int answers = 1;     // leaves once this many are answered...
    double stay_s = 60.0; // ...and this long after the last route sent
    std::string route_file; // or, sent as it is: a route the model never saw
    bool route_for_another = false; // ...for another aircraft's number
    bool route_when_wrecked = false; // ...once its own is a wreck
    // Which station's runways its copilot was last told
    // (frontend::told_by_nearest), said when it changes.
    std::string told_by;
    // **The model that plans its aircraft when it is handed to the AI**
    // (`--hand-over-model P[:MODEL]`, with `--hand-over-at`): none, the
    // default, or a copilot made - for the aircraft the server says is its
    // own, told the data's hand-over words - and asked as it is handed
    // over. Refused, for want of a key, it says so, and the hand-over goes
    // ahead as with none.
    std::optional<glideslope::frontend::HandOverModel> hand_over;
    bool provider_given = false; // --copilot-provider or --copilot-model
    bool hand_over_tried = false; // the copilot for it made, or refused
    std::string hand_over_refused;
    // Taken back (`--take-back-at`): it leaves `stay_s` of the session's
    // clock after an update first shows its player with it again.
    bool taken_back = false;
    // Or taken back as soon as its copilot has a routine look out
    // (`--take-back-while-looking`): the answer to it then comes after the
    // take-back, whatever the machine's speed.
    bool take_back_while_looking = false;
    std::optional<double> back_since_s;
    // Held by the AI with no model planning it: from when the update first
    // shows the AI flying it, how it was flying, for what is said at the end.
    std::optional<double> held_since_s;
    double held_heading_deg = 0.0;
    double held_height_ft = 0.0;
    std::unique_ptr<glideslope::frontend::PlayersCopilot> seat;
    bool asked = false;
    bool route_sent = false;
    std::optional<double> sent_at_s;
    // **Gone once its route has her at rest** (`--copilot-until-at-rest`):
    // a route ending in a landing, flown by the AI and still - under
    // 0.1 m/s for two seconds of the session's clock, as `--until-landed`
    // asks of a learnt landing - and it leaves then, not `stay_s` after the
    // route: an event, not a time. `stay_s` is still the most it waits.
    bool until_at_rest = false;
    double rest_from_s = -1.0;
    bool done = false;
};
ConnectCopilot connect_copilot;

// **A test flag's work (`--flood`)**: a client sending faster than the
// server's stated rates (net/budget.hpp), to be held to them. Once the server
// has applied an input of its own - it is in a session, flying - it sends
// `pings` sealed `PING`s at `pings_per_second`, then knocks with one more
// token every quarter of a second until that is answered - the server has
// read everything before it - and a second after that sends `requests`
// requests at once (`WATCH`, the cheapest); once they are all acknowledged it
// leaves. It says how many of the pings were answered, and over how long
// they went.
struct ConnectFlood {
    bool on = false;
    static constexpr int pings = 1000;
    static constexpr double pings_per_second = 1000.0;
    static constexpr int requests = 50;
    static constexpr std::uint64_t first_token = 1ull << 40;
    static constexpr std::uint64_t last_token = (1ull << 40) + 1000000;
    std::optional<double> began_s;
    int sent = 0;
    double took_s = 0.0;
    int answered = 0;
    bool asked = false;
    double knocked_s = -1.0;
    bool last_answered = false;
    std::optional<double> answered_at_s;
    bool done = false;
};
ConnectFlood connect_flood;

// **The learnt landing asked for** (`--learnt-landing-at S`): S seconds
// of the session's clock after its aircraft is given (at joining, or once its
// turn on final has come), its own aircraft is asked to be handed to the
// landing learnt by reinforcement learning; with `--until-landed`, it leaves
// once the server has said the learnt landing has it and an update shows it
// at rest.
struct ConnectLearnt {
    double at_s = -1.0;
    bool asked = false;
    bool until_landed = false;
    // `--until-answered`: it leaves once the server has answered - handed it
    // to the learnt landing, or refused and said why - a player who goes,
    // leaving the final to the next.
    bool until_answered = false;
    bool refused = false; // the server said so
    bool handed = false; // the server said so
    bool landed = false; // and updates showed it at rest since, two seconds
    double rest_from_s = -1.0; // when they began to, on the session's clock
    // When its aircraft was given, on this client's clock since joining:
    // said, when it was late.
    double given_up_s = -1.0;
    // **And on the session's clock**: the time of the first update that
    // names it as this client's - what the learnt landing's S is counted
    // from, to the newest update's. Counted on this client's own clock from
    // when it first read that update, S began as late as this client was
    // to read it: on a debug runner, a PA-28 started 5 kt behind to be at
    // her gate for 30 s was asked for about 33.4 s after the server started
    // her, at the gate's near edge (CI run 43538125107).
    double given_session_s = -1.0;
};
ConnectLearnt connect_learnt;

// **A test flag's work (`--ask-lesson-at S ID`)**: S seconds after joining,
// once it knows its own aircraft, it asks for lesson ID for her
// (`ASK_LESSON`), says what the server tells of it (`LESSON`), and leaves
// once told it is handed over to her, or that it was refused or ended - a
// player who asked and watched the instructor fly it.
struct ConnectLesson {
    double at_s = -1.0;
    std::string id;
    // How many times at once (`--ask-lesson-times N`), as a client that
    // floods its server with them: it leaves once all but one have been
    // refused or ended.
    std::size_t times = 1;
    std::size_t told_over = 0;
    bool asked = false;
    bool over = false; // handed over, refused or ended, as told
};
ConnectLesson connect_lesson;

// **A test flag's work (`--until-engine-compared N`)**: with `--predict`, stay
// until N updates have been compared since the server said this client's
// engine had stopped - the event a test of predicting a stopped engine
// waits for, not a time.
std::size_t connect_until_engine_compared = 0;
// **And (`--until-compared N`)** until N updates have been compared at all,
// once the clocks' difference is known - what a test of the prediction's
// error waits for.
std::size_t connect_until_compared = 0;
// **(`--until-compared-on-law N`)**: the same, counted only once its
// prediction has begun on a law the server told it (`LAW_STATE`) - given
// her by a take-over or a take-back, not as it joined.
std::size_t connect_until_compared_on_law = 0;
// **(`--until-law-decided`)**: with `--until-compared-on-law`, and until the
// law told has asked a hover or let her go converted - the server's too,
// as its word says no law flies her - as a person taking her back
// converting back waits to see which (server_stovl_take_over.cmake).
bool connect_until_law_decided = false;
// **(`--until-compared-on-ground N`)**: the same, counted only once every
// tile its air's ground asked for has arrived (`note_ground_had`) - what a
// test of a client joining with no tiles cached waits for, however long the
// tiles take (server_tiles_arrive.cmake).
std::size_t connect_until_compared_on_ground = 0;
// **(`--unpaced`)**: with `--predict`, fly at this machine's pace, not
// steered to the server's (sim::Pacing) - what a test shows going wrong.
bool connect_unpaced = false;
// **(`--test-begin-held S`)**: with `--predict --from-held`, her prediction
// is begun S seconds after her levers were first read, the words read and
// counted meanwhile - a flight slow to build, as the window's is held
// (`--slow-start`).
double connect_begin_held_s = 0.0;
// **(`--stopped-once S MS`)**: at S seconds on the session's clock, as it
// reckons it predicting, it runs nothing for MS milliseconds - reads, sends
// and flies nothing - as a machine that stops it does (GitHub's Windows
// runners did for 3.5 s, 2026-10-21); a server told the same moment
// (`--test-stopped-once`) is stopped with it, a whole machine's stall. The
// time is not counted as its own (`Predicting::pass`): to it, it is the
// machine's. A test's stall, built rather than waited for. Negative: none.
// **Stopped with a word waiting unread**: on the first pass from S that comes
// straight after a datagram was read, so that what came meanwhile is behind
// one still in the socket - the order that named macOS's stall after its
// words had been heard (Predicting::pass); a stall on an idle pass is the
// easy one.
double connect_stopped_once_at_s = -1.0;
double connect_stopped_once_ms = 0.0;
// **(`--stopped-sending S MS`)**: the same stop, but made between flying the
// steps owed on one input and sending the next - where a machine too slow
// for its prediction, or one that takes its CPU away part-way through a
// pass, stops it: the next input leaves MS later than the step it is flown
// from. Its first pass from S on; counted the machine's, as above.
double connect_stopped_sending_at_s = -1.0;
double connect_stopped_sending_ms = 0.0;
// **(`--slow-steps US`)**: with `--predict`, every step its prediction flies -
// forward, or again in putting it right - takes US microseconds more of this
// client's own CPU time, spent busy: a machine too slow for its own
// prediction, built on any machine, as a debug build on a starved runner is
// (docs/status, 2026-10-23). Its own time, so never a machine's stall.
double connect_slow_step_s = 0.0;
// **(`--slow-write S MS`)**: the first write of its track (`--track`) to
// reach the system S seconds or more after the file was opened is held MS
// milliseconds, as a runner's disk holds one up (macOS, 2026-11-25: 297 ms
// in a write, a frame 315 ms late). A test's slow disk, built rather than
// waited for. Negative: none.
double connect_slow_write_after_s = -1.0;
double connect_slow_write_ms = 0.0;
// **(`--test-nan-at S`)**: with `--predict`, the first step its prediction
// flies at or after S seconds of this client's clock is given a NaN for its
// elevator - put into the predicted aircraft's input path only, never sent -
// so that a test sees the prediction let go of and started again from the
// server's word (sim::Prediction::lost) rather than flown into JSBSim.
double connect_nan_at_s = -1.0;
// **(`--trap-nan`)**: a NaN made, or an abort, says where and what
// (platform/nan_trap.hpp), with every number not finite of the aircraft
// being predicted, named (`trap_aircraft`).
bool connect_trap_nan = false;
// The aircraft this client is predicting, for the trap to name its numbers.
const glideslope::sim::Aircraft* trap_aircraft = nullptr;
void say_trapped_aircraft() {
    if (trap_aircraft == nullptr) {
        std::fputs("nan trap: no aircraft being predicted\n", stderr);
        return;
    }
    const auto names = trap_aircraft->not_finite_numbers(32);
    std::fprintf(stderr, "nan trap: %zu of the predicted aircraft's numbers not finite%s\n",
                 names.size(), names.size() == 32 ? " (the first 32)" : "");
    for (const std::string& n : names) {
        std::fprintf(stderr, "nan trap:   %s\n", n.c_str());
    }
}

// **Spends `s` seconds of this thread's time busy** (`--slow-steps`).
void busy_for(double s) {
    if (!(s > 0.0)) {
        return;
    }
    const auto until = std::chrono::steady_clock::now() + std::chrono::duration<double>(s);
    volatile std::uint64_t spun = 0;
    while (std::chrono::steady_clock::now() < until) {
        spun = spun + 1;
    }
}
// **(`--stovl-land`)**: with `--predict`, its pilot selects STOVL mode five
// seconds in, with the stick full forward and the lever left where it is, so that
// its F-35B is flown by her transition law - converted, slowed to a hover,
// let down and landed where she is light enough to hover, held wing-borne
// at her conversion speed and let down to her least conversion height
// where she is not - on the server and in this client's prediction, which
// meets the DEM the server does; it leaves once its prediction is down and
// the server's word has her at rest, or as `--until-compared` says.
bool connect_stovl_land = false;
// **(`--stovl-at-once`)**: with `--stovl-land`, STOVL mode is selected with
// its very first input, as by a player who joins already holding the
// selector; and it joins as the windowed client does: it asks the server
// for its own aircraft's levers (`WATCH`), sends nothing until it has them,
// and begins its prediction on them (sim::Prediction::held_by_server). It
// says the throttle integral its law was made with, and at which input.
bool connect_stovl_at_once = false;
// **(`--slow-preparation MS`)**: with `--stovl-land`, the ground it lands on
// takes MS milliseconds longer to prepare, as on a machine too busy to read
// its files at speed - for a test that the preparation never leaves its
// session silent long enough for the server to let it go.
double connect_slow_preparation_ms = 0.0;
// **(`--spend-requests-first`)**: with `--stovl-at-once`, eight requests of
// nothing (`WATCH` of no aircraft) go just before the first asking for its
// levers - the server's whole second of requests, so that the asking is
// acknowledged and ignored (net/budget.hpp), as a player pressing keys while
// joining could make it.
bool connect_spend_requests_first = false;
// **(`--test-keep-ground`)**: the ground prepared for a prediction or a
// STOVL landing kept to the program's end, as it was before it was let go
// of (main) - for the test that sees the program's end say its tile fetcher
// is still alive (client_ends_with_no_fetcher.cmake).
bool connect_keep_ground = false;

// **The ground a STOVL landing is flown onto** (`--stovl-land`), and a
// prediction's air is flown over (`--predict`): the DEM's coverage, its
// tiles, the geoid and the runways, as the server collides on.
struct StovlGround {
    std::unique_ptr<glideslope::world::DemCoverage> coverage;
    std::unique_ptr<glideslope::world::DownloadedTiles> tiles;
    std::unique_ptr<glideslope::world::Geoid> geoid;
    std::shared_ptr<glideslope::world::CollisionGround> collision;
    // Its tiles for the air, fetched ahead (frontend::air_ground).
    std::shared_ptr<glideslope::world::TilesAhead> air_tiles;
};

// **Prepared before joining, not after.** Reading it takes 0.8 s in an idle
// debug build and 5.6 to 7 s on a busy one; prepared after the handshake,
// the client said nothing meanwhile and a server with a five-second timeout
// let it go before its first word (2026-10-23, CI's Ubuntu debug and here).
std::shared_ptr<const StovlGround> prepare_stovl_ground() {
    if (connect_slow_preparation_ms > 0.0) {
        std::this_thread::sleep_for(
            std::chrono::duration<double, std::milli>(connect_slow_preparation_ms));
    }
    auto g = std::make_shared<StovlGround>();
    const std::filesystem::path data = glideslope::platform::data_directory();
    std::ifstream coverage_file(data / "dem" / "coverage.txt", std::ios::binary);
    if (!coverage_file) {
        throw std::runtime_error("cannot read " + (data / "dem" / "coverage.txt").string());
    }
    const std::filesystem::path cache = glideslope::platform::cache_directory();
    const glideslope::world::Fetch fetch = glideslope::world::http_fetch();
    if (const auto said = glideslope::frontend::dem_source_said()) {
        std::fprintf(stderr, "glideslope_cli: %s\n", said->c_str());
    }
    g->coverage = std::make_unique<glideslope::world::DemCoverage>(
        std::string(std::istreambuf_iterator<char>(coverage_file), {}));
    g->tiles = std::make_unique<glideslope::world::DownloadedTiles>(cache, fetch);
    g->geoid = std::make_unique<glideslope::world::Geoid>(
        glideslope::world::egm2008_geoid(cache, fetch));
    g->collision = std::make_shared<glideslope::world::CollisionGround>(
        std::make_shared<glideslope::world::Dem>(*g->coverage, *g->tiles, g->geoid.get()),
        glideslope::world::runway_surfaces(data));
    g->air_tiles = std::make_shared<glideslope::world::TilesAhead>(*g->coverage, cache, fetch);
    return g;
}
// Prepared by `connect` before it sends its initiation, for every stay.
std::shared_ptr<const StovlGround> connect_stovl_ground;
// **(`--stovl-level`)**: with `--stovl-land`, the stick centred once STOVL
// mode is selected, not full forward: she holds the height she was at,
// converts and slows to a hover and holds it, and does not let down.
// **(`--stovl-bank-at N`)**: and N inputs after the selection, the stick
// full right for two seconds (60 inputs) and centred again - jet-borne her
// law holds the 20 degrees of bank that leaves (sim::Transition). For a
// client joining her mid-bank (server_stovl_join.cmake).
bool connect_stovl_level = false;
long connect_stovl_bank_at = -1;
// **(`--leave-once-bank-held`)**: with `--stovl-bank-at`, it leaves once
// her law holds the bank that left and the server has applied the input
// that centred the stick - the event a client joining her mid-bank waits
// for (server_stovl_join.cmake), not a time.
bool connect_leave_once_bank_held = false;
// **(`--stovl-off-braked-at N`)**: with `--stovl-land`, from N inputs after
// the selection her selector off and her brakes on - the left at 0.8, the
// right at 0.6 - so that her law converts her back, and still flies her.
// **(`--stovl-braked-at N`)**: the same brakes from N inputs after the
// selection, her selector left on: at a loading too heavy to hover, her law
// asks wing-borne flight with her selector held on.
// **(`--leave-once-braked`)**: with either, it leaves once the server has
// applied the first such input and her law still flies her: the event a
// client joining her on her key then waits for
// (server_stovl_join.cmake's braked and heavy scenes), not a time.
// **(`--stovl-off-braked-below KT`)**: with `--stovl-off-braked-at`, not
// from N inputs after the selection but from the first input past them at
// which her law flies her jet-borne under KT KCAS: an event, so that her
// conversion back takes as long as the scene needs. Put off 70 s after
// selecting she was at 199 KCAS, a knot under her conversion speed, and
// converted back seconds later - wing-borne, the controls her joining
// client's hands-off stick, and into the ground (client_stovl_join.cmake's
// braked scene; docs/status/2026-12-16-the-windowed-braked-join-scene-keeps-
// her-off-the-ground.md).
long connect_stovl_off_braked_at = -1;
double connect_stovl_off_braked_below_kcas = -1.0;
bool connect_stovl_selector_stays = false;
bool connect_leave_once_braked = false;
// **(`--until-rolled N S`)**: with `--fly`, it leaves once the server's word
// has had N players' aircraft, its own among them, each rolled past 90
// degrees, and S more seconds have passed on the session's clock, SECONDS
// only the most. The event a test of a server behind real time waits for
// (server_behind.cmake), not a wall-clock time, which a slow runner's server
// could fly too little of; and every player's, so that none leaves before
// the last has joined and flown.
int connect_until_rolled = 0;
double connect_until_rolled_then_s = 0.0;
// **(`--when-hovering`)**: `--take-over-at` and `--take-back-at` then name the
// earliest time only: the take-over waits until the AI aircraft it would take
// has been hovering - under half a metre a second, flying - for three seconds
// of the session's clock, and the take-back until its own, handed to the AI,
// has been. An event, not a time (server_stovl_take_over.cmake).
bool connect_when_hovering = false;
// **(`--hand-over-when-slowing`)**: `--hand-over-at` names the earliest time
// only; the hand-over waits until its prediction is converted and slowing
// through 120 knots to a hover (server_stovl_take_over.cmake).
bool connect_hand_over_when_slowing = false;
// **(`--when-converting-back`)**: `--take-back-at` names the earliest time
// only; the take-back waits until its own aircraft, handed to the AI, a law
// still flying her (her motion's height asked said), is going 10 m/s faster
// than the least she has gone since the hand-over: slowed, and gathering
// speed again as the AI converts her back. An event, not a time
// (server_stovl_take_over.cmake). **(`--selector-off-once-handed-over`)**:
// with `--stovl-land`, its pilot's STOVL selector is off from the hand-over
// on, the rest of the stick as it was: a person taking her back on a
// conventional selector, who moves the lever once she is converted back.
bool connect_when_converting_back = false;
bool connect_selector_off_once_handed_over = false;
// **(`--from-held`)**: with `--predict`, it joins as the windowed client does
// - asking for its own aircraft's levers (`WATCH`), sending nothing until it
// has them, its prediction begun on them - and every input it sends is what
// the server held her on, every control kept (frontend::keep_held): a player
// who touches nothing. **(`--nudge`)**: and her first inputs move the stick
// back and right a fortieth for half a second, then centre the stick and
// pedals.
bool connect_from_held = false;
bool connect_nudge = false;
// **(`--gear up|down`)**: where its own pilot - `--fly`'s stick, or
// `--predict`'s test pilot (frontend::test_pilot) - holds her gear lever.
// **Stated by every client that flies her so**, and refused unstated: this
// client cannot know her start before her first input (a player joins
// airborne with her gear up, or on final with it down), and sim::Controls'
// own gear is down, which flew every multi-process test's aircraft
// gear-down from her first input until 2026-12-02. `--from-held` flies the
// gear the server held her on, and `--stovl-land` lands her on it: neither
// takes this.
std::optional<double> connect_gear;
// `--gear up|down` read at `args[i]`, moving `i` past it: false where it is
// not that, and exit code 2, said, in `refused` where its word is neither.
bool read_connect_gear(const std::vector<std::string_view>& args, std::size_t& i, int& refused) {
    if (args[i] != "--gear" || i + 1 >= args.size()) {
        return false;
    }
    const std::string_view gear = args[++i];
    if (gear != "up" && gear != "down") {
        std::fprintf(stderr, "glideslope_cli: --gear is up or down\n");
        refused = 2;
    }
    connect_gear = gear == "down" ? 1.0 : 0.0;
    return true;
}
// A short form's `--fly` without `--gear`, refused, said; 0 where it is not.
int fly_states_gear(bool fly) {
    if (fly && !connect_gear) {
        std::fprintf(stderr, "glideslope_cli: a client that flies her states her "
                             "gear: --gear up or --gear down\n");
        return 2;
    }
    if (!fly && connect_gear) {
        std::fprintf(stderr, "glideslope_cli: --gear is for its own pilot, with --fly\n");
        return 2;
    }
    return 0;
}
// **(`--flap-lever-at S LEVER`)**: from S seconds in, its flap lever is
// LEVER, 0 up to 1 down, whatever else it sends - a player's own hand on
// it, for a test whose aircraft must have her flaps moving when she is
// taken back (cli_swaps_every_aircrafts_flaps.cmake).
double connect_flap_lever_at_s = -1.0;
double connect_flap_lever = 0.0;
// **(`--swaps-since-lever`)**: with `--flap-lever-at`, `--hand-over-at` and
// `--take-back-at` count on the session's clock from the server's first word
// having applied an input with that lever, not on this machine's from its
// joining - on which a client held up as it joined did all three at once,
// and the S.23's flaps had half a second to move (docs/status, 2026-12-08).
bool connect_swaps_since_lever = false;
// **(`--until-held S`)**: stay until its own aircraft has been heard for S
// seconds of the session's clock, and say how high she was when first heard
// and how low and how high she went since - what a test of an aircraft left
// untouched holding her height reads, on simulated time.
struct ConnectHeld {
    double for_s = 0.0;
    double from_s = -1.0; // the session's clock when she was first heard
    double to_s = -1.0;
    double first_m = 0.0;
    double lowest_m = 0.0;
    double highest_m = 0.0;
    // Her attitude meanwhile: her pitch's least and most, and her bank's
    // most either way, degrees.
    double lowest_pitch_deg = 0.0;
    double highest_pitch_deg = 0.0;
    double most_bank_deg = 0.0;
    bool done = false;
};
ConnectHeld connect_held;

// **The aeroplane asked for** (`connect --aircraft ID`), by its catalogue id,
// in the initiation's payload (net::write_asked_aircraft) - the first and any
// joining again. Empty: none asked, the server's plan's.
std::vector<std::uint8_t> connect_asked_aircraft;
// **And the loading asked for with it** (`connect --loading NAME`, after
// `--aircraft`), by its name in her figures file - `vertical_landing`, an
// F-35B light enough to hover - in the same payload (protocol 14).
std::string connect_asked_id;
std::string connect_asked_loading;
// **A test flag's work (`--layout WHICH`)**: the controls' layout this
// client says as it joins (net::write_joining), as a client of another
// layout would; nothing, an empty payload, which says none.
std::optional<std::uint32_t> connect_layout = glideslope::sim::control_layout;
// **The initiation's payload**: the layout said first, then the aeroplane.
std::vector<std::uint8_t> connect_payload() {
    if (!connect_layout) {
        return {};
    }
    return glideslope::net::write_joining(
        *connect_layout,
        std::span<const std::uint8_t>(connect_asked_aircraft.data(), connect_asked_aircraft.size()));
}

// **`--layout WHICH`, read**: `none`; eight hex digits, a fingerprint as
// given; `swap:I:J`, this build's controls with the I-th and J-th swapped;
// `without:I`, with the I-th left out; `with:NAME`, with one more, NAME,
// last. Anything else is an error, said, rather than a guess.
std::optional<std::string> read_layout_flag(const std::string& text,
                                            std::optional<std::uint32_t>& out) {
    namespace sim = glideslope::sim;
    const auto index = [](const std::string& s) -> std::optional<std::size_t> {
        if (s.empty() || s.size() > 2 ||
            !std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; })) {
            return std::nullopt;
        }
        const std::size_t i = static_cast<std::size_t>(std::stoul(s));
        return i < sim::Controls::control_count ? std::optional<std::size_t>(i) : std::nullopt;
    };
    const std::string range =
        "0 to " + std::to_string(sim::Controls::control_count - 1);
    std::vector<std::string_view> names(sim::control_fields.size());
    for (std::size_t i = 0; i < names.size(); ++i) {
        names[i] = sim::control_fields[i].name;
    }
    if (text == "none") {
        out.reset();
        return std::nullopt;
    }
    if (text.size() == 8 && std::all_of(text.begin(), text.end(), [](char c) {
            return std::isxdigit(static_cast<unsigned char>(c)) != 0;
        })) {
        out = static_cast<std::uint32_t>(std::stoul(text, nullptr, 16));
        return std::nullopt;
    }
    if (text.rfind("swap:", 0) == 0) {
        const std::string rest = text.substr(5);
        const std::size_t colon = rest.find(':');
        const auto i = index(rest.substr(0, colon));
        const auto j = colon == std::string::npos ? std::nullopt : index(rest.substr(colon + 1));
        if (!i || !j || *i == *j) {
            return "swap:I:J wants two different controls, each " + range;
        }
        std::swap(names[*i], names[*j]);
        out = sim::layout_of(names);
        return std::nullopt;
    }
    if (text.rfind("without:", 0) == 0) {
        const auto i = index(text.substr(8));
        if (!i) {
            return "without:I wants a control, " + range;
        }
        names.erase(names.begin() + static_cast<std::ptrdiff_t>(*i));
        out = sim::layout_of(names);
        return std::nullopt;
    }
    if (text.rfind("with:", 0) == 0 && text.size() > 5) {
        const std::string extra = text.substr(5);
        names.push_back(extra);
        out = sim::layout_of(names);
        return std::nullopt;
    }
    return "--layout wants none, eight hex digits, swap:I:J, without:I or with:NAME, not '" +
           text + "'";
}

// **A test flag's work (`--until-told-ground`)**: stay until the server has
// said its collision ground and this client has answered one of its knocks -
// the events a test of being told the ground waits for - and, with
// `--until-exists FILE`, until FILE has appeared as well; SECONDS only the
// most. Its stay had been five seconds, which a server slow on CI's macOS
// outlasted before it said anything (2026-10-06).
bool connect_until_told_ground = false;
// **And says so** (`--told-file FILE`): FILE is written once this client has
// been told the ground, its own, and has answered a knock - it is in the
// session - so that a test can start a second client only then. Started at
// once, a client on other ground joined, refused and left before this one's
// initiation was read, emptying a server run `--until-empty`, which stopped
// and answered this one nothing (CI's macOS release, 2026-10-07).
std::string connect_told_file;
// **And says a wreck was heard** (`--wreck-file FILE`): FILE is written the
// first time this client hears any aircraft become a wreck, so that a test
// can start another client while that wreck waits to fly again - its five
// seconds too short to be hit by a wait on the clock.
std::string connect_wreck_file;

// **What the server says the session is** (REQUIREMENTS.md 6.3), as a
// connecting client takes it: its own collision ground, from the data it
// reads, to hold the server's against, and, for a test, whether its
// prediction ignores the server's weather (`--own-air`) - flying still air
// whatever the server flies, as a client that fetched its own would fly the
// wrong air - to show what the server's weather is worth; or whether it
// flies the server's weather over no ground (`--no-ground-lift`), with no
// lift from the hills, to show what the ground's lift is worth; or has its
// air's ground only once it has flown so many steps of its own aircraft
// (`--test-ground-held-steps N`) and its tiles have come: ground
// arriving in flight, made on purpose.
struct ConnectAir {
    std::filesystem::path data;
    bool own_air = false;
    bool no_ground_lift = false;
    std::size_t ground_held_steps = 0;
};
ConnectAir connect_air;

void print_usage(std::FILE* out) {
    std::fputs(
        "usage: glideslope_cli [--data DIR] COMMAND\n"
        "\n"
        "  --version                 print the version\n"
        "  --help                    print this\n"
        "  aircraft                  list the aircraft the data holds\n"
        "  aircraft NAME             print what NAME's model files say\n"
        "  figures NAME [FIGURE]     fly NAME's published figures, or one, and exit 1\n"
        "                            if any lands out of range\n"
        "  selftest [NAME]           fly NAME's selftest input log (default c172p) "
        "and\n"
        "                            print the hash of its state\n"
        "  lakes FILE [REGION]       whether a flying boat could be taught at every\n"
        "                            place on each lake FILE names, or a region's\n"
        "  height LAT LON            the ground's height there, from the Copernicus "
        "DEM,\n"
        "                            fetching what it needs into the cache directory\n"
        "  weather STATION           the weather now at an airfield: its METAR, and "
        "the\n"
        "                            winds aloft over it\n"
        "  sky REPORT LAT LON [SECONDS]  the cloud, haze and precipitation a METAR\n"
        "                            shows observed on the ground at LAT LON, and the\n"
        "                            nearest places in its lowest cloud and its gaps,\n"
        "                            SECONDS on as its wind carries it (and where the\n"
        "                            cloud has arrived and left since 0), and a gap\n"
        "                            beside a cloud, to see its side from; and under\n"
        "                            a cumulonimbus's anvil, clear of its tower, and\n"
        "                            clear of both\n"
        "  air                       the air - gusts, turbulence, thermals and a\n"
        "                            ridge's lift - at a thousand places and times,\n"
        "                            for comparing platforms\n"
        "  plan AIRCRAFT AIRPORT COMMAND [--provider openai|anthropic] [--model M]\n"
        "       [--record FILE | --playback FILE] [--out FILE]\n"
        "                            ask a language model to turn COMMAND - \"take\n"
        "                            off and orbit the CBD\" - into a flight plan for\n"
        "                            AIRCRAFT standing at AIRPORT, with your own key\n"
        "                            (openai-key or anthropic-key in the config\n"
        "                            directory), and print it; --record keeps what\n"
        "                            was asked and said, --playback asks nothing and\n"
        "                            plays a recording back instead\n"
        "  land AIRCRAFT [--learnt] [--crosswind KTS] [--across M] [--high M]\n"
        "       [--fuel LBS]\n"
        "                            hand AIRCRAFT to the AI at a final-approach gate\n"
        "                            two miles out - M metres right of the centreline\n"
        "                            and above the glidepath, in KTS of crosswind from\n"
        "                            the left, LBS in each tank (full by default) - on\n"
        "                            a runway at sea level, and say where it touched\n"
        "                            and stopped: the approach autopilot lands it, or\n"
        "                            with --learnt the landing learnt by reinforcement\n"
        "                            learning (data/rl/AIRCRAFT-landing.txt), rolled\n"
        "                            out by the autopilot; exits 1 unless it touched\n"
        "                            and stopped on the runway\n"
        "  lessons                   list the lessons, and the aeroplane each is\n"
        "                            taught in by default\n"
        "  lesson LESSON [AIRCRAFT]  fly LESSON: the instructor demonstrates it in\n"
        "                            AIRCRAFT (by default the first of its class that\n"
        "                            can be taught it), over level ground, saying each\n"
        "                            stage as it begins; hands the controls over; and\n"
        "                            prints the debrief. Exits 1 if the lesson was not\n"
        "                            flown to its end within fifteen minutes\n"
        "  takeoff-speeds AIRCRAFT [FROM_KT]\n"
        "                            measure the rotation and climb-away speeds of\n"
        "                            an aircraft that publishes none (its figures\n"
        "                            file's <takeoff_speeds>): taken off a level\n"
        "                            3,500 m runway at the weight it flies a plan at\n"
        "  glide-speeds AIRCRAFT       measure the slowest AIRCRAFT may glide at (its\n"
        "                            figures file's <glide_speeds>): round the\n"
        "                            tightest orbit from 30,000 ft, engines stopped,\n"
        "                            both ways, not stalling, from its slowest\n"
        "                            routed speed up by 5 kt\n"
        "  plan-speeds AIRCRAFT [FROM_KT | --every]\n"
        "                            measure the speeds AIRCRAFT may be planned at\n"
        "                            (its figures file's <plan_speeds>): round the\n"
        "                            tightest orbit allowed, clean, both ways round,\n"
        "                            in calm air and a 10 kt wind, holding its height\n"
        "                            within 50 ft and its speed within 5 kt. The\n"
        "                            slowest is sought up from FROM_KT (default its\n"
        "                            approach speed, or its stall warning plus 10 kt\n"
        "                            at the weight it is planned at if more) in 5 kt\n"
        "                            steps; the fastest down\n"
        "                            from a fifth over its start speed, the same way.\n"
        "                            --every flies the speeds the file gives instead,\n"
        "                            every 5 kt from its slowest to its fastest, and\n"
        "                            exits 1 unless every one held\n"
        "  fly-plan FILE [--minutes M] [--orbits N]\n"
        "                            fly a flight plan over the DEM with the AI, and\n"
        "                            say how each part of it was flown; an orbit with\n"
        "                            no end is left after N turns (default 2), and\n"
        "                            the flight after M minutes (default 30)\n"
        "  fly-copilot AIRCRAFT LAT LON FEET HEADING KNOTS TASK\n"
        "       [--provider openai|anthropic] [--model M] [--record FILE | --playback FILE]\n"
        "       [--minutes M] [--thinking S] [--engine-fails-at S] [--to LAT LON]\n"
        "       [--over LAT LON]\n"
        "                            fly AIRCRAFT from LAT LON at FEET with the AI\n"
        "                            and a language model as its copilot, told TASK\n"
        "                            and asked as the flight goes whether its route\n"
        "                            should change, with your own key; its answer is\n"
        "                            flown S seconds after it is asked (default 45),\n"
        "                            or when it comes. --engine-fails-at stops the\n"
        "                            engine S seconds in; --to says when it came to\n"
        "                            LAT LON, and how much of the way the coast was\n"
        "                            near\n"
        "\n"
        "  connect --server HOST PORT --server-key HEX [SECONDS] [--fly --gear up|down]\n"
        "                            connect to a server named on the command line\n"
        "  connect --online [SECONDS] [--fly --gear up|down]\n"
        "                            connect to the server named in server.txt, a\n"
        "                            line of host, port and public key in\n"
        "                            glideslope's config directory\n"
        "  connect HOST:PORT KEY [SECONDS]\n"
        "                            complete a session with a server and say so;\n"
        "                            with SECONDS, stay that long answering its\n"
        "                            pings so that it can measure the round trip.\n"
        "                            --again sends the initiation a second time\n"
        "                            once the session is up, as a network that\n"
        "                            duplicates a datagram would.\n"
        "                            --again-when-let-go says nothing after the\n"
        "                            handshake until the server has let it go,\n"
        "                            then sends the initiation once more and\n"
        "                            says whether and how it was answered.\n"
        "                            --first-from-elsewhere sends a copy of the\n"
        "                            initiation from another port first, and\n"
        "                            waits for it to be answered.\n"
        "                            --again-from-elsewhere FILE, once the session\n"
        "                            is up, sends a copy of the initiation from\n"
        "                            another port, as a replayer would, waits for it\n"
        "                            to be answered, flies on, and goes on sending\n"
        "                            the copy; FILE is written when the copy's\n"
        "                            session has been let go.\n"
        "                            --until-exists FILE leaves once FILE exists,\n"
        "                            SECONDS the most it will wait.\n"
        "                            --fly sends\n"
        "                            inputs - full aileron - so the server has\n"
        "                            something to fly this client's aircraft by.\n"
        "                            --until-rolled N S (with --fly) leaves S\n"
        "                            seconds, on the session's clock, after the\n"
        "                            server has had N players' aircraft, this\n"
        "                            client's among them, each rolled past 90\n"
        "                            degrees, SECONDS the most it will wait.\n"
        "                            --after N waits N seconds before connecting,\n"
        "                            so as to join a session already running.\n"
        "                            --after-ready FILE counts that wait from when\n"
        "                            FILE appears (the server's --ready-file).\n"
        "                            --key HEX connects as the player whose secret\n"
        "                            key that is, rather than a new one.\n"
        "                            --heard FILE also writes each aircraft heard\n"
        "                            becoming a wreck, and flying again, to FILE.\n"
        "                            --wreck-file FILE writes FILE the first time\n"
        "                            any aircraft is heard becoming a wreck.\n"
        "                            --until-flying-again N leaves once N aircraft\n"
        "                            have been heard flying again, SECONDS the most\n"
        "                            it will wait.\n"
        "                            --predict flies its own aircraft (as the model\n"
        "                            the server says it is) ahead of the server, puts\n"
        "                            it right by each update, shows the others 100 ms\n"
        "                            behind, and says how far its own was put right\n"
        "                            --hand-over-when-slowing makes --hand-over-at wait\n"
        "                            for a converted prediction slowing below 120 kt\n"
        "                            --when-hovering makes --take-over-at and\n"
        "                            --take-back-at wait until the aircraft is hovering\n"
        "                            --when-converting-back makes --take-back-at wait\n"
        "                            until the AI gathers speed converting her back\n"
        "                            --selector-off-once-handed-over (with\n"
        "                            --stovl-land) puts its STOVL selector off then\n"
        "                            --hand-over-at S asks, S seconds in, for its own\n"
        "                            aircraft to be handed to the AI pilot, and\n"
        "                            --take-back-at S for it back (or\n"
        "                            --take-back-while-looking, once its copilot has\n"
        "                            a routine look out);\n"
        "                            --learnt-landing-at S, S seconds of the session's\n"
        "                            clock after its aircraft is given (at joining, or\n"
        "                            its turn on final), for it to be handed to the\n"
        "                            learnt landing, and with\n"
        "                            --until-landed leaves once that has it at rest\n"
        "                            (--until-answered, once handed or refused); with\n"
        "                            --hand-over-model P, anthropic or openai (each\n"
        "                            with :MODEL if wanted) or none,\n"
        "                            the hand-over is planned by that model, asked\n"
        "                            here with your key (--copilot-record/-playback),\n"
        "                            or by none - the AI holds its course, and it\n"
        "                            leaves --copilot-stay S after (or, with\n"
        "                            --copilot-until-at-rest, once the route sent\n"
        "                            has her at rest, S the most); predicting, it says\n"
        "                            how far what it showed of its own stepped then;\n"
        "                            with --long-frame-after-switch it draws nothing\n"
        "                            for 0.4 s after the third frame after each switch,\n"
        "                            a test's long frame, and says how many it built;\n"
        "                            --late-update-after-take-over hears the last\n"
        "                            update from before each take-over again after it,\n"
        "                            as a network that reorders them would\n"
        "                            --take-over-at S asks, S seconds in, to take over\n"
        "                            the AI aircraft it watches, or else the first -\n"
        "                            or --take-over-aircraft N, whichever that is,\n"
        "                            and with --once-the-ai-flies-it, not before an\n"
        "                            update shows the AI flying it\n"
        "                            --ask-lesson-times N asks for it N times at\n"
        "                            once, for a test;\n"
        "                            --ask-lesson-at S ID asks, S seconds in, for\n"
        "                            lesson ID for its own aircraft, and leaves once\n"
        "                            told it is handed over, refused or ended\n"
        "                            --watch-ai rides along in an AI's aircraft: told\n"
        "                            its controls, and with --track, writes them\n"
        "                            --dive-after S flies its own into the ground, S\n"
        "                            seconds in: full forward stick and full power\n"
        "                            --own-air (with --predict) flies its own in\n"
        "                            still air, whatever weather the server says it\n"
        "                            flies, to show what the server's is worth\n"
        "                            --no-ground-lift (with --predict) flies the\n"
        "                            server's weather over no ground: no lift from\n"
        "                            the hills, to show what the ground's is worth\n"
        "                            --test-ground-held-steps N (with --predict) has\n"
        "                            the ground under its air only once its own has\n"
        "                            flown N steps, for a test: a tile that arrives\n"
        "                            in flight\n"
        "                            --until-compared N (with --predict) stays until\n"
        "                            N updates are compared\n"
        "                            --until-compared-on-law N the same, counted once\n"
        "                            its prediction begins on a law the server told\n"
        "                            it, taking her over or back\n"
        "                            --until-law-decided (with it) and until that law\n"
        "                            asks a hover or lets her go converted\n"
        "                            --stovl-land (with --predict) selects STOVL mode\n"
        "                            five seconds in, with the stick forward and the\n"
        "                            lever still, and\n"
        "                            leaves once its F-35B has hovered, landed, and\n"
        "                            the server says she is at rest (or as\n"
        "                            --until-compared says)\n"
        "                            --stovl-at-once (with --stovl-land) selects it\n"
        "                            with the first input, sent once the server has\n"
        "                            said the levers it holds her on\n"
        "                            --slow-preparation MS (with --stovl-land) makes\n"
        "                            the ground it lands on MS ms slower to prepare\n"
        "                            --spend-requests-first (with --stovl-at-once)\n"
        "                            sends the server's second of requests first\n"
        "                            --test-keep-ground keeps its ground, and its\n"
        "                            tile fetcher, to the program's end (a test's)\n"
        "                            --stovl-level (with --stovl-land) centres the\n"
        "                            stick once selected; --stovl-bank-at N holds it\n"
        "                            full right for 60 inputs from N after selecting;\n"
        "                            --leave-once-bank-held then leaves once her law\n"
        "                            holds the bank and the server has the input\n"
        "                            --stovl-off-braked-at N (with --stovl-land) puts\n"
        "                            her selector off and brakes on from N after\n"
        "                            selecting (--stovl-off-braked-below KT: and\n"
        "                            once jet-borne under KT KCAS);\n"
        "                            --stovl-braked-at N the brakes alone;\n"
        "                            --leave-once-braked then leaves once the server\n"
        "                            has that input, her law still flying\n"
        "                            --from-held (with --predict) sends what the\n"
        "                            server held her on, once it has said it, as a\n"
        "                            player who touches nothing; --nudge with it\n"
        "                            moves the stick back and right a fortieth for\n"
        "                            half a second once settled, then centres the\n"
        "                            stick and pedals\n"
        "                            --gear up|down (with --fly or --predict, and\n"
        "                            needed there) holds its pilot's gear lever up\n"
        "                            or down; not with --from-held or --stovl-land\n"
        "                            --flap-lever-at S LEVER puts its flap lever at\n"
        "                            LEVER, 0 up to 1 down, from S seconds in;\n"
        "                            --swaps-since-lever (with it) counts\n"
        "                            --hand-over-at and --take-back-at on the\n"
        "                            session's clock from when the server first had\n"
        "                            that lever\n"
        "                            --unpaced (with --predict) flies at this\n"
        "                            machine's pace, not steered to the server's\n"
        "                            --test-begin-held S (with --predict --from-held)\n"
        "                            begins the prediction S seconds after her\n"
        "                            levers were read, as a flight slow to build\n"
        "                            --stopped-once S MS (with --predict) runs\n"
        "                            nothing for MS milliseconds at S seconds on the\n"
        "                            session's clock, as a machine that stops it does,\n"
        "                            on a pass with a word waiting unread\n"
        "                            --stopped-sending S MS (with --predict) the same,\n"
        "                            between flying the steps owed and sending the\n"
        "                            next input\n"
        "                            --slow-write S MS holds the first write of its\n"
        "                            track S seconds or more after it was opened MS\n"
        "                            milliseconds, as a slow disk does\n"
        "                            --slow-steps US (with --predict) spends US\n"
        "                            microseconds busy on every step it flies, forward\n"
        "                            or again: a machine too slow for its prediction\n"
        "                            --test-nan-at S (with --predict) gives its\n"
        "                            prediction a NaN elevator on the first step at\n"
        "                            or after S seconds, never sent: it is let go of\n"
        "                            and started again from the server's word\n"
        "                            --trap-nan stops at the first NaN made (glibc)\n"
        "                            or an abort, saying where, and every number of\n"
        "                            the predicted aircraft that is not finite\n"
        "                            --track FILE writes where every aircraft was\n"
        "                            heard to be, and, predicting, where each other\n"
        "                            one was drawn, to FILE\n"
        "                            At the end of SECONDS it says goodbye, so that\n"
        "                            the server lets it go at once; --no-goodbye\n"
        "                            leaves in silence instead, for the timeout.\n"
        "                            --done FILE writes FILE when it has gone.\n"
        "                            A client the server has let go joins again by\n"
        "                            itself, for what is left of SECONDS.\n"
        "                            --stall-once-rolled (with --fly) stops, sending\n"
        "                            and answering nothing, once its aircraft has\n"
        "                            rolled past 90 degrees, until the server has let\n"
        "                            it go; joined again, it leaves once its new\n"
        "                            aircraft has rolled past 90 too.\n"
        "                            --leave-once-back (with --fly), having believed a\n"
        "                            refusal, leaves once the server has applied an\n"
        "                            input it sent in the session it is back in - its\n"
        "                            old one or a new one\n"
        "                            --aircraft ID asks the server for this aeroplane,\n"
        "                            by its catalogue id, as it joins\n"
        "                            --loading NAME (after --aircraft) asks for her at\n"
        "                            this loading, by its name in her figures file\n"
        "                            --until-held S stays until its own aircraft has\n"
        "                            been heard for S seconds of the session's clock,\n"
        "                            and says how high she was then and how low and\n"
        "                            high she went (SECONDS the most it will wait)\n"
        "                            --until-engine-compared N (with --predict) stays\n"
        "                            until N updates are compared after the server\n"
        "                            says its engine has stopped\n"
        "                            --until-compared-on-ground N (with --predict)\n"
        "                            stays until N updates are compared after every\n"
        "                            tile its air's ground asked for has arrived\n"
        "                            --flood (with --fly), once flown, sends 1,000\n"
        "                            pings at 1,000 a second and, once they are read,\n"
        "                            50 requests at once,\n"
        "                            says how many pings were answered, and leaves\n"
        "                            --layout WHICH says another controls' layout as\n"
        "                            it joins, which the server refuses WRONG_LAYOUT:\n"
        "                            none, eight hex digits, swap:I:J, without:I or\n"
        "                            with:NAME\n"
        "                            --forge-leaving tries, as a forger would, to\n"
        "                            end sessions with goodbyes from the wrong\n"
        "                            address or keys: its own from a second session's\n"
        "                            address and from one with none, and the second\n"
        "                            session's from its own address\n"
        "  --data DIR                read data from DIR instead of data/ beside the\n"
        "                            program\n",
        out);
}

// Every aircraft in the catalogue, and what of it the data holds.
int list_aircraft(const std::filesystem::path& data) {
    for (const glideslope::sim::CatalogueEntry& e :
         glideslope::sim::read_catalogue(data)) {
        const bool figures =
            std::filesystem::exists(data / "figures" / (e.model + ".xml"));
        const bool selftest =
            std::filesystem::exists(data / "selftest" / (e.model + ".log"));
        std::printf("%-12s %-28s model %s, starting at %.0f KCAS%s%s%s\n", e.id.c_str(),
                    e.name.c_str(), e.model.c_str(), e.start_airspeed_kts,
                    e.seaplane ? ", a seaplane" : "", figures ? ", published figures" : "",
                    selftest ? ", a selftest" : "");
    }
    return 0;
}

int print_aircraft(const std::filesystem::path& data, const std::string& model) {
    const glideslope::sim::Aircraft aircraft(data / "jsbsim", model);
    const glideslope::sim::AircraftFigures f = aircraft.figures();
    std::printf("aircraft      %s\n", f.model.c_str());
    std::printf("description   %s\n", f.description.c_str());
    std::printf("wing area     %.1f sq ft\n", f.wing_area_sqft);
    std::printf("wingspan      %.1f ft\n", f.wingspan_ft);
    std::printf("chord         %.1f ft\n", f.chord_ft);
    std::printf("empty weight  %.1f lb\n", f.empty_weight_lbs);
    std::printf("engines       %d\n", f.engines);
    return 0;
}

int fly_figures(const std::filesystem::path& data, const std::string& model,
                const std::string& only) {
    const glideslope::sim::PublishedFigures figures =
        glideslope::sim::read_published_figures(data / "figures" / (model + ".xml"));
    std::printf("%s - %s\n\n", figures.model.c_str(), figures.source.c_str());
    std::printf("  %-22s %10s %22s\n", "figure", "measured", "range");
    int flown = 0;
    int failed = 0;
    for (const auto& spec : figures.figures) {
        if (!only.empty() && spec.name != only) {
            continue;
        }
        const auto result = glideslope::sim::fly_figure(data / "jsbsim", figures, spec);
        ++flown;
        failed += result.passed() ? 0 : 1;
        std::printf("  %-22s %10.2f %9.2f .. %-9.2f %-20s %s\n", spec.name.c_str(),
                    result.measured, spec.low, spec.high, spec.unit.c_str(),
                    result.passed() ? "ok" : "OUT OF RANGE");
    }
    if (flown == 0) {
        std::fprintf(stderr, "glideslope_cli: %s has no figure named %s\n",
                     model.c_str(), only.c_str());
        return 2;
    }
    std::printf("\n%d of %d in range\n", flown - failed, flown);
    return failed == 0 ? 0 : 1;
}

// **The speeds an aircraft may be planned at, measured**: each speed tried
// is asked what a plan may ask of it (sim::holds_plan_speed) - the tightest
// orbit four ways, and a heading in calm air and a crosswind. The slowest is
// sought at speeds rising from FROM_KT, or its approach speed, by 5 kt; the
// fastest at speeds falling from a fifth over its start speed. The slowest
// sought is never under its stall warning plus a gust allowance, at the
// weight a plan flies it at (sim::least_plan_slowest_kts). **What to
// write in its `<plan_speeds>` is printed, by one rule**: where the first
// speed sought (or the fifth over the start speed) held, that - nothing a plan was
// let fly before is taken away; where it did not, the first that held, with
// 5 kt to spare. `--every` instead flies the speeds the file gives, every
// 5 kt from its slowest to its fastest, and exits 1 unless every one held.
int plan_speeds(const std::filesystem::path& data, const std::vector<std::string_view>& args) {
    const glideslope::sim::CatalogueEntry entry =
        glideslope::sim::find_aircraft(data, std::string(args[1]));
    const bool every = args.size() >= 3 && args[2] == "--every";
    double from = 0.0;
    if (args.size() >= 3 && !every) {
        const std::string word(args[2]);
        std::size_t used = 0;
        try {
            from = std::stod(word, &used);
        } catch (const std::exception&) {
            used = 0;
        }
        if (used != word.size() || !(from >= 20.0 && from <= 600.0)) {
            throw std::runtime_error("plan-speeds: FROM_KT is a speed from 20 to 600, not '" +
                                     word + "'");
        }
    } else if (!every) {
        // Her approach speed, and her stall warning plus a gust allowance at
        // the weight a plan flies her at (sim::least_plan_slowest_kts); an
        // aircraft that publishes no stall has neither, and is given FROM_KT.
        from = glideslope::sim::least_plan_slowest_kts(data, entry);
        if (from == 0.0) {
            throw std::runtime_error("plan-speeds: " + entry.id +
                                     " publishes no stall speed; give FROM_KT");
        }
    }
    const auto say = [](const std::string& line) {
        std::printf("%s\n", line.c_str());
        std::fflush(stdout);
    };
    const auto holds = [&](double kts) {
        return glideslope::sim::holds_plan_speed(data, entry, kts, say);
    };
    if (every) {
        const glideslope::sim::PlanSpeeds speeds = glideslope::sim::plan_speeds(data, entry.model);
        std::size_t held = 0;
        std::size_t asked = 0;
        for (double kts = speeds.slowest_kts;; kts = std::min(kts + 5.0, speeds.fastest_kts)) {
            ++asked;
            if (holds(kts)) {
                ++held;
            }
            if (kts >= speeds.fastest_kts) {
                break;
            }
        }
        std::printf("%s: %zu of %zu speeds from %.0f to %.0f kt held\n", entry.id.c_str(), held,
                    asked, speeds.slowest_kts, speeds.fastest_kts);
        return held == asked ? 0 : 1;
    }
    const double top = std::round(entry.start_airspeed_kts * 1.2);
    double first_held = 0.0;
    for (double kts = from; kts <= top; kts += 5.0) {
        if (holds(kts)) {
            first_held = kts;
            break;
        }
    }
    if (first_held == 0.0) {
        std::printf("%s: no speed from %.0f to %.0f kt holds\n", entry.id.c_str(), from, top);
        return 1;
    }
    double last_held = 0.0;
    for (double kts = top; kts > first_held; kts -= 5.0) {
        if (holds(kts)) {
            last_held = kts;
            break;
        }
    }
    if (last_held == 0.0) {
        std::printf("%s: no speed from %.0f down to %.0f kt holds\n", entry.id.c_str(), top,
                    first_held);
        return 1;
    }
    const double slowest = first_held == from ? first_held : first_held + 5.0;
    const double fastest = last_held == top ? last_held : last_held - 5.0;
    std::printf("%s: slowest held %.0f kt, fastest held %.0f kt\n", entry.id.c_str(),
                first_held, last_held);
    std::printf("%s: write <plan_speeds slowest_kcas=\"%.0f\" fastest_kcas=\"%.0f\" "
                "weight_lbs=\"%.0f\">\n",
                entry.id.c_str(), slowest, fastest, glideslope::sim::plan_weight_lbs(data, entry));
    return 0;
}

// **The slowest a glide may fly an aircraft, measured**
// (sim::glide_tightest_orbit): from the slowest a route may fly it up in 5 kt
// steps, as far as the fastest a plan may, each glided round its tightest
// orbit from 30,000 ft both ways round with its engines stopped, until one
// goes round (sim::GlideOrbitFlown::round) and stalls neither way. What to write in its figures file's `<glide_speeds>` is
// printed.
// **Who is taught a lesson by default**: the first aeroplane in the roster of
// its class that can be taught it (sim::cannot_be_taught), or nothing.
std::optional<glideslope::sim::CatalogueEntry> taught_by(const std::filesystem::path& data,
                                                         const glideslope::sim::Lesson& lesson) {
    for (const auto& entry : glideslope::sim::read_catalogue(data)) {
        if (entry.aircraft_class == lesson.teaches &&
            glideslope::sim::cannot_be_taught(lesson,
                                              glideslope::sim::lesson_speeds(data, entry.model))
                .empty()) {
            return entry;
        }
    }
    return std::nullopt;
}

int lessons_command(const std::filesystem::path& data) {
    const auto lessons = glideslope::sim::read_lessons(data);
    for (const auto& lesson : lessons) {
        const auto entry = taught_by(data, lesson);
        std::printf("%-38s %-13s %s\n", lesson.id.c_str(),
                    entry ? entry->id.c_str() : "(none)", lesson.name.c_str());
    }
    std::printf("%zu lessons\n", lessons.size());
    return 0;
}

// **A lesson flown from the command line**: the instructor's demonstration
// (sim::Instructor), each stage said as it begins, then the controls handed
// over and held three seconds where the instructor left the pilot's hands,
// and the debrief. Over level ground at sea level, as `land` is.
int lesson_command(const std::filesystem::path& data, const std::vector<std::string_view>& args) {
    const auto lessons = glideslope::sim::read_lessons(data);
    const auto found = std::find_if(lessons.begin(), lessons.end(),
                                    [&](const auto& l) { return l.id == args[1]; });
    if (found == lessons.end()) {
        std::fprintf(stderr, "glideslope_cli: no lesson \"%s\" (glideslope_cli lessons)\n",
                     std::string(args[1]).c_str());
        return 1;
    }
    const std::optional<glideslope::sim::CatalogueEntry> entry =
        args.size() == 3 ? std::optional(glideslope::sim::find_aircraft(data, std::string(args[2])))
                         : taught_by(data, *found);
    if (!entry) {
        std::fprintf(stderr, "glideslope_cli: no aeroplane can be taught %s\n", found->id.c_str());
        return 1;
    }
    glideslope::sim::Runway runway;
    runway.name = "07";
    runway.threshold_lat_deg = -33.9461;
    runway.threshold_lon_deg = 151.1772;
    runway.elevation_ft = 0.0;
    runway.heading_deg = 70.0;
    runway.length_m = 3000.0;
    glideslope::sim::Instructor instructor(
        data, *entry, *found, runway,
        std::make_shared<glideslope::sim::FunctionTerrain>(
            [](double, double) { return 0.0; },
            [water = entry->seaplane](double, double) { return water; }));
    std::printf("lesson %s: %s, in the %s\n", found->id.c_str(), found->name.c_str(),
                entry->id.c_str());
    constexpr std::int64_t per_second = glideslope::sim::steps_per_second;
    const auto seconds = [&](std::int64_t tick) {
        return static_cast<double>(tick) / static_cast<double>(per_second);
    };
    std::optional<std::size_t> said;
    bool demonstrating = false;
    std::int64_t until = -1;
    for (std::int64_t tick = 0; tick < 900 * per_second; ++tick) {
        (void)instructor.step();
        const auto part = instructor.part();
        if (!demonstrating && part == glideslope::sim::Instructor::Part::demonstrating) {
            demonstrating = true;
            std::printf("%7.1f s  the instructor demonstrates\n", seconds(tick));
        }
        if (part == glideslope::sim::Instructor::Part::demonstrating &&
            (!said || *said != instructor.run().stage()) && instructor.stage() != nullptr) {
            said = instructor.run().stage();
            std::printf("%7.1f s  stage %zu of %zu: %s\n", seconds(tick), *said + 1,
                        found->stages.size(), instructor.stage()->name.c_str());
            for (const std::string& doing : instructor.stage()->doing) {
                std::printf("             %s\n", doing.c_str());
            }
        }
        if (part == glideslope::sim::Instructor::Part::handed_over && until < 0) {
            std::printf("%7.1f s  handed over: you have control\n", seconds(tick));
            until = tick + 3 * per_second;
        }
        if (until >= 0 && tick >= until) {
            break;
        }
    }
    std::fflush(stdout);
    const auto debrief = instructor.run().debrief_lines();
    std::printf("debrief: %zu of %zu stages flown\n", instructor.run().completed(),
                found->stages.size());
    if (debrief.empty()) {
        std::printf("  flown to the book: nothing to do differently\n");
    }
    for (const std::string& line : debrief) {
        std::printf("  %s\n", line.c_str());
    }
    return instructor.part() == glideslope::sim::Instructor::Part::handed_over ? 0 : 1;
}

int glide_speeds(const std::filesystem::path& data, const std::vector<std::string_view>& args) {
    const glideslope::sim::CatalogueEntry entry =
        glideslope::sim::find_aircraft(data, std::string(args[1]));
    glideslope::copilot::Brief brief = glideslope::frontend::brief_for(data, entry.id);
    brief.glide_slowest_kts = 0.0;
    const double from = std::round(glideslope::copilot::slowest_routed_kts(brief));
    const double top = glideslope::sim::plan_speeds(data, entry.model).fastest_kts;
    for (double kts = from; kts <= top; kts += 5.0) {
        bool stalled = false;
        for (const bool right : {false, true}) {
            const auto g = glideslope::sim::glide_tightest_orbit(data, entry, kts, right);
            std::printf("%s glide %.0f kt %s: alpha %.1f (lift peaked at %.1f), round %.2f%s\n",
                        entry.id.c_str(), kts, right ? "right" : "left", g.most_alpha_deg,
                        g.alpha_at_most_lift_deg, g.turns, g.stalled() ? ", STALLED" : "");
            std::fflush(stdout);
            stalled = stalled || g.stalled() || !g.round();
        }
        if (!stalled) {
            std::printf("%s: write <glide_speeds slowest_kcas=\"%.0f\">\n", entry.id.c_str(),
                        kts);
            return 0;
        }
    }
    std::printf("%s: no glide from %.0f to %.0f kt goes round without stalling\n",
                entry.id.c_str(), from, top);
    return 1;
}

// **The speeds an aircraft that publishes none takes off at, measured**
// (sim/takeoff_trial.hpp): at its take-off field length's flap, or none, and
// the weight its model flies a plan at. The rotation is sought at speeds
// rising from FROM_KT (100 by default) by 5 kt, each climbing away at 20
// more, until one lifts off by its rotation (sim::TakeoffFlown::lifted_off);
// then the climb away, the slowest speed at 500 ft of any asked. **What to write in its `<takeoff_speeds>` is printed by
// plan-speeds' rule**: the first rotation that held, with 5 kt to spare.
int takeoff_speeds(const std::filesystem::path& data,
                   const std::vector<std::string_view>& args) {
    const glideslope::sim::CatalogueEntry entry =
        glideslope::sim::find_aircraft(data, std::string(args[1]));
    double from = 100.0;
    if (args.size() >= 3) {
        const std::string word(args[2]);
        std::size_t used = 0;
        try {
            from = std::stod(word, &used);
        } catch (const std::exception&) {
            used = 0;
        }
        if (used != word.size() || !(from >= 20.0 && from <= 400.0)) {
            throw std::runtime_error("takeoff-speeds: FROM_KT is a speed from 20 to 400, not '" +
                                     word + "'");
        }
    }
    const glideslope::sim::MeasuredTakeoff m = glideslope::sim::measure_takeoff_speeds(
        data, entry, from, [](const std::string& line) {
            std::printf("%s\n", line.c_str());
            std::fflush(stdout);
        });
    if (!m.why_not.empty()) {
        std::printf("%s: %s\n", entry.id.c_str(), m.why_not.c_str());
        return 1;
    }
    std::printf("%s: rotation held from %.0f kt; the slowest it climbed away at, %.1f kt\n",
                entry.id.c_str(), m.rotate_kts - 5.0, m.slowest_away_kts);
    std::printf("%s: write <takeoff_speeds rotate_kcas=\"%.0f\" climb_kcas=\"%.0f\" "
                "flaps_deg=\"%.0f\" weight_lbs=\"%.0f\">\n",
                entry.id.c_str(), m.rotate_kts, m.climb_kts, m.flaps_deg, m.weight_lbs);
    return 0;
}

// **A landing handed to the AI at the gate**, the approach autopilot's or the
// learnt one, through the controller as any hand-over is: on a runway at sea
// level over level ground - the runway the landing tests fly to, pointing
// 070 - so that what is shown is the landing, not the terrain.
int land(const std::filesystem::path& data, const std::vector<std::string_view>& args) {
    constexpr double degrees = 180.0 / 3.14159265358979323846;
    constexpr double feet_per_metre = 3.280839895013123;
    const glideslope::sim::CatalogueEntry entry =
        glideslope::sim::find_aircraft(data, std::string(args[1]));
    bool learnt = false;
    double crosswind_kts = 0.0;
    double across_m = 0.0;
    double high_m = 0.0;
    double fuel_lbs = 0.0;
    bool fuel_set = false;
    std::size_t fuel_arg = 0;
    // A number, the whole word and finite: "10kt", "ten", "nan" and "inf" are
    // refused, not read as far as they go.
    const auto number = [&](std::size_t i) {
        if (i >= args.size()) {
            throw std::runtime_error("land: " + std::string(args[i - 1]) + " needs a number");
        }
        const std::string word(args[i]);
        double value = 0.0;
        std::size_t used = 0;
        try {
            value = std::stod(word, &used);
        } catch (const std::exception&) {
            used = 0;
        }
        if (word.empty() || used != word.size() || !std::isfinite(value)) {
            throw std::runtime_error("land: " + std::string(args[i - 1]) + " needs a number, not '" +
                                     word + "'");
        }
        return value;
    };
    for (std::size_t i = 2; i < args.size(); ++i) {
        if (args[i] == "--learnt") {
            learnt = true;
        } else if (args[i] == "--crosswind") {
            crosswind_kts = number(++i);
        } else if (args[i] == "--across") {
            across_m = number(++i);
        } else if (args[i] == "--high") {
            high_m = number(++i);
        } else if (args[i] == "--fuel") {
            fuel_lbs = number(++i);
            fuel_arg = i;
            fuel_set = true;
        } else {
            throw std::runtime_error("land: what is " + std::string(args[i]) + "?");
        }
    }
    std::shared_ptr<const glideslope::sim::LearntPolicy> policy;
    if (learnt) {
        policy = glideslope::sim::learnt_landing(data, entry.model);
        if (!policy) {
            throw std::runtime_error("land: " + entry.model + " has no learnt landing (" +
                                     (data / "rl" / (entry.model + "-landing.txt")).string() +
                                     ")");
        }
    }
    const glideslope::sim::ApproachSpeeds speeds =
        glideslope::sim::approach_speeds(data, entry.model);

    glideslope::sim::Runway runway;
    runway.name = "070";
    runway.threshold_lat_deg = -33.9461;
    runway.threshold_lon_deg = 151.1772;
    runway.elevation_ft = 0.0;
    runway.heading_deg = 70.0;
    runway.length_m = 3000.0;

    glideslope::sim::Aircraft aircraft(data / "jsbsim", entry.model);
    aircraft.set_terrain(std::make_shared<glideslope::sim::FunctionTerrain>(
        [](double, double) { return 0.0; }, [](double, double) { return false; }));
    if (crosswind_kts != 0.0) {
        glideslope::sim::Conditions conditions;
        const double towards = (runway.heading_deg + 90.0) / degrees;
        conditions.wind_north_mps = crosswind_kts * 0.514444 * std::cos(towards);
        conditions.wind_east_mps = crosswind_kts * 0.514444 * std::sin(towards);
        aircraft.set_weather(std::make_shared<glideslope::sim::SteadyWeather>(conditions));
    }
    // The same in every tank the model has, and no more than each holds.
    if (fuel_set) {
        const std::vector<double> capacities = aircraft.tank_capacities_lbs();
        if (fuel_lbs < 0.0) {
            throw std::runtime_error("land: --fuel " + std::string(args[fuel_arg]) +
                                     " lb is less than nothing");
        }
        if (capacities.empty()) {
            throw std::runtime_error("land: " + entry.model + " has no fuel tanks for --fuel");
        }
        glideslope::sim::Loading loading;
        for (std::size_t t = 0; t < capacities.size(); ++t) {
            if (fuel_lbs > capacities[t]) {
                char text[160];
                std::snprintf(text, sizeof text,
                              "land: --fuel %g lb will not go in %s's tank %zu, which holds 0 to %g",
                              fuel_lbs, entry.model.c_str(), t, capacities[t]);
                throw std::runtime_error(text);
            }
            loading.tank_lbs[static_cast<int>(t)] = fuel_lbs;
        }
        aircraft.load(loading);
    }
    const double out_m = 2.0 * 1852.0;
    const double heading = runway.heading_deg / degrees;
    const double north_m = -out_m * std::cos(heading) - across_m * std::sin(heading);
    const double east_m = -out_m * std::sin(heading) + across_m * std::cos(heading);
    const double lat = runway.threshold_lat_deg / degrees;
    const double per_deg_lat = 111132.92 - 559.82 * std::cos(2.0 * lat) +
                               1.175 * std::cos(4.0 * lat) - 0.0023 * std::cos(6.0 * lat);
    const double per_deg_lon = 111412.84 * std::cos(lat) - 93.5 * std::cos(3.0 * lat) +
                               0.118 * std::cos(5.0 * lat);
    glideslope::sim::InitialConditions ic;
    ic.latitude_deg = runway.threshold_lat_deg + north_m / per_deg_lat;
    ic.longitude_deg = runway.threshold_lon_deg + east_m / per_deg_lon;
    ic.altitude_ft = runway.elevation_ft +
                     ((out_m + speeds.aim_m) * std::tan(3.0 / degrees) + high_m) * feet_per_metre;
    ic.terrain_elevation_ft = runway.elevation_ft;
    ic.heading_deg = runway.heading_deg;
    // At her approach speed for what she weighs (sim::for_weight), as the
    // approach autopilot will fly it; a learnt landing at its policy's own.
    ic.airspeed_kts = policy ? policy->vref_kts
                             : glideslope::sim::for_weight(speeds, aircraft.loaded_weight_lbs())
                                   .vref_kts;
    ic.engine_running = true;
    ic.flaps = policy ? policy->flaps : speeds.flap;
    ic.flight_path_deg = -3.0;
    ic.trim = true;
    aircraft.initialize(ic);
    if (const auto why = aircraft.trim_fallback()) {
        std::printf("not trimmed as asked: %s\n", why->c_str());
    }

    // Flown by its pilot, hands still, and handed to the AI.
    glideslope::sim::Controls pilot;
    pilot.flaps = ic.flaps;
    glideslope::sim::Controller controller(aircraft, pilot);
    if (policy) {
        controller.to_ai_learnt_approach(runway, speeds, policy);
    } else {
        controller.to_ai_approach(runway, speeds);
    }
    bool touched = false;
    long decisions = 0; // the learnt policy's, which says it flew
    bool stopped = false;
    double sink_fpm = 0.0;
    double touch_across_m = 0.0;
    double touch_along_m = 0.0;
    double touch_pitch_deg = 0.0;
    double stop_across_m = 0.0;
    double stop_along_m = 0.0;
    for (long tick = 0; tick < 600L * glideslope::sim::steps_per_second && !stopped; ++tick) {
        glideslope::sim::apply(aircraft, controller);
        aircraft.step();
        const glideslope::sim::Lander* rolling = nullptr;
        if (const auto* l = controller.learnt()) {
            if (l->touched() && !touched) {
                touched = true;
                sink_fpm = l->touchdown_sink_fpm();
                touch_across_m = l->touchdown_across_m();
                touch_along_m = l->touchdown_along_m();
            }
            rolling = &l->rollout();
            decisions = l->decisions();
            stopped = l->stage() == glideslope::sim::LearntLander::Stage::stopped;
        } else if (const auto* a = controller.lander()) {
            if (a->touched() && !touched) {
                touched = true;
                sink_fpm = a->touchdown_sink_fpm();
                touch_across_m = a->touchdown_across_m();
                touch_along_m = a->touchdown_along_m();
                touch_pitch_deg = a->touchdown_pitch_deg();
            }
            rolling = a;
            stopped = a->stage() == glideslope::sim::Lander::Stage::stopped;
        }
        if (stopped && rolling != nullptr) {
            stop_along_m = -rolling->along_m();
            stop_across_m = rolling->across_m();
        }
    }
    std::printf("%s landed by the %s from 2 nm, %+.0f m across, %+.0f m high, %+.0f kt of "
                "crosswind\n",
                entry.model.c_str(), policy ? "learnt landing" : "approach autopilot",
                across_m, high_m, crosswind_kts);
    if (!touched) {
        std::printf("  never touched down\n");
        return 1;
    }
    std::printf("  touched down at %.0f ft/min, %+.2f m across the centreline, %.0f m past "
                "the threshold\n",
                sink_fpm, touch_across_m, touch_along_m);
    if (policy == nullptr) {
        std::printf("  her nose %.1f degrees up as she touched\n", touch_pitch_deg);
    }
    if (!stopped) {
        std::printf("  did not stop\n");
        return 1;
    }
    std::printf("  stopped %.0f m past the threshold, %+.2f m across\n", stop_along_m,
                stop_across_m);
    if (policy) {
        std::printf("  the learnt policy decided %ld times, ten a second, to the touch\n",
                    decisions);
    }
    const bool on_runway = touch_along_m >= 0.0 && touch_along_m <= runway.length_m &&
                           stop_along_m >= 0.0 && stop_along_m <= runway.length_m &&
                           std::abs(stop_across_m) <= 15.0;
    return on_runway ? 0 : 1;
}

int selftest(const std::filesystem::path& data, const std::string& model) {
    const auto result = glideslope::sim::run_selftest(
        data / "jsbsim", data / "selftest" / (model + ".log"));
    const auto& s = result.final_state;
    std::printf("selftest %s: %" PRId64 " steps, %.3f s\n", result.model.c_str(),
                result.steps, s.sim_time_s);
    std::printf("  ends at    %.7f, %.7f, %.1f ft\n", s.latitude_deg, s.longitude_deg,
                s.altitude_ft);
    std::printf("  attitude   roll %.2f, pitch %.2f, heading %.2f deg\n", s.roll_deg,
                s.pitch_deg, s.heading_deg);
    std::printf("  airspeed   %.2f KCAS, climbing %.1f ft/min, engine %.0f RPM\n",
                s.airspeed_kts, s.climb_rate_fpm, s.engine_rpm);
    std::printf("hash %016" PRIx64 "\n", result.hash);
    return 0;
}

int height(const std::filesystem::path& data, std::string_view latitude_text,
           std::string_view longitude_text) {
    const auto number = [](std::string_view text, double low, double high,
                           const char* what) {
        const std::string copy(text);
        char* end = nullptr;
        const double v = std::strtod(copy.c_str(), &end);
        if (copy.empty() || *end != '\0' || !(v >= low && v <= high)) {
            std::fprintf(stderr, "glideslope_cli: %s must be a number from %g to %g\n",
                         what, low, high);
            glideslope::platform::end_process(2);
        }
        return v;
    };
    const double lat = number(latitude_text, -90.0, 90.0, "the latitude");
    const double lon = number(longitude_text, -180.0, 180.0, "the longitude");

    std::ifstream coverage_file(data / "dem" / "coverage.txt", std::ios::binary);
    if (!coverage_file) {
        throw std::runtime_error("cannot read " +
                                 (data / "dem" / "coverage.txt").string());
    }
    const glideslope::world::DemCoverage coverage(
        std::string(std::istreambuf_iterator<char>(coverage_file), {}));
    const std::filesystem::path cache = glideslope::platform::cache_directory();
    const glideslope::world::Fetch fetch = glideslope::world::http_fetch();
    glideslope::world::DownloadedTiles tiles(cache, fetch);
    const glideslope::world::Geoid geoid =
        glideslope::world::egm2008_geoid(cache, fetch);
    glideslope::world::Dem dem(coverage, tiles, &geoid);

    const double above_geoid = dem.height_above_geoid(lat, lon);
    const double undulation = geoid.undulation(lat, lon);
    const glideslope::world::DemCell cell{
        std::clamp(static_cast<int>(std::ceil(lat)) - 1, -90, 89),
        std::clamp(static_cast<int>(std::floor(lon)), -180, 179)};
    const glideslope::world::DemDataset dataset = coverage.at(cell);
    std::printf("height at %.7f, %.7f\n", lat, lon);
    std::printf("  above sea level (EGM2008)   %10.3f m\n", above_geoid);
    std::printf("  geoid above the ellipsoid   %10.3f m\n", undulation);
    std::printf("  above the WGS84 ellipsoid   %10.3f m\n", above_geoid + undulation);
    std::printf("  from                        %s\n",
                dataset == glideslope::world::DemDataset::none
                    ? "no tile: the sea"
                    : glideslope::world::dem_tile_name(dataset, cell).c_str());
    std::printf("  cache                       %s (%d tile%s fetched)\n",
                cache.string().c_str(), tiles.downloads(),
                tiles.downloads() == 1 ? "" : "s");
    std::printf("%s\n", glideslope::world::copernicus_dem_notice);
    return 0;
}

// **Whether a flying boat could be taught on a list of lakes**
// (sim::lake_places): every place a kilometre apart on each lake of FILE -
// lines of REGION NAME LAT LON - or of one region of it, to 15 km from the
// place given, asked for a lane over the collision ground as the server asks;
// and the share refused, for want of water and for the ground past its ends.
// Only the ranges of the DEM it reads are fetched.
int lakes_command(const std::filesystem::path& data, const std::string& file,
                  const std::string& only) {
    std::ifstream list(file);
    if (!list) {
        throw std::runtime_error("cannot read " + file);
    }
    std::ifstream coverage_file(data / "dem" / "coverage.txt", std::ios::binary);
    if (!coverage_file) {
        throw std::runtime_error("cannot read " + (data / "dem" / "coverage.txt").string());
    }
    const glideslope::world::DemCoverage coverage(
        std::string(std::istreambuf_iterator<char>(coverage_file), {}));
    const std::filesystem::path cache = glideslope::platform::cache_directory();
    glideslope::world::RangedTiles tiles(cache, glideslope::world::http_range_fetch());
    const glideslope::world::Geoid geoid =
        glideslope::world::egm2008_geoid(cache, glideslope::world::http_fetch());
    const auto ground = std::make_shared<glideslope::world::CollisionGround>(
        std::make_shared<glideslope::world::Dem>(coverage, tiles, &geoid),
        glideslope::world::runway_surfaces(data));
    glideslope::sim::FunctionTerrain terrain(
        [&](double lat, double lon) { return ground->height_above_ellipsoid(lat, lon); },
        [&](double lat, double lon) {
            return ground->water(lat, lon) != glideslope::world::Water::none;
        });
    struct Counted {
        std::size_t lakes = 0, places = 0, taught = 0, too_short = 0;
    };
    Counted all;
    std::map<std::string, Counted> regions;
    bool not_on_water = false; // a line's place on land: said, and the run a failure
    const auto say = [](const std::string& what, const Counted& c) {
        const std::size_t not_clear = c.places - c.taught - c.too_short;
        const double of = c.places > 0 ? 100.0 / static_cast<double>(c.places) : 0.0;
        std::printf("%-26s %5zu places, %5zu taught; refused %5zu (%.0f%%): %zu too short of "
                    "water, %zu with ground past the ends\n",
                    what.c_str(), c.places, c.taught, c.places - c.taught,
                    static_cast<double>(c.places - c.taught) * of, c.too_short, not_clear);
        std::fflush(stdout);
    };
    for (std::string line; std::getline(list, line);) {
        std::istringstream in(line);
        std::string region;
        std::string name;
        double lat = 0.0;
        double lon = 0.0;
        if (!(in >> region) || region[0] == '#' || (!only.empty() && region != only)) {
            continue;
        }
        if (!(in >> name >> lat >> lon) || std::abs(lat) > 90.0 || std::abs(lon) > 180.0) {
            throw std::runtime_error(file + ": not REGION NAME LAT LON: " + line);
        }
        Counted c;
        c.lakes = 1;
        for (const auto& place : glideslope::sim::lake_places(terrain, lat, lon)) {
            ++c.places;
            c.taught += place.lane ? 1U : 0U;
            c.too_short += place.too_short ? 1U : 0U;
        }
        if (c.places == 0) {
            std::fprintf(stderr, "glideslope_cli: %s: %s is not on water\n", file.c_str(),
                         name.c_str());
            not_on_water = true;
            continue;
        }
        say(region + " " + name, c);
        for (Counted* into : {&regions[region], &all}) {
            into->lakes += c.lakes;
            into->places += c.places;
            into->taught += c.taught;
            into->too_short += c.too_short;
        }
    }
    for (const auto& [region, c] : regions) {
        say(region + ", " + std::to_string(c.lakes) + " lakes", c);
    }
    if (regions.size() > 1) {
        say("all, " + std::to_string(all.lakes) + " lakes", all);
    }
    std::printf("%s\n", glideslope::world::copernicus_dem_notice);
    return not_on_water ? 1 : 0;
}

// **Words to a flight plan**, by a language model (copilot/planner.hpp).
int plan_command(const std::filesystem::path& data, const std::vector<std::string_view>& args) {
    const std::string aircraft(args[1]);
    const std::string airport(args[2]);
    const std::string command(args[3]);
    std::string provider_name = "openai";
    std::string model;
    std::string record;
    std::string played;
    std::string out;
    for (std::size_t i = 4; i < args.size(); ++i) {
        const bool value = i + 1 < args.size();
        if (args[i] == "--provider" && value) {
            provider_name = std::string(args[++i]);
        } else if (args[i] == "--model" && value) {
            model = std::string(args[++i]);
        } else if (args[i] == "--record" && value) {
            record = std::string(args[++i]);
        } else if (args[i] == "--playback" && value) {
            played = std::string(args[++i]);
        } else if (args[i] == "--out" && value) {
            out = std::string(args[++i]);
        } else {
            std::fprintf(stderr, "glideslope_cli: plan: what is \"%s\"?\n",
                         std::string(args[i]).c_str());
            return 2;
        }
    }
    if (!record.empty() && !played.empty()) {
        std::fprintf(stderr, "glideslope_cli: plan: --record or --playback, not both\n");
        return 2;
    }
    const glideslope::sim::CatalogueEntry entry = glideslope::sim::find_aircraft(data, aircraft);
    glideslope::copilot::PlanRequest request =
        // Planned with no weather - still air, its runways dry.
        glideslope::frontend::plan_request_for(data, entry.id, std::nullopt);
    request.command = command;
    request.airport = airport;
    const std::vector<glideslope::world::RunwayEnd> all = glideslope::world::world_runways(
        glideslope::platform::cache_directory(), glideslope::world::http_fetch());
    request.runways = glideslope::world::runways_at(all, airport);
    request.fields = glideslope::frontend::landing_fields(all, request.runways);
    if (request.runways.empty()) {
        std::fprintf(stderr, "glideslope_cli: plan: OurAirports has no runways at %s\n",
                     airport.c_str());
        return 2;
    }

    glideslope::copilot::Post post = glideslope::copilot::http_post();
    if (!played.empty()) {
        post = glideslope::copilot::playback(played);
    } else if (!record.empty()) {
        std::filesystem::remove(record);
        post = glideslope::copilot::recording(post, record);
    }
    const std::string key = !played.empty()             ? std::string()
                            : provider_name == "openai" ? glideslope::platform::openai_key()
                                                        : glideslope::platform::anthropic_key();
    const auto provider = glideslope::copilot::make_provider(provider_name, key, model,
                                                             std::move(post), !played.empty());
    const glideslope::copilot::Planned planned =
        glideslope::copilot::plan_from_words(*provider, request);
    std::printf("# planned by %s, %s, in %d answer%s%s\n", provider->name().c_str(),
                provider->model().c_str(), planned.attempts, planned.attempts == 1 ? "" : "s",
                !played.empty() ? ", played back" : "");
    for (const std::string& why : planned.refused) {
        std::printf("# refused: %s\n", why.c_str());
    }
    std::printf("%s", planned.text.c_str());
    if (!out.empty()) {
        std::ofstream file(out, std::ios::binary);
        file << planned.text;
        if (!file) {
            throw std::runtime_error("cannot write " + out);
        }
    }
    return 0;
}

// **A flight plan flown by the AI over the DEM**, headless, saying how each
// part of it went: the take-off, each waypoint passed, each orbit flown.
// Heights said are above sea level, as the plan's are; the aircraft flies
// above the ellipsoid, as everything here does.
int fly_plan(const std::filesystem::path& data, const std::vector<std::string_view>& args) {
    double minutes = 30.0;
    int orbits = 2;
    for (std::size_t i = 2; i < args.size(); ++i) {
        if (args[i] == "--minutes" && i + 1 < args.size()) {
            minutes = std::strtod(std::string(args[++i]).c_str(), nullptr);
        } else if (args[i] == "--orbits" && i + 1 < args.size()) {
            orbits = std::atoi(std::string(args[++i]).c_str());
        } else {
            std::fprintf(stderr, "glideslope_cli: fly-plan: what is \"%s\"?\n",
                         std::string(args[i]).c_str());
            return 2;
        }
    }
    std::ifstream in{std::filesystem::path(std::string(args[1])), std::ios::binary};
    if (!in) {
        throw std::runtime_error("cannot read " + std::string(args[1]));
    }
    glideslope::sim::FlightPlan plan =
        glideslope::sim::parse_plan_file(std::string(std::istreambuf_iterator<char>(in), {}));
    const glideslope::sim::CatalogueEntry entry = glideslope::sim::find_aircraft(data, plan.aircraft);
    // Held to its aircraft's speeds, as a model's plan is.
    glideslope::sim::refuse_what_it_cannot_fly(data, plan, entry.id);

    std::ifstream coverage_file(data / "dem" / "coverage.txt", std::ios::binary);
    if (!coverage_file) {
        throw std::runtime_error("cannot read " + (data / "dem" / "coverage.txt").string());
    }
    const glideslope::world::DemCoverage coverage(
        std::string(std::istreambuf_iterator<char>(coverage_file), {}));
    const std::filesystem::path cache = glideslope::platform::cache_directory();
    const glideslope::world::Fetch fetch = glideslope::world::http_fetch();
    glideslope::world::DownloadedTiles tiles(cache, fetch);
    const glideslope::world::Geoid geoid = glideslope::world::egm2008_geoid(cache, fetch);
    auto dem = std::make_shared<glideslope::world::Dem>(coverage, tiles, &geoid);
    // The ground the aircraft meets: the DEM, with every runway its own
    // surface (world/runway_ground.hpp).
    auto ground = std::make_shared<glideslope::world::CollisionGround>(
        dem, glideslope::world::runway_surfaces(data));
    constexpr double feet_per_metre = 3.280839895013123;
    const auto sea_level_ft = [&](double lat, double lon, double ellipsoid_ft) {
        return ellipsoid_ft - geoid.undulation(lat, lon) * feet_per_metre;
    };
    // The plan's heights, above sea level, as the aircraft's are: above the
    // ellipsoid.
    const std::vector<glideslope::sim::Waypoint> as_written = plan.waypoints;
    for (glideslope::sim::Waypoint& w : plan.waypoints) {
        w.altitude_ft += geoid.undulation(w.latitude_deg, w.longitude_deg) * feet_per_metre;
    }

    glideslope::sim::Aircraft aircraft(data / "jsbsim", entry.model);
    // At the plan's loading, before she is put anywhere: refused above
    // where her figures do not name it.
    if (!plan.loading.empty()) {
        aircraft.load(glideslope::sim::named_loading(data, entry.model, plan.loading)->loading);
    }
    aircraft.set_terrain(std::make_shared<glideslope::sim::FunctionTerrain>(
        [ground](double lat, double lon) { return ground->height_above_ellipsoid(lat, lon); },
        [ground](double lat, double lon) {
            return ground->water(lat, lon) != glideslope::world::Water::none;
        }));
    glideslope::sim::InitialConditions ic;
    glideslope::sim::Controller controller(aircraft, glideslope::sim::Controls{});
    double runway_ft = 0.0;
    if (plan.takeoff) {
        // **The runway is where the ground is**: its height is the collision
        // ground's at the threshold, which is what the aircraft stands on and
        // collides with.
        glideslope::sim::Runway& runway = plan.takeoff->runway;
        runway_ft = ground->height_above_ellipsoid(runway.threshold_lat_deg, runway.threshold_lon_deg) *
                    feet_per_metre;
        runway.elevation_ft = runway_ft;
        ic.latitude_deg = runway.threshold_lat_deg;
        ic.longitude_deg = runway.threshold_lon_deg;
        ic.altitude_ft = runway_ft;
        ic.terrain_elevation_ft = runway_ft;
        ic.heading_deg = runway.heading_deg;
        ic.airspeed_kts = 0.0;
        ic.gear = 1.0;
    } else if (plan.start) {
        ic.latitude_deg = plan.start->latitude_deg;
        ic.longitude_deg = plan.start->longitude_deg;
        ic.altitude_ft = plan.start->altitude_ft +
                         geoid.undulation(ic.latitude_deg, ic.longitude_deg) * feet_per_metre;
        ic.terrain_elevation_ft =
            ground->height_above_ellipsoid(ic.latitude_deg, ic.longitude_deg) * feet_per_metre;
        ic.heading_deg = plan.start->heading_deg;
        ic.airspeed_kts = plan.start->airspeed_kts;
        ic.gear = 0.0;
    } else {
        std::fprintf(stderr, "glideslope_cli: fly-plan: the plan neither starts nor takes off\n");
        return 2;
    }
    ic.engine_running = true;
    aircraft.initialize(ic);
    if (plan.takeoff) {
        controller.to_ai_flying(plan, glideslope::sim::departure_speeds(data, entry.model));
        std::printf("taking off from %s, the ground there %.0f ft above sea level\n",
                    plan.takeoff->runway.name.c_str(),
                    sea_level_ft(ic.latitude_deg, ic.longitude_deg, runway_ft));
    } else {
        controller.to_ai(plan);
    }

    glideslope::sim::GroundJudge judge(entry.seaplane);
    const auto seconds = [](std::int64_t steps) {
        return static_cast<double>(steps) / glideslope::sim::steps_per_second;
    };
    const std::int64_t most_steps =
        static_cast<std::int64_t>(minutes * 60.0) * glideslope::sim::steps_per_second;
    bool departing = controller.departure() != nullptr;
    std::size_t leg = 0;
    double closest_m = std::numeric_limits<double>::infinity();
    double closest_ft = 0.0;
    double nearest_m = std::numeric_limits<double>::infinity();
    double farthest_m = 0.0;
    double lowest_ft = std::numeric_limits<double>::infinity();
    double highest_ft = -std::numeric_limits<double>::infinity();
    double turns = 0.0;
    const auto said_orbit = [&](const glideslope::sim::Waypoint& w, std::int64_t step,
                                const char* how) {
        std::printf("round %s: %.2f turns, %.0f to %.0f m from its centre, at %.0f to %.0f ft, "
                    "%.0f s in%s\n",
                    w.name.c_str(), turns, nearest_m, farthest_m, lowest_ft, highest_ft,
                    seconds(step), how);
    };
    std::int64_t step = 0;
    for (; step < most_steps; ++step) {
        glideslope::sim::apply(aircraft, controller);
        aircraft.step();
        if (const auto wrecked = judge.judge(aircraft)) {
            std::printf("wrecked, %.0f s in: %s\n", seconds(step), wrecked->c_str());
            return 1;
        }
        const double lat = aircraft.property("position/lat-geod-deg");
        const double lon = aircraft.property("position/long-gc-deg");
        const double ft = sea_level_ft(lat, lon, aircraft.property("position/h-sl-ft"));
        if (departing && controller.departure() == nullptr) {
            departing = false;
            std::printf("took off: the take-off autopilot handed over at %.0f ft, %.0f ft above "
                        "the runway, %.0f s in\n",
                        ft, aircraft.property("position/h-sl-ft") - runway_ft, seconds(step));
        }
        const glideslope::sim::Navigator* navigator = controller.navigator();
        if (departing || navigator == nullptr) {
            continue;
        }
        // **A vertical landing's point is one more waypoint**: the controller
        // adds it after the plan's last (Controller::to_its_point), so past
        // the waypoints as written the one flown to is the navigator's.
        const auto written = [&](std::size_t k) -> const glideslope::sim::Waypoint& {
            return k < as_written.size() ? as_written[k] : navigator->plan().waypoints[k];
        };
        if (navigator->next() != leg) {
            const glideslope::sim::Waypoint& passed = written(leg);
            if (passed.orbit) {
                said_orbit(passed, step, "");
            } else {
                std::printf("passed %s %.0f m off at %.0f ft, %.0f s in\n", passed.name.c_str(),
                            closest_m, closest_ft, seconds(step));
            }
            leg = navigator->next();
            closest_m = nearest_m = std::numeric_limits<double>::infinity();
            farthest_m = turns = 0.0;
            lowest_ft = std::numeric_limits<double>::infinity();
            highest_ft = -std::numeric_limits<double>::infinity();
        }
        if (navigator->finished()) {
            std::printf("the plan is flown, %.0f s in\n", seconds(step));
            return 0;
        }
        const glideslope::sim::Waypoint& to = written(leg);
        const double d = glideslope::sim::distance_m(lat, lon, to.latitude_deg, to.longitude_deg);
        if (!to.orbit) {
            if (d < closest_m) {
                closest_m = d;
                closest_ft = ft;
            }
            continue;
        }
        // Round an orbit, once on its circle: after the half turn joining it
        // (sim::OrbitFlown says why).
        if (navigator->circling() && navigator->turns_flown() >= 0.5) {
            turns = navigator->turns_flown();
            nearest_m = std::min(nearest_m, d);
            farthest_m = std::max(farthest_m, d);
            lowest_ft = std::min(lowest_ft, ft);
            highest_ft = std::max(highest_ft, ft);
            if (to.orbit->turns == 0 && turns >= orbits) {
                said_orbit(to, step, ", and round for ever: left there");
                return 0;
            }
        }
    }
    const glideslope::sim::Navigator* last = controller.navigator();
    std::printf("not flown in %.0f minutes: at %s\n", minutes,
                leg < as_written.size() ? as_written[leg].name.c_str()
                : last != nullptr && leg < last->plan().waypoints.size()
                    ? last->plan().waypoints[leg].name.c_str()
                    : "the end");
    return 1;
}

int weather(const std::string& station) {
    constexpr double radians = 3.14159265358979323846 / 180.0;
    constexpr double knots_per_mps = 3600.0 / 1852.0;
    const std::string hour =
        glideslope::world::utc_hour(std::chrono::system_clock::now());
    const glideslope::world::WeatherReport report = glideslope::world::fetch_weather(
        station, hour, glideslope::world::http_fetch());

    const glideslope::world::Metar& m = report.surface.metar;
    std::printf("weather at %s, %.4f, %.4f, %.0f m, reported day %d at %02d%02dZ\n",
                m.station.c_str(), report.surface.latitude_deg,
                report.surface.longitude_deg, report.surface.elevation_m, m.day, m.hour,
                m.minute);
    if (!m.wind_speed_kt) {
        // What flies in its place, as the server says it.
        std::printf("  wind          %s\n",
                    glideslope::world::surface_wind_said(report).c_str());
    } else if (*m.wind_speed_kt == 0.0) {
        std::printf("  wind          calm\n");
    } else {
        if (m.wind_from_deg) {
            std::printf("  wind          from %03.0f at %.0f kt", *m.wind_from_deg,
                        *m.wind_speed_kt);
        } else {
            std::printf("  wind          variable at %.0f kt", *m.wind_speed_kt);
        }
        if (m.gust_kt) {
            std::printf(", gusting %.0f kt", *m.gust_kt);
        }
        std::printf("\n");
    }
    if (m.temperature_c) {
        std::printf("  temperature   %.1f C\n", *m.temperature_c);
    }
    if (m.dewpoint_c) {
        std::printf("  dew point     %.1f C\n", *m.dewpoint_c);
    }
    if (m.qnh_hpa) {
        std::printf("  QNH           %.1f hPa\n", *m.qnh_hpa);
    }

    std::printf("winds near the ground for %s UTC\n", hour.c_str());
    for (const auto& w : report.aloft->near_ground) {
        const double speed = std::hypot(w.wind_north_mps, w.wind_east_mps);
        const double from = std::fmod(
            std::atan2(-w.wind_east_mps, -w.wind_north_mps) / radians + 360.0, 360.0);
        std::printf("  %5.0f m above the ground     from %03.0f at %3.0f kt%s\n",
                    w.height_m, from, speed * knots_per_mps,
                    w.height_m > 10.0      ? ""
                    : m.wind_speed_kt ? "  (the METAR's is used)"
                                      : "  (used: the METAR has none)");
    }
    std::printf("winds aloft for %s UTC\n", hour.c_str());
    std::printf("  %8s %9s %16s %13s\n", "pressure", "height", "wind", "temperature");
    for (const auto& level : report.aloft->levels) {
        const double speed = std::hypot(level.wind_north_mps, level.wind_east_mps);
        const double from = std::fmod(
            std::atan2(-level.wind_east_mps, -level.wind_north_mps) / radians + 360.0,
            360.0);
        std::printf("  %4.0f hPa %7.0f m   from %03.0f at %3.0f kt %11.1f C%s\n",
                    level.pressure_hpa, level.height_m, from, speed * knots_per_mps,
                    level.temperature_c,
                    level.height_m <= report.surface.elevation_m ? "  (underground)"
                                                                 : "");
    }
    std::printf("METAR from aviationweather.gov, NOAA's Aviation Weather Center\n");
    std::printf("%s (https://open-meteo.com/), CC BY 4.0\n",
                glideslope::world::open_meteo_credit);
    return 0;
}

// The air a fixed gusty report gives at a thousand fixed places and times,
// each wind component in whole 1e-11 m/s: what CI compares across platforms
// (tests/cmake/cross_platform_flights.cmake), whose arithmetic is in integers.
// What a report shows observed on the ground at a place - the DEM's, fetched
// as `height` fetches it: its cloud decks, the nearest places well inside the
// lowest deck's cloud and well inside its gaps - for the frame tests to look
// from - its haze and what falls.
int sky(const std::filesystem::path& data, std::string_view report,
        std::string_view latitude_text, std::string_view longitude_text,
        std::string_view seconds_text) {
    namespace world = glideslope::world;
    const auto number = [](std::string_view text, double low, double high,
                           const char* what) {
        const std::string copy(text);
        char* end = nullptr;
        const double v = std::strtod(copy.c_str(), &end);
        if (copy.empty() || *end != '\0' || !(v >= low && v <= high)) {
            std::fprintf(stderr, "glideslope_cli: %s must be a number from %g to %g\n",
                         what, low, high);
            glideslope::platform::end_process(2);
        }
        return v;
    };
    const double lat = number(latitude_text, -90.0, 90.0, "the latitude");
    const double lon = number(longitude_text, -180.0, 180.0, "the longitude");
    const double seconds =
        seconds_text.empty() ? 0.0 : number(seconds_text, 0.0, 86400.0, "the seconds");
    const world::Metar metar = world::parse_metar(report);

    // The station's ground, from the DEM, as `height` finds it.
    std::ifstream coverage_file(data / "dem" / "coverage.txt", std::ios::binary);
    if (!coverage_file) {
        throw std::runtime_error("cannot read " +
                                 (data / "dem" / "coverage.txt").string());
    }
    const world::DemCoverage coverage(
        std::string(std::istreambuf_iterator<char>(coverage_file), {}));
    const std::filesystem::path cache = glideslope::platform::cache_directory();
    const world::Fetch fetch = world::http_fetch();
    world::DownloadedTiles tiles(cache, fetch);
    const world::Geoid geoid = world::egm2008_geoid(cache, fetch);
    world::Dem dem(coverage, tiles, &geoid);
    const double elevation = dem.height_above_geoid(lat, lon);
    const double undulation = geoid.undulation(lat, lon);
    const std::vector<world::CloudDeck> decks = world::cloud_decks(metar, elevation);
    std::printf("sky of %s %02d%02d%02dZ over %.7f, %.7f, %.3f m above sea level\n",
                metar.station.c_str(), metar.day, metar.hour, metar.minute, lat, lon,
                elevation);
    std::printf("visibility %.0f m, in haze to %.3f m above sea level\n",
                world::drawn_visibility_m(metar), world::haze_top_m(decks, elevation));
    for (std::size_t d = 0; d < decks.size(); ++d) {
        std::printf("deck %zu cover %.3f base %.3f top %.3f m above sea level; base "
                    "%.3f m above the ellipsoid\n",
                    d + 1, decks[d].cover, decks[d].base_m, decks[d].top_m,
                    decks[d].base_m + undulation);
    }
    if (!decks.empty()) {
        // The nearest places, on a 100 m grid, where the lowest deck is thick
        // cloud or clear for 250 m all round.
        // At `seconds` on, the pattern carried by the deck's drift - the
        // METAR's wind, as the terrain screen's --metar has no winds aloft;
        // and with seconds given, also where the cloud has come to that was
        // clear at 0, and gone from that was cloudy.
        const world::CloudPattern pattern(world::air_seed_of(metar), decks.front());
        const world::Drift drift = world::deck_drift(decks.front(), metar, nullptr);
        std::printf("deck 1 drifts %.3f m/s east, %.3f m/s north; %.0f s on\n",
                    drift.east_mps, drift.north_mps, seconds);
        // Thick (1), clear (0) or neither (-1) for 250 m all round.
        const auto everywhere_near = [&](double e, double n, double t) {
            bool thick = true;
            bool clear = true;
            for (int i = -1; i <= 1; ++i) {
                for (int j = -1; j <= 1; ++j) {
                    const double d = pattern.density(e + 250.0 * i, n + 250.0 * j, drift, t);
                    thick = thick && d >= 0.999;
                    clear = clear && d <= 0.001;
                }
            }
            return thick ? 1 : clear ? 0 : -1;
        };
        constexpr double metres_per_degree = 111319.49;
        struct Wanted {
            const char* name;
            int now;
            int at_zero; // -1: either
        };
        std::vector<Wanted> wanted{{"cloudy", 1, -1}, {"clear", 0, -1}};
        if (!seconds_text.empty()) {
            wanted.push_back({"arrived", 1, 0});
            wanted.push_back({"left", 0, 1});
        }
        for (const Wanted& w : wanted) {
            bool found = false;
            for (int r = 0; r <= 100 && !found; ++r) {
                for (int i = -r; i <= r && !found; ++i) {
                    for (int j = -r; j <= r && !found; ++j) {
                        if (std::max(std::abs(i), std::abs(j)) != r ||
                            everywhere_near(100.0 * i, 100.0 * j, seconds) != w.now ||
                            (w.at_zero >= 0 &&
                             everywhere_near(100.0 * i, 100.0 * j, 0.0) != w.at_zero)) {
                            continue;
                        }
                        std::printf(
                            "%s at %.7f,%.7f\n", w.name,
                            lat + 100.0 * j / metres_per_degree,
                            lon + 100.0 * i /
                                      (metres_per_degree *
                                       std::cos(lat * 3.14159265358979323846 / 180.0)));
                        found = true;
                    }
                }
            }
            if (!found) {
                std::printf("%s nowhere within 10 km\n", w.name);
            }
        }
        // **Beside a cloud**: the nearest clear place from which, in one of 16
        // directions, thick cloud begins 400 to 900 m off, with clear air
        // (0.2 at most) to 100 m short of it and thick (0.9 at least) for
        // 300 m from 150 m past it, and 80 m either side 200 m past it. Said
        // with a place 250 m into that cloud, to look level at, and the place
        // halfway to it, under which to look up past its top.
        const auto place = [&](double e, double n) {
            return std::array<double, 2>{
                lat + n / metres_per_degree,
                lon + e / (metres_per_degree * std::cos(lat * 3.14159265358979323846 / 180.0))};
        };
        bool beside = false;
        for (int r = 0; r <= 100 && !beside; ++r) {
            for (int i = -r; i <= r && !beside; ++i) {
                for (int j = -r; j <= r && !beside; ++j) {
                    const double e0 = 100.0 * i;
                    const double n0 = 100.0 * j;
                    if (std::max(std::abs(i), std::abs(j)) != r ||
                        everywhere_near(e0, n0, seconds) != 0) {
                        continue;
                    }
                    for (int k = 0; k < 16 && !beside; ++k) {
                        const double a = 3.14159265358979323846 * k / 8.0;
                        const double ue = std::sin(a);
                        const double un = std::cos(a);
                        const auto along = [&](double s, double across) {
                            return pattern.density(e0 + s * ue + across * un,
                                                   n0 + s * un - across * ue, drift, seconds);
                        };
                        double hit = -1.0;
                        for (double s = 0.0; s <= 900.0; s += 10.0) {
                            if (along(s, 0.0) >= 0.5) {
                                hit = s;
                                break;
                            }
                        }
                        if (hit < 400.0) {
                            continue;
                        }
                        bool ok = true;
                        for (double s = 0.0; s <= hit - 100.0 && ok; s += 10.0) {
                            ok = along(s, 0.0) <= 0.2;
                        }
                        for (double s = hit + 150.0; s <= hit + 450.0 && ok; s += 10.0) {
                            ok = along(s, 0.0) >= 0.9;
                        }
                        ok = ok && along(hit + 200.0, 80.0) >= 0.9 &&
                             along(hit + 200.0, -80.0) >= 0.9;
                        if (!ok) {
                            continue;
                        }
                        const auto at = place(e0, n0);
                        const auto into = place(e0 + (hit + 250.0) * ue, n0 + (hit + 250.0) * un);
                        const auto half = place(e0 + hit / 2.0 * ue, n0 + hit / 2.0 * un);
                        std::printf("beside at %.7f,%.7f toward %.7f,%.7f past %.7f,%.7f; "
                                    "cloud from %.0f m\n",
                                    at[0], at[1], into[0], into[1], half[0], half[1], hit);
                        beside = true;
                        // **Its silhouette**: from there at the deck's middle
                        // height, looking level towards it, the highest line
                        // of sight, in hundredths of a degree, that meets the
                        // cloud within 3 km - rounded (world::in_rounded_
                        // cloud), and as it would be were its sides upright.
                        const world::CloudDeck& deck = decks.front();
                        const double middle = (deck.base_m + deck.top_m) / 2.0;
                        const auto meets = [&](double up_deg, bool rounded) {
                            const double rise = std::tan(up_deg * 3.14159265358979323846 / 180.0);
                            for (double s = 0.0; s <= 3000.0; s += 2.0) {
                                const double h = middle + s * rise;
                                if (h > deck.top_m) {
                                    return false;
                                }
                                const double e = e0 + s * ue;
                                const double n = n0 + s * un;
                                if (rounded ? world::in_rounded_cloud(pattern, deck, e, n, h,
                                                                      drift, seconds)
                                            : pattern.density(e, n, drift, seconds) >= 0.5) {
                                    return true;
                                }
                            }
                            return false;
                        };
                        const auto silhouette = [&](bool rounded) {
                            for (int c = 4500; c >= 0; --c) {
                                if (meets(c / 100.0, rounded)) {
                                    return c / 100.0;
                                }
                            }
                            return 0.0;
                        };
                        std::printf("its silhouette from there level at %.3f m: %.2f degrees "
                                    "up, %.2f were its sides upright\n",
                                    middle, silhouette(true), silhouette(false));
                    }
                }
            }
        }
        if (!beside) {
            std::printf("beside nowhere within 10 km\n");
        }
    }
    // **Under a cumulonimbus's anvil**: the nearest place, on a 100 m grid
    // within 30 km, where the first cumulonimbus's tower is clear for 500 m
    // all round and its anvil thick; and the nearest where both are clear.
    for (std::size_t t = 0; t < decks.size(); ++t) {
        if (!decks[t].cumulonimbus) {
            continue;
        }
        std::size_t a = t;
        while (a < decks.size() && !(decks[a].anvil && decks[a].noise == decks[t].noise)) {
            ++a;
        }
        if (a == decks.size()) {
            break;
        }
        std::printf("deck %zu is the cumulonimbus's tower, deck %zu its anvil\n", t + 1,
                    a + 1);
        const world::CloudPattern tower(world::air_seed_of(metar), decks[t]);
        const world::CloudPattern anvil(world::air_seed_of(metar), decks[a]);
        const world::Drift drift = world::deck_drift(decks[t], metar, nullptr);
        // Thick (1), clear (0) or neither (-1) within 500 m: a 5 by 5 grid.
        const auto within = [&](const world::CloudPattern& p, double e, double n) {
            bool thick = true;
            bool clear = true;
            for (int i = -2; i <= 2; ++i) {
                for (int j = -2; j <= 2; ++j) {
                    const double d = p.density(e + 250.0 * i, n + 250.0 * j, drift, seconds);
                    thick = thick && d >= 0.999;
                    clear = clear && d <= 0.001;
                }
            }
            return thick ? 1 : clear ? 0 : -1;
        };
        constexpr double metres_per_degree = 111319.49;
        for (const int wanted : {1, 0}) {
            const char* name = wanted == 1 ? "under the anvil" : "clear of the storm";
            bool found = false;
            for (int r = 0; r <= 300 && !found; ++r) {
                for (int i = -r; i <= r && !found; ++i) {
                    for (int j = -r; j <= r && !found; ++j) {
                        if (std::max(std::abs(i), std::abs(j)) != r ||
                            within(tower, 100.0 * i, 100.0 * j) != 0 ||
                            within(anvil, 100.0 * i, 100.0 * j) != wanted) {
                            continue;
                        }
                        std::printf(
                            "%s at %.7f,%.7f\n", name, lat + 100.0 * j / metres_per_degree,
                            lon + 100.0 * i /
                                      (metres_per_degree *
                                       std::cos(lat * 3.14159265358979323846 / 180.0)));
                        found = true;
                    }
                }
            }
            if (!found) {
                std::printf("%s nowhere within 30 km\n", name);
            }
        }
        break;
    }
    const world::Falling falling = world::precipitation_of(metar);
    const char* what = falling.what == world::Precipitation::rain      ? "rain"
                       : falling.what == world::Precipitation::drizzle ? "drizzle"
                       : falling.what == world::Precipitation::snow    ? "snow"
                                                                       : "none";
    std::printf("falling %s\n", what);
    return 0;
}

int air() {
    namespace world = glideslope::world;
    // Ground for the air to rise and sink over: a stand-in for the Sandias, a
    // ridge 900 m high 8 km east of the station, and hills about it.
    constexpr double station_lat = 35.0419;
    constexpr double station_lon = -106.6092;
    constexpr double elevation = 1631.0;
    const world::GroundAt ground = [](double lat, double lon) {
        const double east = (lon - station_lon) * 111319.49 *
                            std::cos(station_lat * 3.14159265358979323846 / 180.0);
        const double north = (lat - station_lat) * 111319.49;
        const double ridge = (east - 8000.0) / 3000.0;
        return elevation + 900.0 * std::exp(-ridge * ridge) +
               150.0 * std::sin(north / 2500.0) * std::cos(east / 4000.0);
    };

    // A gusty morning, and a hot, calm afternoon under a well-mixed layer 3 km
    // deep, with a westerly strengthening above it.
    world::WeatherReport gusty;
    gusty.surface.metar =
        world::parse_metar("KABQ 180759Z 18027G37KT 9999 18/16 A2992");
    world::WeatherReport warm;
    warm.surface.metar =
        world::parse_metar("KABQ 182200Z 24008KT 9999 SKC 33/02 A3005");
    world::WindsAloft aloft;
    aloft.latitude_deg = station_lat;
    aloft.longitude_deg = station_lon;
    const struct {
        double pressure;
        double height;
        double temperature;
        double east;
    } levels[] = {{800.0, 2000.0, 26.0, 6.0},
                  {700.0, 3100.0, 15.2, 9.0},
                  {600.0, 4300.0, 8.0, 12.0},
                  {500.0, 5700.0, -2.0, 16.0},
                  {400.0, 7300.0, -14.0, 20.0}};
    for (const auto& l : levels) {
        world::AloftLevel level;
        level.pressure_hpa = l.pressure;
        level.height_m = l.height;
        level.temperature_c = l.temperature;
        level.wind_east_mps = l.east;
        aloft.levels.push_back(level);
    }
    warm.aloft = aloft;
    for (world::WeatherReport* r : {&gusty, &warm}) {
        r->surface.latitude_deg = station_lat;
        r->surface.longitude_deg = station_lon;
        r->surface.elevation_m = elevation;
        r->air_seed = world::air_seed_of(r->surface.metar);
    }
    world::ReportedWeather gusty_weather(gusty, nullptr, 0.0, ground);
    world::ReportedWeather warm_weather(warm, nullptr, 0.0, ground);

    std::uint64_t state = 12345;
    const auto next = [&] {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<double>(state >> 11) / 9007199254740992.0;
    };
    std::printf(
        "air of KABQ 180759Z 18027G37KT, then KABQ 182200Z 24008KT 33/02 under a "
        "well-mixed layer, over a ridge, in 1e-11 m/s north, east and down\n");
    for (int i = 0; i < 1000; ++i) {
        const bool morning = i < 500;
        const double lat = station_lat + (next() - 0.5) * 0.36;
        const double lon = station_lon + (next() - 0.5) * 0.36;
        const double above = next() * (morning ? 1500.0 : 3000.0);
        const double time = next() * 3600.0;
        const double height = (morning ? elevation : ground(lat, lon)) + above;
        const auto c =
            (morning ? gusty_weather : warm_weather).at(lat, lon, height, time);
        std::printf("air %d %lld %lld %lld\n", i,
                    static_cast<long long>(std::llround(c.wind_north_mps * 1e11)),
                    static_cast<long long>(std::llround(c.wind_east_mps * 1e11)),
                    static_cast<long long>(std::llround(c.wind_down_mps * 1e11)));
    }
    return 0;
}

} // namespace

// **Completes a session with a server, and says so.** This is a client in
// the only sense the transport needs: it knows the server's static key, does
// the handshake, seals something and is answered. It flies nothing.
//
// It is here rather than in the client proper because the transport can be
// shown to work long before there is anything to fly over it, and a test
// needs something to point at a server.
// **Staying connected, which is answering the server's knocks.** The server
// pings each connection once a second and draws the round trip on its
// dashboard; a client that answers is also a client the server does not let
// go. Nothing else is sent, because nothing else is defined to go inside a
// sealed body yet - see `docs/TRANSPORT.md`, "What is not here yet".
// **How often a client sends its inputs.** REQUIREMENTS.md does not fix a
// rate; 30 Hz is enough that the server never waits for one and few enough
// that four clients do not flood it, and with four frames in every packet a
// loss of three in a row still loses nothing.
constexpr double inputs_every_s = 1.0 / 30.0;

// **A client that predicts** (`connect ... --predict`): what a real
// client does with its own aircraft and everybody else's, measured.
//
// Its own aircraft is flown here, at 120 Hz, on the inputs this client sends,
// and put right by the motion in each state update (sim::Prediction) - how far
// each correction moved it is the prediction error. Every other aircraft is
// shown 100 ms in the past between the snapshots that arrived
// (net::Interpolated), sampled at 60 Hz as a screen would be, and each frame
// written down (`--track`). What it drew is not judged here: against the
// updates it heard itself it could only agree with itself, since what it lost
// it never knew. A test judges it against a client that heard everything
// (tests/tools/interpolation_check.cpp).
// **The time this client's own writing kept it waiting**, seconds: what
// handing its files' lines over took less the CPU time it used, which is
// already its own. A wait the system makes it - for the thread that writes
// them, which it shares a lock with - is this client's time between frames,
// not the machine's not running it (`Predicting::render`).
double own_writes_waited_s = 0.0;

// **The longest one write of its files took**, seconds, on the thread that
// writes them: a disk that holds a write up holds that thread, not this
// client's frames.
std::mutex longest_write_mutex;
double longest_write_s = 0.0;
double own_longest_write_s() {
    const std::lock_guard<std::mutex> held(longest_write_mutex);
    return longest_write_s;
}
// And how many of its files' writes failed, there.
std::atomic<int> writes_failed{0};

// **A file written on a thread of its own**, its lines handed over in
// chunks. Written on the client's thread, a write a macOS runner's disk held
// up for 297 ms held its frames as long: a frame 315 ms late, its CPU time
// 3 ms of it (2026-11-25, and very likely nightly 44954156532's 401 ms). The
// handing over is timed into `own_writes_waited_s`; what is not yet written
// as the file is let go of is written then, and the thread joined.
class TimedFileBuf : public std::streambuf {
public:
    TimedFileBuf() = default;
    TimedFileBuf(const TimedFileBuf&) = delete;
    TimedFileBuf& operator=(const TimedFileBuf&) = delete;
    ~TimedFileBuf() override { close(); }

    bool open(const std::string& file, std::ios::openmode mode) {
        close();
        file_.open(file, std::ios::binary | std::ios::out |
                             ((mode & std::ios::app) != 0 ? std::ios::app : std::ios::trunc));
        if (!file_.is_open()) {
            return false;
        }
        stopping_ = false;
        failed_ = false;
        writer_ = std::thread([this] { write_out(); });
        return true;
    }
    // A test's slow disk (`--slow-write`): the first write `after_s` or more
    // after now held `ms` milliseconds.
    void slow_once(double after_s, double ms) {
        const std::lock_guard<std::mutex> held(mutex_);
        slow_from_ = std::chrono::steady_clock::now() +
                     std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                         std::chrono::duration<double>(after_s));
        slow_ms_ = ms;
    }

protected:
    // **A write that failed fails the stream**, as a filebuf's does: once
    // the thread that writes has had one fail, every write after it is
    // refused, so the stream's badbit is set and `if (track_out)` stops.
    int_type overflow(int_type c) override {
        if (failed_) {
            return traits_type::eof();
        }
        if (traits_type::eq_int_type(c, traits_type::eof())) {
            return traits_type::not_eof(c);
        }
        chunk_.push_back(traits_type::to_char_type(c));
        if (chunk_.size() >= chunk_bytes) {
            hand_over();
        }
        return c;
    }
    std::streamsize xsputn(const char_type* s, std::streamsize n) override {
        if (failed_) {
            return 0;
        }
        chunk_.append(s, static_cast<std::size_t>(n));
        if (chunk_.size() >= chunk_bytes) {
            hand_over();
        }
        return n;
    }
    int sync() override {
        hand_over();
        return failed_ ? -1 : 0;
    }

private:
    static constexpr std::size_t chunk_bytes = 64 * 1024;

    // The chunk so far, to the thread that writes, timed.
    void hand_over() {
        if (chunk_.empty() || !file_.is_open()) {
            return;
        }
        const auto began = std::chrono::steady_clock::now();
        const double cpu_s = glideslope::platform::thread_cpu_s();
        {
            const std::lock_guard<std::mutex> held(mutex_);
            waiting_.push_back(std::move(chunk_));
        }
        chunk_.clear();
        ready_.notify_one();
        const double wall =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
        const double cpu = glideslope::platform::thread_cpu_s() - cpu_s;
        own_writes_waited_s += std::max(0.0, wall - std::max(0.0, cpu));
    }

    void write_out() {
        std::unique_lock<std::mutex> held(mutex_);
        for (;;) {
            ready_.wait(held, [this] { return stopping_ || !waiting_.empty(); });
            if (waiting_.empty()) {
                return; // stopping, and all written
            }
            std::deque<std::string> these;
            these.swap(waiting_);
            const bool slow =
                slow_ms_ > 0.0 && std::chrono::steady_clock::now() >= slow_from_;
            const double slow_ms = slow ? slow_ms_ : 0.0;
            if (slow) {
                slow_ms_ = 0.0;
            }
            held.unlock();
            const auto began = std::chrono::steady_clock::now();
            if (slow_ms > 0.0) {
                std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(slow_ms));
            }
            for (const std::string& c : these) {
                file_.write(c.data(), static_cast<std::streamsize>(c.size()));
            }
            file_.flush();
            if (!file_ && !failed_) {
                failed_ = true;
                ++writes_failed;
            }
            const double wall =
                std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
            {
                const std::lock_guard<std::mutex> longest(longest_write_mutex);
                longest_write_s = std::max(longest_write_s, wall);
            }
            held.lock();
        }
    }

    void close() {
        if (!file_.is_open()) {
            return;
        }
        hand_over();
        {
            const std::lock_guard<std::mutex> held(mutex_);
            stopping_ = true;
        }
        ready_.notify_one();
        writer_.join();
        file_.close();
    }

    std::ofstream file_;
    std::atomic<bool> failed_{false};
    std::string chunk_;
    std::mutex mutex_;
    std::condition_variable ready_;
    std::deque<std::string> waiting_;
    bool stopping_ = false;
    std::chrono::steady_clock::time_point slow_from_{};
    double slow_ms_ = 0.0;
    std::thread writer_;
};

// An output file written through a TimedFileBuf.
class TimedFile : public std::ostream {
public:
    TimedFile() : std::ostream(&buf_) {}
    void open(const std::string& file, std::ios::openmode mode) {
        if (!buf_.open(file, mode | std::ios::out)) {
            setstate(std::ios::failbit);
        }
    }
    void slow_once(double after_s, double ms) { buf_.slow_once(after_s, ms); }

private:
    TimedFileBuf buf_;
};

class Predicting {
public:
    // **What she weighs**, lb, as her prediction has her, for her copilot
    // (PlayersCopilot::look); none before her prediction is built.
    std::optional<double> weight_lbs() const {
        if (!aircraft_) {
            return std::nullopt;
        }
        return aircraft_->property("inertia/weight-lbs");
    }

    // **A STOVL landing flown through a server** (`--stovl-land`): the
    // pilot's controls - for her first `stovl_selected_from` inputs the
    // power a server holds for a player who has not touched anything (0.6,
    // the stick centred), and from then on every input the same: STOVL mode
    // selected, the stick full forward, the lever at 0.7 and never moved,
    // so that it is never the pilot's speed - and the prediction built over
    // the DEM.
    //
    // **Selected once the server is flying her inputs**, five seconds in, as
    // a pilot would: the transition law is seeded from the controls she
    // has when it is selected, and its integrals carry that seed for as
    // long as it flies her. Selected with the first input, it was seeded on
    // the server from the power the server held for her before any input
    // had arrived (0.6), and in the prediction from a model just loaded (0):
    // the two laws' throttle integrals began 0.6 apart and were still 0.17
    // apart two minutes on (PROJECT_STATUS.md, 2026-10-14).
    //
    // **And once this client's prediction has settled** - the clocks'
    // difference known (sim::Prediction::settled) - not at an input's
    // number. The law's height asked is seeded on each side from her height
    // as each saw it at the selector (sim::Controller), and the stick moves
    // both alike from there: before the server told it (net::OwnMotion,
    // since protocol 13) the prediction held whatever it was off by then,
    // and selected while a busy machine was still settling the median error
    // stayed 108 mm. Told it, selected at the 150th input under the same
    // load, the median was 1 to 37 mm (PROJECT_STATUS.md, 2026-10-16): what
    // is left is the law's other state, also seeded on each side, and a
    // step apart when the selector reaches the server a step late
    // (COMPLETION_PLAN, Phase 9, "drifts from the server's flight-control
    // laws"). Selecting once settled pins the law's agreement, not the
    // join's.
    static constexpr std::uint32_t stovl_selected_from = 150;
    //
    // **The ground built before joining**: the DEM's coverage, its tiles'
    // store and the geoid, read here rather than as the prediction begins.
    // Read then, they held the first frame of the prediction for 0.8 s in a
    // debug build: the steps it then flew at once were taken as begun on
    // the input sent after the hold, the clocks' difference was put 55
    // steps short, and once it came right the prediction was put right by
    // 85 m (PROJECT_STATUS.md, 2026-10-14).
    void stovl_land(std::shared_ptr<const StovlGround> ground) {
        stovl_land_ = true;
        stovl_ground_ = std::move(ground);
        collision_ = stovl_ground_->collision;
    }
    glideslope::sim::Controls stovl_pilot(std::uint32_t sequence) {
        glideslope::sim::Controls c;
        // Gear down: it lands her, vertically.
        c.gear = 1.0;
        c.throttle = 0.6;
        if (!stovl_selected_at_ && sequence >= stovl_selected_from && prediction_ &&
            prediction_->settled()) {
            stovl_selected_at_ = sequence;
        }
        if (!stovl_selected_at_ && stovl_at_once_ && sequence > 0) {
            stovl_selected_at_ = sequence;
        }
        if (stovl_selected_at_) {
            c.stovl = selector_off_ ? 0.0 : 1.0;
            c.throttle = 0.7;
            c.elevator = stovl_level_ ? 0.0 : -1.0;
            const long after = static_cast<long>(sequence) - static_cast<long>(*stovl_selected_at_);
            if (stovl_bank_at_ >= 0 && after >= stovl_bank_at_ && after < stovl_bank_at_ + 60) {
                c.aileron = 1.0;
            }
            if (stovl_off_braked_at_ >= 0 && after >= stovl_off_braked_at_ && !stovl_off_from_ &&
                (stovl_off_below_kcas_ < 0.0 || stovl_jet_borne_under(stovl_off_below_kcas_))) {
                stovl_off_from_ = sequence;
                stovl_off_kcas_ = aircraft_ ? aircraft_->property("velocities/vc-kts") : 0.0;
            }
            if (stovl_off_from_ && sequence >= *stovl_off_from_) {
                if (!stovl_selector_stays_) {
                    c.stovl = 0.0;
                }
                c.left_brake = 0.8;
                c.right_brake = 0.6;
            }
            // **Her selector off, converted back, her lever moved**: with
            // her pilot's hands off her law holds her converted back
            // (sim::Controller, `hands_off`), so a person flying her on
            // moves the lever, and she is let go.
            if (selector_off_ && prediction_ && prediction_->laws() &&
                prediction_->laws()->transition() &&
                prediction_->laws()->transition()->stage() ==
                    glideslope::sim::Transition::Stage::wing_borne) {
                c.throttle = 0.8;
            }
        }
        return c;
    }
    // `--stovl-off-braked-at`.
    void stovl_off_braked(long at, bool selector_stays, double below_kcas) {
        stovl_off_braked_at_ = at;
        stovl_selector_stays_ = selector_stays;
        stovl_off_below_kcas_ = below_kcas;
    }
    // `--stovl-off-braked-below`: her prediction's law flies her jet-borne,
    // under `kcas`.
    bool stovl_jet_borne_under(double kcas) const {
        return aircraft_ && prediction_ && prediction_->laws() &&
               prediction_->laws()->transition() &&
               prediction_->laws()->transition()->stage() ==
                   glideslope::sim::Transition::Stage::jet_borne &&
               aircraft_->property("velocities/vc-kts") < kcas;
    }
    // Her KCAS at the input that put her brakes on, as her prediction had it.
    double stovl_off_kcas() const {
        return stovl_off_kcas_;
    }
    // **Her brakes on (and her selector off, but with `--stovl-braked-at`),
    // the server has it, and her law still flies her**
    // (`--leave-once-braked`): the stage her law is in, or none.
    std::optional<int> off_braked_and_applied() const {
        if (!stovl_off_from_ || !prediction_ || !prediction_->laws() ||
            !prediction_->laws()->transition()) {
            return std::nullopt;
        }
        if (applied_seen_ < *stovl_off_from_) {
            return std::nullopt;
        }
        return static_cast<int>(prediction_->laws()->transition()->stage());
    }
    // `--stovl-level`, `--stovl-bank-at`.
    void stovl_stick(bool level, long bank_at) {
        stovl_level_ = level;
        stovl_bank_at_ = bank_at;
    }
    // **Selected with its very first input** (`--stovl-at-once`): its
    // inputs wait for the server's word on the levers it holds her on.
    void stovl_at_once() {
        stovl_at_once_ = true;
    }
    // `--selector-off-once-handed-over`: its pilot's selector off from now.
    void selector_off() {
        selector_off_ = true;
    }
    // **Flown from what the server held her on** (`--from-held`): it joins
    // as the windowed client does, asking for her levers and sending
    // nothing until it has them, and its pilot's every input is those
    // controls, every one kept (frontend::keep_held) - a player who touches
    // nothing. With `nudge`, once the clocks' difference is settled, the
    // stick is moved back and right a fortieth for half a second of steps,
    // and then the stick and pedals are centred, as a player's first touch
    // of a stick or an arrow key does.
    void from_held(bool nudge) {
        from_held_ = true;
        nudge_.asked = nudge;
    }
    // **How long the nudge holds the stick, in this client's steps**: half
    // a second of them. Counted in inputs, as it was, it was as long as a
    // loaded machine made fifteen of its passes, and the server's held it
    // longer still (docs/status/2026-10-24-first-input-nudge-steady.md).
    static constexpr std::uint64_t nudge_steps = 60;
    static constexpr double nudge_stick = 0.025;
    glideslope::sim::Controls held_pilot(std::uint32_t sequence) {
        glideslope::sim::Controls c;
        if (levers_) {
            glideslope::frontend::keep_held(*levers_, c);
        }
        // **The stick first moves once the clocks' difference is settled**,
        // not with her first input: a server joining her is busy, owes
        // steps, and flies what arrives meanwhile early (net::HeldInputs) -
        // a nudge begun as she joined was flown 110 to 200 steps by a
        // loaded server, not 60, and banked her up to 8 degrees. Her first
        // input is still the levers she was held on (frontend::keep_held).
        if (nudge_ && prediction_) {
            const std::uint64_t step = prediction_->steps();
            if (!nudge_.from && prediction_->settled()) {
                nudge_.from = Nudge::At{sequence, step};
            }
            if (nudge_.from) {
                const double moved = step < nudge_.from->step + nudge_steps ? nudge_stick : 0.0;
                if (moved == 0.0 && !nudge_.to) {
                    nudge_.to = Nudge::At{sequence, step};
                }
                c.elevator = moved;
                c.aileron = moved;
                c.rudder = 0.0;
            }
        }
        return c;
    }
    bool flies_from_held() const {
        return from_held_;
    }
    // Whether it asks for her levers and waits for them.
    bool wants_levers() const {
        return stovl_at_once_ || from_held_;
    }
    // The aircraft it asks the levers of, once it knows its own; none once
    // they are said, or when it does not ask.
    std::optional<std::uint8_t> levers_wanted(std::uint8_t mine) const {
        if (!wants_levers() || levers_ || mine == glideslope::net::no_aircraft) {
            return std::nullopt;
        }
        return mine;
    }
    bool levers_known() const {
        return levers_.has_value();
    }
    // **Whether its levers are still watched**: until her prediction has
    // begun, so that the word she begins on says where the server read her
    // asking (net::Watched::asked_due_on, since protocol 40). Watched no
    // longer once her levers were said, a client building her for 2.5 s
    // beside 40 busy loops began on a word saying none, and counted where
    // an older word said it was read, the server 190 steps of catching up on
    // since: placed -96 steps off (docs/status/
    // 2026-12-18-a-joins-steps-owed-counted-beside-a-loaded-server.md).
    bool levers_still_watched() const {
        return levers_.has_value() && prediction_ == nullptr;
    }
    // **Her levers asked again as her prediction begins again** - a
    // take-over, a take-back, a prediction let go of: what the server holds
    // now, and where her flaps are now (since protocol 19), not where they
    // were when this client joined - an AI's S.23 taken over may have her
    // motor winding them. Her prediction waits for them, as at joining.
    void ask_levers_again() {
        if (wants_levers()) {
            levers_.reset();
            levers_count_.reset();
        }
    }
    // What the server holds her on before her first input, where it has
    // said its levers; `otherwise` where not.
    glideslope::sim::Controls held_or(const glideslope::sim::Controls& otherwise) const {
        return levers_ ? glideslope::frontend::held_as_told(*levers_) : otherwise;
    }
    // **What her prediction flies a step of input `sequence` on**: before
    // her first input (none sent, `sequence` 0), what the server holds her
    // on, where it has said it - the server flies her on its levers until an
    // input of hers arrives - and `c` after. Flown on this client's untouched
    // stick instead - the steps its prediction began by catching up, a server
    // letting steps slip having said her a word fewer steps on than this
    // client's clock - an S.23 joined with her flaps out had her motor wind
    // them in as long, and they stayed where it left them, inside her
    // selector's hundredth: 0.9973 on nightly 48743418200, run 5 of 5.
    glideslope::sim::Controls flown_on(std::uint32_t sequence,
                                       const glideslope::sim::Controls& c) const {
        if (sequence == 0 && held_on_law_) {
            return *held_on_law_;
        }
        return sequence == 0 ? held_or(c) : c;
    }
    // Whether it may send inputs: always, but selecting at once, not until
    // its prediction has begun on the server's levers - and a client flying
    // her STOVL level (`--stovl-level`), joining her, not until it has
    // begun on the server's law: an input of its own sent first, selector
    // off, would end the law and the bank it held before the server told it.
    bool ready_to_send() const {
        return (!wants_levers() && !stovl_level_) || prediction_ != nullptr;
    }
    // Its prediction down after a hover, and the server's word at rest.
    // **Her bank held, and the server has it** (`--leave-once-bank-held`):
    // the stick centred after `--stovl-bank-at`'s two seconds, the server
    // has applied that input, and this client's law holds a bank. The
    // bank held, or none.
    std::optional<double> bank_held_and_applied() const {
        if (stovl_bank_at_ < 0 || !stovl_selected_at_ || !prediction_ || !prediction_->laws() ||
            !prediction_->laws()->transition()) {
            return std::nullopt;
        }
        const long centred = static_cast<long>(*stovl_selected_at_) + stovl_bank_at_ + 60;
        const double held = prediction_->laws()->transition()->bank_held_deg();
        if (static_cast<long>(applied_seen_) < centred || held == 0.0) {
            return std::nullopt;
        }
        return held;
    }

    // **Converted and slowing** (`--hand-over-when-slowing`): her prediction's
    // lift system fully converted, jet-borne, and her ground speed under
    // `kt` and above a hover's: slowing to one.
    bool stovl_slowing_below(double kt) const {
        if (!aircraft_ || !aircraft_->has_lift_system() || stovl_hovering_at_s_) {
            return false;
        }
        const double ground_kt = std::hypot(aircraft_->property("velocities/v-north-fps"),
                                            aircraft_->property("velocities/v-east-fps")) *
                                 3600.0 / 6076.12;
        return aircraft_->property("fcs/stovl-pos-norm") >= 1.0 && ground_kt < kt;
    }
    bool stovl_done() const {
        return stovl_down_at_s_.has_value() && server_at_rest_;
    }

    // What the server has said each aircraft is (`AIRCRAFT`): its own is
    // flown as the model the server flies it as, at the loading the server
    // gives her (since protocol 14) - her figures' by that name, looked up
    // there and never joined to a path - and not before it is known; and
    // with her tanks as the server last said them (since protocol 24), put
    // on her as each prediction of her begins, after the loading.
    void introduced(std::uint8_t aircraft, const std::string& model,
                    const std::string& loading = "", const std::vector<double>& tanks = {}) {
        models_[aircraft] = model;
        loadings_[aircraft] = loading;
        tanks_[aircraft] = tanks;
        // **Each model built as it is introduced, on a thread of its own**:
        // loading one is most of a tenth of a second in a debug build, and
        // twice that on a macOS runner. Built as the prediction began it was
        // a frame not drawn for all of it - 265 to 490 ms on CI's macOS -
        // and built here, on this client's thread, it held the updates
        // unread for half a second just after the session's clock began,
        // which put the clock's rate at 0.5 and its prediction 10.9 m off
        // (docs/status, 2026-10-21). One of each model is kept ready, built
        // and never flown (`spare`); the first frame and the prediction
        // wait for this client's own.
        if (!built_.contains(model) && !building_.contains(model)) {
            build_next(model);
        }
    }

    // **The pilot**: the controls keep changing, so that when an input
    // arrives, late or not at all, matters - a stick held still would make
    // every input the same and prediction trivially right.
    // The window client's `--test-pilot` flies the same (frontend/test_pilot.hpp).
    // Her gear where the test says (`--gear`).
    static glideslope::sim::Controls pilot(std::uint32_t sequence) {
        return glideslope::frontend::test_pilot(sequence, connect_gear.value_or(0.0));
    }

    // **The server's weather** (REQUIREMENTS.md 6.3), each whole one as it is
    // heard: its own aircraft flies it, on the session's clock - the server's
    // air, not a fetch of this client's own - with the geoid built the first
    // time a weather that is not still air is heard, from the cache.
    // The runways the server's air lays a condition on, laid on the
    // weather flown if they are for it (frontend::HeardAir::conditions_heard).
    void runway_conditions(const glideslope::net::RunwayConditions& conditions) {
        if (air_) {
            (void)air_->conditions_heard(conditions);
        }
    }
    // **The air its own aircraft flew, step by step**, of the server's
    // stations (frontend::AirFlown).
    void note_air() {
        if (air_ && air_->stations()) {
            constexpr double mps_per_fps = 0.3048;
            air_flown_.note({aircraft_->property("atmosphere/wind-north-fps") * mps_per_fps,
                             aircraft_->property("atmosphere/wind-east-fps") * mps_per_fps,
                             aircraft_->property("atmosphere/wind-down-fps") * mps_per_fps},
                            aircraft_->property("position/lat-geod-deg"),
                            aircraft_->property("position/long-gc-deg"), *air_->stations());
            // **As its ground arrives**: the worst step of the wind from the
            // first flown with every tile had, until it is all in and a
            // second more.
            if (arrived_at_step_ &&
                air_flown_.steps() - *arrived_at_step_ <= arriving_steps) {
                worst_arriving_mps_ =
                    std::max(worst_arriving_mps_, air_flown_.last_wind_step_mps());
                ++steps_arriving_;
            } else if (!arrived_at_step_ && air_ground_had()) {
                // From here, and not before, the next step flies on it where
                // it is held for a test: none flown on it goes uncounted.
                arrived_at_step_ = air_flown_.steps();
            }
        }
    }
    // Every tile the air has asked for, fetched, and none held for a test.
    bool air_ground_had() const {
        if (!connect_stovl_ground || !connect_stovl_ground->air_tiles ||
            connect_air.no_ground_lift || air_flown_.steps() < connect_air.ground_held_steps) {
            return false;
        }
        const glideslope::world::TilesAhead& tiles = *connect_stovl_ground->air_tiles;
        return tiles.fetched() > 0 && tiles.waiting() == 0;
    }

    // False, with why, for a weather refused (frontend::HeardAir::heard).
    bool weather(const glideslope::net::Weather& w,
                 const std::optional<glideslope::net::WeatherAloft>& aloft, std::string& why) {
        // **Over the collision ground**, prepared before joining, as the
        // server's air is (glideslope_server's Fleet::fly_in): its thermals
        // stand on it and its lift is made from it. Without it - a client
        // flying its own still air - over none; and over none for a test
        // (`--no-ground-lift`).
        const std::shared_ptr<const StovlGround> ground = connect_stovl_ground;
        if (!ground && !geoid_for_air_ && !w.metar.empty()) {
            // Built for the first weather that is not still air; still air
            // before it was no weather at all, and nothing is lost.
            geoid_for_air_ = std::make_unique<glideslope::world::Geoid>(
                glideslope::world::egm2008_geoid(glideslope::platform::cache_directory(),
                                                 glideslope::world::http_fetch()));
            air_.reset();
        }
        if (!air_) {
            // The geoid is kept: the wind's profile is in height above the
            // sea.
            // **On the clock of the step being flown** - forward or again,
            // in a replay - as the server will fly it (sim::Prediction::
            // session_time_s), and this machine's estimate of the session's
            // clock before that is known.
            // **The moment it was asked at is kept** (`air_asked_at_s_`),
            // so that each step flown forward is held to the server's
            // moment for it (`gust_clock_`).
            glideslope::world::GroundAt beneath;
            glideslope::world::WaterAt water;
            if (ground && !connect_air.no_ground_lift) {
                beneath = glideslope::frontend::air_ground(ground->collision, ground->air_tiles,
                                                   ground->geoid.get());
                water = glideslope::frontend::air_water(ground->collision, ground->air_tiles,
                                                        ground->geoid.get());
                if (connect_air.ground_held_steps > 0) {
                    beneath = [this, had = std::move(beneath)](double lat, double lon) {
                        const double height = had(lat, lon);
                        if (!arrived_at_step_) {
                            throw glideslope::world::GroundNotHad("held for a test");
                        }
                        return height;
                    };
                    water = [this, had = std::move(water)](double lat, double lon) {
                        const bool open = had(lat, lon);
                        if (!arrived_at_step_) {
                            throw glideslope::world::GroundNotHad("held for a test");
                        }
                        return open;
                    };
                }
            }
            air_.emplace(ground ? ground->geoid.get() : geoid_for_air_.get(), beneath, [this] {
                double t = session_now_s_;
                if (prediction_) {
                    if (const auto known = prediction_->session_time_s()) {
                        t = *known;
                    }
                }
                air_asked_at_s_ = t;
                return t;
            }, water);
        }
        if (!air_->heard(w, aloft, &why)) {
            return false;
        }
        if (aircraft_ && air_->air()) {
            aircraft_->set_weather(air_->air());
        }
        return true;
    }

    // Flies its own aircraft forward to `local_s`, on the input most recently
    // sent, which is what the server will fly too.
    void advance(double local_s, std::uint32_t sequence, const glideslope::sim::Controls& c) {
        // The session's clock, which the air is on: as this machine's clock
        // makes it now.
        if (clock_.known()) {
            session_now_s_ = clock_.now(local_s);
        }
        // **At the server's pace** (sim::Pacing), steered by the clocks'
        // difference the prediction measures: a server behind real time
        // flies each input for fewer steps, and so, then, does this.
        if (paced_ && clock_.known()) {
            pacing_.before_held(clock_.rate());
        }
        const double flown_s = paced_ ? pacing_.at(local_s) : local_s;
        const auto due = static_cast<long long>(flown_s *
                                                static_cast<double>(glideslope::sim::steps_per_second));
        note_began(sequence, c);
        if (ai_flying_) {
            // The AI pilot flies it, on the server: nothing is flown here.
            stepped_ = due;
            return;
        }
        if (!prediction_) {
            keep_unflown(due, sequence, c);
            return;
        }
        // Where it was flown to on this input, step by step, for the
        // server's word on the same input, as far into it, to be held
        // against - once it has had the server's word on any input of its.
        // Before that it flew on from an update a trip old, which it could
        // not carry forward over the time the server flew before any input
        // of its arrived: it is joining, not predicting.
        // Taken back from the AI, likewise, until the server has applied an
        // input sent since and the controls have met the pilot's
        // (sim::Controller: at a hand's pace, full travel in a second).
        // And once the clocks' difference is known (sim::offset_settled):
        // before that the error is the estimate settling.
        const bool answering = answered_ && !resuming_ && local_s >= settled_at_s_;
        const bool counted = answering && prediction_->settled();
        for (; stepped_ < due; ++stepped_) {
            const std::uint64_t step = prediction_->steps();
            glideslope::sim::Controls fed = flown_on(sequence, c);
            if (connect_nan_at_s >= 0.0 && !nan_given_ && local_s >= connect_nan_at_s) {
                fed.elevator = std::numeric_limits<double>::quiet_NaN();
                nan_given_ = true;
            }
            air_asked_at_s_.reset();
            prediction_->step(sequence, fed);
            if (law_since_ && sequence == 0) {
                ++law_steps_before_first_input_;
            }
            const std::optional<double> air_at_s = air_asked_at_s_;
            const std::optional<std::int64_t> difference = prediction_->clocks_difference();
            busy_for(connect_slow_step_s);
            if (prediction_->lost()) {
                let_go(sequence);
                break;
            }
            if (law_since_ && !law_since_->did && prediction_->laws()) {
                const glideslope::sim::Transition* law = prediction_->laws()->transition();
                if (!law) {
                    char did[80];
                    std::snprintf(did, sizeof did, "let her go, converted, %.1f s after",
                                  static_cast<double>(prediction_->steps() - law_since_->told_at_step) /
                                      static_cast<double>(glideslope::sim::steps_per_second));
                    law_since_->did = did;
                }
            }
            if (!law_made_ && prediction_->laws() && prediction_->laws()->transition()) {
                law_made_ = {sequence, step,
                             prediction_->laws()->transition()->throttle_integral_made_with(),
                             prediction_->laws()->pilots_laws().applied.pitch_trim};
            }
            const glideslope::sim::Motion flown = aircraft_->motion();
            predicted_at_.push_back({step, flown.location_ecef_m,
                                     std::hypot(flown.uvw_mps[0], flown.uvw_mps[1],
                                                flown.uvw_mps[2]),
                                     counted && sequence > 0, glideslope::frontend::pitch_of(flown), air_at_s, difference,
                                     shown_window_.empty()
                                         ? std::nullopt
                                         : std::optional<std::int64_t>(*std::min_element(
                                               shown_window_.begin(), shown_window_.end())),
                                     difference ? std::count_if(shown_window_.begin(),
                                                                shown_window_.end(),
                                                                [d = *difference](std::int64_t v) {
                                                                    return v < d;
                                                                })
                                                : 0});
            if (predicted_at_.size() > glideslope::sim::most_unacknowledged) {
                predicted_at_.pop_front();
            }
            note_air();
        }
        if (!prediction_) {
            // Let go of on the way (let_go): the rest kept for the next.
            keep_unflown(due, sequence, c);
            return;
        }
        if (stepped_ == due && sequence > 0 && !answering &&
            (joining_.empty() || joining_.back() != sequence)) {
            joining_.push_back(sequence);
        }
        if (stovl_land_) {
            stovl_stages(local_s);
        }
        held_trim_stages();
        flap_stages();
    }

    // **The step input `sequence` leaves at** (sim::Prediction::sent): the
    // step it will be flown from, plus the steps this machine's clock -
    // paced, as `advance` flies - has moved on since that was reckoned.
    // Returns the step it names on the wire, or `net::step_not_said`.
    std::uint32_t sending(std::uint32_t sequence, double local_s) {
        if (!prediction_ || ai_flying_) {
            return glideslope::net::step_not_said;
        }
        const double flown_s = paced_ ? pacing_.would_be_at(local_s) : local_s;
        const auto due = static_cast<long long>(
            flown_s * static_cast<double>(glideslope::sim::steps_per_second));
        const auto late = static_cast<std::uint64_t>(std::max(0LL, due - stepped_));
        most_sent_late_ = std::max(most_sent_late_, late);
        // How late each recent input was sent, for her selecting input's
        // (`selecting_`): it is sent before her law is made on it.
        if (!selecting_.sent_late) {
            sent_late_of_.emplace_back(sequence, late);
            if (sent_late_of_.size() > 64) {
                sent_late_of_.pop_front();
            }
            if (law_made_) {
                for (const auto& [s, l] : sent_late_of_) {
                    if (s == law_made_->input) {
                        selecting_.sent_late = l;
                    }
                }
            }
        }
        return glideslope::frontend::stamp_sent(*prediction_, sequence, late);
    }

    // **The step each input began at here**, whoever flies her: the server
    // says which input it last applied and how far into it it has flown,
    // and a prediction begun on that word is carried from there to now
    // (start). Kept from the newest input the server says it applied, and
    // so across a hand-over, where `before_` keeps four seconds; at most
    // 65,536 of them, the oldest let go first. A sequence lower than the
    // newest kept - a session begun again numbers from 1 - lets every one
    // kept go: they were another session's.
    void note_began(std::uint32_t sequence, const glideslope::sim::Controls& c) {
        newest_sent_ = c;
        if (!input_began_.empty() && sequence < input_began_.rbegin()->first) {
            input_began_.clear();
        }
        if (sequence == 0 || (!input_began_.empty() && input_began_.rbegin()->first == sequence)) {
            return;
        }
        input_began_[sequence] = stepped_;
        // Bounded: as many as `steps_into_input` can count steps for.
        while (input_began_.size() > 65536) {
            input_began_.erase(input_began_.begin());
        }
    }
    void heard_applied(std::uint32_t last_applied) {
        input_began_.erase(input_began_.begin(), input_began_.lower_bound(last_applied));
    }

    // Nothing to fly yet, but what would have been flown is kept: when the
    // first update comes it is already a trip old, and these are what carry
    // it forward to now (start).
    void keep_unflown(long long due, std::uint32_t sequence, const glideslope::sim::Controls& c) {
        for (; stepped_ < due; ++stepped_) {
            before_.push_back({sequence, c});
            if (before_.size() > glideslope::sim::most_unacknowledged) {
                before_.pop_front();
            }
        }
        if (sequence > 0 && (joining_.empty() || joining_.back() != sequence)) {
            joining_.push_back(sequence);
        }
    }

    // **A prediction gone to a number not finite is let go of**
    // (sim::Prediction::lost) and its aircraft with it, and the server's
    // state taken back as on a fresh start: a new aircraft, put where the
    // next word says and flown on from there, as after a take-back. Said
    // once for each thing it went to, with the step and the aircraft;
    // counted every time.
    void let_go(std::uint32_t sequence) {
        const glideslope::sim::Prediction::Lost lost = *prediction_->lost();
        ++let_go_;
        compared_when_let_go_ = compared_;
        if (said_lost_.insert(lost.what).second) {
            std::fprintf(stderr,
                         "glideslope_cli: its prediction of aircraft %u (%s) went to a number "
                         "not finite at its step %llu - %s - and is let go of, and started "
                         "again from the server's next word\n",
                         static_cast<unsigned>(yours_), aircraft_model_.c_str(),
                         static_cast<unsigned long long>(lost.step), lost.what.c_str());
        }
        resuming_ = true;
        resumed_from_ = sequence + 1;
        prediction_.reset();
        ask_levers_again();
        shown_window_.clear(); // as the prediction's own window is (`gust_clock_`)
        drop_words("let go of, not finite");
        keep_built();
        before_.clear();
        predicted_at_.clear();
        pacing_.hold();
    }

    // **The words held for a prediction let go of, dropped** - and the
    // joined words compared in the pass, never to be put right from.
    void drop_words(const std::string& why) {
        words_.drop(why);
        after_a_slip_.figure(std::nullopt);
        joined_let_go_ += joined_in_pass_.size();
        joined_in_pass_.clear();
    }

    void heard(const glideslope::net::StatePacket& state, double local_s) {
        yours_ = state.your_aircraft;
        // The session clock, at the rate it runs (net::SessionClock).
        clock_.heard(state.simulation_time_s, local_s);
        // When each update arrived, and what the clock made of it.
        if (track_) {
            *track_ << "arrived " << state.simulation_time_s << ' ' << local_s << ' '
                    << clock_.now(local_s) << ' ' << clock_.rate() << '\n';
        }
        // The watched aircraft's controls, kept by the time they were true.
        if (state.watched) {
            watched_[state.simulation_time_s] = *state.watched;
            while (watched_.size() > 64) {
                watched_.erase(watched_.begin());
            }
        }
        // **An update older than one already used is not used again** for
        // this client's own aircraft: the network reorders them, the newer
        // one has put it right already, and the inputs the older would have
        // it fly again are gone. The other aircraft take it - interpolation
        // sorts its snapshots itself.
        const bool newest = !reconciled_s_ || state.simulation_time_s > *reconciled_s_;
        // **The server's word on a STOVL landing**: at a hover's speed while
        // this client's prediction hovers, and at rest once it is down.
        if (stovl_land_ && state.yours) {
            const double mps = std::hypot(static_cast<double>(state.yours->uvw_mps[0]),
                                          static_cast<double>(state.yours->uvw_mps[1]),
                                          static_cast<double>(state.yours->uvw_mps[2]));
            if (stovl_hovering_at_s_ && !stovl_down_at_s_ && mps < 1.5) {
                server_hovered_ = true;
            }
            if (stovl_down_at_s_ && mps < 0.3) {
                server_at_rest_ = true;
            }
        }
        if (newest) {
            heard_applied(state.last_input_applied);
        }
        if (state.yours && newest && !ai_flying_) {
            if (law_since_ && !glideslope::net::stovl_height_asked(*state.yours)) {
                law_since_->server_let_go = true;
            }
            reconciled_s_ = state.simulation_time_s;
            if (wants_levers() && !levers_ && state.watched &&
                state.watched->aircraft == state.your_aircraft) {
                levers_ = state.watched;
                levers_told_s_ = state.simulation_time_s;
                // Where the server was, and when, as her levers were read:
                // the pace it flies at is measured from here (join_pace).
                levers_read_s_ = since_began();
                levers_first_trip_ =
                    wall_step(since_began()) -
                    glideslope::frontend::asked_step_answered(levers_asked_steps_,
                                                             state.watched->asking)
                        .value_or(wall_step(since_began()));
                // **The round trip they took**: from the asking they answer -
                // by its number, which they carry (since protocol 38), not
                // the newest sent before they came - to now, on the clock
                // `stepped_` counts by. Asked again each second while
                // unanswered, an older asking answered more than a second
                // late was counted from the newest, up to 120 steps short
                // (docs/status/
                // 2026-12-17-the-command-line-client-counts-its-joins-from-the-asking-answered.md).
                if (glideslope::frontend::asked_step_answered(levers_asked_steps_,
                                                              state.watched->asking)) {
                    levers_answered_ = state.watched->asking;
                }
            }
            // **Counted again from each word read until she is begun**, from
            // that word's own asking and where it says the server read it
            // (since protocol 40, frontend::JoinLeversCount): one begun on a
            // later word than her levers' is a round trip on from the asking
            // all the same, the server's catching up and letting slip
            // between the two words said in the later one.
            if (levers_ && !prediction_ && state.watched &&
                state.watched->aircraft == state.your_aircraft) {
                // **In the server's steps**, at the pace the word says the
                // server flew over the asking's own span
                // (frontend::join_pace_over_asking): a server run slower
                // than real time (`--test-pace`) flies fewer in the same
                // round trip.
                const double pace = glideslope::frontend::join_pace_answered(
                    levers_asked_steps_, state.watched->asking, wall_step(since_began()),
                    state.watched->asked_due_on, levers_first_trip_);
                levers_count_.word(levers_asked_steps_, state.watched->asking,
                                   wall_step(since_began()),
                                   state.watched->asked_due_on,
                                   static_cast<long long>(glideslope::sim::most_owed_at_a_join),
                                   pace);
                levers_round_trip_ = levers_count_.owed();
            }
            if (!prediction_) {
                const auto model = models_.find(state.your_aircraft);
                if (model != models_.end() && (!wants_levers() || levers_) &&
                    (!levers_ || since_began() - levers_read_s_ >= begin_held_s_)) {
                    // **A law flying her already**: not predicted until the
                    // server's `LAW_STATE` says the whole of it, and begun
                    // from that (law_told); drawn from the updates meanwhile.
                    if (glideslope::net::stovl_height_asked(*state.yours)) {
                        if (!waiting_for_law_) {
                            waiting_for_law_ = state.your_aircraft;
                            waiting_for_law_since_s_ = state.simulation_time_s;
                            ++waited_for_law_;
                        }
                        if (law_heard_ && law_heard_->aircraft == state.your_aircraft &&
                            given_for_law()) {
                            start_on_law();
                        } else if (state.simulation_time_s - waiting_for_law_since_s_ >=
                                   law_waited_most_s) {
                            // **Not waited for for ever**: a server that has
                            // not said it by now is not going to, and she is
                            // predicted from this update as before, a law made
                            // afresh, and put right by the server's words.
                            waiting_for_law_.reset();
                            ++gave_up_on_law_;
                            start(motion_of(*state.yours), model->second,
                                  loadings_[state.your_aircraft],
                                  tanks_[state.your_aircraft], state.last_input_applied,
                                  state.yours->steps_into_input);
                        }
                    } else {
                        // **What the server owed at this word, and her
                        // round trip** (since protocol 42), for a join that
                        // asks for no levers (start).
                        plain_word_ = PlainWord{state.steps_owed, state.round_trip_steps};
                        start(motion_of(*state.yours), model->second, loadings_[state.your_aircraft],
                              tanks_[state.your_aircraft], state.last_input_applied, state.yours->steps_into_input);
                        plain_word_.reset();
                    }
                }
            } else {
                // **Put right once the socket is read dry, from the newest
                // word read** (`put_right`): a word read before it is
                // superseded, and is only held against where this client
                // had flown. Put right from each, a client too slow to fly
                // the steps again as fast as the words came read them ever
                // later and never caught up (sim::Prediction::hear_clock).
                // Counted here, apart from `read_word`'s own count, so that
                // a word it misses is seen (own_words_check.cmake).
                ++own_words_heard_;
                read_word(state, local_s);
            }
        }
        for (const glideslope::net::AircraftState& a : state.aircraft) {
            if (!origin_) {
                origin_ = glideslope::world::to_geodetic({a.x_m, a.y_m, a.z_m});
                origin_ecef_ = {a.x_m, a.y_m, a.z_m};
            }
            glideslope::net::RemoteState r;
            r.time_s = state.simulation_time_s;
            local(a.x_m, a.y_m, a.z_m, true, r.north_m, r.east_m, r.down_m);
            local(static_cast<double>(a.vx_mps), static_cast<double>(a.vy_mps),
                  static_cast<double>(a.vz_mps), false, r.north_mps, r.east_mps, r.down_mps);
            r.heading_deg = static_cast<double>(a.heading_deg);
            r.pitch_deg = static_cast<double>(a.pitch_deg);
            r.roll_deg = static_cast<double>(a.roll_deg);
            r.wrecked = a.condition == glideslope::net::Condition::wrecked;
            // Its own is kept too: while the AI flies it, it is drawn from
            // the updates like any other.
            if (a.index == state.your_aircraft) {
                own_shown_.received(r);
            } else {
                others_[a.index].received(r);
            }
        }
    }

private:
    // A word on its own aircraft, as read (`read_word`).
    struct Unread {
        glideslope::net::StatePacket state;
        double local_s = 0.0;
        // Across a machine's stall (frontend::MachineStalls), and joined
        // with the clocks' difference known, as it was read.
        bool across = false;
        bool joined = false;
        // **The clocks' difference this word itself shows**: the server's
        // step its input began on, less this client's - from the word and
        // the step the input began here, not from the estimate placing it
        // (`gust_clock_`). None for an input not begun here.
        std::optional<std::int64_t> shown_difference;
    };
    using Words = glideslope::frontend::OwnWords<Unread>;

public:
    // **A word on its own aircraft, read**: placed on this client's clock
    // (sim::Prediction::hear_clock), the pace steered by it, and held
    // against where this client had flown by its own step - at once, or once
    // that step is flown (frontend::OwnWords, which the client with the
    // window shares). The newest compared puts the prediction right once the
    // socket is read dry (`put_right`): put right from each, a client too
    // slow to fly the steps again as fast as the words came read them ever
    // later and never caught up.
    void read_word(const glideslope::net::StatePacket& state, double local_s) {
        if (!prediction_ || !state.yours) {
            return;
        }
        last_read_s_ = local_s;
        // **An engine the server has stopped**, from when it was first said.
        const auto own = std::find_if(
            state.aircraft.begin(), state.aircraft.end(),
            [&](const glideslope::net::AircraftState& a) { return a.index == state.your_aircraft; });
        if (own != state.aircraft.end() &&
            own->condition == glideslope::net::Condition::engine_stopped && !engine_stopped_at_s_) {
            engine_stopped_at_s_ = local_s;
        }
        Unread word{state, local_s, false, false, std::nullopt};
        // Joined, and the clocks' difference known, before this word:
        // a correction from here on is the prediction's, not the
        // joining's (`predicted, joined:`).
        word.joined =
            answered_ && !resuming_ && local_s >= settled_at_s_ && prediction_->settled();
        // Within the words after a machine's stall, counted apart
        // (frontend::MachineStalls).
        word.across = stalls_.word(state.simulation_time_s);
        const std::uint64_t server_steps =
            glideslope::frontend::server_steps_of(state.simulation_time_s);
        const std::uint32_t applied = state.last_input_applied;
        applied_seen_ = std::max(applied_seen_, applied);
        const std::size_t samples_before = prediction_->samples_taken();
        const auto at =
            prediction_->hear_clock(applied, state.yours->steps_into_input, server_steps);
        // **This word's sample, if it took one**, and how far the samples
        // fell across a slip (frontend::AfterASlip::sampled).
        if (prediction_->samples_taken() > samples_before) {
            after_a_slip_.sampled(prediction_->newest_sample()->difference);
        }
        // **The clocks' difference as this word left it**, settled: moved
        // two steps or more at once, a slip is seen (frontend::AfterASlip).
        after_a_slip_.figure(prediction_->settled() ? prediction_->clocks_difference()
                                                    : std::nullopt);
        if (const auto began = prediction_->began_at(applied);
            began && state.yours->steps_into_input <= server_steps) {
            word.shown_difference =
                static_cast<std::int64_t>(server_steps - state.yours->steps_into_input) -
                static_cast<std::int64_t>(*began);
            // **The words' own differences, over the words the estimate is
            // taken over** (sim::offset_window): the least of them is what
            // the estimate would be were it right (`gust_clock_`).
            if (prediction_->samples_taken() > samples_before) {
                shown_window_.push_back(*word.shown_difference);
                while (shown_window_.size() > glideslope::sim::offset_window) {
                    shown_window_.pop_front();
                }
            }
        }
        // **The server's step her selecting input was first flown on**, from
        // the first word naming it or a later input as the newest applied:
        // that input's first step, which is hers where the word names hers,
        // and later than hers where it names a later one - a bound, said so
        // (StovlLawByStep::said).
        if (law_made_ && !selecting_.server_began && applied >= law_made_->input &&
            state.yours->steps_into_input <= server_steps) {
            selecting_.server_began = server_steps - state.yours->steps_into_input;
            selecting_.exact = applied == law_made_->input;
        }
        // **Each word's sample, for a test to read**: the input, the clocks'
        // difference taken, how late its input was sent, and what it said
        // from the step the input began on.
        if (const auto sample = prediction_->newest_sample()) {
            most_sampled_late_ = std::max(most_sampled_late_, sample->sent_late);
            if (track_) {
                *track_ << "sample " << local_s << ' ' << applied << ' ' << sample->difference
                        << ' ' << sample->sent_late << ' ' << sample->from_began << '\n';
            }
        }
        // **Where the server flew the nudge from, and the stick centred**:
        // the first input of each heard, and the server's step it began at
        // - as near as the words fall. By every word read.
        if (nudge_.from && applied >= nudge_.from->input) {
            const Nudge::At began{applied, server_steps - state.yours->steps_into_input};
            auto& first = nudge_.to && applied >= nudge_.to->input ? nudge_.centred_heard
                                                                    : nudge_.heard;
            if (!first || applied < first->input) {
                first = began;
            }
        }
        ++read_in_pass_;
        // The pace steered by the clocks' difference, once it is
        // known; from the session clock's fitted rate the first time.
        // **By every word, superseded or not**: the pace's loop
        // integrates word by word, and steered only once a pass it came
        // back from a stall's catching up three times as slowly - within
        // a metre from the 22nd to 27th word after, against the 4th to
        // 13th (Linux debug).
        if (paced_) {
            pacing_.follow(*prediction_, local_s,
                           clock_.known() ? std::optional<double>(clock_.rate()) : std::nullopt);
        }
        words_.read(std::move(word), at, prediction_->steps(), local_s,
                    [&](const Words::Placed& p) {
                        return compare_word(p.word, *p.at_step, p.index);
                    });
        answered_ = answered_ || state.last_input_applied > 0;
        if (resuming_ && state.last_input_applied >= resumed_from_) {
            resuming_ = false;
            settled_at_s_ = local_s + 1.0;
        }
    }

    // **The prediction error**: where the server says the aircraft was
    // when it had got to an input, against where this client had flown it
    // to by the step the word is placed at. A client that lagged the server
    // - put back to each update and never flown forward again - would be
    // corrected by little at a time, and it is this, not the corrections,
    // that shows it.
    glideslope::frontend::Held compare_word(const Unread& word, std::uint64_t at_step,
                                            std::size_t index) {
        const glideslope::net::StatePacket& state = word.state;
        const double local_s = word.local_s;
        const bool across = word.across;
        const glideslope::sim::Motion m = motion_of(*state.yours);
        const std::uint32_t applied = state.last_input_applied;
        // A word not finite measures nothing (sim::first_not_finite).
        const bool not_finite = glideslope::sim::first_not_finite(m).has_value();
        glideslope::sim::Prediction::Correction c;
        // **At the step flown under the clocks' difference its own step maps
        // to** (sim::Prediction::compared_at), not the difference as now
        // known: `at_step` where the prediction cannot say.
        c.at_step = prediction_
                        ? prediction_
                              ->compared_at(glideslope::frontend::server_steps_of(
                                  state.simulation_time_s))
                              .value_or(at_step)
                        : at_step;
            const Predicted* at = glideslope::frontend::flown_at(predicted_at_, c.at_step);
            if (at != nullptr && at->counted && !not_finite) {
                const double error = glideslope::frontend::apart_m(at->where, m);
                if (across) {
                    stalls_.compared(error);
                } else if (error > worst_error_m_) {
                    worst_error_m_ = error;
                    worst_error_at_s_ = local_s;
                }
                ++compared_;
                // **Her travel in a step, from the server's words alone**:
                // between two words compared, the distance the server says
                // she moved over the steps between them, at most - her
                // speed over the ground in metres a step, wind and all,
                // which a word placed a step off is off by. Words whose
                // steps are more than twelve apart are not a speed.
                {
                    const std::uint64_t word_step =
                        glideslope::frontend::server_steps_of(state.simulation_time_s);
                    if (last_word_step_ && word_step > *last_word_step_ &&
                        word_step - *last_word_step_ <= 12) {
                        const double moved = std::hypot(
                            m.location_ecef_m[0] - last_word_where_[0],
                            m.location_ecef_m[1] - last_word_where_[1],
                            m.location_ecef_m[2] - last_word_where_[2]);
                        most_step_travel_m_ = std::max(
                            most_step_travel_m_,
                            moved / static_cast<double>(word_step - *last_word_step_));
                    }
                    last_word_step_ = word_step;
                    last_word_where_ = {m.location_ecef_m[0], m.location_ecef_m[1],
                                        m.location_ecef_m[2]};
                }
                // Joined: in the pass it is put right in, it is the word
                // put right from or one superseded (`joined words:`).
                if (word.joined) {
                    ++joined_compared_;
                    joined_in_pass_.push_back(index);
                }
                // **The gust clock**: the moment this client met the air at,
                // flying the step that is the word's own - found from the
                // difference the word itself shows, not the estimate that
                // placed it - against the server's: the word's step, which
                // it flew at `steps / 120` s (glideslope_server's now_s). A
                // step flown on an estimate other than that difference was
                // flown out by exactly as much (`estimate_off`).
                if (word.shown_difference) {
                    const std::int64_t own =
                        static_cast<std::int64_t>(
                            glideslope::frontend::server_steps_of(state.simulation_time_s)) -
                        *word.shown_difference;
                    const Predicted* truly =
                        own > 0 ? glideslope::frontend::flown_at(
                                      predicted_at_, static_cast<std::uint64_t>(own))
                                : nullptr;
                    if (truly != nullptr && truly->air_at_s && truly->clocks_difference) {
                        const std::int64_t off = std::llround(
                            (*truly->air_at_s - state.simulation_time_s) *
                            static_cast<double>(glideslope::sim::steps_per_second));
                        // **Later than the server is a fault only where the
                        // estimate stood above as many of the words' own
                        // differences as would have lowered it**
                        // (`shown_below`). Once settled the estimate is held
                        // above fewer than `offset_lowered_after` of the
                        // samples before the step (sim::ClockDifference), each
                        // sampled no later than its own word's difference -
                        // so above fewer of the words' own. A word under it is
                        // one of the few it is held against, flown later than
                        // the server by the gap: that is the estimate's
                        // design, not a fault. Until 2026-11-22 the estimate
                        // was the least, none was below it, and any later word
                        // that set no new least was one.
                        const bool a_fault_if_later =
                            truly->shown_below >=
                            static_cast<std::ptrdiff_t>(glideslope::sim::offset_lowered_after);
                        gust_clock_.compared(off,
                                             *truly->clocks_difference - *word.shown_difference,
                                             a_fault_if_later, error);
                    } else {
                        ++gust_clock_.unjudged_;
                    }
                } else {
                    ++gust_clock_.unjudged_;
                }
                // **The steps each flew between the first update
                // compared and the last**, counted, not timed: this
                // client's, from the step each was placed at, and the
                // server's, from the update's own step.
                const std::uint64_t server_step =
                    glideslope::frontend::server_steps_of(state.simulation_time_s);
                // **Not across a machine's stall**: the steps between
                // two updates either side of one are the server's late
                // flying of what came meanwhile, and the pace's steering
                // by the clocks' difference it moved (MachineStalls).
                // **Nor before the difference has settled** after one, a
                // jump or a prediction begun again: a server still
                // catching up moves it, not the pace (StepsCounted).
                // Run by run, outside them, the steps are summed.
                steps_counted_.word(
                    *c.at_step, server_step, across,
                    glideslope::frontend::StepsCounted::settled(
                        prediction_->settled(), prediction_->clocks_difference(),
                        prediction_->recent_clocks_difference(),
                        prediction_->oldest_clocks_difference()));
                errors_m_.push_back(error);
                // **Before the air's ground was had, and after**
                // (`--until-compared-on-ground`): the error while the
                // tiles its lift is made from were still being fetched -
                // the server's air with the lift on its end only - and
                // once every tile asked for had arrived.
                note_ground_had(state.simulation_time_s);
                (ground_had_at_s_ ? errors_ground_had_m_ : errors_ground_not_had_m_)
                    .push_back(error);
                if (!first_compared_at_s_) {
                    first_compared_at_s_ = state.simulation_time_s;
                }
                // **Her pitch's error**, the same way: what a law that
                // has wandered in the prediction shows first.
                const double pitch_error = std::abs(at->pitch_deg - glideslope::frontend::pitch_of(m));
                worst_pitch_error_deg_ = std::max(worst_pitch_error_deg_, pitch_error);
                if (law_step_ && !law_clocks_off_) {
                    if (const auto difference = prediction_->clocks_difference()) {
                        law_clocks_off_ = *difference - *law_step_;
                    }
                }
                if (begun_step_ && !begun_off_) {
                    if (const auto difference = prediction_->clocks_difference()) {
                        begun_off_ = *difference - *begun_step_;
                        begun_off_at_s_ = state.simulation_time_s;
                    }
                }
                // **The speed's error**: the server's word against what
                // this client had flown it to, as the distance is.
                const double server_speed =
                    std::hypot(m.uvw_mps[0], m.uvw_mps[1], m.uvw_mps[2]);
                const double speed_error = std::abs(at->speed_mps - server_speed);
                // **And where it was, not when**: the speed this client
                // had flown at the step it had flown nearest the
                // server's word. Placed by the clocks' difference, a
                // word is held against the step that difference names,
                // and a server behind real time by fits and starts moves
                // it by tens of steps for seconds (PROJECT_STATUS.md,
                // 2026-10-17): every step off is the speed's change in
                // a 120th of a second, which a glide with its engine
                // stopped makes ten times a cruise's. Nearest in place,
                // the steps off are taken out; an engine run on is not,
                // as she got there faster. Not at either end of the
                // steps kept, where the nearest may lie beyond: those are
                // left out of it and counted, and a test holds how many
                // were placed.
                const Predicted* nearest = nullptr;
                double nearest_m = std::numeric_limits<double>::infinity();
                for (const Predicted& p : predicted_at_) {
                    const double d = std::hypot(p.where[0] - m.location_ecef_m[0],
                                                p.where[1] - m.location_ecef_m[1],
                                                p.where[2] - m.location_ecef_m[2]);
                    if (d < nearest_m) {
                        nearest_m = d;
                        nearest = &p;
                    }
                }
                const bool at_an_end =
                    nearest == &predicted_at_.front() || nearest == &predicted_at_.back();
                if (at_an_end) {
                    ++nearest_at_an_end_;
                }
                const double placed_speed_error = std::abs(nearest->speed_mps - server_speed);
                const double steps_off = std::abs(static_cast<double>(nearest->step + 1) -
                                                  static_cast<double>(*c.at_step));
                // **Off where, apart from off when**: the server's word
                // against the nearest step this client flew, and how
                // many steps from the one its input placed it at. A
                // word whose input reached the server late - a relay or
                // server held up on a busy machine, which this client
                // cannot see (MachineStalls) - is placed whole steps
                // off, and its error above is those steps' travel on a
                // path flown alike; a prediction gone wrong is off the
                // path. Outside the machine's stalls, as the worst is.
                // Against the path between the steps, not the steps
                // alone: where a correction moved the steps on, the
                // steps kept skip one, and the word between them is a
                // step's travel from each on the same path.
                double off_path_m = nearest_m;
                double pitch_on_path_deg = nearest->pitch_deg;
                for (std::size_t i = 1; i < predicted_at_.size(); ++i) {
                    const auto& a = predicted_at_[i - 1].where;
                    const auto& b = predicted_at_[i].where;
                    const double ab[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
                    const double am[3] = {m.location_ecef_m[0] - a[0],
                                          m.location_ecef_m[1] - a[1],
                                          m.location_ecef_m[2] - a[2]};
                    const double length2 = ab[0] * ab[0] + ab[1] * ab[1] + ab[2] * ab[2];
                    const double t =
                        length2 > 0.0
                            ? std::clamp((am[0] * ab[0] + am[1] * ab[1] + am[2] * ab[2]) /
                                             length2,
                                         0.0, 1.0)
                            : 0.0;
                    const double off_m =
                        std::hypot(am[0] - t * ab[0], am[1] - t * ab[1], am[2] - t * ab[2]);
                    if (off_m < off_path_m) {
                        off_path_m = off_m;
                        pitch_on_path_deg = predicted_at_[i - 1].pitch_deg +
                                            t * (predicted_at_[i].pitch_deg -
                                                 predicted_at_[i - 1].pitch_deg);
                    }
                }
                // Those once the air's ground was had that are not held to
                // the path, counted, so a test can say they were all seen.
                if (ground_had_at_s_ && across) {
                    ++off_path_ground_had_across_;
                } else if (ground_had_at_s_ && at_an_end) {
                    ++off_path_ground_had_at_an_end_;
                }
                // **After a server's slip, and otherwise**
                // (frontend::AfterASlip): outside the machine's stalls, as
                // the worst is. Nearest an end of the steps kept, the steps
                // off are as many as it was placed off at least.
                if (!across) {
                    after_a_slip_.compared(std::llround(steps_off), error);
                    if (at_an_end) {
                        ++placed_at_an_end_;
                    } else {
                        ++placed_compared_;
                        worst_placed_error_m_ = std::max(worst_placed_error_m_, off_path_m);
                        // **Its median, apart from where it was placed**:
                        // a word placed a step off on a busy machine is a
                        // step's travel at its step, and none off the
                        // path; air flown wrong is off it
                        // (server_tiles_arrive.cmake).
                        off_path_m_.push_back(off_path_m);
                        if (ground_had_at_s_) {
                            off_path_ground_had_m_.push_back(off_path_m);
                        }
                        worst_steps_off_ = std::max(worst_steps_off_, steps_off);
                        // **Her pitch where she was, not when**: the
                        // server's word against her pitch on the path
                        // flown, between the steps either side of where
                        // the word is. Placed whole steps off, the
                        // pitch at the step placed at is off by those
                        // steps' pitching (0.024 degree, 2 steps off, on
                        // Windows debug, where it was 0.001; docs/status,
                        // 2026-10-29); a law gone astray is off here too.
                        const double pitch_on_path_error =
                            std::abs(pitch_on_path_deg - glideslope::frontend::pitch_of(m));
                        ++pitch_on_path_compared_;
                        if (pitch_on_path_error > worst_pitch_on_path_deg_) {
                            worst_pitch_on_path_deg_ = pitch_on_path_error;
                            worst_pitch_on_path_at_s_ = local_s;
                            worst_pitch_on_path_steps_off_ = steps_off;
                            worst_pitch_on_path_off_m_ = off_path_m;
                        }
                        if (pitch_error > worst_pitch_placed_deg_) {
                            worst_pitch_placed_deg_ = pitch_error;
                            worst_pitch_steps_off_ = steps_off;
                        }
                    }
                }
                // **Each comparison, for a test to read the series**:
                // when, the error, the step it was placed at, the input
                // and how far into it, the clocks' difference over all
                // the words and the newest, the pace, the speed's error,
                // how far off the path and how many steps off, and her
                // pitch's error at the step placed and at the nearest in
                // place - which told a law's drift from a word placed a
                // step off (2026-10-29).
                if (track_) {
                    *track_ << "compared " << local_s << ' ' << error << ' ' << *c.at_step
                            << ' ' << applied << ' ' << state.yours->steps_into_input
                            << ' ' << prediction_->clocks_difference().value_or(0) << ' '
                            << prediction_->recent_clocks_difference().value_or(0) << ' '
                            << (paced_ ? pacing_.pace() : 1.0) << ' ' << speed_error
                            << ' ' << off_path_m << ' ' << steps_off << ' '
                            << at->pitch_deg - glideslope::frontend::pitch_of(m) << ' '
                            << nearest->pitch_deg - glideslope::frontend::pitch_of(m) << ' '
                            << state.simulation_time_s << ' ' << (across ? 1 : 0) << '\n';
                }
                // **Before and after an engine stopped**, apart.
                if (engine_stopped_at_s_) {
                    worst_error_engine_stopped_m_ =
                        std::max(worst_error_engine_stopped_m_, error);
                    ++compared_engine_stopped_;
                    errors_engine_stopped_m_.push_back(error);
                    speed_errors_engine_stopped_mps_.push_back(speed_error);
                    if (!at_an_end) {
                        placed_speed_errors_engine_stopped_mps_.push_back(placed_speed_error);
                        steps_off_engine_stopped_.push_back(steps_off);
                    }
                } else {
                    if (!at_an_end) {
                        placed_speed_errors_engine_running_mps_.push_back(placed_speed_error);
                        steps_off_engine_running_.push_back(steps_off);
                    }
                    worst_error_engine_running_m_ =
                        std::max(worst_error_engine_running_m_, error);
                    errors_engine_running_m_.push_back(error);
                    speed_errors_engine_running_mps_.push_back(speed_error);
                }
                // **After a take-over, apart**: updates the server can
                // only have sent if it is flying the aircraft taken over
                // by this client's inputs.
                if (taken_over_ > 0 && !resuming_ && !across) {
                    worst_error_since_m_ = std::max(worst_error_since_m_, error);
                    ++compared_since_;
                }
            }
            // Kept from two seconds before that step on: a later word is
            // about a later one, and is held against where this client
            // had flown nearest it, which a misplacing puts up to a
            // second either side (`placed_speed_error`).
            while (c.at_step && !predicted_at_.empty() &&
                   predicted_at_.front().step + 1 +
                           static_cast<std::uint64_t>(2 * glideslope::sim::steps_per_second) <
                       *c.at_step) {
                predicted_at_.pop_front();
            }
            if (not_finite) {
                return glideslope::frontend::Held::not_finite;
            }
            return at != nullptr ? glideslope::frontend::Held::compared
                                 : glideslope::frontend::Held::not_kept;
    }

    // **The newest word compared, put right from**, once the socket is read
    // dry: one replay a pass, however many words came; nothing if every word
    // read is past the steps flown - the next pass, once they are flown.
    void put_right(std::optional<double> now_s = std::nullopt) {
        if (!prediction_) {
            return;
        }
        const auto settled = words_.settle(
            prediction_->steps(), now_s ? *now_s : last_read_s_,
            [&](const Words::Placed& p) {
                return compare_word(p.word, *p.at_step, p.index);
            });
        if (!settled) {
            // **A word older than one already put right from** is superseded
            // by it, compared and never put right from (frontend::OwnWords).
            std::erase_if(joined_in_pass_, [&](std::size_t index) {
                if (last_put_right_index_ && index < *last_put_right_index_) {
                    ++joined_superseded_;
                    return true;
                }
                return false;
            });
            return;
        }
        last_put_right_index_ = settled->index;
        // **Every joined word compared this pass is the one put right from
        // or superseded by it**, a newer word read with it - or by one put
        // right from before it: counted apart, so that a pass compared and
        // not put right from is seen.
        bool joined_put_right = false;
        for (const std::size_t index : joined_in_pass_) {
            if (index == settled->index) {
                joined_put_right = true;
            } else {
                ++joined_superseded_;
            }
        }
        joined_in_pass_.clear();
        const Unread& word = settled->word;
        const glideslope::net::StatePacket& state = word.state;
        const bool across = word.across;
        const bool joined = word.joined;
        const glideslope::sim::Motion m = motion_of(*state.yours);
        const auto own = std::find_if(
            state.aircraft.begin(), state.aircraft.end(),
            [&](const glideslope::net::AircraftState& a) { return a.index == state.your_aircraft; });
        std::optional<int> engine_stopped;
        if (own != state.aircraft.end() &&
            own->condition == glideslope::net::Condition::engine_stopped) {
            engine_stopped = static_cast<int>(own->stopped_engine);
        }
        // **An engine the server has stopped**, stopped here before the
        // inputs since are flown again (sim::Prediction).
        (void)prediction_->hear_engine_stopped(engine_stopped);
        // **A wreck is held where the server holds it**, not flown
        // through the ground at every word (sim::Prediction).
        prediction_->hear_wrecked(own != state.aircraft.end() &&
                                  own->condition == glideslope::net::Condition::wrecked);
        // And the height her STOVL law was asked to hold there, and its
        // autopilot's pitch integral and speed held, put on this client's law where one
        // flies her (sim::Prediction) - from the word as it was placed.
        const glideslope::sim::Prediction::Correction c = prediction_->reconcile_placed(
            m, state.last_input_applied, settled->at_step,
            glideslope::net::stovl_height_asked(*state.yours),
            glideslope::frontend::carried_told(*state.yours), std::nullopt,
            glideslope::frontend::told_heard(*state.yours));
        // **Her pitch law as the server's word left it** (sim::Aircraft::told):
        // armed or not, and its weight, for a test to hold against the
        // server's.
        // **And whether a STOVL law flew her on each end at that step**:
        // the server's word carries her law's height asked while one flies
        // her there (net::stovl_height_asked), and the prediction says
        // whether its own held one at the step the word was placed at, as
        // it had flown it (sim::Prediction::Correction::law_held_here).
        if (aircraft_->has_lift_system()) {
            const bool server_held = glideslope::net::stovl_height_asked(*state.yours).has_value();
            stovl_law_by_step_.heard(server_held, c.law_held_here, settled->at_step,
                                     state.last_input_applied,
                                     glideslope::frontend::server_steps_of(
                                         state.simulation_time_s));
        }
        if (aircraft_->has_property("fcs/pitch-law-armed")) {
            ++law_words_;
            law_words_armed_ += aircraft_->property("fcs/pitch-law-armed") >= 0.5 ? 1U : 0U;
            law_weight_ = aircraft_->property("fcs/pitch-law-weight");
        }
        if (prediction_->lost()) {
            joined_let_go_ += joined_put_right ? 1 : 0;
            let_go(prediction_->newest());
            return;
        }
        joined_put_right_from_ += joined_put_right ? 1 : 0;
        busy_for(static_cast<double>(c.replayed) * connect_slow_step_s);
        ++reconciled_in_pass_;
        replayed_in_pass_ += c.replayed;
        replayed_ += c.replayed;
            // **A correction small enough to hide is hidden** - taken up
            // over the next frames, as sim/prediction.hpp says - and one
            // too large is shown as the jump it is.
            corrected_ = !c.snapped;
            if (across) {
                stalls_.corrected(c.moved_m, c.snapped);
            } else {
                ++corrections_;
                worst_correction_m_ = std::max(worst_correction_m_, c.moved_m);
            }
            if (engine_stopped_at_s_) {
                worst_correction_engine_stopped_m_ =
                    std::max(worst_correction_engine_stopped_m_, c.moved_m);
            } else {
                worst_correction_engine_running_m_ =
                    std::max(worst_correction_engine_running_m_, c.moved_m);
            }
            if (c.snapped && !across) {
                ++snapped_;
                if (taken_over_ > 0) {
                    ++snapped_since_;
                }
            }
            if (joined && !across) {
                ++corrections_joined_;
                worst_correction_joined_m_ = std::max(worst_correction_joined_m_, c.moved_m);
                snapped_joined_ += c.snapped ? 1 : 0;
                // And apart, after a server's slip (frontend::AfterASlip).
                after_a_slip_.corrected(c.moved_m, c.snapped);
            }
            // **Each putting right, for a test to read**: the server's moment
            // of the word put right from, how far it moved her, whether too
            // far to hide, joined, and across a machine's stall - so that a
            // test can judge it against the moments its server said it
            // slipped (server_stovl_landing.cmake).
            if (track_) {
                *track_ << "putright " << state.simulation_time_s << ' ' << c.moved_m << ' '
                        << (c.snapped ? 1 : 0) << ' ' << (joined ? 1 : 0) << ' '
                        << (across ? 1 : 0) << '\n';
            }
    }

    static glideslope::sim::Motion motion_of(const glideslope::net::OwnMotion& y) {
        glideslope::sim::Motion m;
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

    // **Another aircraft taken over** (`CONTROLLER_SWAP` to this client, for
    // an AI's): it is this client's own now, predicted from the next update
    // with its motion, as after a take-back - and what is shown of it moves
    // on from where it was being drawn as another, not from where the one
    // left behind was.
    void taken_over(std::uint8_t number, std::uint32_t sequence) {
        display_.taken_over(number);
        // What it had of that aircraft as another carries on as its own.
        const auto was_other = others_.find(number);
        own_shown_ = was_other != others_.end() ? was_other->second
                                                 : glideslope::net::Interpolated{};
        others_.erase(number);
        ai_flying_ = false;
        ++taken_over_;
        resuming_ = true;
        resumed_from_ = sequence + 1;
        prediction_.reset();
        // **Its initiation is its join's, not this aircraft's**: the server
        // counts a take-over's steps from the take-over (initiation_step_).
        initiation_step_.reset();
        ask_levers_again();
        shown_window_.clear(); // as the prediction's own window is (`gust_clock_`)
        drop_words("a take-over");
        keep_built();
        before_.clear();
        predicted_at_.clear();
        pacing_.hold();
        waiting_for_law_.reset();
        // Her law, if it was told first, is hers.
        if (law_heard_ && law_heard_->aircraft != number) {
            law_heard_.reset();
        }
    }

    // **Its own aircraft handed to the AI pilot, or taken back**, as the
    // server said (`CONTROLLER_SWAP`). Handed over, it is no longer
    // predicted - nothing sent here flies it - and is drawn from the updates;
    // taken back, it is predicted again from the next update with its motion.
    // Either way what is shown of it moves across over `blend_s` rather than
    // jumping from where it was shown to where it now is.
    // `sequence` is the newest input sent: the next one is the first the
    // server can apply after a take-back.
    void handed(bool to_ai, std::uint32_t sequence) {
        if (to_ai == ai_flying_) {
            return;
        }
        ai_flying_ = to_ai;
        // Handed over or taken back, the join's initiation counts nothing
        // more: the server counts a take-back's from the take-back.
        initiation_step_.reset();
        if (to_ai) {
            ++handed_over_;
        } else {
            ++taken_back_;
            resuming_ = true;
            resumed_from_ = sequence + 1;
            prediction_.reset();
            ask_levers_again();
            shown_window_.clear(); // as the prediction's own window is (`gust_clock_`)
            drop_words("a take-back");
            keep_built();
            before_.clear();
            predicted_at_.clear();
            pacing_.hold();
            waiting_for_law_.reset();
            law_heard_.reset();
        }
        display_.switching();
    }

    // The session's clock now, once it is known.
    std::optional<double> session_now(double local_s) const {
        if (!clock_.known()) {
            return std::nullopt;
        }
        return clock_.now(local_s);
    }

    // **The socket read dry**: the words put right since it last was, and
    // the steps flown again for them, counted (`report`, `reconciled:`).
    void read_dry(double local_s = -1.0) {
        if (track_ && local_s >= 0.0) {
            *track_ << "pass " << local_s << ' ' << read_in_pass_ << '\n';
        }
        ++read_dry_;
        most_reconciled_in_pass_ = std::max(most_reconciled_in_pass_, reconciled_in_pass_);
        most_replayed_in_pass_ = std::max(most_replayed_in_pass_, replayed_in_pass_);
        most_read_in_pass_ = std::max(most_read_in_pass_, read_in_pass_);
        read_in_pass_ = 0;
        reconciled_in_pass_ = 0;
        replayed_in_pass_ = 0;
    }

    // A sleep between passes, of `asked_s` asked for: this client's own.
    void slept(double asked_s) {
        asked_s_ += asked_s;
        pass_asked_s_ += asked_s;
    }

    // **A pass begun at `local_s`: was the time since the last one the
    // machine's?** Asked at the top of every pass, before anything waiting
    // is read - not at a frame, which is drawn only once the socket is read
    // dry. Named at a frame, a stall that came on a pass with words still
    // waiting was named after the words that came through it had been
    // heard: the session's clock, refitted on them, put the server's
    // catching up after the stall, not before, and its 60 words were spent
    // on it (macOS release, run 39796618052: 0 words catching up, 4.2 m
    // off past the 60). Once frames are drawn (`render`), as there.
    void pass(double local_s) {
        const double cpu_s = glideslope::platform::thread_cpu_s();
        // **The longest pass between the word the prediction began on and
        // the word that first placed it** (`begun_off_`), the machine's or
        // its own: the sign of a machine stopped there, server and relay
        // with it, which neither figure in the word she began on can see.
        // She was placed +12 after a 517 ms pass on a CI runner (job
        // 157158456619) and after a 292 ms stall of the machine's beside 40
        // busy loops; a stall of this client's alone, built, did not move
        // her (docs/status/
        // 2026-12-22-a-plain-join-says-the-longest-pass-before-she-is-placed.md).
        if (pass_at_s_ >= 0.0 && begun_step_ && !begun_off_) {
            begun_longest_pass_s_ = std::max(begun_longest_pass_s_, local_s - pass_at_s_);
        }
        if (rendered_s_ >= 0.0 && pass_at_s_ >= 0.0) {
            const double between = local_s - pass_at_s_;
            const double own = (cpu_s >= 0.0 && cpu_at_pass_s_ >= 0.0
                                    ? cpu_s - cpu_at_pass_s_
                                    : between) +
                               pass_asked_s_ +
                               (own_writes_waited_s - writes_waited_at_pass_s_);
            // **A pass the machine mostly took**, and long enough to put the
            // server's handling of inputs behind (frontend::MachineStalls).
            stalls_.frame(local_s, between, own,
                          clock_.known() ? std::optional<double>(clock_.now(local_s))
                                         : std::nullopt);
        }
        pass_at_s_ = local_s;
        cpu_at_pass_s_ = cpu_s;
        writes_waited_at_pass_s_ = own_writes_waited_s;
        pass_asked_s_ = 0.0;
    }

    // Shows every other aircraft at `local_s`, as a 60 Hz screen would.
    //
    // **Not before its own aircraft is built**, as a client shows nothing
    // of the session while it loads her: the first frame waits for her to
    // be introduced (`introduced`), so that loading her is not a frame
    // held, and every frame after it is drawn on time.
    void render(double local_s) {
        if (!clock_.known() || local_s - rendered_s_ < 1.0 / 60.0 ||
            (rendered_s_ < 0.0 && yours_ != glideslope::net::no_aircraft && !own_built())) {
            return;
        }
        // **A frame drawn**: a joined word compared and still in the pass
        // now was neither put right from nor superseded before it was
        // (`joined words:`). Flying on before putting right is not this:
        // the inputs flown since a word are flown again from it
        // (`advance` before each input sent, mid-pass).
        joined_left_ += joined_in_pass_.size();
        joined_in_pass_.clear();
        // **How long between frames, and how much of it this client's**:
        // the CPU time its thread used, the sleeps it asked for and what its
        // files' writes waited. The rest is the machine's -
        // a runner that did not run it (GitHub's macOS, whose timed waits
        // come back 200 ms and more late, and which stops its guests) - and
        // is never this client's: a machine that stops it while it works
        // is counted as its own, since it cannot be told from that. A wait
        // of its own that is none of these - a blocking call it has not
        // timed - is counted the machine's; the test bounds that share.
        // **Timed where its CPU time is read**, not at the top of the pass
        // that draws it: what this pass did before drawing - the words it
        // put right from, the steps it flew - was the CPU time of this
        // frame and the wall time of the next, and a client busy 300 ms
        // there of its own was said to be the machine's 300 ms.
        const double cpu_s = glideslope::platform::thread_cpu_s();
        const double timed_s = since_began();
        if (rendered_s_ >= 0.0 && timed_at_s_ >= 0.0) {
            const double between = timed_s - timed_at_s_;
            const double cpu = cpu_s >= 0.0 && cpu_at_frame_s_ >= 0.0
                                   ? cpu_s - cpu_at_frame_s_
                                   : between;
            const double written = own_writes_waited_s - writes_waited_at_frame_s_;
            const double own = cpu + asked_s_ + written;
            if (between > longest_between_frames_s_) {
                longest_between_frames_s_ = between;
                longest_machines_s_ = std::max(0.0, between - own);
            }
            // **And what the longest of its own was made of**, and when: a
            // thread's CPU time on a virtual machine counts the machine not
            // running it while it worked, which nothing here can tell from
            // its own work - said, so that a long one is placed and read
            // (nightly 44954156532: 401 ms of its own, no work known there).
            if (std::min(between, own) > longest_own_between_frames_s_) {
                longest_own_between_frames_s_ = std::min(between, own);
                longest_own_parts_ = {cpu, asked_s_, written, timed_s};
            }
        }
        cpu_at_frame_s_ = cpu_s;
        timed_at_s_ = timed_s;
        writes_waited_at_frame_s_ = own_writes_waited_s;
        asked_s_ = 0.0;
        rendered_s_ = local_s;
        const double now = clock_.now(local_s);
        own_frame(now, local_s);
        // **The watched aircraft's controls, shown as it is**: 100 ms behind
        // the clock, between the two updates either side, as its position is.
        if (track_ && !watched_.empty()) {
            const double at = now - glideslope::net::shown_behind_s;
            auto after = watched_.lower_bound(at);
            if (after != watched_.end() && after != watched_.begin()) {
                const auto before = std::prev(after);
                const double span = after->first - before->first;
                const double k = span > 0.0 ? (at - before->first) / span : 0.0;
                const auto mix = [k](double a, double b) { return a + k * (b - a); };
                const glideslope::net::Watched& a = before->second;
                const glideslope::net::Watched& b = after->second;
                *track_ << "showncontrols " << at << ' ' << static_cast<unsigned>(a.aircraft)
                        << ' ' << mix(a.aileron, b.aileron) << ' '
                        << mix(a.elevator, b.elevator) << ' ' << mix(a.rudder, b.rudder)
                        << ' ' << mix(a.throttle, b.throttle) << ' '
                        << mix(a.flaps, b.flaps) << ' '
                        << (a.speedbrake && b.speedbrake ? mix(*a.speedbrake, *b.speedbrake)
                                                         : -1.0)
                        << '\n';
                ++controls_shown_;
            }
        }
        for (auto& [index, shown] : others_) {
            if (!shown.known()) continue;
            const glideslope::net::RemoteState got = shown.at(now);
            ++shown_;
            if (shown.extrapolating()) {
                ++extrapolated_;
            }
            {
                // Where it is shown, for taking it over without a step.
                // Moving as its path moves, per second of this machine's
                // clock - not as the update reports, which a blend back from
                // a guess differs from by up to 20 m/s - so that a take-over
                // blends from where it was going (review, 2026-09-26).
                const std::array<double, 3> here = ecef(got.north_m, got.east_m, got.down_m);
                const std::array<double, 3> path = shown.path_velocity();
                const double rate = clock_.known() ? clock_.rate() : 1.0;
                display_.seen(index, local_s, {here[0], here[1], here[2]},
                            velocity(path[0] * rate, path[1] * rate, path[2] * rate));
            }
            if (track_) {
                // Where it was drawn, back in the Earth-centred frame, and the
                // session time it was drawn as being at.
                std::array<double, 3> at = ecef(got.north_m, got.east_m, got.down_m);
                // After them, what explains a frame drawn wrong: this
                // machine's clock, whether it was a guess, the newest update
                // it had, and how far a blend back from a guess moved it
                // (tools/interpolation_check.cpp prints them).
                *track_ << "shown " << now - glideslope::net::shown_behind_s << ' '
                        << static_cast<unsigned>(index) << ' ' << at[0] << ' ' << at[1]
                        << ' ' << at[2] << ' ' << local_s << ' '
                        << (shown.extrapolating() ? 1 : 0) << ' ' << shown.newest_s() << ' '
                        << shown.blending_m() << '\n';
            }
        }
    }

    void track_to(std::ostream& out) { track_ = &out; }
    // This client's clock's nought, which every time it says is from.
    void began_at(std::chrono::steady_clock::time_point t) { began_ = t; }
    // **When the copy of its session's initiation the server heard first
    // was sent** (net::ClientSession::initiated_at), `before_s` before this
    // stay's clock began: the server counts the steps it holds her on from
    // hearing it (`steps_into_input`), and an input sent that much after it
    // arrives that much after, so the steps owed at a join under her law are
    // counted from there (start), as the windowed client counts them.
    // Counted from this stay's start instead - a round trip, the proof sent
    // and her ground made after that copy - the prediction began 25 steps
    // and more behind where the server applies an input sent now, whichever
    // copy was heard (docs/status/
    // 2026-12-17-the-command-line-client-counts-the-steps-owed-at-a-join-from-its-initiation.md).
    // **When it asked for its own aircraft's levers** (`WATCH`), on this
    // stay's clock (`up_s`): the server answers with the word her prediction
    // begins on, so the steps owed at a join are counted from here (start).
    // On the paced clock `stepped_` counts by (`advance`), not the
    // machine's: a server behind real time flies fewer steps a second, and
    // so, then, does this.
    // This stay's clock now, in steps, as `advance` counts them (paced).
    long long clock_step_now() const {
        const double at_s = since_began();
        return static_cast<long long>((paced_ ? pacing_.would_be_at(at_s) : at_s) *
                                      static_cast<double>(glideslope::sim::steps_per_second));
    }
    // Each asking numbered from 1 (net::Watch::asking), and its step kept
    // by its number: the number of the asking to send. **On this machine's
    // clock, not the paced one** (since 2026-12-18): the server's word says
    // what it let slip since the asking (net::Watched::asked_due_on), and
    // the step due at a server runs with the wall but for what it lets
    // slip. Paced, a client's round trip beside a server letting slip was
    // shortened by the slips its pace had learnt and had them taken off again
    // from the word: 234 paced steps of some 310, and none caught up (the
    // SLIPPING scene beside 40 busy loops, docs/status/
    // 2026-12-18-a-joins-steps-owed-counted-beside-a-loaded-server.md). A
    // server flown slower than real time for a test (`--test-pace`) runs its
    // due step slower too, and a join on her levers there counts long; no
    // scene builds one.
    std::uint16_t levers_asked_at(double up_s) {
        levers_askings_ = static_cast<std::uint16_t>(levers_askings_ == 65535 ? 1
                                                                               : levers_askings_ + 1);
        levers_asked_steps_[levers_askings_] = wall_step(up_s);
        return levers_askings_;
    }
    static long long wall_step(double at_s) {
        return static_cast<long long>(at_s * static_cast<double>(glideslope::sim::steps_per_second));
    }

    void initiation_heard_before(double before_s) {
        initiation_step_ = stepped_ - static_cast<long long>(std::llround(
                                          before_s * static_cast<double>(
                                                         glideslope::sim::steps_per_second)));
    }
    void long_frame_after_switch() { long_frame_after_switch_ = true; }
    // **Flown at this machine's pace, not the server's** (`--unpaced`): what
    // a test shows going wrong against a server behind real time.
    void unpaced() { paced_ = false; }
    void begin_held(double s) { begin_held_s_ = s; }

    // **Where its own aircraft is shown this frame**: predicted while this
    // client flies it, drawn from the updates while the AI does, and blended
    // across a switch. The step measured is how far what is shown is from
    // where the frame before it, carried on part by part, puts it, and the
    // blend's own pace - nought for an aircraft moving smoothly, whatever the
    // frames' timing, and the size of any jump - at a switch and everywhere
    // else.
    void own_frame(double now, double local_s) {
        std::optional<std::array<double, 3>> at;
        // Predicted while this client flies it; drawn from the updates while
        // the AI does, and until its prediction starts again after a
        // take-back or a take-over - nothing drawn then would leave a gap the
        // blend afterwards would start from.
        const bool predicted = !ai_flying_ && prediction_ != nullptr;
        // And how fast it moves, as its own flight model or the updates say.
        std::array<double, 3> v_at{};
        constexpr double m_per_ft = 0.3048;
        if (predicted) {
            at = aircraft_->motion().location_ecef_m;
            // Its flight model's north, east and down are where it is, not
            // at the session's origin: turned there, 100 km off they would
            // be a degree out.
            const glideslope::world::Geodetic here =
                glideslope::world::to_geodetic({(*at)[0], (*at)[1], (*at)[2]});
            v_at = turned_to_ecef(here.latitude_deg, here.longitude_deg,
                                  aircraft_->property("velocities/v-north-fps") * m_per_ft,
                                  aircraft_->property("velocities/v-east-fps") * m_per_ft,
                                  aircraft_->property("velocities/v-down-fps") * m_per_ft);
        } else if (own_shown_.known() && origin_) {
            const glideslope::net::RemoteState r = own_shown_.at(now);
            at = ecef(r.north_m, r.east_m, r.down_m);
            // Drawn from the updates, it moves as the interpolation between
            // them moves it - which in a turn, or with jitter, is not the
            // velocity an update reports - so the path's own, as the
            // interpolation says it, per second of this machine's clock.
            // Guessed from where it was a frame ago instead, a jump between
            // two frames was counted again, larger, at the next long one.
            const std::array<double, 3> path = own_shown_.path_velocity();
            const double rate = clock_.known() ? clock_.rate() : 1.0;
            v_at = velocity(path[0] * rate, path[1] * rate, path[2] * rate);
        }
        if (!at) {
            return;
        }
        // **For a test: a long frame just after a switch**, as a runner that
        // stalls draws one, where anything carried on wrongly shows. With
        // `--long-frame-after-switch`, nothing is drawn for 0.4 s after the
        // third frame after a switch - the client goes on flying, sending and
        // hearing all the while; only the drawing waits. The third, not the
        // first: the frames before it are what show a blend too quick, which
        // a long frame at once would have covered - a blend of a millisecond
        // passed. Each is counted, so a test can say every switch had one.
        if (long_frame_after_switch_ && display_.frames_since_switch() == 3 &&
            display_.last_frame_s()) {
            if (local_s - *display_.last_frame_s() < 0.4) {
                if (!building_long_frame_) {
                    building_long_frame_ = true;
                    ++long_frames_;
                }
                return;
            }
            // One the machine made long enough by itself is one all the same.
            if (!building_long_frame_) {
                ++long_frames_;
            }
        }
        building_long_frame_ = false;
        // **Shown, blended and measured by the one model of a display**
        // (frontend/shown.hpp), which the client with the window draws by.
        // One switch overtaken by another before its long frame came - a
        // take-back is two, a frame or two apart, when prediction starts
        // again - has the next one's instead, and is counted as such.
        const std::size_t switches_before = display_.switches();
        const int frames_before = display_.frames_since_switch();
        (void)display_.frame(local_s, glideslope::frontend::OwnShown::Source{
                                        {(*at)[0], (*at)[1], (*at)[2]}, v_at, predicted,
                                        corrected_});
        corrected_ = false;
        if (display_.switches() > switches_before && switches_before > 0 && frames_before < 3) {
            ++overtaken_;
        }
    }

    // What it found, as the lines it says: a test reads them from the file
    // it was given (`--heard`).
    // How many updates have been compared since the server said its engine
    // had stopped (`--until-engine-compared`).
    std::size_t compared_engine_stopped() const { return compared_engine_stopped_; }
    // How many updates have been compared at all (`--until-compared`).
    std::size_t compared() const { return compared_; }
    // Updates compared once the air's ground was had (note_ground_had).
    std::size_t compared_on_ground() const { return errors_ground_had_m_.size(); }
    // Whether its prediction has begun on a law the server told it.
    bool begun_on_law() const { return !law_begun_lines_.empty(); }
    // `--until-law-decided`: the law told has asked a hover, or let her
    // go converted here and on the server alike.
    bool law_asks_hover() const {
        const glideslope::sim::Transition* law =
            prediction_ && prediction_->laws() ? prediction_->laws()->transition() : nullptr;
        return law && law->state().last_asked_hover.value_or(false);
    }
    bool law_decided() const {
        return law_since_ && (law_asks_hover() || (law_since_->did && law_since_->server_let_go));
    }

    std::vector<std::string> report() const {
        std::vector<std::string> lines;
        char line[384];
        // **The nudge, here and on the server**, for a test to say.
        if (nudge_.from && nudge_.to && nudge_.heard && nudge_.centred_heard) {
            std::snprintf(
                line, sizeof line,
                "nudged: inputs %u to %u, %llu steps here; the server flew input %u from its "
                "step %llu and input %u from %llu, %lld steps",
                nudge_.from->input, nudge_.to->input - 1,
                static_cast<unsigned long long>(nudge_.to->step - nudge_.from->step),
                nudge_.heard->input, static_cast<unsigned long long>(nudge_.heard->step),
                nudge_.centred_heard->input,
                static_cast<unsigned long long>(nudge_.centred_heard->step),
                static_cast<long long>(nudge_.centred_heard->step) -
                    static_cast<long long>(nudge_.heard->step));
            lines.emplace_back(line);
        }
        std::snprintf(line, sizeof line,
                      "predicted: %zu corrections, the worst %.3f m, %zu too large to hide",
                      corrections_, worst_correction_m_, snapped_);
        lines.emplace_back(line);
        // **Given her while a law flew her** (`LAW_STATE`): how often it
        // waited for the law, how many were told, and each begun on.
        if (waited_for_law_ > 0 || laws_told_ > 0) {
            std::snprintf(line, sizeof line,
                          "stovl: waited for the server's law %d times; %d LAW_STATE told; "
                          "gave up waiting %d times",
                          waited_for_law_, laws_told_, gave_up_on_law_);
            lines.emplace_back(line);
        }
        lines.insert(lines.end(), law_begun_lines_.begin(), law_begun_lines_.end());
        if (law_since_) {
            const LawSince& l = *law_since_;
            std::snprintf(line, sizeof line,
                          "stovl: told her law last asked %s, held on selector %s, %s; since, "
                          "her prediction's law %s",
                          !l.asked ? "nothing" : *l.asked ? "a hover" : "wing-borne flight",
                          !l.selector ? "none" : *l.selector >= 0.5 ? "1" : "0",
                          l.selected ? "selected" : "not selected",
                          l.did ? l.did->c_str() : law_asks_hover() ? "asks a hover" : "asks wing-borne flight");
            lines.emplace_back(line);
        }
        // **And once joined**: from the first word heard with the clocks'
        // difference known, as the prediction error is compared. Joining,
        // the prediction is flown on from an update a trip old over steps
        // the server flew before any input of its had arrived, and put
        // right by as much as it moved meanwhile - 20 m at the F-35B's 300
        // kt on a slow machine, which no prediction could have hidden.
        std::snprintf(line, sizeof line,
                      "predicted, joined: %zu corrections, the worst %.3f m, %zu too large to hide",
                      corrections_joined_, worst_correction_joined_m_, snapped_joined_);
        lines.emplace_back(line);
        // **Each joined word compared, put right from or superseded**: a
        // client puts itself right once a pass, from the newest word read
        // (frontend::OwnWords), so a pass of several words puts right from
        // one; the rest are measured, and their corrections would be undone
        // by the newest's before a frame was drawn. What this says is
        // whether a frame was drawn with a pass's words compared and not
        // yet put right from (the last figure).
        std::snprintf(line, sizeof line,
                      "joined words: %zu compared, %zu put right from, %zu superseded by a "
                      "newer read with them, %zu let go of, %zu drawn without either",
                      joined_compared_, joined_put_right_from_, joined_superseded_,
                      joined_let_go_, joined_left_);
        lines.emplace_back(line);
        std::snprintf(line, sizeof line,
                      "sent late: an input sent at most %llu steps after the step it is flown "
                      "from, and a word's sample taken of one sent %lld after",
                      static_cast<unsigned long long>(most_sent_late_),
                      static_cast<long long>(most_sampled_late_));
        lines.emplace_back(line);
        std::snprintf(line, sizeof line,
                      "let go of: %zu predictions gone to a number not finite, %zu updates "
                      "compared since the last",
                      let_go_, compared_ - compared_when_let_go_);
        lines.emplace_back(line);
        std::snprintf(line, sizeof line,
                      "reconciled: the socket read dry %zu times, at most %zu words read, %zu "
                      "put right from and %zu steps flown again between two, %zu steps flown "
                      "again in all; %zu words superseded by a newer read with them, compared "
                      "and not put right from",
                      read_dry_, std::max(most_read_in_pass_, read_in_pass_),
                      std::max(most_reconciled_in_pass_, reconciled_in_pass_),
                      std::max(most_replayed_in_pass_, replayed_in_pass_), replayed_,
                      words_.read() - words_.put_right_from());
        lines.emplace_back(line);
        // **Every word read, compared or named** (frontend/own_words.hpp),
        // as the client with the window says it.
        lines.emplace_back(glideslope::frontend::said(
            words_, std::max(most_read_in_pass_, read_in_pass_)));
        lines.emplace_back("heard " + std::to_string(own_words_heard_) +
                           " words on its own aircraft while predicting it");
        std::snprintf(line, sizeof line,
                      "prediction error: %zu updates compared, the worst %.3f m (%zu inputs "
                      "flown while joining or taking back, before the server had applied one, "
                      "not compared), "
                      "%.1f s in",
                      compared_, worst_error_m_, joining_.size(), worst_error_at_s_);
        lines.emplace_back(line);
        lines.emplace_back(after_a_slip_.said());
        std::snprintf(line, sizeof line,
                      "her travel in a step, from the server's words compared: at most %.3f m",
                      most_step_travel_m_);
        lines.emplace_back(line);
        if (air_flown_.steps() > 0) {
            lines.emplace_back(air_flown_.said());
        }
        if (gust_clock_.compared_ + gust_clock_.unjudged_ > 0) {
            lines.emplace_back(gust_clock_.said());
        }
        // **Off where, and off when** (`own_word`): the worst of every word
        // against the path flown, and the most steps its input placed one
        // from the nearest step on it.
        std::snprintf(line, sizeof line,
                      "prediction error off the path: the worst %.3f m from the path flown "
                      "over %zu updates, %zu nearest at an end of the steps kept; placed "
                      "%.0f steps from there at most",
                      worst_placed_error_m_, placed_compared_, placed_at_an_end_,
                      worst_steps_off_);
        lines.emplace_back(line);
        // **The machine's stalls, apart** (frontend::MachineStalls): the
        // worst and the corrections above are of every other word; the median
        // and percentiles below are of all of them.
        for (const std::string& said : stalls_.said()) {
            lines.push_back(said);
        }
        if (stovl_law_by_step_.words > 0) {
            for (std::string& said : stovl_law_by_step_.said(law_made_, selecting_)) {
                lines.push_back(std::move(said));
            }
        }
        if (law_words_ > 0) {
            std::snprintf(line, sizeof line,
                          "pitch law: armed at %zu of %zu words put right from, its weight "
                          "%.3f at the last",
                          law_words_armed_, law_words_, law_weight_);
            lines.emplace_back(line);
        }
        // **And the median**: what the error is in the run of updates, where
        // the worst is what one slow frame made it (server_weather.cmake).
        if (!errors_m_.empty()) {
            std::vector<double> sorted = errors_m_;
            std::sort(sorted.begin(), sorted.end());
            const auto middle = sorted.begin() + static_cast<std::ptrdiff_t>(sorted.size() / 2);
            std::snprintf(line, sizeof line, "prediction error median: %.3f m over %zu updates",
                          *middle, sorted.size());
            lines.emplace_back(line);
            // **And off the path flown**, outside the machine's stalls and
            // not at an end of the steps kept: the median a word placed a
            // step off does not move.
            if (!off_path_m_.empty()) {
                std::vector<double> off = off_path_m_;
                std::sort(off.begin(), off.end());
                std::snprintf(line, sizeof line,
                              "prediction error off the path median: %.3f m over %zu updates",
                              off[off.size() / 2], off.size());
                lines.emplace_back(line);
                // Its 95th percentile, taken as the error's below is.
                const std::size_t off_95 = std::min(
                    off.size() - 1,
                    static_cast<std::size_t>(std::ceil(0.95 * static_cast<double>(off.size()))) - 1);
                std::snprintf(line, sizeof line,
                              "prediction error off the path 95th percentile: %.4f m over %zu "
                              "updates",
                              off[off_95], off.size());
                lines.emplace_back(line);
            }
            // **And the 95th and 99th percentiles**: what all but five and
            // one update in a hundred were within. On Windows about one in a
            // hundred is put right by two steps' travel as the clocks'
            // difference is learnt again (server_paced_prediction.cmake).
            for (const int percent : {95, 99}) {
                const std::size_t at = std::min(
                    sorted.size() - 1,
                    static_cast<std::size_t>(std::ceil(static_cast<double>(percent) / 100.0 *
                                                       static_cast<double>(sorted.size()))) -
                        1);
                std::snprintf(line, sizeof line,
                              "prediction error %dth percentile: %.3f m over %zu updates, the "
                              "%zu worst above it",
                              percent, sorted[at], sorted.size(), sorted.size() - 1 - at);
                lines.emplace_back(line);
            }
        }
        // **The air's ground, fetched while it flew** (note_ground_had):
        // how long its tiles took, when they were all had, and the error
        // before and after - a client joining with no tiles cached
        // (server_tiles_arrive.cmake).
        if (connect_stovl_ground && connect_stovl_ground->air_tiles &&
            !connect_air.no_ground_lift) {
            const glideslope::world::TilesAhead& tiles = *connect_stovl_ground->air_tiles;
            std::snprintf(line, sizeof line,
                          "the air's ground: %d tiles fetched in %.3f s, %d failed, %d waiting",
                          tiles.fetched(), tiles.fetching_s(), tiles.failed(), tiles.waiting());
            lines.emplace_back(line);
            if (ground_had_at_s_ && first_compared_at_s_) {
                std::snprintf(line, sizeof line,
                              "the air's ground had at %.3f s on the session's clock, %.3f s "
                              "after the first update compared",
                              *ground_had_at_s_, *ground_had_at_s_ - *first_compared_at_s_);
                lines.emplace_back(line);
            }
            if (arrived_at_step_) {
                std::snprintf(line, sizeof line,
                              "the air's ground arrived after step %zu: in the %zu steps from "
                              "it the wind changed by at most %.5f m/s in one",
                              *arrived_at_step_, steps_arriving_, worst_arriving_mps_);
                lines.emplace_back(line);
            }
            const auto median_of = [](std::vector<double> v) {
                std::sort(v.begin(), v.end());
                return v.empty() ? 0.0 : v[v.size() / 2];
            };
            std::snprintf(line, sizeof line,
                          "prediction error median before the air's ground was had: %.3f m "
                          "over %zu updates; once it was had: %.3f m over %zu updates",
                          median_of(errors_ground_not_had_m_), errors_ground_not_had_m_.size(),
                          median_of(errors_ground_had_m_), errors_ground_had_m_.size());
            lines.emplace_back(line);
            std::snprintf(line, sizeof line,
                          "prediction error off the path once the air's ground was had: median "
                          "%.3f m over %zu updates; %zu across the machine's stalls and %zu "
                          "nearest an end of the steps kept, not held to it",
                          median_of(off_path_ground_had_m_), off_path_ground_had_m_.size(),
                          off_path_ground_had_across_, off_path_ground_had_at_an_end_);
            lines.emplace_back(line);
        }
        // **The pace it flew at** (sim::Pacing), and how far the clocks'
        // difference moved from the one it was held to.
        std::snprintf(line, sizeof line,
                      "paced: %s at %.3f of this machine's clock at the end; the clocks' "
                      "difference %lld steps from the one held then, %lld at worst",
                      paced_ ? (pacing_.holding() ? "flown" : "not yet steered, flown")
                             : "unpaced (--unpaced), flown",
                      paced_ ? pacing_.pace() : 1.0, static_cast<long long>(pacing_.off()),
                      static_cast<long long>(pacing_.worst_off()));
        lines.emplace_back(line);
        // **And in steps**, which no clock's granularity moves: as many as
        // the server's, flown at its pace.
        if (steps_counted_.any()) {
            const std::pair<std::uint64_t, std::uint64_t> steps = steps_counted_.counted();
            std::snprintf(line, sizeof line,
                          "paced in steps: %llu flown here while the server flew %llu, from the "
                          "first update compared to the last, outside the machine's stalls; "
                          "%llu of the server's while the clocks' difference settled, not "
                          "counted, %llu of them in the %zu words after a stall or a "
                          "prediction begun",
                          static_cast<unsigned long long>(steps.first),
                          static_cast<unsigned long long>(steps.second),
                          static_cast<unsigned long long>(steps_counted_.unsettled()),
                          static_cast<unsigned long long>(steps_counted_.settling()),
                          glideslope::frontend::StepsCounted::settling_words);
            lines.emplace_back(line);
        }
        if (engine_stopped_at_s_) {
            std::snprintf(line, sizeof line,
                          "engine stopped for the server's word (%d stopped here): %zu updates "
                          "compared after, the worst error %.3f m and correction %.3f m; "
                          "before, %.3f m and %.3f m",
                          prediction_ ? prediction_->engines_stopped_for_the_server() : 0,
                          compared_engine_stopped_, worst_error_engine_stopped_m_,
                          worst_correction_engine_stopped_m_, worst_error_engine_running_m_,
                          worst_correction_engine_running_m_);
            lines.emplace_back(line);
            // **And the medians**, which the worst is not: half a second at a
            // time, every few seconds, a prediction is put right by a metre
            // or more whether an engine has stopped or not (PROJECT_STATUS.md,
            // 2026-10-06), and the worst is what that made it.
            const auto median = [](std::vector<double> v) {
                if (v.empty()) {
                    return 0.0;
                }
                const auto middle = v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2);
                std::nth_element(v.begin(), middle, v.end());
                return *middle;
            };
            std::snprintf(line, sizeof line,
                          "engine stopped: the median error after %.3f m, before %.3f m",
                          median(errors_engine_stopped_m_), median(errors_engine_running_m_));
            lines.emplace_back(line);
            // **And in speed**, which placing the server's word a step or
            // two off - Windows' sleeps of 15.6 ms do, for seconds at a time
            // (server_engine_prediction.cmake) - moves by a step's change in
            // speed, millimetres a second, where an engine run on moves it by
            // its thrust over the round trip.
            std::snprintf(line, sizeof line,
                          "engine stopped: the median speed error after %.4f m/s, before %.4f m/s",
                          median(speed_errors_engine_stopped_mps_),
                          median(speed_errors_engine_running_mps_));
            lines.emplace_back(line);
            // **And in speed where it was, not when** (`heard`), with how
            // far the clocks' difference had placed the word from there -
            // what the speed above pays a step's change in speed for.
            std::snprintf(line, sizeof line,
                          "engine stopped: the median speed error where it was after %.4f m/s "
                          "over %zu updates, before %.4f m/s over %zu; placed %.0f and %.0f "
                          "steps from there at the median, %zu nearest at an end of the steps "
                          "kept and left out",
                          median(placed_speed_errors_engine_stopped_mps_),
                          placed_speed_errors_engine_stopped_mps_.size(),
                          median(placed_speed_errors_engine_running_mps_),
                          placed_speed_errors_engine_running_mps_.size(),
                          median(steps_off_engine_stopped_), median(steps_off_engine_running_),
                          nearest_at_an_end_);
            lines.emplace_back(line);
        }
        if (handed_over_ + taken_back_ + taken_over_ > 0) {
            std::snprintf(line, sizeof line,
                          "own aircraft: handed to the AI %zu times, taken back %zu and another "
                          "taken over %zu; the largest step at a switch %.3f m, and otherwise "
                          "%.3f m",
                          handed_over_, taken_back_, taken_over_,
                          display_.worst_step_at_switch_m(), display_.worst_step_otherwise_m());
            lines.emplace_back(line);
            if (!display_.worst_step_what().empty()) {
                lines.emplace_back("the largest step at a switch: " + display_.worst_step_what());
            }
        }
        if (long_frame_after_switch_) {
            std::snprintf(line, sizeof line,
                          "long frames: one of 0.4 s built after %zu of %zu switches, and %zu "
                          "overtaken by another before theirs",
                          long_frames_, display_.switches(), overtaken_);
            lines.emplace_back(line);
        }
        if (taken_over_ > 0) {
            std::snprintf(line, sizeof line,
                          "after the take-over: %zu updates compared, the worst %.3f m, %zu "
                          "corrections too large to hide",
                          compared_since_, worst_error_since_m_, snapped_since_);
            lines.emplace_back(line);
        }
        std::snprintf(line, sizeof line, "interpolated: %zu aircraft drawn, %zu of them carried on "
                      "past the newest update; the longest between frames %.0f ms, %.0f ms of "
                      "it the machine's, not running it; the longest of this client's own %.0f "
                      "ms, ending at %.3f s: %.0f ms of its thread's CPU time, %.0f ms asleep "
                      "as it asked and %.0f ms waiting on its files' writes",
                      shown_, extrapolated_, longest_between_frames_s_ * 1000.0,
                      longest_machines_s_ * 1000.0, longest_own_between_frames_s_ * 1000.0,
                      longest_own_parts_.at_s, longest_own_parts_.cpu_s * 1000.0,
                      longest_own_parts_.asked_s * 1000.0,
                      longest_own_parts_.written_s * 1000.0);
        lines.emplace_back(line);
        {
            const std::lock_guard<std::mutex> said(builds_mutex_);
            for (const std::string& b : builds_) {
                lines.push_back("built: " + b);
            }
        }
        for (const std::string& b : begins_) {
            lines.push_back("prediction begun: " + b);
        }
        // **Where its first words were placed**: its clocks' difference,
        // first known, against the word the newest prediction began on - 0
        // where it began where the server was (`begun_step_`).
        if (begun_off_) {
            std::snprintf(line, sizeof line,
                          "prediction begun: its clocks' difference, first known, %lld steps "
                          "from the word it began on, known at the word for %.3f s; the "
                          "longest pass between them %.0f ms, %s (a stall from %.0f ms)",
                          static_cast<long long>(*begun_off_), begun_off_at_s_,
                          begun_longest_pass_s_ * 1000.0,
                          begun_longest_pass_s_ >= glideslope::frontend::MachineStalls::from_s
                              ? "a stall"
                              : "no stall",
                          glideslope::frontend::MachineStalls::from_s * 1000.0);
            lines.emplace_back(line);
        }
        // **Which asking the levers it began on answered**, by its number
        // (net::Watched::asking), of how many sent: a test builds an answer
        // that comes after an asking again, and holds that it was counted
        // from its own.
        if (levers_askings_ > 0) {
            std::snprintf(line, sizeof line,
                          "levers: asked %u times, the levers it began on answering asking %u",
                          static_cast<unsigned>(levers_askings_),
                          static_cast<unsigned>(levers_answered_));
            lines.emplace_back(line);
        }
        std::snprintf(line, sizeof line, "its files' writes: the longest %.0f ms, %d failed",
                      own_longest_write_s() * 1000.0, writes_failed.load());
        lines.emplace_back(line);
        if (prediction_held_trim_) {
            std::snprintf(line, sizeof line,
                          "held trim: the prediction's %.4f, told %.4f; its pitch loop's "
                          "integral %.4f at most",
                          *prediction_held_trim_,
                          levers_ && levers_->held_trim ? *levers_->held_trim : 0.0,
                          most_pitch_integral_);
            lines.emplace_back(line);
        }
        if (levers_ && flaps_begun_ && flaps_least_) {
            std::snprintf(line, sizeof line,
                          "flaps: the prediction's begun at %.4f, told %.4f where they "
                          "are and %.4f the lever; flown and put right, %.4f to %.4f",
                          *flaps_begun_, levers_->flaps_at, levers_->flaps, *flaps_least_,
                          *flaps_most_);
            lines.emplace_back(line);
        }
        if (levers_ && flaps_begun_s_ && levers_told_s_) {
            std::snprintf(line, sizeof line,
                          "flaps: the newest prediction begun from the word at %.3f s, its "
                          "levers told by the word at %.3f s",
                          *flaps_begun_s_, *levers_told_s_);
            lines.emplace_back(line);
        }
        if (stovl_land_) {
            std::snprintf(line, sizeof line,
                          "stovl: converted at %.1f s, hovering at %.1f s, down at %.1f s; the "
                          "server's word: hovering %s, at rest %s; lowest %.0f ft above the "
                          "ground, %.0f KCAS at the end",
                          stovl_converted_at_s_.value_or(-1.0), stovl_hovering_at_s_.value_or(-1.0),
                          stovl_down_at_s_.value_or(-1.0), server_hovered_ ? "yes" : "no",
                          server_at_rest_ ? "yes" : "no", stovl_lowest_ft_, stovl_kcas_);
            lines.emplace_back(line);
            std::snprintf(line, sizeof line, "stovl: predicted at %.0f lb as it began",
                          start_weight_lbs_);
            lines.emplace_back(line);
            if (stovl_selected_at_ && stovl_at_once_) {
                std::snprintf(line, sizeof line,
                              "stovl: selected with input %u, at once, on the server's levers "
                              "(%s)",
                              static_cast<unsigned>(*stovl_selected_at_),
                              levers_ ? "said" : "never said");
            } else if (stovl_selected_at_) {
                std::snprintf(line, sizeof line,
                              "stovl: selected with input %u, its prediction settled",
                              static_cast<unsigned>(*stovl_selected_at_));
            } else {
                std::snprintf(line, sizeof line, "stovl: never selected - its prediction never settled");
            }
            lines.emplace_back(line);
            lines.emplace_back(
                "stovl: flown " + std::to_string(law_steps_before_first_input_) +
                " steps on her law before its first input, on " +
                (held_on_law_ ? "the levers the server holds her on: " + held_on_law_said_
                              : std::string("its own stick, not told what the server holds her "
                                            "on")));
            // **Her law as the prediction made it**, and the one flying her
            // now as it was made - flown again in a replay, a law is made
            // again - for a test to hold against the server's.
            if (law_made_) {
                const glideslope::sim::Transition* now =
                    prediction_ && prediction_->laws() ? prediction_->laws()->transition()
                                                       : nullptr;
                std::snprintf(line, sizeof line,
                              "stovl: law made with input %u at step %llu: throttle integral "
                              "%.17g; the law flying her made with %.17g; pitch trim %.17g, "
                              "flying her %.17g",
                              static_cast<unsigned>(law_made_->input),
                              static_cast<unsigned long long>(law_made_->step),
                              law_made_->throttle_integral,
                              now ? now->throttle_integral_made_with() : -1.0,
                              law_made_->pitch_trim,
                              now ? prediction_->laws()->pilots_laws().applied.pitch_trim
                                  : -1.0);
                lines.emplace_back(line);
            }
            std::snprintf(line, sizeof line,
                          "stovl: predicted pitch within %.3f degrees of the server's at every "
                          "update compared",
                          worst_pitch_error_deg_);
            lines.emplace_back(line);
            // **Its clocks' difference, first known, against her law's step**
            // (law_step_), as the windowed client says it: the steps owed at
            // its join counted from its stay's start, not the initiation the
            // server counts from, it was a round trip and more from it
            // (docs/status/2026-12-17-the-command-line-client-counts-the-steps-
            // owed-at-a-join-from-its-initiation.md).
            if (law_clocks_off_) {
                std::snprintf(line, sizeof line,
                              "stovl: its clocks' difference, first known, %lld steps from the "
                              "law's",
                              static_cast<long long>(*law_clocks_off_));
                lines.emplace_back(line);
            }
            std::snprintf(line, sizeof line,
                          "stovl: predicted pitch where she was within %.3f degrees of the "
                          "server's over %zu updates outside the machine's stalls, the worst "
                          "%.1f s in, matched %.0f steps from the step placed at and %.3f m "
                          "from the path; at the step each was placed at, within %.3f there, "
                          "%.0f steps off",
                          worst_pitch_on_path_deg_, pitch_on_path_compared_,
                          worst_pitch_on_path_at_s_, worst_pitch_on_path_steps_off_,
                          worst_pitch_on_path_off_m_, worst_pitch_placed_deg_,
                          worst_pitch_steps_off_);
            lines.emplace_back(line);
        }
        return lines;
    }

    // **Her STOVL law told** (`LAW_STATE`): kept until a prediction begins,
    // and begun from at once if one is waiting for it. **Kept while another
    // is predicted**: taking one over, the law comes reliably, ahead of the
    // update that says she is this client's now, while the one left is still
    // predicted - dropped then, the prediction waited for it for ever
    // (2026-10-22). The server tells it only as it gives her, so one heard
    // is always for her next prediction.
    void law_told(const glideslope::net::LawState& law) {
        ++laws_told_;
        law_heard_ = law;
        if (!prediction_ && waiting_for_law_ == law.aircraft && models_.count(law.aircraft) > 0 &&
            given_for_law()) {
            start_on_law();
        }
    }
    // **Her engines, controls and levers as given** (`GIVEN_STATE`): sent in
    // the same pass as her law, before it, at the same step. A prediction
    // begun on her law flies the levers until this client's first input, as
    // the server flies her (held_on_law_); so begun on the law only once
    // both are heard, in either order.
    void given(const glideslope::net::GivenState& g) {
        given_ = Given{g.aircraft, g.simulation_time_s, g.none, g.levers, g.left_brake,
                       g.right_brake, g.selector};
        if (!prediction_ && law_heard_ && waiting_for_law_ == law_heard_->aircraft &&
            models_.count(law_heard_->aircraft) > 0 && given_for_law()) {
            start_on_law();
        }
    }

private:
    // Whether the `GIVEN_STATE` of her law's step is heard - or that there
    // is none to say.
    bool given_for_law() const {
        return law_heard_ && given_ && given_->aircraft == law_heard_->aircraft &&
               (given_->none || given_->simulation_time_s == law_heard_->simulation_time_s);
    }
    // **Begun from the law told**: her motion and law at the server's step,
    // and this client's inputs since flown forward from there (start); the
    // prediction's errors counted afresh from it.
    void start_on_law() {
        const glideslope::net::LawState law = *law_heard_;
        start(motion_of(law.motion), models_[law.aircraft], loadings_[law.aircraft],
              tanks_[law.aircraft], law.last_input_applied, law.motion.steps_into_input, &law);
        if (!prediction_) {
            return; // her aircraft is not built yet: asked again at the next update
        }
        law_heard_.reset();
        waiting_for_law_.reset();
        // **Her law's step**, which this prediction's step 0 is: flown on to
        // where an input sent now reaches the server (start), the clocks'
        // difference, once known, is this, as the windowed client measures
        // it (client::Flight's `law_steps`). Measured against the step the
        // server began counting from - this less the steps into her input -
        // it read some 50 steps whether or not the fix of 2026-12-16 was in:
        // those steps into her input, added to a count short by its own
        // (docs/status/2026-12-17-the-command-line-client-counts-the-steps-
        // owed-at-a-join-from-its-initiation.md).
        law_step_ =
            static_cast<std::int64_t>(glideslope::frontend::server_steps_of(law.simulation_time_s));
        law_clocks_off_.reset();
        char line[200];
        std::snprintf(line, sizeof line,
                      "stovl: prediction begun on the server's LAW_STATE at %.3f s: stage %u, "
                      "bank held %.3f degrees",
                      law.simulation_time_s, static_cast<unsigned>(law.stage),
                      law.bank_held_deg);
        law_begun_lines_.emplace_back(line);
        law_since_ = LawSince{prediction_->steps(), law.last_asked_hover,
                              law.selector_at_take_back, law.selected_at_take_back, {}};
        // **The errors counted from here**: what was compared before - the
        // aircraft it flew before a take-over - is another aircraft's.
        compared_ = 0;
        gust_clock_ = {};
        errors_m_.clear();
        errors_ground_not_had_m_.clear();
        errors_ground_had_m_.clear();
        off_path_m_.clear();
        off_path_ground_had_m_.clear();
        off_path_ground_had_across_ = 0;
        off_path_ground_had_at_an_end_ = 0;
        first_compared_at_s_.reset();
        ground_had_at_s_.reset();
        worst_error_m_ = 0.0;
        worst_error_at_s_ = 0.0;
        after_a_slip_ = {};
        most_step_travel_m_ = 0.0;
        last_word_step_.reset();
        worst_pitch_error_deg_ = 0.0;
        worst_pitch_placed_deg_ = 0.0;
        worst_pitch_steps_off_ = 0.0;
        pitch_on_path_compared_ = 0;
        worst_pitch_on_path_steps_off_ = 0.0;
        worst_pitch_on_path_off_m_ = 0.0;
        worst_pitch_on_path_deg_ = 0.0;
        worst_pitch_on_path_at_s_ = 0.0;
        steps_counted_.clear();
    }

    static std::unique_ptr<glideslope::sim::Aircraft> build(const std::string& model) {
        return std::make_unique<glideslope::sim::Aircraft>(
            glideslope::platform::data_directory() / "jsbsim", model);
    }
    // The aircraft no longer predicted - handed to the AI, or left for
    // another taken over - let go: the next is one never flown (`spare`).
    // One flown and begun again is not one just built: JSBSim keeps state
    // no initial condition puts back - electrical systems, filters, engine
    // internals - and ten seconds after being set up alike, one begun again
    // differed from one just built in up to 240 numbers of her property tree,
    // by aircraft (docs/status, 2026-10-21).
    void keep_built() {
        trap_aircraft = nullptr;
        aircraft_.reset();
        aircraft_model_.clear();
    }
    // **A model's next aircraft, built and never flown**: the one kept
    // ready, or the one being built for it; and as it is taken, another
    // begun on a thread of its own, so that a take-back flies a new one
    // without building it in a frame. JSBSim's instances may be built on
    // threads of their own once the first is built (JSBSim issue 666), as
    // the first here is, at its introduction. Only a model never
    // introduced, or one asked for again before its next is built, is
    // built - or waited for - here.
    std::unique_ptr<glideslope::sim::Aircraft> spare(const std::string& model) {
        std::unique_ptr<glideslope::sim::Aircraft> out;
        const auto ready = built_.find(model);
        if (ready != built_.end()) {
            out = std::move(ready->second);
            built_.erase(ready);
        } else if (const auto coming = building_.find(model); coming != building_.end()) {
            if (coming->second.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
                return nullptr; // not built yet: asked again at the next update
            }
            Built built = coming->second.get();
            out = std::move(built.aircraft);
            building_.erase(coming);
        } else {
            build_next(model);
            return nullptr;
        }
        build_next(model);
        return out;
    }
    // A model's next aircraft, begun on a thread of its own. **One aircraft
    // is built at a time, and none on this client's own thread**: JSBSim's
    // instances may be built on threads of their own once the first is
    // built (JSBSim issue 666), and here the first is built alone, while
    // this thread flies none - nothing is predicted before it is built.
    void build_next(const std::string& model) {
        building_.emplace(model, std::async(std::launch::async, [this, model] {
                              static std::mutex one_at_a_time;
                              const std::lock_guard<std::mutex> alone(one_at_a_time);
                              Built b;
                              b.from_s = since_began();
                              b.aircraft = build(model);
                              b.to_s = since_began();
                              // Said as it ends, flown or not: the one begun
                              // at a take-back is built while the prediction
                              // begins again, and is flown by nothing.
                              const std::lock_guard<std::mutex> said(builds_mutex_);
                              builds_.push_back(model + " on a thread of its own from " +
                                                seconds(b.from_s) + " to " + seconds(b.to_s) +
                                                " s");
                              return b;
                          }));
    }
    // Whether this client's own aircraft is built and can be flown now.
    bool own_built() {
        const auto model = models_.find(yours_);
        if (model == models_.end()) {
            return false;
        }
        if (aircraft_ || built_.contains(model->second)) {
            return true;
        }
        const auto coming = building_.find(model->second);
        return coming != building_.end() &&
               coming->second.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
    }
    void start(const glideslope::sim::Motion& m, const std::string& model,
               const std::string& loading, const std::vector<double>& tanks,
               std::uint32_t last_applied, std::size_t steps_into,
               const glideslope::net::LawState* law = nullptr) {
        // A server's word not finite is no start: the next is waited for.
        if (const auto bad = glideslope::sim::first_not_finite(m)) {
            if (said_lost_.insert("a start from the server's word's " + *bad).second) {
                std::fprintf(stderr,
                             "glideslope_cli: the server's word on aircraft %u has %s not "
                             "finite: not started from\n",
                             static_cast<unsigned>(yours_), bad->c_str());
            }
            return;
        }
        aircraft_ = spare(model);
        if (!aircraft_) {
            return;
        }
        // **How long beginning took**, on this thread: set up, and every
        // step since the server's word flown, in the frame that began it.
        const double began_at_s = since_began();
        const double began_cpu_s = glideslope::platform::thread_cpu_s();
        std::size_t caught_up = 0;
        // **The word it begins on, by its step**: this prediction's step 0.
        // Begun where the server is, its clocks' difference, once known, is
        // this (`begun_off_`).
        begun_step_.reset();
        begun_off_.reset();
        begun_longest_pass_s_ = 0.0;
        if (law != nullptr) {
            begun_step_ = static_cast<std::int64_t>(
                glideslope::frontend::server_steps_of(law->simulation_time_s));
        } else if (reconciled_s_) {
            begun_step_ =
                static_cast<std::int64_t>(glideslope::frontend::server_steps_of(*reconciled_s_));
        }
        trap_aircraft = aircraft_.get();
        aircraft_model_ = model;
        // **At the loading the server gave her**, before she is put
        // anywhere: a prediction at her model's own weight would fly another
        // aeroplane than the server's.
        if (!loading.empty()) {
            const auto named = glideslope::sim::named_loading(
                glideslope::platform::data_directory(), model, loading);
            if (named) {
                aircraft_->load(named->loading);
            } else {
                std::fprintf(stderr, "glideslope_cli: the server gives her a loading %s, which "
                                     "her figures here do not name: predicted at her model's "
                                     "own\n",
                             loading.c_str());
            }
        }
        // **And her tanks as the server said them**, as the window client
        // puts them on (client::Flight::put_tanks): the fuel burned while
        // this client did not predict her told. A count not her model's, or
        // a tank holding more than it can, is the server's data: refused,
        // said, and she is predicted at the loading's tanks.
        {
            const std::vector<double> capacities = aircraft_->tank_capacities_lbs();
            bool fits = tanks.size() == capacities.size();
            for (std::size_t i = 0; fits && i < tanks.size(); ++i) {
                fits = tanks[i] >= 0.0 && tanks[i] <= capacities[i];
            }
            if (fits) {
                glideslope::sim::Loading told;
                for (std::size_t i = 0; i < tanks.size(); ++i) {
                    told.tank_lbs[static_cast<int>(i)] = tanks[i];
                }
                aircraft_->load(told);
            } else if (said_lost_.insert("her tanks as the server says them").second) {
                std::fprintf(stderr, "glideslope_cli: the server says %zu tanks of hers, one "
                                     "not a tank of hers or holding more than it can: "
                                     "predicted at her loading's tanks\n",
                             tanks.size());
            }
        }
        aircraft_->set_terrain(std::make_shared<glideslope::sim::FunctionTerrain>(
            [](double, double) { return 0.0; }, [](double, double) { return false; }));
        // **Landing, it meets the ground the server does**: the DEM, with
        // every runway its own surface, as the server builds it (`stovl_land`).
        if (collision_) {
            const std::shared_ptr<glideslope::world::CollisionGround> collision = collision_;
            aircraft_->set_terrain(std::make_shared<glideslope::sim::FunctionTerrain>(
                [collision](double lat, double lon) {
                    return collision->height_above_ellipsoid(lat, lon);
                },
                [collision](double lat, double lon) {
                    return collision->water(lat, lon) != glideslope::world::Water::none;
                }));
        }
        const glideslope::world::Geodetic g = glideslope::world::to_geodetic(
            {m.location_ecef_m[0], m.location_ecef_m[1], m.location_ecef_m[2]});
        glideslope::sim::InitialConditions ic;
        ic.latitude_deg = g.latitude_deg;
        ic.longitude_deg = g.longitude_deg;
        ic.altitude_ft = g.height_m * 3.28083989501312;
        ic.airspeed_kts = std::hypot(m.uvw_mps[0], m.uvw_mps[1], m.uvw_mps[2]) / 0.514444;
        ic.engine_running = true;
        ic.gear = 0.0;
        // **Her flaps where the server says they are** (since protocol 19),
        // where it has said her levers: begun up, a client joining an S.23
        // on final had her flaps up and her motor winding them out for a
        // minute while the server's were out. Up where it has not.
        ic.flaps = levers_ ? levers_->flaps_at : 0.0;
        // In the server's air, if it has said any: before she is started,
        // so that she is started in it (sim::Aircraft::set_weather).
        if (air_ && air_->air()) {
            aircraft_->set_weather(air_->air());
        }
        aircraft_->initialize(ic);
        if (const auto at = aircraft_->flaps_at()) {
            flaps_begun_ = *at;
            flaps_begun_s_ = reconciled_s_;
        }
        aircraft_->set_motion(m);
        start_weight_lbs_ = aircraft_->property("inertia/weight-lbs");
        prediction_ = std::make_unique<glideslope::sim::Prediction>(*aircraft_);
        shown_window_.clear(); // as the prediction's own window is (`gust_clock_`)
        // **The steps counted so far kept, and counted afresh from here**:
        // a prediction begun again (a take-back, a take-over) numbers its
        // steps from its own start, so the run before it is summed as a
        // stall's is, not subtracted across (nightly 43988660972: "paced in
        // steps: 18446744073709551541", the take-back's steps from the
        // first compared before it).
        steps_counted_.ended();
        // **On the levers the server holds her on**, where it has said them
        // (`--stovl-at-once`, `--from-held`), as the windowed client begins.
        if (levers_) {
            prediction_->held_by_server(glideslope::frontend::held_as_told(*levers_),
                                        levers_->held_trim);
        }
        // **Her law as the server's flies her**, put on her at its step
        // before the steps since are flown (sim::Prediction::reconcile).
        if (law) {
            (void)prediction_->reconcile(
                m, last_applied, steps_into,
                static_cast<std::uint64_t>(std::llround(
                    law->simulation_time_s *
                    static_cast<double>(glideslope::sim::steps_per_second))),
                glideslope::net::stovl_height_asked(law->motion),
                glideslope::frontend::carried_told(law->motion),
                glideslope::frontend::law_heard(*law),
                glideslope::frontend::told_heard(law->motion));
        }
        // From where the server said it was to where it is now: every step
        // flown since - from as far into the input it had applied as it had
        // flown it, or, if that input was not kept, from the next.
        const auto began = std::find_if(before_.begin(), before_.end(), [&](const auto& b) {
            return b.first == last_applied;
        });
        const auto from = began != before_.end()
                              ? static_cast<std::size_t>(began - before_.begin()) + steps_into
                              : before_.size();
        // **Begun on a law told, its input not among them but its step
        // known** (note_began) - the input the server counts from at a
        // take-back: as many steps flown as the server's word is behind this
        // client's present (frontend::steps_owed_on_law; none counted from a
        // saturated count), the newest kept as they were, the rest before
        // them on the first kept, or the newest sent. Taken back while her
        // law flew her, the prediction begun on the law told - the steps
        // since the take-back cleared - flew none: her law ran a round trip
        // behind the server's and converted her back that much later, her
        // pitch 0.93 degree off (2026-12-04). **A law's alone**: a prediction
        // begun on the motion is put right by the next word, and an AI's
        // c172p taken over and caught up this way, 52 steps through a 200 ms
        // relay, was drawn 20.9 m on from where the window had drawn her
        // from the updates, as it was given her - the count was fresh there,
        // the server applying the input the take-over came with (CI and
        // linux-debug, a_player_takes_over_an_ai_aircraft_with_no_step_at_200_ms...).
        held_on_law_.reset();
        if (law != nullptr && given_ && !given_->none && given_->aircraft == law->aircraft &&
            given_->simulation_time_s == law->simulation_time_s) {
            // **Her brakes and selector as the server holds her on them**
            // (`GIVEN_STATE`, since protocol 36), which her levers do not
            // say: on brakes off and a selector worked out from her law
            // (frontend::selector_told), a client joining her on her key
            // flew its first steps on neither of the client before's.
            held_on_law_ = glideslope::frontend::held_on_law(
                given_->levers, given_->left_brake, given_->right_brake, given_->selector);
            // **What it flies, said**: those controls as flown - her law's
            // selector put in, and as the wire rounds them - not the levers
            // as told, so that a test holds what was flown to the server's.
            const glideslope::sim::Controls& f = *held_on_law_;
            held_on_law_said_ = glideslope::frontend::levers_said(
                f.aileron, f.elevator, f.rudder, f.pitch_trim, f.roll_trim, f.yaw_trim,
                f.throttle, f.flaps, f.mixture, f.propeller,
                given_->levers.gear ? std::optional<double>(f.gear) : std::nullopt,
                given_->levers.speedbrake ? std::optional<double>(f.speedbrake)
                                          : std::nullopt) +
                " " +
                glideslope::frontend::brakes_and_selector_said(f.left_brake, f.right_brake,
                                                               f.stovl);
        }
        std::vector<std::pair<std::uint32_t, glideslope::sim::Controls>> to_fly;
        const auto known = input_began_.find(last_applied);
        // **Joining under her law, no input of its applied yet**: the steps
        // the server has held her on are counted from the copy of its
        // initiation it heard first (initiation_heard_before), and as many
        // more as this client's clock is past them, to at most
        // sim::most_owed_at_a_join - as the windowed client flies them. Once.
        // Each count's value read only where it is there - not carried in
        // an optional through the choice below, which GCC 14's release
        // build took as perhaps unset (-Wmaybe-uninitialized).
        const bool on_law_joining = law != nullptr && last_applied == 0 && initiation_step_;
        const long long initiated = on_law_joining ? *initiation_step_ : 0;
        initiation_step_.reset();
        // **Joining on her levers, no input of its applied yet, not under
        // her law**: a round trip of steps owed - the one her asking for
        // them (`WATCH`) took, which comes after the giving however long it
        // took - from the word she begins on, read now: it left the server
        // a one-way trip ago, and an input sent now arrives a one-way trip
        // on. Counted from the stay, begun after the giving, she began a
        // round trip behind (24 steps through a 100 ms relay); from her
        // initiation, 526 steps on, the server having let a giving held
        // 600 steps slip. From the asking itself to the word begun on,
        // beside 40 busy loops, none at all: the server, catching up,
        // flew 2.6 s of steps between the word that said her levers and
        // the word she began on in less, and her first words were placed
        // 285 to 369 steps off (docs/status/
        // 2026-12-17-a-joins-steps-owed-count-from-her-levers-asked.md).
        const long long now_step = clock_step_now();
        const bool on_levers_joining =
            law == nullptr && last_applied == 0 && levers_ && levers_round_trip_;
        const long long round_trip = on_levers_joining ? *levers_round_trip_ : 0;
        levers_round_trip_.reset();
        // **Joining without asking for her levers, the first time**: what
        // the server owed at the word she begins on and her round trip as
        // it measured it (since protocol 42) - the steps it flies after
        // that word before an input sent now is flown. Begun on her first
        // word, quiet, that is the round trip and her inputs since her stay
        // began are the same count; begun seconds later, beside 40 busy
        // loops, on a word owing 0 to 321 steps, every input since her
        // stay began was flown and she was placed -306 to +182 steps off
        // (docs/status/
        // 2026-12-21-a-plain-predict-join-counts-what-the-server-owes-at-her-word.md).
        // A server that has not yet measured her round trip says none, and
        // she is counted as before. **Hers is flown where the server owed
        // nothing at the word and the two counts agree within
        // `plain_agree_steps`**: her own inputs since the input
        // the word says applied are her round trip exactly where she begins
        // on the first word with her, and the server's ping is one sample a
        // second, with each end's loop in it - 33 steps through a 200 ms
        // relay on a Windows runner, 7 more than her inputs' trip, placing
        // her -7 and an F-35B's law 7 steps early (CI, 2026-12-21). Begun
        // seconds late they differ by hundreds.
        // (frontend::plain_join_counts_the_servers.) Her own: every step
        // kept after the input the word says applied - what is flown below
        // where nothing else is counted.
        const auto hers = [&](std::size_t i) {
            return began != before_.end() ? i >= from : before_[i].first > last_applied;
        };
        std::size_t own_count = 0;
        for (std::size_t i = 0; i < before_.size(); ++i) {
            own_count += hers(i) ? std::size_t{1} : std::size_t{0};
        }
        const long long server_count =
            plain_word_ ? static_cast<long long>(plain_word_->owed) +
                              static_cast<long long>(plain_word_->round_trip)
                        : 0;
        // Every first plain join is counted by one of the two, and says
        // which (below): the server's where the rule says, hers otherwise -
        // a round trip not yet measured too.
        const bool plain_first =
            law == nullptr && !wants_levers() && !plain_joined_ && plain_word_.has_value();
        const bool on_plain_joining =
            plain_first && glideslope::frontend::plain_join_counts_the_servers(
                               own_count, plain_word_->owed, plain_word_->round_trip);
        const bool on_plain_first = plain_first && !on_plain_joining;
        if (law == nullptr && !wants_levers()) {
            plain_joined_ = true;
        }
        std::optional<long long> owing;
        if (on_levers_joining) {
            owing = round_trip;
        } else if (on_plain_joining) {
            // To at most sim::most_owed_at_a_join, as the levers' and the
            // law's counts are: past it the steps are not kept to fly.
            owing = std::min(static_cast<long long>(plain_word_->owed) +
                                 static_cast<long long>(plain_word_->round_trip),
                             static_cast<long long>(glideslope::sim::most_owed_at_a_join));
        } else if (on_law_joining) {
            // **Less what the server says it let slip** while it held her
            // (net::OwnMotion::slipped_into_input, since protocol 41): this
            // clock counted those as flown, and a giving held 600 steps, 180
            // let slip, flew 180 steps too many.
            owing = glideslope::frontend::steps_owed_on_law(
                stepped_, initiated,
                static_cast<std::uint16_t>(std::min<std::size_t>(steps_into, 65535)),
                law->motion.slipped_into_input,
                static_cast<long long>(glideslope::sim::most_owed_at_a_join));
            std::fprintf(stderr,
                         "glideslope_cli: joined under her law, the server said %u steps let "
                         "slip while it held her\n",
                         static_cast<unsigned>(law->motion.slipped_into_input));
        } else if (law != nullptr && began == before_.end() && known != input_began_.end()) {
            owing = glideslope::frontend::steps_owed_on_law(
                stepped_, known->second,
                static_cast<std::uint16_t>(std::min<std::size_t>(steps_into, 65535)), 0,
                static_cast<long long>(glideslope::sim::most_unacknowledged));
        }
        if (owing) {
            const long long owed = *owing;
            const auto kept = std::min(static_cast<std::size_t>(owed), before_.size());
            for (long long i = 0; i < owed - static_cast<long long>(kept); ++i) {
                to_fly.emplace_back(last_applied,
                                    before_.empty() ? newest_sent_ : before_.front().second);
            }
            to_fly.insert(to_fly.end(), before_.end() - static_cast<std::ptrdiff_t>(kept),
                          before_.end());
        } else {
            for (std::size_t i = 0; i < before_.size(); ++i) {
                if (hers(i)) {
                    to_fly.push_back(before_[i]);
                }
            }
        }
        for (const auto& [sequence, controls] : to_fly) {
            const std::uint64_t step = prediction_->steps();
            prediction_->step(sequence, flown_on(sequence, controls));
            ++caught_up;
            if (law != nullptr && sequence == 0) {
                ++law_steps_before_first_input_;
            }
            // **Kept, as every step flown is**: the first words after
            // are about these steps, and are held against them
            // (frontend::OwnWords) - not counted in the error, flown
            // while joining.
            const glideslope::sim::Motion flown = aircraft_->motion();
            predicted_at_.push_back({step, flown.location_ecef_m,
                                     std::hypot(flown.uvw_mps[0], flown.uvw_mps[1],
                                                flown.uvw_mps[2]),
                                     false, glideslope::frontend::pitch_of(flown), std::nullopt, std::nullopt,
                                     std::nullopt});
        }
        before_.clear();
        // Flown to now: the next pass flies on from there.
        if (on_levers_joining) {
            stepped_ = std::max(stepped_, now_step);
        }
        const double ended_s = since_began();
        char line[240];
        std::snprintf(line, sizeof line,
                      "at %.3f s, %zu steps caught up: %.0f ms, %.0f ms of its thread's CPU "
                      "time",
                      began_at_s, caught_up, (ended_s - began_at_s) * 1000.0,
                      (glideslope::platform::thread_cpu_s() - began_cpu_s) * 1000.0);
        std::string begun = line;
        // **Where the server said it read her asking**, from the word she
        // began on (net::Watched::asked_due_on): what it owed then and let
        // slip since, counted in her catch-up.
        if (on_levers_joining) {
            std::snprintf(line, sizeof line,
                          "; her asking read %lld steps on from the word she began on, "
                          "its round trip %lld steps, flown to at most %lld",
                          levers_count_.asked_due_on(), levers_count_.trip(),
                          static_cast<long long>(glideslope::sim::most_owed_at_a_join));
            begun += line;
        }
        if (on_plain_joining) {
            std::snprintf(line, sizeof line,
                          "; begun on a word owing %u steps, her round trip %u steps",
                          static_cast<unsigned>(plain_word_->owed),
                          static_cast<unsigned>(plain_word_->round_trip));
            begun += line;
        } else if (on_plain_first &&
                   plain_word_->round_trip == glideslope::net::no_round_trip) {
            std::snprintf(line, sizeof line,
                          "; her own count, %zu steps, her round trip not yet measured",
                          own_count);
            begun += line;
        } else if (on_plain_first) {
            std::snprintf(line, sizeof line,
                          "; her own count, %zu steps, within %lld of the server's %lld",
                          own_count, glideslope::frontend::plain_agree_steps, server_count);
            begun += line;
        }
        begins_.emplace_back(begun);
    }

    // Earth-centred to north-east-down about the first aircraft seen: a
    // position (less the origin), or a velocity (as it is).
    void local(double x, double y, double z, bool position, double& n, double& e,
               double& d) const {
        if (position) {
            x -= origin_ecef_[0];
            y -= origin_ecef_[1];
            z -= origin_ecef_[2];
        }
        const double lat = origin_->latitude_deg * 3.14159265358979323846 / 180.0;
        const double lon = origin_->longitude_deg * 3.14159265358979323846 / 180.0;
        n = -std::sin(lat) * std::cos(lon) * x - std::sin(lat) * std::sin(lon) * y +
            std::cos(lat) * z;
        e = -std::sin(lon) * x + std::cos(lon) * y;
        d = -std::cos(lat) * std::cos(lon) * x - std::cos(lat) * std::sin(lon) * y -
            std::sin(lat) * z;
    }

    // A velocity in the session's local frame, north, east and down about
    // its origin, turned into the Earth-centred one.
    std::array<double, 3> velocity(double n, double e, double d) const {
        return turned_to_ecef(origin_->latitude_deg, origin_->longitude_deg, n, e, d);
    }
    // North, east and down where the latitude and longitude are, turned into
    // the Earth-centred frame.
    static std::array<double, 3> turned_to_ecef(double latitude_deg, double longitude_deg,
                                                double n, double e, double d) {
        const double lat = latitude_deg * 3.14159265358979323846 / 180.0;
        const double lon = longitude_deg * 3.14159265358979323846 / 180.0;
        return {-std::sin(lat) * std::cos(lon) * n - std::sin(lon) * e -
                    std::cos(lat) * std::cos(lon) * d,
                -std::sin(lat) * std::sin(lon) * n + std::cos(lon) * e -
                    std::cos(lat) * std::sin(lon) * d,
                std::cos(lat) * n - std::sin(lat) * d};
    }
    std::array<double, 3> ecef(double n, double e, double d) const {
        const double lat = origin_->latitude_deg * 3.14159265358979323846 / 180.0;
        const double lon = origin_->longitude_deg * 3.14159265358979323846 / 180.0;
        return {origin_ecef_[0] - std::sin(lat) * std::cos(lon) * n - std::sin(lon) * e -
                    std::cos(lat) * std::cos(lon) * d,
                origin_ecef_[1] - std::sin(lat) * std::sin(lon) * n + std::cos(lon) * e -
                    std::cos(lat) * std::sin(lon) * d,
                origin_ecef_[2] + std::cos(lat) * n - std::sin(lat) * d};
    }

    // **Her held trim, where her model has one** (sim::Aircraft::held_trim,
    // the F-22A's), and the most her pitch loop's integral reaches in her
    // prediction: put at the held trim the server tells her, the integral
    // stays near nought, as the server's does; left at nought, it winds up to
    // take the held trim's place.
    void held_trim_stages() {
        if (!aircraft_ || !aircraft_->held_trim() ||
            !aircraft_->has_property("fcs/pitch-rate-integrator")) {
            return;
        }
        prediction_held_trim_ = *aircraft_->held_trim();
        most_pitch_integral_ = std::max(
            most_pitch_integral_, std::abs(aircraft_->property("fcs/pitch-rate-integrator")));
    }

    // **Her predicted flaps**, put right and flown again with every word:
    // the least and most they are after her prediction begins, so that a
    // test sees they began where the server's were and never ran from up.
    void flap_stages() {
        if (!aircraft_ || !aircraft_->flaps_at()) {
            return;
        }
        const double at = *aircraft_->flaps_at();
        flaps_least_ = std::min(flaps_least_.value_or(at), at);
        flaps_most_ = std::max(flaps_most_.value_or(at), at);
    }

    // **The stages of a STOVL landing**, as its prediction reaches them:
    // converted, hovering, and down after it.
    void stovl_stages(double local_s) {
        if (!aircraft_ || !aircraft_->has_lift_system()) {
            return;
        }
        const glideslope::sim::Aircraft& a = *aircraft_;
        const bool converted = a.property("fcs/stovl-pos-norm") >= 1.0;
        const bool down = a.property("gear/wow") > 0.5;
        const double ground_kt = std::hypot(a.property("velocities/v-north-fps"),
                                            a.property("velocities/v-east-fps")) *
                                 3600.0 / 6076.12;
        if (converted && !stovl_converted_at_s_) {
            stovl_converted_at_s_ = local_s;
        }
        if (converted && !down && ground_kt < 3.0 &&
            a.property("fcs/nozzle-pos-deg") >= 89.5 && !stovl_hovering_at_s_) {
            stovl_hovering_at_s_ = local_s;
        }
        if (down && stovl_hovering_at_s_ && !stovl_down_at_s_) {
            stovl_down_at_s_ = local_s;
        }
        stovl_lowest_ft_ = std::min(stovl_lowest_ft_, a.state().height_above_ground_ft);
        stovl_kcas_ = a.property("velocities/vc-kts");
    }
    bool stovl_land_ = false;
    bool stovl_at_once_ = false;
    bool selector_off_ = false;
    // **What her law did first since the law told**, as her prediction
    // flew it: from the law told asking no hover, a hover asked, or her let
    // go converted; said with the told law's selector and selection, for
    // server_stovl_take_over.cmake's converting-back scenes to hold beside
    // the server's.
    struct LawSince {
        std::uint64_t told_at_step = 0;
        std::optional<bool> asked;
        std::optional<double> selector;
        bool selected = false;
        std::optional<std::string> did;
        // The server's word since says no law flies her.
        bool server_let_go = false;
    };
    std::optional<LawSince> law_since_;
    bool stovl_level_ = false;
    long stovl_bank_at_ = -1;
    long stovl_off_braked_at_ = -1;
    bool stovl_selector_stays_ = false;
    double stovl_off_below_kcas_ = -1.0;
    // The input her brakes went on from, and her KCAS then.
    std::optional<std::uint32_t> stovl_off_from_;
    double stovl_off_kcas_ = 0.0;
    bool from_held_ = false;
    // **The nudge** (`--nudge`): whether asked for, the input and this
    // client's step it began and ended at, and the first of each heard
    // from the server with the server's step it began at.
    struct Nudge {
        struct At {
            std::uint32_t input = 0;
            std::uint64_t step = 0;
        };
        bool asked = false;
        std::optional<At> from;
        std::optional<At> to;
        std::optional<At> heard;
        std::optional<At> centred_heard;
        explicit operator bool() const { return asked; }
    };
    Nudge nudge_;
    // The levers the server said it holds her on (`--stovl-at-once`,
    // `--from-held`).
    std::optional<glideslope::net::Watched> levers_;
    // **A law flying her as she was given**: the aircraft waiting for the
    // server's `LAW_STATE`, the one heard and not yet begun from, how many
    // were told, and whether the prediction was begun on one.
    std::optional<std::uint8_t> waiting_for_law_;
    // The server's clock when it began to wait, and the most it waits (s).
    double waiting_for_law_since_s_ = 0.0;
    static constexpr double law_waited_most_s = 10.0;
    int gave_up_on_law_ = 0;
    std::optional<glideslope::net::LawState> law_heard_;
    int laws_told_ = 0;
    int waited_for_law_ = 0;
    std::vector<std::string> law_begun_lines_;
    // Her STOVL law, as the prediction made it: on which input, at which of
    // its steps, and the throttle integral it was made with.
    struct LawMade {
        std::uint32_t input = 0;
        std::uint64_t step = 0;
        double throttle_integral = 0.0;
        // And the pitch trim it flew her on, the first step.
        double pitch_trim = 0.0;
    };
    std::optional<LawMade> law_made_;
    // **Her selecting input** - the input `law_made_` was made on: the steps
    // after the one it is flown from it was sent, and the server's step it
    // was first flown on (exact, or a later input's first step).
    struct Selecting {
        std::optional<std::uint64_t> sent_late;
        std::optional<std::uint64_t> server_began;
        bool exact = false;
    };
    Selecting selecting_;
    std::deque<std::pair<std::uint32_t, std::uint64_t>> sent_late_of_;
    std::size_t law_steps_before_first_input_ = 0;
    // **What the server holds her on until this client's first input, begun
    // on her law** (`GIVEN_STATE`'s levers, her selector as `LAW_STATE` tells
    // it): what its prediction flies until then. None where it was not told.
    std::optional<glideslope::sim::Controls> held_on_law_;
    std::string held_on_law_said_;
    // The newest `GIVEN_STATE` heard, kept until a prediction begins.
    struct Given {
        std::uint8_t aircraft = 0;
        double simulation_time_s = 0.0;
        bool none = false;
        glideslope::net::Watched levers;
        // Her brakes and selector held (since protocol 36).
        double left_brake = 0.0;
        double right_brake = 0.0;
        double selector = 0.0;
    };
    std::optional<Given> given_;
    // The input the STOVL selector was first sent with (stovl_pilot).
    std::optional<std::uint32_t> stovl_selected_at_;
    // The newest input the server has said it applied.
    std::uint32_t applied_seen_ = 0;
    std::optional<double> stovl_converted_at_s_;
    std::optional<double> stovl_hovering_at_s_;
    std::optional<double> stovl_down_at_s_;
    bool server_hovered_ = false;
    bool server_at_rest_ = false;
    double stovl_lowest_ft_ = 1e9;
    std::optional<double> prediction_held_trim_;
    double most_pitch_integral_ = 0.0;
    std::optional<double> flaps_begun_;
    // **When, on the session's clock**: the word her newest prediction was
    // begun from, and the word that told her levers - the same word, where
    // they were asked again as she was taken over or back (`ask_levers_again`).
    std::optional<double> flaps_begun_s_;
    std::optional<double> levers_told_s_;
    std::optional<double> flaps_least_;
    std::optional<double> flaps_most_;
    double stovl_kcas_ = 0.0;
    std::shared_ptr<const StovlGround> stovl_ground_;
    std::shared_ptr<glideslope::world::CollisionGround> collision_;

    std::map<std::uint8_t, std::string> models_;
    std::map<std::uint8_t, std::string> loadings_;
    std::map<std::uint8_t, std::vector<double>> tanks_;
    // What her prediction weighed as it began, pounds.
    double start_weight_lbs_ = 0.0;
    // The server's air (`weather`), and the geoid its heights are over.
    std::unique_ptr<glideslope::world::Geoid> geoid_for_air_;
    std::optional<glideslope::frontend::HeardAir> air_;
    double session_now_s_ = 0.0;
    std::unique_ptr<glideslope::sim::Aircraft> aircraft_;
    // **Whether a STOVL law flew her on each end, word by word**: at each
    // word put right from, the server's (its word carries her law's height
    // asked while one flies her) against the prediction's own at the step
    // the word was placed at. Counted so that a test can hold every word to
    // agreement, and say how many it covered.
    struct StovlLawByStep {
        std::size_t words = 0;
        std::size_t both = 0;
        std::size_t neither = 0;
        std::size_t server_alone = 0;
        std::size_t prediction_alone = 0;
        // Words no step could be placed at - before the clocks' difference
        // is known - and of those, how many came after a word that was.
        std::size_t unplaced = 0;
        std::size_t unplaced_after_placed = 0;
        // Placed, but on no step her prediction holds.
        std::size_t off_held = 0;
        // The words where the prediction alone held a law, the first few:
        // the step each was placed at, the clocks' difference it was placed
        // by (the server's step less that), and the newest input the
        // server's word says it had applied - which a test holds to her
        // selecting input (`said`).
        struct Apart {
            std::uint64_t at_step = 0;
            std::int64_t placed_by = 0;
            std::uint32_t last_applied = 0;
        };
        std::vector<Apart> apart;
        void heard(bool server, std::optional<bool> prediction,
                   std::optional<std::uint64_t> at_step, std::uint32_t last_applied,
                   std::uint64_t server_steps) {
            ++words;
            if (!at_step) {
                ++unplaced;
                unplaced_after_placed += words > unplaced ? 1U : 0U;
                return;
            }
            if (!prediction) {
                ++off_held;
                return;
            }
            if (server == *prediction) {
                ++(server ? both : neither);
                return;
            }
            ++(server ? server_alone : prediction_alone);
            if (!server && apart.size() < 64) {
                apart.push_back({*at_step,
                                 static_cast<std::int64_t>(server_steps) -
                                     static_cast<std::int64_t>(*at_step),
                                 last_applied});
            }
        }
        // **Said in two lines**: the counts, and the words apart against her
        // selecting input. **The server makes her law on the step it first
        // flies the input that selects STOVL mode**, and it flies it when it
        // has it: the input left this client as many steps after the step it
        // is flown from as it was sent late, and its trip took as many steps
        // over the clocks' difference a word is placed by as it was slower
        // than the quickest of the window. So until the server has flown a
        // step of it the prediction may hold her law at the step a word is
        // placed at, and the server's word not - **by as many steps as
        // that**: a word from before the server's first step on it, placed
        // by its own difference, is placed at most that step less the
        // difference - the steps sent late and the trip over - after her
        // law was made. **Not by the input the word names as applied**: a
        // server names the input due by its next step once a pass is done
        // (apply_due, frontend/server/main.cpp), none of it flown - its
        // word at that very step, her law not yet made - and on CI's
        // Windows and macOS eight such words named her input at exactly
        // their bound (run 50507268490). Allowed by the bound alone, said
        // for each such word ("at most"), from the server's step she
        // was first flown on as the first word naming her input or a later
        // one says it: exact where it names hers, a bound where a later one,
        // whose first step is after hers. Not the steps sent late and the
        // clock's worst move: that left the trip out, and on CI's Windows a
        // word four steps after her law fell outside a window of three (run
        // 50482072587).
        std::vector<std::string> said(const std::optional<LawMade>& law,
                                      const Selecting& selecting) const {
            std::size_t within = 0;
            std::string after;
            for (const Apart& a : apart) {
                if (law && a.at_step > law->step) {
                    std::string most = "none";
                    const auto steps = static_cast<std::int64_t>(a.at_step - law->step);
                    if (selecting.server_began) {
                        const std::int64_t bound =
                            static_cast<std::int64_t>(*selecting.server_began) - a.placed_by -
                            static_cast<std::int64_t>(law->step);
                        most = std::to_string(bound);
                        within += steps <= bound ? 1U : 0U;
                    }
                    after += (after.empty() ? "" : " ") + std::to_string(a.at_step - law->step) +
                             " (input " + std::to_string(a.last_applied) + ", at most " + most +
                             ")";
                }
            }
            std::vector<std::string> lines;
            char out[1000];
            std::snprintf(out, sizeof out,
                          "stovl law by step: held alike at %zu of %zu words put right from "
                          "(both %zu, neither %zu); the server's alone %zu, the prediction's "
                          "alone %zu; not placed %zu (%zu after a word that was), placed off "
                          "the steps held %zu",
                          both + neither, words, both, neither, server_alone, prediction_alone,
                          unplaced, unplaced_after_placed, off_held);
            lines.emplace_back(out);
            char sent[64] = "its sending not seen";
            if (selecting.sent_late) {
                std::snprintf(sent, sizeof sent, "sent %llu steps late",
                              static_cast<unsigned long long>(*selecting.sent_late));
            }
            char began[96] = "never flown on the server";
            if (selecting.server_began) {
                std::snprintf(began, sizeof began, "first flown on the server's step %llu (%s)",
                              static_cast<unsigned long long>(*selecting.server_began),
                              selecting.exact ? "exact" : "at the latest, a later input's");
            }
            std::snprintf(out, sizeof out,
                          "stovl law by step, apart: %zu words, %zu of them after her "
                          "prediction made its law and no more steps after it than the "
                          "server's first step on her selecting input %u allows, the server's "
                          "alone %zu; the prediction's alone "
                          "that many steps after it, with the server's newest input and the "
                          "steps the server's first step on hers allows: %s; her selecting "
                          "input %s, %s",
                          server_alone + prediction_alone, within,
                          law ? static_cast<unsigned>(law->input) : 0U, server_alone,
                          after.empty() ? "none" : after.c_str(), sent, began);
            lines.emplace_back(out);
            return lines;
        }
    };
    StovlLawByStep stovl_law_by_step_;
    // Her pitch law at the words put right from: how many, how many armed,
    // and its weight at the last.
    std::size_t law_words_ = 0;
    std::size_t law_words_armed_ = 0;
    double law_weight_ = 0.0;
    std::string aircraft_model_;
    std::uint8_t yours_ = glideslope::net::no_aircraft;
    // **When each aircraft was built**, on this client's clock: said, so
    // that a frame or an error can be laid beside them. Every one that
    // ended, flown or not, said by the thread that built it; declared before
    // the builds, so that a build still running as they are let go has them.
    std::vector<std::string> builds_;
    mutable std::mutex builds_mutex_;
    // **Each prediction begun** (`start`): when, and what it cost this
    // thread, as a gap between frames is laid beside it.
    std::vector<std::string> begins_;
    // Of each model introduced, one built and never flown (`spare`), or one
    // being built.
    std::map<std::string, std::unique_ptr<glideslope::sim::Aircraft>> built_;
    struct Built {
        std::unique_ptr<glideslope::sim::Aircraft> aircraft;
        double from_s = 0.0;
        double to_s = 0.0;
    };
    std::map<std::string, std::future<Built>> building_;
    std::chrono::steady_clock::time_point began_ = std::chrono::steady_clock::now();
    double since_began() const {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - began_).count();
    }
    static std::string seconds(double s) {
        char text[32];
        std::snprintf(text, sizeof text, "%.3f", s);
        return text;
    }
    std::unique_ptr<glideslope::sim::Prediction> prediction_;
    long long stepped_ = 0;
    // The step of this stay's clock the copy of its initiation the server
    // heard first was sent at (initiation_heard_before; negative, before the
    // stay began), until a prediction is begun on a law told from it - its
    // join's first, for its own aircraft: let go at a take-over, a hand-over
    // or a take-back, which the server counts from instead.
    std::optional<long long> initiation_step_;
    // The step of this stay's clock it last asked for its own levers at
    // (levers_asked_at), and the asking the levers it has answer, until a
    // prediction is begun from it.
    std::map<std::uint16_t, long long> levers_asked_steps_;
    std::uint16_t levers_askings_ = 0;
    std::uint16_t levers_answered_ = 0;
    std::optional<long long> levers_round_trip_;
    // **The word a join asking no levers begins on**: what the server owed
    // as it sent it and her round trip as it measured it (since protocol
    // 42), set only while `start` reads it; and whether she has joined so
    // once, after which a prediction begun again counts as before.
    struct PlainWord {
        std::uint16_t owed = 0;
        std::uint16_t round_trip = glideslope::net::no_round_trip;
    };
    std::optional<PlainWord> plain_word_;
    bool plain_joined_ = false;
    // Her count on her levers, from the newest word read
    // (frontend::JoinLeversCount).
    glideslope::frontend::JoinLeversCount levers_count_;
    // When her levers were first read, and the round trip of the asking they
    // answered, in this machine's steps: the span the pace is measured over
    // is the asking's, less this (frontend::join_pace_over_asking).
    double levers_read_s_ = 0.0;
    long long levers_first_trip_ = 0;
    // For a test (`--test-begin-held S`): her prediction is not begun until
    // S seconds after her levers were first read, as the window's is held
    // building her flight; the words go on being read and counted.
    double begin_held_s_ = 0.0;
    // The step each input began at here, from the newest the server says
    // it applied (note_began); and the newest sent.
    std::map<std::uint32_t, long long> input_began_;
    glideslope::sim::Controls newest_sent_{};
    // The most steps an input was sent after the step it is flown from
    // (`sending`), and the most a word's sample was taken from.
    std::uint64_t most_sent_late_ = 0;
    std::int64_t most_sampled_late_ = 0;
    glideslope::sim::Pacing pacing_;
    // **This client's steps and the server's**, from the first update
    // compared to the last, in runs where the clocks' difference had settled
    // (frontend::StepsCounted).
    glideslope::frontend::StepsCounted steps_counted_;
    bool paced_ = true;
    std::deque<std::pair<std::uint32_t, glideslope::sim::Controls>> before_;
    glideslope::net::SessionClock clock_;
    double rendered_s_ = -1.0;
    std::optional<glideslope::world::Geodetic> origin_;
    std::array<double, 3> origin_ecef_{};
    std::map<std::uint8_t, glideslope::net::Interpolated> others_;
    std::ostream* track_ = nullptr;
    std::size_t shown_ = 0;
    std::size_t extrapolated_ = 0;
    std::map<double, glideslope::net::Watched> watched_;
    std::size_t controls_shown_ = 0;
    // Handing over and taking back (`handed`), and what is shown of its own.
    bool ai_flying_ = false;
    bool resuming_ = false;
    std::uint32_t resumed_from_ = 0;
    // `--test-nan-at`'s NaN given; how many times a prediction was let go
    // of (let_go), the updates compared by the last, and what each went to.
    bool nan_given_ = false;
    std::size_t let_go_ = 0;
    std::size_t compared_when_let_go_ = 0;
    std::set<std::string> said_lost_;
    double settled_at_s_ = 0.0;
    bool corrected_ = false;
    glideslope::net::Interpolated own_shown_;
    // What is shown of its own, blended across switches and measured.
    glideslope::frontend::OwnShown display_;
    bool long_frame_after_switch_ = false;
    bool building_long_frame_ = false;
    std::size_t long_frames_ = 0;
    std::size_t overtaken_ = 0;
    std::size_t handed_over_ = 0;
    std::size_t taken_over_ = 0;
    std::size_t taken_back_ = 0;
    double longest_between_frames_s_ = 0.0;
    // **The machine's stalls**, and what is counted apart after each
    // (frontend::MachineStalls).
    glideslope::frontend::MachineStalls stalls_;
    // Of the longest between frames, the time that was not this client's.
    double longest_machines_s_ = 0.0;
    // The longest of this client's own between two frames (`render`), and
    // its parts: its thread's CPU time, the sleeps it asked for and its
    // files' writes' waits, and when on this machine's clock it ended.
    double longest_own_between_frames_s_ = 0.0;
    struct OwnParts {
        double cpu_s = 0.0;
        double asked_s = 0.0;
        double written_s = 0.0;
        double at_s = 0.0;
    };
    OwnParts longest_own_parts_;
    // Since the last frame: its thread's CPU time then, and what its files'
    // writes had waited then; the sleep it asked for.
    double cpu_at_frame_s_ = -1.0;
    // And on this machine's clock then (`render`), read with it.
    double timed_at_s_ = -1.0;
    double writes_waited_at_frame_s_ = 0.0;
    double asked_s_ = 0.0;
    // The same since the last pass (`pass`), and when it began.
    double pass_at_s_ = -1.0;
    double cpu_at_pass_s_ = -1.0;
    double writes_waited_at_pass_s_ = 0.0;
    double pass_asked_s_ = 0.0;
    std::optional<double> reconciled_s_;
    // Where each step of its own flying took it, and whether that counts
    // towards the prediction error (not while joining or resuming).
    struct Predicted {
        std::uint64_t step = 0; // sim::Prediction::steps() before it
        std::array<double, 3> where{};
        // Its speed over the ground, what an engine run on changes and a
        // step's misplacing hardly does.
        double speed_mps = 0.0;
        bool counted = false;
        // And its pitch, degrees (`pitch_of`).
        double pitch_deg = 0.0;
        // The moment on the session's clock the air was asked at, flying it;
        // none in no air.
        std::optional<double> air_at_s;
        // And the clocks' difference it was flown with.
        std::optional<std::int64_t> clocks_difference;
        // And the least of the words' own differences then (`shown_window_`).
        std::optional<std::int64_t> shown_least;
        // And how many of them were below the clocks' difference it was flown
        // with (sim::ClockDifference holds it above fewer than
        // `offset_lowered_after`).
        std::ptrdiff_t shown_below = 0;
    };
    // The worst of her pitch's error, the server's word against this
    // client's, over the updates compared, degrees.
    double worst_pitch_error_deg_ = 0.0;
    // Her law's step, at the law told, and the clocks' difference first
    // known against it.
    std::optional<std::int64_t> law_step_;
    std::optional<std::int64_t> law_clocks_off_;
    // The step of the word the newest prediction began on, and the clocks'
    // difference first known against it (start).
    std::optional<std::int64_t> begun_step_;
    std::optional<std::int64_t> begun_off_;
    double begun_off_at_s_ = 0.0;
    // And the longest pass between the two, seconds (`pass`).
    double begun_longest_pass_s_ = 0.0;
    // **And where she was**, against her pitch on the path flown, outside
    // the machine's stalls and not at an end of the steps kept, as the
    // error off the path is; with the worst at the placed step over those
    // same updates, and how many steps it was placed off.
    double worst_pitch_on_path_deg_ = 0.0;
    double worst_pitch_on_path_at_s_ = 0.0;
    double worst_pitch_placed_deg_ = 0.0;
    double worst_pitch_steps_off_ = 0.0;
    std::size_t pitch_on_path_compared_ = 0;
    // Where the worst of it was matched: steps from the step placed at, and
    // metres from the path flown.
    double worst_pitch_on_path_steps_off_ = 0.0;
    double worst_pitch_on_path_off_m_ = 0.0;
    std::deque<Predicted> predicted_at_;
    std::size_t compared_ = 0;
    // Every error compared, for its median: a wrong wind is in every update,
    // where a slow frame is in a few (`report`).
    std::vector<double> errors_m_;
    // **The air's ground had** (`note_ground_had`): the session's time at
    // the first update compared once every tile its air asked for had
    // arrived, at least one fetched; the session's time at the first update
    // compared; and the errors before it and after.
    std::optional<double> ground_had_at_s_;
    std::optional<double> first_compared_at_s_;
    std::vector<double> errors_ground_not_had_m_;
    std::vector<double> errors_ground_had_m_;
    // **Off the path flown** (`off_path_m`), every update outside the
    // machine's stalls and not at an end of the steps kept, and those once
    // the air's ground was had: where a word is, apart from where its
    // input placed it.
    std::vector<double> off_path_m_;
    std::vector<double> off_path_ground_had_m_;
    std::size_t off_path_ground_had_across_ = 0;
    std::size_t off_path_ground_had_at_an_end_ = 0;
    void note_ground_had(double session_s) {
        if (!ground_had_at_s_ && air_ground_had()) {
            ground_had_at_s_ = session_s;
        }
    }
    std::size_t compared_since_ = 0;
    std::size_t snapped_since_ = 0;
    double worst_error_since_m_ = 0.0;
    // **When the server's word first said its engine had stopped**, and the
    // worst error and correction before and after it.
    std::optional<double> engine_stopped_at_s_;
    std::size_t compared_engine_stopped_ = 0;
    double worst_error_engine_stopped_m_ = 0.0;
    std::vector<double> errors_engine_stopped_m_;
    std::vector<double> errors_engine_running_m_;
    // **And in speed**, apart (`report`).
    std::vector<double> speed_errors_engine_stopped_mps_;
    std::vector<double> speed_errors_engine_running_mps_;
    // **And in speed where it was, not when** (`heard`): against the step
    // this client had flown nearest the server's word, and how many steps
    // that was from the one the clocks' difference placed it at.
    std::vector<double> placed_speed_errors_engine_stopped_mps_;
    std::vector<double> placed_speed_errors_engine_running_mps_;
    std::vector<double> steps_off_engine_stopped_;
    std::vector<double> steps_off_engine_running_;
    std::size_t nearest_at_an_end_ = 0;
    // Every word outside the machine's stalls against the nearest step flown
    // (`own_word`): how many, how many nearest at an end, the worst distance
    // and the most steps placed off.
    std::size_t placed_compared_ = 0;
    std::size_t placed_at_an_end_ = 0;
    double worst_placed_error_m_ = 0.0;
    double worst_steps_off_ = 0.0;
    double worst_error_engine_running_m_ = 0.0;
    double worst_correction_engine_stopped_m_ = 0.0;
    double worst_correction_engine_running_m_ = 0.0;
    std::vector<std::uint32_t> joining_;
    bool answered_ = false;
    double worst_error_m_ = 0.0;
    // **The words compared after a server's slip, apart from the rest**
    // (frontend::AfterASlip).
    glideslope::frontend::AfterASlip after_a_slip_;
    // **Each compared word's own step's moment in the air against the
    // server's**, the step found from the difference the word itself shows
    // (`Unread::shown_difference`): how many were flown at the server's
    // moment; how many on an estimate of the clocks' difference other than
    // the word's, out by exactly as much - which a client cannot know until
    // the word says so; how many out otherwise, which is a wrong gust clock;
    // and how many could not be judged (their input not begun here, or the
    // step no longer kept). With the worst prediction error, as placed, of
    // each (server_weather_gusts.cmake).
    struct GustClock {
        struct Kind {
            std::size_t count = 0;
            std::size_t later = 0;
            // Later than the server, and for a word the estimate is held
            // against (sim::ClockDifference): the rule's own, not a fault.
            std::size_t excused = 0;
            std::int64_t most_steps = 0;
            double worst_m = 0.0;
            void add(std::int64_t steps, bool may_be_later, double error_m) {
                ++count;
                later += steps > 0 && may_be_later ? 1U : 0U;
                excused += steps > 0 && !may_be_later ? 1U : 0U;
                if (std::llabs(steps) > std::llabs(most_steps)) {
                    most_steps = steps;
                }
                worst_m = std::max(worst_m, error_m);
            }
        };
        std::size_t compared_ = 0;
        std::size_t unjudged_ = 0;
        Kind at_, estimate_off_, wrong_;
        void compared(std::int64_t off, std::int64_t estimate_off, bool may_be_later,
                      double error_m) {
            ++compared_;
            (off == 0 ? at_ : off == estimate_off ? estimate_off_ : wrong_)
                .add(off, may_be_later, error_m);
        }
        std::string said() const {
            char line[640];
            std::snprintf(line, sizeof line,
                          "gust clock: %zu updates judged in air, %zu not; %zu flown at the "
                          "server's moment, the worst error %.3f m; %zu flown on another "
                          "estimate of the clocks' difference than the word's, %zu of them "
                          "later than the server with the estimate held above too many words, at most %lld steps out, the worst %.3f m; %zu "
                          "out otherwise, at most %lld steps, the worst %.3f m; %zu later than "
                          "the server for words the estimate is held against",
                          compared_, unjudged_, at_.count, at_.worst_m, estimate_off_.count,
                          estimate_off_.later,
                          static_cast<long long>(estimate_off_.most_steps),
                          estimate_off_.worst_m, wrong_.count,
                          static_cast<long long>(wrong_.most_steps), wrong_.worst_m,
                          estimate_off_.excused);
            return line;
        }
    };
    GustClock gust_clock_;
    std::deque<std::int64_t> shown_window_;
    std::optional<double> air_asked_at_s_;
    // The air flown (note_air).
    glideslope::frontend::AirFlown air_flown_;
    // The steps the ground takes to come in, and a second.
    static constexpr auto arriving_steps =
        static_cast<std::size_t>(120.0 * (glideslope::world::ground_arrives_over_s + 1.0));
    std::optional<std::size_t> arrived_at_step_;
    std::size_t steps_arriving_ = 0;
    double worst_arriving_mps_ = 0.0;
    double worst_error_at_s_ = 0.0;
    // Her most travel in a step, from consecutive words compared.
    double most_step_travel_m_ = 0.0;
    std::optional<std::uint64_t> last_word_step_;
    std::array<double, 3> last_word_where_{};
    std::size_t corrections_ = 0;
    std::size_t snapped_ = 0;
    double worst_correction_m_ = 0.0;
    std::size_t corrections_joined_ = 0;
    // Joined words compared (`joined words:`): in all; and of those, put
    // right from, superseded by a newer read with them, let go of with
    // their prediction (mid-pass, at a switch, or while putting right), or
    // still in the pass when a frame was drawn. The four add up to the
    // first by construction; the test holds the last at none.
    // The pass's, until it is put right.
    std::size_t joined_compared_ = 0;
    std::size_t joined_put_right_from_ = 0;
    std::size_t joined_superseded_ = 0;
    std::size_t joined_let_go_ = 0;
    std::size_t joined_left_ = 0;
    std::vector<std::size_t> joined_in_pass_;
    // The index of the word last put right from (frontend::OwnWords).
    std::optional<std::size_t> last_put_right_index_;
    std::size_t snapped_joined_ = 0;
    double worst_correction_joined_m_ = 0.0;
    // **The work of putting it right**, per time the socket was read dry
    // (`read_dry`): words put right, and steps flown again for them.
    std::size_t read_dry_ = 0;
    std::size_t reconciled_in_pass_ = 0;
    std::size_t replayed_in_pass_ = 0;
    std::size_t most_reconciled_in_pass_ = 0;
    std::size_t most_replayed_in_pass_ = 0;
    // And the words on its own aircraft read, put right from or not.
    std::size_t read_in_pass_ = 0;
    std::size_t most_read_in_pass_ = 0;
    std::size_t replayed_ = 0;
    // Words superseded by a newer one read before the socket ran dry:
    // compared, not put right from.
    // **The newest word on its own aircraft read since the socket was last
    // read dry**, and when it came (`put_right`).
    Words words_;
    double last_read_s_ = 0.0;
    std::size_t own_words_heard_ = 0;
};

// **How a stay ended**: it stayed its time, or the server let it go (and it
// may join again), or the operator dropped it (and it may not).
enum class Ended { stayed, let_go, dropped };

// **A test flag's work (`--stall-once-rolled`)**: the client stops, as a
// process suspended or a laptop shut would - sending nothing and answering
// nothing - until the server has let it go: the session's own stall
// (net::ClientSession::stall_until_let_go), the one the client with the
// window stalls by too. **That is waited for, not timed**: what arrives is
// thrown away until nothing has come for three seconds, then the session
// knocks once a second, and the server's `BAD_HANDSHAKE` is the let-go.
// Returns false if that did not come in five minutes.
bool stall_until_let_go(glideslope::net::ClientSession& session,
                        const std::function<double()>& session_now) {
    constexpr double most_waited_s = 300.0;
    const double began_s = session_now();
    session.stall_until_let_go();
    while (session.standing() == glideslope::net::ClientSession::Standing::joined) {
        if (session_now() - began_s > most_waited_s) {
            return false;
        }
        session.poll(session_now());
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return session.standing() == glideslope::net::ClientSession::Standing::joining_again;
}

// **What a session carries from one stay in it to the next**: the client's
// input frames, numbered from 1 (and the reliable stream both ways, which is
// the session's own: net::ClientSession keeps it). A client
// that goes back to its old session after a refusal it believed is in the same
// session as before, and the server's count of its inputs did not start again:
// inputs numbered afresh from 1 were all older than the newest it had applied,
// and every one was dropped until the count passed where it had been. A new
// session starts them all again.
struct SessionStreams {
    glideslope::net::InputSender sending;
    std::uint32_t sequence = 0;
};

// Stays in a session (net::ClientSession, the one both clients use, read a
// datagram at a time): answers the server's knocks, flies if told to, and
// hears what the server says. `session_now` is the session's clock, which
// runs on across stays. **Says in `ended` how it ended**, returning
// early when the server has let this session go - a `BAD_HANDSHAKE` from the
// server's address heard after the session had gone quiet
// (`quiet_before_believing_s`) - so that the caller can join again; or when
// the server said goodbye (`LEAVING`), which is the operator dropping it.
int stay(glideslope::net::ClientSession& session, const std::function<double()>& session_now,
         double seconds, const std::string& until_exists, bool initiation_again, bool fly, const std::string& me,
         const std::string& heard_file, int until_flying_again,
         bool predict, const std::string& track_file, double hand_over_at_s,
         double take_back_at_s, double dive_after_s, bool watch_ai,
         double take_over_at_s, int take_over_aircraft, bool take_over_once_ai,
         bool long_frame_after_switch, bool late_update_after_take_over, bool goodbye,
         bool stall_once_rolled, bool until_rolled, SessionStreams& streams, Ended& ended,
         bool until_applied = false,
         std::optional<std::chrono::steady_clock::time_point> initiation_heard = std::nullopt) {
    ended = Ended::stayed;
    // A client that predicts flies a pilot of its own (Predicting::pilot).
    std::optional<Predicting> predicting;
    if (predict) {
        predicting.emplace();
        if (long_frame_after_switch) {
            predicting->long_frame_after_switch();
        }
        if (connect_unpaced) {
            predicting->unpaced();
        }
        predicting->begin_held(connect_begin_held_s);
        if (connect_stovl_land) {
            predicting->stovl_land(connect_stovl_ground ? connect_stovl_ground
                                                        : prepare_stovl_ground());
            if (connect_stovl_at_once) {
                predicting->stovl_at_once();
            }
            predicting->stovl_stick(connect_stovl_level, connect_stovl_bank_at);
            predicting->stovl_off_braked(connect_stovl_off_braked_at,
                                         connect_stovl_selector_stays,
                                         connect_stovl_off_braked_below_kcas);
        }
        if (connect_from_held) {
            predicting->from_held(connect_nudge);
        }
        fly = true;
    }
    // **What must arrive**: the server's reliable messages, acknowledged,
    // and what each aircraft is, said as it is heard.
    std::uint8_t mine = glideslope::net::no_aircraft;
    std::optional<double> newest_state_s;
    // For `--swaps-since-lever`: the first input sent with the lever, and the
    // session's clock when the server first said it had applied it.
    std::uint32_t lever_sequence = 0;
    std::optional<double> lever_applied_s;
    std::optional<glideslope::net::StatePacket> before_take_over;
    std::optional<glideslope::net::StatePacket> hear_again;
    bool asked_to_hand_over = false;
    bool asked_to_watch = false;
    // Asked for its own levers (`--stovl-at-once`), and riding in nothing
    // again once they are said.
    bool asked_own_levers = false;
    double asked_own_levers_at_s = 0.0;
    bool rides_in_nothing = false;
    bool asked_to_take_over = false;
    std::uint8_t ai_to_take = glideslope::net::no_aircraft;
    // Whether an update has shown the AI flying it (`--once-the-ai-flies-it`).
    bool ai_flies_it = false;
    bool asked_to_take_back = false;
    // `--when-hovering`: since when, on the session's clock, the aircraft it
    // would take over, and its own, have been hovering; none if not.
    double ai_hovering_from_s = -1.0;
    double own_hovering_from_s = -1.0;
    double hover_clock_s = 0.0;
    // `--when-converting-back`: the least its own has gone since the
    // hand-over, m/s, and whether she is now going 10 m/s faster than it
    // with a law still flying her.
    double own_least_mps = -1.0;
    bool own_converting_back = false;
    // **Stay until what is waited for is heard** (`--until-flying-again N`):
    // a test waiting for a collision and the flying again after it waits for
    // that, with SECONDS only the most it will wait. Thirty seconds of the
    // clock was less than a debug server on CI took to get there.
    int flown_again = 0;
    // **What was heard, into a file of its own** when asked (`--heard FILE`):
    // a test running several clients in one pipeline reads each one's file.
    // Standard error was meant to do it, and on Windows a pipeline's
    // standard error came back empty.
    TimedFile heard_out;
    if (!heard_file.empty()) {
        heard_out.open(heard_file, std::ios::app);
    }
    // **Where every aircraft was, as heard, and where each was shown**
    // (`--track FILE`): a line for every aircraft in every update, and, from
    // a client that predicts, a line for every other aircraft on every frame
    // it drew. The network checks judge one client's frames against another's
    // updates - one that heard everything, straight from the server.
    TimedFile track_out;
    if (!track_file.empty()) {
        track_out.open(track_file, std::ios::trunc);
        if (connect_slow_write_after_s >= 0.0) {
            track_out.slow_once(connect_slow_write_after_s, connect_slow_write_ms);
        }
        track_out.precision(4);
        track_out.setf(std::ios::fixed);
        if (predicting) {
            predicting->track_to(track_out);
        }
    }
    // **The server's stations as told, slot by slot**, each with when it
    // took over: the runways told after it are laid on it when they are for
    // it. Its copilot is told where **the one nearest its aircraft** wets the
    // runways (frontend::wet_runways_nearest), judged as it looks - not the
    // last one told. A slot told still air is emptied; a METAR that cannot
    // be read leaves its slot as it was, as the air before it is kept.
    struct ToldAir {
        glideslope::world::WeatherReport air;
        double changed_at_s = 0.0;
    };
    std::map<std::uint8_t, ToldAir> told_airs;
    const auto say_heard = [&](const std::string& line) {
        std::fprintf(stderr, "client %s: %s\n", me.c_str(), line.c_str());
        if (heard_out) {
            heard_out << "client " << me << ": " << line << '\n';
            heard_out.flush();
        }
    };
    // **Every aircraft's condition, as last heard**, so that a change -
    // a wreck, or a wreck flying again - is said once, when it is heard.
    std::map<std::uint8_t, glideslope::net::Condition> heard_as;
    // **What each aircraft is**, by its number, as the server's `AIRCRAFT`
    // messages said: the catalogue's id, for a hand-over's copilot.
    std::map<std::uint8_t, std::string> ids_heard;
    // **What the server says the session is** (REQUIREMENTS.md 6.3): the
    // ground it collides on - another than this client's is refused, and it
    // leaves - the session, the lobby and the weather it flies.
    glideslope::net::Told told;
    bool told_same_ground = false;
    bool refused_ground = false;
    // **A test flag's work**: send the initiation once more, now that the
    // session is up. A network that duplicates a datagram does this by
    // itself, and a server that answered it with a fresh session would leave
    // this client sealing under keys the server had thrown away - so if the
    // pings below stop being answered, that is what happened.
    if (initiation_again) {
        session.send_the_initiation_again();
    }
    session.keep_in_order();
    // **What arrived and is still to be dealt with**, one a pass, in the
    // order it came: a datagram of what must arrive can deliver several.
    std::deque<glideslope::net::ClientSession::Arrived> waiting;
    const auto began = std::chrono::steady_clock::now();
    if (predicting) {
        predicting->began_at(began);
        // At its first stay, the session's own initiation; at a stay in a
        // session joined again (net::Rejoin), that one's.
        if (initiation_heard) {
            predicting->initiation_heard_before(
                std::chrono::duration<double>(began - *initiation_heard).count());
        }
    }
    // The server's knocks answered in this stay (the session answers them).
    const int answered_before = session.answered();
    int answered = 0;
    int heard = 0;
    // The simulation's step in the first and the last update heard: a test
    // counts the twenty-fifths of a second between them and expects an update
    // for each.
    long long first_step = -1;
    long long last_step = -1;
    std::size_t aircraft_last = 0;
    // **What this client flies, if it was told to.** Full left aileron and a
    // little up elevator: a thing no AI pilot on a flight plan would ever do,
    // so an aircraft that rolls over is one being flown from here and could
    // not be anything else.
    glideslope::sim::Controls stick;
    stick.throttle = 1.0;
    stick.aileron = -1.0;
    stick.elevator = 0.2;
    // Her gear where the test says (`--gear`, which a client that flies
    // states).
    stick.gear = connect_gear.value_or(0.0);
    glideslope::net::InputSender& sending = streams.sending;
    std::uint32_t& sequence = streams.sequence;
    // The input count when this stay began: `until_applied` waits for the
    // server to apply one sent since - flown from here, now, and not by what
    // it was sent before.
    const std::uint32_t sequence_at_start = sequence;
    double sent_inputs_at_s = -1.0;
    std::uint32_t applied = 0;
    double roll_seen_deg = 0.0;
    // For `--until-rolled`: the players' aircraft seen past 90 degrees, and
    // the session's clock when the last wanted was, and now.
    std::set<int> rolled_players;
    double all_rolled_s = -1.0;
    double rolled_now_s = -1.0;
    double last_heard_s = 0.0;
    double looked_for_file_at_s = -1.0;
    bool drained = true;
    for (;;) {
        double up_s =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - began)
                .count();
        if (predicting) {
            predicting->pass(up_s);
        }
        if (until_flying_again > 0 && flown_again >= until_flying_again) {
            break;
        }
        // **Landed by the learnt landing, and at rest** (`--until-landed`).
        if (connect_learnt.until_landed && connect_learnt.landed) {
            break;
        }
        // **Its lesson handed over, or refused, it goes** (`--ask-lesson-at`).
        if (connect_lesson.asked && connect_lesson.over) {
            break;
        }
        // **Answered, it goes** (`--until-answered`).
        if (connect_learnt.until_answered && (connect_learnt.handed || connect_learnt.refused)) {
            break;
        }
        // **On other ground, it leaves**, saying goodbye below.
        if (refused_ground) {
            break;
        }
        // **Stay until the copilot's route has been flown a while**
        // (`--copilot`, `--send-route`), on the session's clock.
        if (connect_copilot.done) {
            break;
        }
        // **Stay until enough updates have been compared with the engine
        // stopped** (`--until-engine-compared`).
        if (connect_until_compared > 0 && predicting &&
            predicting->compared() >= connect_until_compared) {
            break;
        }
        if (connect_until_compared_on_law > 0 && predicting && predicting->begun_on_law() &&
            predicting->compared() >= connect_until_compared_on_law &&
            (!connect_until_law_decided || predicting->law_decided())) {
            break;
        }
        if (connect_stovl_land && predicting && predicting->stovl_done()) {
            break;
        }
        if (connect_leave_once_braked && predicting) {
            if (const auto stage = predicting->off_braked_and_applied()) {
                char line[220];
                std::snprintf(line, sizeof line,
                              "stovl: left once her selector was %s and her brakes on, and the "
                              "server had that input, her law still flying her in stage %d; "
                              "put on at %.6f KCAS",
                              connect_stovl_selector_stays ? "on" : "off", *stage,
                              predicting->stovl_off_kcas());
                say_heard(line);
                break;
            }
        }
        if (connect_leave_once_bank_held && predicting) {
            if (const auto held = predicting->bank_held_and_applied()) {
                char line[120];
                std::snprintf(line, sizeof line,
                              "stovl: left once her bank was held, %.3f degrees, and the server "
                              "had the input that centred the stick",
                              *held);
                say_heard(line);
                break;
            }
        }
        if (connect_held.done) {
            break;
        }
        if (connect_until_compared_on_ground > 0 && predicting &&
            predicting->compared_on_ground() >= connect_until_compared_on_ground) {
            break;
        }
        if (connect_until_engine_compared > 0 && predicting &&
            predicting->compared_engine_stopped() >= connect_until_engine_compared) {
            break;
        }
        // **Stay until told the ground** (`--until-told-ground`) - and, with
        // `--until-exists`, until that file has appeared too: both events.
        const bool told_and_in = told_same_ground && answered > 0;
        if (told_and_in && !connect_told_file.empty() &&
            !std::filesystem::exists(connect_told_file)) {
            std::ofstream(connect_told_file) << "told and in\n";
        }
        if (connect_until_told_ground && told_and_in && until_exists.empty()) {
            break;
        }
        // **Stay until the flood is over** (`--flood`): read and answered.
        if (connect_flood.done) {
            break;
        }
        // **Stay until its aircraft has rolled past 90 degrees**
        // (`--stall-once-rolled`, in the session it joins again): what a test
        // waits for to know it flew again, SECONDS only the most.
        if (until_rolled && std::abs(roll_seen_deg) >= 90.0) {
            break;
        }
        // **Stay until every player's has, and a while after**
        // (`--until-rolled`).
        if (all_rolled_s >= 0.0 && rolled_now_s - all_rolled_s >= connect_until_rolled_then_s) {
            break;
        }
        // **Stay until the server has applied an input sent in this stay**
        // (`--leave-once-back`, in the session it is back in): flown from
        // here again, which is what a test waits for, SECONDS only the most.
        // **And has answered one of the server's knocks there**, which is
        // what a stay counts as having been in a session: back in the old
        // one, the updates held from before are its answer's to drop now
        // (net::Rejoin), and the first update after it could already carry
        // an input applied.
        if (until_applied && applied > sequence_at_start && answered > 0) {
            break;
        }
        if (stall_once_rolled && std::abs(roll_seen_deg) >= 90.0) {
            stall_once_rolled = false;
            std::printf("stalled once rolled to %.0f degrees\n", roll_seen_deg);
            std::fflush(stdout);
            if (!stall_until_let_go(session, session_now)) {
                std::fprintf(stderr, "glideslope_cli: the server never let this client go\n");
                return 1;
            }
            std::printf("let go by the server while stalled; going on\n");
            std::fflush(stdout);
            ended = Ended::let_go;
            return 0;
        }
        // **Stay until a file appears** (`--until-exists FILE`): a test that
        // needs the server kept running while something else happens waits
        // for that thing to say it is done, with SECONDS only the most.
        if (!until_exists.empty() && up_s - looked_for_file_at_s >= 0.1) {
            looked_for_file_at_s = up_s;
            if (std::filesystem::exists(until_exists) &&
                (!connect_until_told_ground || told_and_in)) {
                break;
            }
        }
        // **When the time is up, a client that flew waits for the server to
        // have applied the last input it sent** - resending it, in case it
        // was lost - so that what it says about its inputs is what the server
        // did with all of them, not how far behind a slow machine had fallen
        // at the moment it stopped. A minute is the most it waits, and a
        // server that has said nothing for five seconds - gone, or it has
        // dropped this client - is not waited for.
        constexpr double wait_for_the_last_input_s = 60.0;
        constexpr double server_gone_quiet_s = 5.0;
        const bool finishing = up_s >= seconds;
        if (finishing) {
            session.leaving_soon();
        }
        // **Nor is a stay over before it has answered one of the server's
        // knocks** - been in the session, which is what its exit code says -
        // a minute past its time the most: a server slow enough to say
        // nothing for a whole stay of a few seconds was taken for one that
        // had never answered (2026-10-06).
        const bool been_in_it = answered > 0 || up_s >= seconds + wait_for_the_last_input_s;
        // **Waiting to send, a server thirty seconds quiet is gone** - for
        // its levers (`--stovl-at-once`) or her law (`--stovl-level`,
        // joining): it sends no input until they are said, and a
        // server that let it go and then stopped says nothing more - not even
        // the refusal its knocks would otherwise be answered with - so it
        // waited out its whole stay (900 s on CI). Thirty seconds, not the
        // five a finishing client allows: a server held up is not gone, and
        // CI's longest machine stall has been 5.2 s.
        constexpr double levers_server_gone_quiet_s = 30.0;
        if (predicting && !predicting->ready_to_send() &&
            up_s - last_heard_s >= levers_server_gone_quiet_s) {
            say_heard("the server said nothing for 30 s while this client waited to send "
                      "(for its levers or her law): gone");
            std::fprintf(stderr, "glideslope_cli: the server went quiet while this client "
                                 "waited to send\n");
            ended = Ended::dropped;
            return 1;
        }
        if (finishing && been_in_it &&
            (!fly || applied >= sequence || up_s >= seconds + wait_for_the_last_input_s ||
             up_s - last_heard_s >= server_gone_quiet_s)) {
            break;
        }
        // **A test's stall** (`--stopped-once`): nothing run, as when a
        // machine stops it, and not counted as its own; on a pass with a
        // word still waiting, the order that is hard to get right.
        if (connect_stopped_once_at_s >= 0.0 && predicting && !drained &&
            predicting->session_now(up_s).value_or(-1.0) >= connect_stopped_once_at_s) {
            connect_stopped_once_at_s = -1.0;
            std::this_thread::sleep_for(
                std::chrono::duration<double, std::milli>(connect_stopped_once_ms));
            continue;
        }
        if (fly && (!predicting || predicting->ready_to_send()) &&
            up_s - sent_inputs_at_s >= inputs_every_s) {
            sent_inputs_at_s = up_s;
            if (!finishing) {
                // **Flown on the input before up to now, before the next is
                // made.** The server flies an input until the next arrives,
                // so whatever time has passed since this client last flew -
                // a pass, or seconds the machine did not run it - the server
                // flies on the last input it was sent. Flown after it, on
                // the new one (as `advance` below would), the steps of a
                // 3.5 s stall were flown on the input made after it: 0.58 m
                // at worst through one, 0.49 m flown this way (Linux
                // release, the scripted pilot's inputs a thirtieth of a
                // second apart, 2026-10-22).
                // Before its first input, the input before is none: the
                // server holds her on its own levers (`--stovl-at-once`,
                // which has them), and so is she flown here.
                if (predicting) {
                    predicting->advance(up_s, sequence,
                                        sequence == 0 ? predicting->held_or(stick) : stick);
                }
                // **A test's stall between flying and sending**
                // (`--stopped-sending`).
                if (connect_stopped_sending_at_s >= 0.0 && predicting &&
                    predicting->session_now(up_s).value_or(-1.0) >=
                        connect_stopped_sending_at_s) {
                    connect_stopped_sending_at_s = -1.0;
                    std::this_thread::sleep_for(
                        std::chrono::duration<double, std::milli>(connect_stopped_sending_ms));
                }
                ++sequence;
                // **Into the sea** (`--dive-after`): full forward stick and
                // full power, for a test that needs its own aircraft wrecked.
                if (dive_after_s >= 0.0 && up_s >= dive_after_s) {
                    stick.elevator = -1.0;
                    stick.aileron = 0.0;
                    stick.throttle = 1.0;
                }
                // **Her flap lever moved** (`--flap-lever-at`), from then on.
                const auto flap_lever = [&](glideslope::sim::Controls c) {
                    if (connect_flap_lever_at_s >= 0.0 && up_s >= connect_flap_lever_at_s) {
                        c.flaps = connect_flap_lever;
                        if (lever_sequence == 0) {
                            lever_sequence = sequence;
                        }
                    }
                    return c;
                };
                if (predicting) {
                    // What it sends is what it flies: rounded as the wire
                    // rounds it, as TRANSPORT.md asks, so that the two agree.
                    stick = glideslope::sim::Controls::from_list(glideslope::net::as_sent(
                        flap_lever(connect_stovl_land  ? predicting->stovl_pilot(sequence)
                                   : connect_from_held ? predicting->held_pilot(sequence)
                                                       : Predicting::pilot(sequence))
                            .as_list()));
                }
                // **Stamped as it leaves** (sim::Prediction::sent): the step
                // this client's flying has got to now, not the step the
                // input will be flown from, which a pass slow to get here
                // left behind - and that step named on the wire.
                std::uint32_t step = glideslope::net::step_not_said;
                if (predicting) {
                    step = predicting->sending(
                        sequence,
                        std::chrono::duration<double>(std::chrono::steady_clock::now() - began)
                            .count());
                }
                sending.add(sequence, glideslope::net::as_sent(stick.as_list()), step);
            }
            const std::vector<std::uint8_t> packet = sending.packet();
            session.send_inputs(std::span<const std::uint8_t>(packet.data(), packet.size()));
        }

        // **Asking for its own aircraft to be handed to the AI, and back**
        // (`--hand-over-at`, `--take-back-at`), once each, when the time comes
        // and it knows which aircraft is its own.
        if (!lever_applied_s && lever_sequence != 0 && applied >= lever_sequence) {
            lever_applied_s = newest_state_s;
        }
        // What the two count by: this machine's clock, or the session's since
        // her lever was the server's (`--swaps-since-lever`).
        const double swaps_s = !connect_swaps_since_lever ? up_s
                               : lever_applied_s && newest_state_s
                                   ? *newest_state_s - *lever_applied_s
                                   : -1.0;
        const auto ask = [&](glideslope::net::Controller to) {
            glideslope::net::ControllerSwap swap;
            swap.aircraft = mine;
            swap.to = to;
            const std::vector<std::uint8_t> body = glideslope::net::write(swap);
            (void)session.send_message(std::span<const std::uint8_t>(body.data(), body.size()));
        };
        // **The copilot that plans it handed over** (`--hand-over-model`),
        // made once the server has said which aircraft is its own and what
        // it is - or refused, saying why, and the hand-over made as with
        // none. The hand-over waits for that.
        ConnectCopilot& hc = connect_copilot;
        const bool hand_over_model = hc.hand_over && !hc.hand_over->provider.empty();
        if (hand_over_model && !hc.hand_over_tried && mine != glideslope::net::no_aircraft) {
            if (const auto id = ids_heard.find(mine); id != ids_heard.end()) {
                hc.hand_over_tried = true;
                glideslope::frontend::PlayersCopilotOptions o =
                    hc.options ? *hc.options : glideslope::frontend::PlayersCopilotOptions{};
                o.aircraft = id->second;
                o.provider = hc.hand_over->provider;
                o.model = hc.hand_over->model;
                // **The hand-over's words**, the data's - the installed data
                // beside the program, as the catalogue is read here, not
                // `--data`. Not had, that is said for what it is, not as a
                // key refused.
                try {
                    o.task = glideslope::frontend::hand_over_task(
                        glideslope::platform::data_directory());
                } catch (const std::exception& e) {
                    hc.hand_over_refused = "its words cannot be read";
                    say_heard(std::string("the hand-over's words cannot be read: ") + e.what());
                }
                if (hc.hand_over_refused.empty()) {
                    try {
                        hc.seat = std::make_unique<glideslope::frontend::PlayersCopilot>(
                            glideslope::platform::data_directory(), o);
                        hc.asked = true; // asked as it is handed over, not before
                    } catch (const std::exception& e) {
                        hc.hand_over_refused = o.provider + " was refused";
                        say_heard("the hand-over's model, " + o.provider + ", is refused: " +
                                  e.what());
                    }
                }
            }
        }
        if (mine != glideslope::net::no_aircraft) {
            // **When its aircraft was given**: at joining, or later, where
            // the server made it wait its turn on final with none
            // (`--players-on-final`) - which the learnt landing's time is
            // counted from, as a person counts from when she has her
            // aircraft.
            if (connect_learnt.given_up_s < 0.0) {
                connect_learnt.given_up_s = up_s;
                if (up_s > 1.0) {
                    say_heard("given its aircraft, " + std::to_string(mine) + ", " +
                              std::to_string(static_cast<int>(up_s)) + " s after joining");
                }
            }
            if (hand_over_at_s >= 0.0 && swaps_s >= hand_over_at_s && !asked_to_hand_over &&
                (!connect_hand_over_when_slowing || (predicting && predicting->stovl_slowing_below(120.0))) &&
                (!hand_over_model || hc.hand_over_tried)) {
                asked_to_hand_over = true;
                ask(glideslope::net::Controller::ai);
                if (predicting && connect_selector_off_once_handed_over) {
                    predicting->selector_off();
                }
                if (hc.seat && hand_over_model) {
                    hc.seat->handed_over();
                    say_heard("handed over, planned by " + hc.seat->provider());
                } else if (hc.hand_over) {
                    say_heard("handed over, planned by no model" +
                              (hc.hand_over_refused.empty()
                                   ? std::string()
                                   : " (" + hc.hand_over_refused + ")") +
                              ": the AI holds its course");
                }
            }
            if (connect_learnt.at_s >= 0.0 && connect_learnt.given_session_s >= 0.0 &&
                newest_state_s &&
                *newest_state_s - connect_learnt.given_session_s >= connect_learnt.at_s &&
                !connect_learnt.asked) {
                connect_learnt.asked = true;
                ask(glideslope::net::Controller::learnt_landing);
                say_heard("asked for the learnt landing");
            }
            if (connect_lesson.at_s >= 0.0 && up_s >= connect_lesson.at_s &&
                !connect_lesson.asked) {
                connect_lesson.asked = true;
                glideslope::net::AskLesson lesson;
                lesson.aircraft = mine;
                lesson.lesson = connect_lesson.id;
                const std::vector<std::uint8_t> body = glideslope::net::write(lesson);
                for (std::size_t n = 0; n < connect_lesson.times; ++n) {
                    (void)session.send_message(
                        std::span<const std::uint8_t>(body.data(), body.size()));
                }
                say_heard("asked for lesson " + connect_lesson.id);
            }
            const auto hovered = [&](double from_s) {
                return !connect_when_hovering ||
                       (from_s >= 0.0 && hover_clock_s - from_s >= 3.0);
            };
            const bool back_now = (take_back_at_s >= 0.0 && swaps_s >= take_back_at_s &&
                                   (hand_over_at_s < 0.0 || asked_to_hand_over) &&
                                   hovered(own_hovering_from_s) &&
                                   (!connect_when_converting_back || own_converting_back)) ||
                                  (hc.take_back_while_looking && hc.seat && hc.seat->looking());
            if (back_now && !asked_to_take_back) {
                asked_to_take_back = true;
                ask(glideslope::net::Controller::person);
                // Its copilot stands by now, not when an update first shows
                // the player with it.
                if (hc.seat) {
                    hc.seat->taken_back();
                    for (const std::string& line : hc.seat->said()) {
                        say_heard(line);
                    }
                }
                hc.taken_back = true;
            }
            if (take_over_at_s >= 0.0 && up_s >= take_over_at_s && !asked_to_take_over &&
                hovered(ai_hovering_from_s) && ai_to_take != glideslope::net::no_aircraft &&
                (!take_over_once_ai || ai_flies_it)) {
                asked_to_take_over = true;
                glideslope::net::ControllerSwap swap;
                swap.aircraft = ai_to_take;
                swap.to = glideslope::net::Controller::person;
                const std::vector<std::uint8_t> body = glideslope::net::write(swap);
                (void)session.send_message(std::span<const std::uint8_t>(body.data(), body.size()));
                say_heard("asked to take over aircraft " + std::to_string(ai_to_take));
            }
        }
        // **The flood** (`--flood`, ConnectFlood), once flying.
        ConnectFlood& flood = connect_flood;
        const auto knock_with = [&](std::uint64_t token) {
            const std::vector<std::uint8_t> ping =
                glideslope::net::knock(glideslope::net::Inside::ping, token);
            const std::vector<std::uint8_t> out =
                session.sealed(std::span<const std::uint8_t>(ping.data(), ping.size()));
            session.send_from_here(std::span<const std::uint8_t>(out.data(), out.size()));
        };
        if (flood.on && !flood.done && !flood.began_s && applied > 0) {
            flood.began_s = up_s;
        }
        if (flood.began_s && flood.sent < ConnectFlood::pings) {
            const int due = std::min(
                ConnectFlood::pings,
                1 + static_cast<int>((up_s - *flood.began_s) * ConnectFlood::pings_per_second));
            for (; flood.sent < due; ++flood.sent) {
                knock_with(ConnectFlood::first_token + static_cast<std::uint64_t>(flood.sent));
            }
            flood.took_s = up_s - *flood.began_s;
        }
        // The pings sent, a knock until the server has read them all.
        const bool pinged = flood.began_s && flood.sent == ConnectFlood::pings;
        if (pinged && !flood.last_answered && up_s - flood.knocked_s >= 0.25) {
            flood.knocked_s = up_s;
            knock_with(ConnectFlood::last_token);
        }
        if (flood.last_answered && !flood.answered_at_s) {
            flood.answered_at_s = up_s;
        }
        // **The requests at once, into a datagram budget full again**: a
        // second after the server has read the pings it has a second's worth
        // of datagrams, far more than the requests, so it reads all of them
        // as they come. Sent while the pings had emptied it, some were dropped
        // and read when sent again a quarter of a second later, by when two
        // more requests were due (CI's Windows, 10 taken; reproduced by
        // sending them 50 ms after the pings).
        if (flood.answered_at_s && up_s - *flood.answered_at_s >= 1.0 && !flood.asked) {
            flood.asked = true;
            for (int i = 0; i < ConnectFlood::requests; ++i) {
                glideslope::net::Watch watch;
                watch.aircraft = i % 2 == 0 ? mine : glideslope::net::no_aircraft;
                const std::vector<std::uint8_t> body = glideslope::net::write(watch);
                (void)session.send_message(std::span<const std::uint8_t>(body.data(), body.size()));
            }
        }
        if (flood.asked && session.messages_in_flight() == 0 && !flood.done) {
            flood.done = true;
            // On standard error, which a test reads whatever order its
            // pipeline is in.
            std::fprintf(stderr,
                         "flood: %d sealed pings over %.3f s, %d answered; %d requests, all "
                         "acknowledged\n",
                         ConnectFlood::pings, flood.took_s, flood.answered,
                         ConnectFlood::requests);
            std::fflush(stderr);
        }
        // Acknowledgements of what must arrive, when any are owed, and the
        // knocks of a session gone quiet - a `PING` of its own, once a
        // second, so that a server that has it answers, and one that has let
        // it go refuses, even from a client that sends nothing else.
        session.tend(session_now());

        // **Everything waiting is read before a frame is drawn**, as a real
        // client reads its socket dry each frame: reading one datagram a
        // pass, a slow client drew from updates that had arrived and sat
        // unread.
        // Its time up, a client waiting for its last input to be applied
        // makes no new ones, and a prediction keyed by input could only
        // replay nothing and fall a round trip behind: it stops predicting,
        // and measuring, there.
        if (predicting && drained && !finishing) {
            predicting->read_dry(up_s);
            predicting->put_right(up_s);
            predicting->advance(up_s, sequence, stick);
            predicting->render(up_s);
        }
        glideslope::net::ClientSession::Arrived arrived;
        if (hear_again) {
            // A test's late update (`--late-update-after-take-over`), heard
            // now as if the network had held it back.
            arrived.state = std::move(*hear_again);
            hear_again.reset();
        } else if (!waiting.empty()) {
            drained = false;
            arrived = std::move(waiting.front());
            waiting.pop_front();
        } else {
            const bool got = session.read_one(session_now());
            answered = session.answered() - answered_before;
            // **A refusal is believed only of a session gone quiet**, only
            // from the server's address, and only for `BAD_HANDSHAKE` - "no
            // session here" (net::lets_go, in the session). Not while
            // finishing: a client leaving has no use for another session
            // (`leaving_soon`).
            if (session.standing() == glideslope::net::ClientSession::Standing::joining_again) {
                std::printf("let go by the server: refused BAD_HANDSHAKE after %.1f s of "
                            "nothing\n",
                            session.quiet_when_let_go_s());
                std::fflush(stdout);
                ended = Ended::let_go;
                return 0;
            }
            // **The server's goodbye** (`LEAVING`, sealed under this
            // session, so the server's own): the operator dropped this
            // client. It does not come back.
            if (session.standing() == glideslope::net::ClientSession::Standing::dropped) {
                say_heard("the server ended this session (dropped, or taken over by a newer "
                          "session for this key); not joining again");
                std::printf("the server ended this session (dropped, or taken over by a newer "
                            "session for this key)\n");
                std::fflush(stdout);
                ended = Ended::dropped;
                return 1;
            }
            drained = !got;
            if (!got) {
                // What was asked is counted as this client's own; only
                // what the machine slept past it is not.
                constexpr std::chrono::duration<double> nap = std::chrono::milliseconds(1);
                std::this_thread::sleep_for(nap);
                if (predicting) {
                    predicting->slept(nap.count());
                }
                continue;
            }
            last_heard_s = up_s;
            for (glideslope::net::ClientSession::Arrived& a : session.take_arrived()) {
                waiting.push_back(std::move(a));
            }
            if (waiting.empty()) {
                continue;
            }
            arrived = std::move(waiting.front());
            waiting.pop_front();
        }
        // **Where everybody is.** Nothing is done with it here beyond
        // counting and printing it: this is the command-line tool, and it has
        // no sky to draw them in.
        if (arrived.what == glideslope::net::ClientSession::Arrived::What::state) {
            const glideslope::net::StatePacket* const state = &arrived.state;
            ++heard;
            // **An update the network held back past a newer one** says
            // what was so then: an aircraft since given up is not taken over
            // again by it, nor is its motion taken for this one's own. One
            // from before its own aircraft's number changed is dropped; any
            // other still tells where the others were (2026-09-26: through
            // 200 ms of jitter, "took over aircraft 4, then 1, then 4").
            const bool newest_state = !newest_state_s || state->simulation_time_s > *newest_state_s;
            if (!newest_state && state->your_aircraft != mine) {
                continue;
            }
            if (newest_state) {
                newest_state_s = state->simulation_time_s;
            }
            // **For a test: an update from before each take-over, heard
            // again just after it**, as the network reorders them - built,
            // not waited for. The last update to name the aircraft given up
            // is kept for it.
            if (late_update_after_take_over && newest_state) {
                if (state->your_aircraft == mine) {
                    before_take_over = *state;
                } else if (mine != glideslope::net::no_aircraft &&
                           state->your_aircraft != glideslope::net::no_aircraft &&
                           before_take_over) {
                    hear_again = before_take_over;
                    say_heard("an update from before the take-over is heard again after it");
                }
            }
            // **Its own aircraft's number changed**: another taken over -
            // noticed before the update is used, which would otherwise put the
            // aircraft left behind right by the one taken over's motion.
            if (newest_state && mine != glideslope::net::no_aircraft &&
                state->your_aircraft != mine &&
                state->your_aircraft != glideslope::net::no_aircraft) {
                say_heard("took over aircraft " + std::to_string(state->your_aircraft));
                if (predicting) {
                    predicting->taken_over(state->your_aircraft, sequence);
                }
            }
            if (predicting && !finishing) {
                predicting->heard(*state, up_s);
            }
            if (track_out) {
                for (const glideslope::net::AircraftState& a : state->aircraft) {
                    track_out << "heard " << state->simulation_time_s << ' '
                              << static_cast<unsigned>(a.index) << ' ' << a.x_m << ' '
                              << a.y_m << ' ' << a.z_m << '\n';
                }
                // The watched aircraft's controls, as this update gave them.
                if (state->watched) {
                    const glideslope::net::Watched& w = *state->watched;
                    track_out << "watched " << state->simulation_time_s << ' '
                              << static_cast<unsigned>(w.aircraft) << ' ' << w.aileron << ' '
                              << w.elevator << ' ' << w.rudder << ' ' << w.throttle << ' '
                              << w.flaps << ' ' << (w.speedbrake ? *w.speedbrake : -1.0)
                              << '\n';
                }
            }
            // **Riding along** (`--watch-ai`): once it knows the aircraft,
            // it asks to watch the lowest-numbered one an AI flies.
            if (watch_ai && !asked_to_watch && state->your_aircraft != glideslope::net::no_aircraft) {
                for (const glideslope::net::AircraftState& a : state->aircraft) {
                    if (a.index != state->your_aircraft &&
                        a.controller == glideslope::net::Controller::ai) {
                        glideslope::net::Watch watch;
                        watch.aircraft = a.index;
                        const std::vector<std::uint8_t> body = glideslope::net::write(watch);
                        (void)session.send_message(std::span<const std::uint8_t>(body.data(), body.size()));
                        asked_to_watch = true;
                        say_heard("watching aircraft " + std::to_string(a.index));
                        break;
                    }
                }
            }
            // **Its own levers** (`--stovl-at-once`), asked by riding along in
            // its own aircraft once it knows which it is, and riding in
            // nothing again once said - as the windowed client joins.
            if (predicting) {
                std::optional<std::uint8_t> watch_for;
                std::uint16_t asking = 0;
                // Asked again once a second until they are said: a request
                // past the server's rate is acknowledged and ignored
                // (net/budget.hpp), so its arriving is not its answer.
                if (const auto wanted = predicting->levers_wanted(state->your_aircraft);
                    wanted && (!asked_own_levers || up_s - asked_own_levers_at_s >= 1.0)) {
                    if (!asked_own_levers && connect_spend_requests_first) {
                        for (int spent = 0;
                             spent < static_cast<int>(glideslope::net::session_requests_per_second);
                             ++spent) {
                            glideslope::net::Watch nothing;
                            nothing.aircraft = glideslope::net::no_aircraft;
                            const std::vector<std::uint8_t> body = glideslope::net::write(nothing);
                            (void)session.send_message(
                                std::span<const std::uint8_t>(body.data(), body.size()));
                        }
                    }
                    watch_for = *wanted;
                    asked_own_levers = true;
                    asked_own_levers_at_s = up_s;
                    asking = predicting->levers_asked_at(up_s);
                    // Asked again as a prediction begins again (`ask_levers_again`):
                    // riding in nothing once more once they are said.
                    rides_in_nothing = false;
                } else if (asked_own_levers && !rides_in_nothing &&
                           predicting->levers_known() && !predicting->levers_still_watched()) {
                    watch_for = glideslope::net::no_aircraft;
                    rides_in_nothing = true;
                }
                if (watch_for) {
                    glideslope::net::Watch watch;
                    watch.aircraft = *watch_for;
                    watch.asking = asking;
                    const std::vector<std::uint8_t> body = glideslope::net::write(watch);
                    (void)session.send_message(std::span<const std::uint8_t>(body.data(), body.size()));
                }
            }
            if (newest_state) {
                applied = state->last_input_applied;
                mine = state->your_aircraft;
                if (mine != glideslope::net::no_aircraft && connect_learnt.given_session_s < 0.0) {
                    connect_learnt.given_session_s = state->simulation_time_s;
                }
            }
            // **Its copilot, asked here and answered as a route sent** - or a
            // route read from a file, sent as it is.
            ConnectCopilot& cc = connect_copilot;
            if (newest_state && mine != glideslope::net::no_aircraft &&
                (cc.seat || !cc.route_file.empty())) {
                const double now_s = state->simulation_time_s;
                const auto send_route = [&](glideslope::net::CopilotRoute route) {
                    route.aircraft = mine;
                    const std::vector<std::uint8_t> body = glideslope::net::write(route);
                    (void)session.send_message(std::span<const std::uint8_t>(body.data(), body.size()));
                    cc.sent_at_s = now_s;
                    say_heard("sent its copilot's route of " + std::to_string(route.waypoints.size()) +
                              " at " + std::to_string(std::llround(now_s)) + " s");
                };
                for (const glideslope::net::AircraftState& a : state->aircraft) {
                    if (a.index != mine || now_s < cc.at_s) {
                        continue;
                    }
                    if (!cc.route_file.empty() && !cc.route_sent &&
                        (!cc.route_when_wrecked ||
                         a.condition == glideslope::net::Condition::wrecked)) {
                        glideslope::net::CopilotRoute route = glideslope::frontend::route_from_file(cc.route_file);
                        std::uint8_t to = mine;
                        if (cc.route_for_another) {
                            // Another player's: an AI's is refused anyway,
                            // as no player's.
                            for (const glideslope::net::AircraftState& other : state->aircraft) {
                                if (other.index != mine &&
                                    other.controller == glideslope::net::Controller::person) {
                                    to = other.index;
                                    break;
                                }
                            }
                        }
                        if (to != mine || !cc.route_for_another) {
                            cc.route_sent = true;
                            route.aircraft = to;
                            const std::vector<std::uint8_t> body = glideslope::net::write(route);
                            (void)session.send_message(
                                std::span<const std::uint8_t>(body.data(), body.size()));
                            cc.sent_at_s = now_s;
                            say_heard("sent its copilot's route of " +
                                      std::to_string(route.waypoints.size()) + " for aircraft " +
                                      std::to_string(to) + " at " +
                                      std::to_string(std::llround(now_s)) + " s");
                        }
                    }
                    if (cc.seat) {
                        if (!cc.asked) {
                            cc.asked = true;
                            cc.seat->ask();
                        }
                        std::vector<const glideslope::world::WeatherReport*> flown;
                        for (const auto& [slot, told_air] : told_airs) {
                            flown.push_back(&told_air.air);
                        }
                        const glideslope::world::Geodetic at =
                            glideslope::world::to_geodetic({a.x_m, a.y_m, a.z_m});
                        const glideslope::frontend::StationWet nearest =
                            glideslope::frontend::wet_runways_nearest(flown, at.latitude_deg,
                                                                      at.longitude_deg);
                        // What it is told, said each time it changes.
                        if (!nearest.station.empty()) {
                            const std::string told_by =
                                glideslope::frontend::told_by_nearest(nearest);
                            if (told_by != cc.told_by) {
                                cc.told_by = told_by;
                                say_heard("its copilot " + told_by);
                            }
                        }
                        const auto route = cc.seat->look(
                            now_s, a, nearest.wet,
                            predicting ? predicting->weight_lbs() : std::nullopt);
                        for (const std::string& line : cc.seat->said()) {
                            say_heard(line);
                        }
                        if (route) {
                            send_route(*route);
                        }
                    }
                    // **At rest under its route** (`--copilot-until-at-rest`):
                    // the AI's - flying the route, or the landing at its end
                    // the server hands her to at its gate - after a route was
                    // sent, unwrecked, and still.
                    if (cc.until_at_rest && cc.sent_at_s && !cc.done) {
                        if ((a.controller == glideslope::net::Controller::ai ||
                             a.controller == glideslope::net::Controller::learnt_landing) &&
                            a.condition != glideslope::net::Condition::wrecked &&
                            std::hypot(a.vx_mps, a.vy_mps, a.vz_mps) < 0.1F) {
                            if (cc.rest_from_s < 0.0) {
                                cc.rest_from_s = now_s;
                            }
                            if (now_s - cc.rest_from_s >= 2.0) {
                                say_heard("aircraft " + std::to_string(mine) +
                                          " is at rest under its copilot's route, " +
                                          std::to_string(std::llround(now_s)) + " s in");
                                cc.done = true;
                            }
                        } else {
                            cc.rest_from_s = -1.0;
                        }
                    }
                }
                const bool all_answered = !cc.seat || cc.seat->answers() >= cc.answers;
                if (all_answered && cc.sent_at_s && now_s - *cc.sent_at_s >= cc.stay_s) {
                    cc.done = true;
                }
            }
            // **Taken back**: from when an update first shows its player with
            // it, `--copilot-stay` seconds of the session's clock, then it
            // leaves - what a test of a take-back waits for.
            if (newest_state && cc.hand_over && cc.taken_back && mine != glideslope::net::no_aircraft) {
                const double now_s = state->simulation_time_s;
                for (const glideslope::net::AircraftState& a : state->aircraft) {
                    if (a.index != mine || a.controller != glideslope::net::Controller::person) {
                        continue;
                    }
                    if (!cc.back_since_s) {
                        cc.back_since_s = now_s;
                    } else if (now_s - *cc.back_since_s >= cc.stay_s) {
                        say_heard("flown by its pilot again for " +
                                  std::to_string(std::llround(now_s - *cc.back_since_s)) + " s");
                        cc.done = true;
                    }
                }
            }
            // **Handed over with no model to plan it** - none chosen, or one
            // refused: the AI holds what the aircraft was doing. How it was
            // flying when the update first showed the AI with it, and how it
            // is `--copilot-stay` seconds of the session's clock later, said;
            // then it leaves.
            if (newest_state && cc.hand_over && !cc.seat && !cc.taken_back && asked_to_hand_over &&
                mine != glideslope::net::no_aircraft) {
                const double now_s = state->simulation_time_s;
                for (const glideslope::net::AircraftState& a : state->aircraft) {
                    if (a.index != mine || a.controller != glideslope::net::Controller::ai) {
                        continue;
                    }
                    const double height_ft =
                        glideslope::world::to_geodetic({a.x_m, a.y_m, a.z_m}).height_m *
                        3.280839895013123;
                    const double heading_deg = static_cast<double>(a.heading_deg);
                    if (!cc.held_since_s) {
                        cc.held_since_s = now_s;
                        cc.held_heading_deg = heading_deg;
                        cc.held_height_ft = height_ft;
                    } else if (now_s - *cc.held_since_s >= cc.stay_s) {
                        char line[200];
                        std::snprintf(line, sizeof line,
                                      "held by the AI for %.0f s: heading %.1f to %.1f, "
                                      "height %.0f to %.0f ft",
                                      now_s - *cc.held_since_s, cc.held_heading_deg, heading_deg,
                                      cc.held_height_ft, height_ft);
                        say_heard(line);
                        cc.done = true;
                    }
                }
            }
            // **At rest under the learnt landing** (`--until-landed`): its
            // own, handed to it, flown by the AI and still.
            // At rest is under 0.1 m/s - a third of the 1 ft/s the
            // approach autopilot calls stopped - for two seconds on the
            // session's clock, so the server has said its landing before
            // this client goes and takes the aircraft with it.
            if (connect_learnt.handed && !connect_learnt.landed) {
                for (const glideslope::net::AircraftState& a : state->aircraft) {
                    if (a.index != mine) {
                        continue;
                    }
                    if (a.controller == glideslope::net::Controller::ai &&
                        a.condition == glideslope::net::Condition::flying &&
                        std::hypot(a.vx_mps, a.vy_mps, a.vz_mps) < 0.1F) {
                        if (connect_learnt.rest_from_s < 0.0) {
                            connect_learnt.rest_from_s = state->simulation_time_s;
                        }
                        if (state->simulation_time_s - connect_learnt.rest_from_s >= 2.0) {
                            connect_learnt.landed = true;
                            say_heard("aircraft " + std::to_string(mine) +
                                      " is at rest, landed by the learnt landing");
                        }
                    } else {
                        connect_learnt.rest_from_s = -1.0;
                    }
                }
            }
            // The AI aircraft it would take over: the one it watches, or else
            // the first the AI flies - or the one it is told, whoever's.
            if (take_over_aircraft >= 0) {
                ai_to_take = static_cast<std::uint8_t>(take_over_aircraft);
                for (const glideslope::net::AircraftState& a : state->aircraft) {
                    if (a.index == ai_to_take) {
                        ai_flies_it = a.controller == glideslope::net::Controller::ai;
                    }
                }
            } else if (ai_to_take == glideslope::net::no_aircraft) {
                for (const glideslope::net::AircraftState& a : state->aircraft) {
                    if (a.index != mine && a.controller == glideslope::net::Controller::ai) {
                        ai_to_take = a.index;
                        break;
                    }
                }
            }
            // `--when-hovering`: the aircraft it would take, and its own,
            // flying under 0.5 m/s over the ground since when.
            hover_clock_s = state->simulation_time_s;
            const auto hovering_since = [&](std::uint8_t index, double& from_s) {
                bool hovering = false;
                for (const glideslope::net::AircraftState& a : state->aircraft) {
                    hovering = hovering || (a.index == index &&
                                            a.condition == glideslope::net::Condition::flying &&
                                            std::hypot(a.vx_mps, a.vy_mps, a.vz_mps) < 0.5F);
                }
                if (!hovering) {
                    from_s = -1.0;
                } else if (from_s < 0.0) {
                    from_s = state->simulation_time_s;
                }
            };
            if (ai_to_take != glideslope::net::no_aircraft) {
                hovering_since(ai_to_take, ai_hovering_from_s);
            }
            if (mine != glideslope::net::no_aircraft) {
                hovering_since(mine, own_hovering_from_s);
            }
            if (connect_when_converting_back && asked_to_hand_over &&
                mine != glideslope::net::no_aircraft) {
                for (const glideslope::net::AircraftState& a : state->aircraft) {
                    if (a.index != mine) {
                        continue;
                    }
                    const double mps = std::hypot(static_cast<double>(a.vx_mps),
                                                  static_cast<double>(a.vy_mps),
                                                  static_cast<double>(a.vz_mps));
                    own_least_mps = own_least_mps < 0.0 ? mps : std::min(own_least_mps, mps);
                    own_converting_back =
                        a.controller == glideslope::net::Controller::ai && state->yours &&
                        glideslope::net::stovl_height_asked(*state->yours) &&
                        mps >= own_least_mps + 10.0;
                }
            }
            last_step = std::llround(state->simulation_time_s *
                                     static_cast<double>(glideslope::sim::steps_per_second));
            if (first_step < 0) {
                first_step = last_step;
            }
            // **Its own aircraft**, which the server names in every update
            // because a client cannot reconcile without knowing which line is
            // its own.
            // **Told of a collision**: said on standard error, with this
            // client's name, so that a test running several clients at once
            // can read what each one heard (standard output goes on down a
            // pipe to the next program).
            for (const glideslope::net::AircraftState& a : state->aircraft) {
                const auto was = heard_as.find(a.index);
                if (was == heard_as.end() || was->second != a.condition) {
                    // A wreck flown again first, whatever it flies again
                    // with - an engine stopped among it.
                    if (a.condition == glideslope::net::Condition::wrecked) {
                        say_heard("aircraft " + std::to_string(a.index) + " is a wreck");
                        if (!connect_wreck_file.empty() &&
                            !std::filesystem::exists(connect_wreck_file)) {
                            std::ofstream(connect_wreck_file)
                                << "aircraft " << static_cast<unsigned>(a.index)
                                << " is a wreck\n";
                        }
                    } else if (was != heard_as.end() &&
                               was->second == glideslope::net::Condition::wrecked) {
                        say_heard("aircraft " + std::to_string(a.index) + " flies again");
                        ++flown_again;
                    }
                    if (a.condition == glideslope::net::Condition::engine_stopped) {
                        say_heard("aircraft " + std::to_string(a.index) + "'s engine has stopped");
                    }
                    heard_as[a.index] = a.condition;
                }
            }
            if (connect_until_rolled > 0) {
                for (const glideslope::net::AircraftState& a : state->aircraft) {
                    if (a.controller == glideslope::net::Controller::person &&
                        std::abs(static_cast<double>(a.roll_deg)) >= 90.0) {
                        rolled_players.insert(static_cast<int>(a.index));
                    }
                }
                rolled_now_s = std::max(rolled_now_s, state->simulation_time_s);
                if (all_rolled_s < 0.0 &&
                    rolled_players.size() >= static_cast<std::size_t>(connect_until_rolled) &&
                    rolled_players.contains(static_cast<int>(state->your_aircraft))) {
                    all_rolled_s = rolled_now_s;
                }
            }
            for (const glideslope::net::AircraftState& a : state->aircraft) {
                if (a.index == state->your_aircraft) {
                    if (std::abs(static_cast<double>(a.roll_deg)) >
                        std::abs(roll_seen_deg)) {
                        roll_seen_deg = static_cast<double>(a.roll_deg);
                    }
                    if (connect_held.for_s > 0.0 && newest_state) {
                        const double m =
                            glideslope::world::to_geodetic({a.x_m, a.y_m, a.z_m}).height_m;
                        const auto pitch = static_cast<double>(a.pitch_deg);
                        if (connect_held.from_s < 0.0) {
                            connect_held.from_s = state->simulation_time_s;
                            connect_held.first_m = connect_held.lowest_m =
                                connect_held.highest_m = m;
                            connect_held.lowest_pitch_deg = connect_held.highest_pitch_deg =
                                pitch;
                        }
                        connect_held.to_s = state->simulation_time_s;
                        connect_held.lowest_m = std::min(connect_held.lowest_m, m);
                        connect_held.highest_m = std::max(connect_held.highest_m, m);
                        connect_held.lowest_pitch_deg =
                            std::min(connect_held.lowest_pitch_deg, pitch);
                        connect_held.highest_pitch_deg =
                            std::max(connect_held.highest_pitch_deg, pitch);
                        connect_held.most_bank_deg =
                            std::max(connect_held.most_bank_deg,
                                     std::abs(static_cast<double>(a.roll_deg)));
                        connect_held.done =
                            connect_held.to_s - connect_held.from_s >= connect_held.for_s;
                    }
                }
            }
            if (heard == 1 || state->aircraft.size() != aircraft_last) {
                aircraft_last = state->aircraft.size();
                std::printf("state: %zu aircraft at %.3f s, mine is %d\n",
                            state->aircraft.size(), state->simulation_time_s,
                            state->your_aircraft == glideslope::net::no_aircraft
                                ? -1
                                : static_cast<int>(state->your_aircraft));
                for (const glideslope::net::AircraftState& a : state->aircraft) {
                    const glideslope::world::Geodetic g =
                        glideslope::world::to_geodetic({a.x_m, a.y_m, a.z_m});
                    std::printf("  %u at %.5f, %.5f  %.0f m  heading %.0f\n",
                                static_cast<unsigned>(a.index), g.latitude_deg,
                                g.longitude_deg, g.height_m,
                                static_cast<double>(a.heading_deg));
                }
                std::fflush(stdout);
            }
            continue;
        }
        if (arrived.what == glideslope::net::ClientSession::Arrived::What::message) {
            {
                const std::vector<std::uint8_t>& message = arrived.message;
                switch (told.hear(std::span<const std::uint8_t>(message.data(), message.size()))) {
                case glideslope::net::Told::Heard::dataset: {
                    const glideslope::net::TerrainDataset ours =
                        glideslope::frontend::collision_dataset(connect_air.data);
                    const std::string theirs = glideslope::frontend::describe(*told.dataset());
                    if (glideslope::frontend::same_ground(*told.dataset(), ours)) {
                        say_heard("told the collision ground: " + theirs + ", this client's too");
                        told_same_ground = true;
                    } else {
                        // **Refused, not fetched**: the ground is the data
                        // this build carries and the tiles it names, and a
                        // client on other ground is another build or other
                        // data (REQUIREMENTS.md 6.3).
                        say_heard("refused the server's collision ground: it collides on " +
                                  theirs + ", and this client's is " +
                                  glideslope::frontend::describe(ours));
                        refused_ground = true;
                    }
                    break;
                }
                case glideslope::net::Told::Heard::session:
                    say_heard("told the session: " + told.session()->name + ", " +
                              std::to_string(told.session()->id) + ", begun at " +
                              std::to_string(told.session()->began_unix_ms) + " ms, " +
                              std::to_string(told.session()->simulation_time_s) +
                              " s on its clock");
                    break;
                case glideslope::net::Told::Heard::lobby: {
                    std::string line = "told the lobby: " +
                                       std::to_string(told.lobby()->players_allowed) +
                                       " players allowed";
                    for (const glideslope::net::Lobby::Slot& sl : told.lobby()->slots) {
                        line += ", slot " + std::to_string(sl.index) +
                                (sl.controller == glideslope::net::Controller::nobody
                                     ? " open"
                                     : sl.controller == glideslope::net::Controller::person
                                           ? " a person's"
                                           : " the AI's");
                    }
                    say_heard(line);
                    break;
                }
                case glideslope::net::Told::Heard::weather: {
                    const glideslope::net::Weather& w = *told.weather();
                    char when[96];
                    std::snprintf(when, sizeof(when), " (weather %d, from %.3f s over %.0f s%s)",
                                  told.weathers(), w.changed_at_s, w.blend_s,
                                  told.aloft() ? ", with the forecast above it" : "");
                    // The station's slot, where it is not the first.
                    const std::string slot =
                        w.station == 0 ? "" : " (station " + std::to_string(w.station) + ")";
                    say_heard("told the weather" + slot + ": " +
                              (w.metar.empty() ? "still air" : w.metar) + when);
                    try {
                        glideslope::world::WeatherReport heard_air;
                        if (!w.metar.empty()) {
                            heard_air.surface.metar =
                                glideslope::world::parse_metar(w.metar);
                        }
                        heard_air.surface.latitude_deg = w.latitude_deg;
                        heard_air.surface.longitude_deg = w.longitude_deg;
                        if (w.metar.empty()) {
                            told_airs.erase(w.station);
                        } else {
                            told_airs[w.station] = {std::move(heard_air), w.changed_at_s};
                        }
                    } catch (const glideslope::world::MetarError&) {
                    }
                    std::string why;
                    if (predicting && !connect_air.own_air &&
                        !predicting->weather(w, told.aloft(), why)) {
                        say_heard("refused the server's weather, and flies the last: " + why);
                    }
                    break;
                }
                case glideslope::net::Told::Heard::runway_conditions: {
                    const glideslope::net::RunwayConditions& rc = *told.runway_conditions();
                    const std::string wet =
                        rc.wet_until_s ? std::to_string(*rc.wet_until_s) + " s" : "none";
                    char said[200];
                    std::snprintf(said, sizeof(said),
                                  "told the runways: %zu contaminated, %zu blended from, wet "
                                  "until %s (for the weather from %.3f s)",
                                  rc.now.size(), rc.before.size(), wet.c_str(),
                                  rc.weather_changed_at_s);
                    say_heard(said);
                    if (predicting && !connect_air.own_air) {
                        predicting->runway_conditions(rc);
                    }
                    // **Its copilot told them too**: the runways reported
                    // contaminated, for the weather its station was last told.
                    if (const auto told_air = told_airs.find(rc.station);
                        told_air != told_airs.end() &&
                        rc.weather_changed_at_s == told_air->second.changed_at_s) {
                        glideslope::world::WeatherReport& laid = told_air->second.air;
                        laid.contaminated.clear();
                        for (const glideslope::net::RunwayCondition& c : rc.now) {
                            laid.contaminated.push_back(glideslope::frontend::condition_heard(c));
                        }
                    }
                    break;
                }
                case glideslope::net::Told::Heard::law_state: {
                    const glideslope::net::LawState& law = *told.law_state();
                    char said[200];
                    std::snprintf(said, sizeof(said),
                                  "told her STOVL law: aircraft %u at %.3f s, stage %u, bank "
                                  "held %.3f degrees",
                                  static_cast<unsigned>(law.aircraft), law.simulation_time_s,
                                  static_cast<unsigned>(law.stage), law.bank_held_deg);
                    say_heard(said);
                    if (predicting) {
                        predicting->law_told(law);
                    }
                    break;
                }
                // Her engines and flight controls as given: this client's
                // prediction begins from its own (docs/status, 2026-12-05);
                // her levers it takes, for a prediction begun on her law
                // (Predicting::given).
                case glideslope::net::Told::Heard::given_state:
                    if (predicting) {
                        predicting->given(*told.given_state());
                    }
                    break;
                case glideslope::net::Told::Heard::nothing:
                    break;
                }
                glideslope::net::AircraftDefinition d;
                if (glideslope::net::read(
                        std::span<const std::uint8_t>(message.data(), message.size()), d)) {
                    say_heard("aircraft " + std::to_string(d.aircraft) + " is " + d.id +
                              (d.loading.empty() ? "" : ", loaded " + d.loading));
                    ids_heard[d.aircraft] = d.id;
                    // **The model is the catalogue's for that id**, never the
                    // wire's: a directory a server named would be joined to a
                    // path as it stood. An id not in the catalogue flies
                    // nothing here.
                    if (predicting) {
                        if (const auto entry = glideslope::sim::known_aircraft(
                                glideslope::platform::data_directory(), d.id)) {
                            predicting->introduced(d.aircraft, entry->model, d.loading, d.tank_lbs);
                        }
                    }
                }
                glideslope::net::ControllerSwap swap;
                if (glideslope::net::read(
                        std::span<const std::uint8_t>(message.data(), message.size()), swap)) {
                    // The learnt landing is the AI flying it too.
                    const bool learnt =
                        swap.to == glideslope::net::Controller::learnt_landing;
                    const bool to_ai = swap.to == glideslope::net::Controller::ai || learnt;
                    say_heard("aircraft " + std::to_string(swap.aircraft) +
                              (learnt ? " handed to the learnt landing"
                                      : to_ai ? " handed to the AI" : " handed to its pilot"));
                    if (swap.aircraft == mine) {
                        connect_learnt.handed = learnt;
                    }
                    if (predicting && swap.aircraft == mine) {
                        predicting->handed(to_ai, sequence);
                    }
                }
                glideslope::net::LearntLandingRefused refused;
                if (glideslope::net::read(
                        std::span<const std::uint8_t>(message.data(), message.size()),
                        refused)) {
                    say_heard("aircraft " + std::to_string(refused.aircraft) +
                              " refused the learnt landing: " + refused.why);
                    if (refused.aircraft == mine) {
                        connect_learnt.refused = true;
                    }
                }
                glideslope::net::LessonTold lesson;
                if (glideslope::net::read(
                        std::span<const std::uint8_t>(message.data(), message.size()), lesson)) {
                    using Part = glideslope::net::LessonPart;
                    const char* part = lesson.part == Part::refused         ? "refused"
                                       : lesson.part == Part::settling      ? "settling"
                                       : lesson.part == Part::demonstrating ? "demonstrating"
                                       : lesson.part == Part::handed_over   ? "handed over"
                                       : lesson.part == Part::ended         ? "ended"
                                       : lesson.part == Part::flying        ? "flying"
                                                                            : "debriefed";
                    say_heard("aircraft " + std::to_string(lesson.aircraft) + "'s lesson " +
                              lesson.lesson + ": " + part +
                              (lesson.lines.empty() ? std::string() : ": " + lesson.lines.front()));
                    if (lesson.aircraft == mine &&
                        (lesson.part == Part::handed_over || lesson.part == Part::refused ||
                         lesson.part == Part::ended)) {
                        connect_lesson.over = ++connect_lesson.told_over + 1 >= connect_lesson.times;
                    }
                }
                glideslope::net::TrafficInstruction instruction;
                if (glideslope::net::read(
                        std::span<const std::uint8_t>(message.data(), message.size()),
                        instruction)) {
                    say_heard("aircraft " + std::to_string(instruction.aircraft) +
                              " told: " + instruction.what);
                }
            }
            continue;
        }
        // The server's answers to the flood's knocks (`--flood`); the
        // server's own knocks the session has answered.
        if (connect_flood.on) {
            const std::uint64_t pong = arrived.token;
            if (pong == ConnectFlood::last_token) {
                connect_flood.last_answered = true;
            } else if (pong >= ConnectFlood::first_token &&
                       pong < ConnectFlood::first_token + ConnectFlood::pings) {
                ++connect_flood.answered;
            }
        }
    }
    // **A client that is leaving says so** (`LEAVING`), so that the server
    // lets it go now rather than after its `--timeout` of silence. Not
    // reliable - this client will not wait to hear it acknowledged - so it
    // goes `leaving_copies` times, each sealed afresh: the first to arrive
    // lets the session go, and the server's timeout is there if none does.
    answered = session.answered() - answered_before;
    if (goodbye) {
        session.leave();
        std::printf("said goodbye\n");
    } else {
        session.end_without_goodbye();
    }
    std::printf("stayed %.1f s, answered %d ping%s and heard %d state update%s\n",
                seconds, answered, answered == 1 ? "" : "s", heard,
                heard == 1 ? "" : "s");
    if (heard > 0) {
        std::printf("state updates from step %lld to step %lld of the simulation\n",
                    first_step, last_step);
        // And to `--heard`: which steps a client was told of is how a test
        // counts, in simulated steps, the gap between two of them.
        say_heard("state updates from step " + std::to_string(first_step) + " to step " +
                  std::to_string(last_step));
    }
    if (connect_held.from_s >= 0.0) {
        // And to `--heard`: a test running clients in a pipeline reads that.
        char line[160];
        std::snprintf(line, sizeof line,
                      "my aircraft heard from %.3f s to %.3f s: %.1f m at first, %.1f m to "
                      "%.1f m",
                      connect_held.from_s, connect_held.to_s, connect_held.first_m,
                      connect_held.lowest_m, connect_held.highest_m);
        say_heard(line);
        std::snprintf(line, sizeof line,
                      "my aircraft's attitude meanwhile: pitch %.2f to %.2f degrees, bank "
                      "%.2f degrees at most",
                      connect_held.lowest_pitch_deg, connect_held.highest_pitch_deg,
                      connect_held.most_bank_deg);
        say_heard(line);
    }
    if (fly) {
        std::printf("sent %u input frames, the server applied %u\n", sequence,
                    applied);
        say_heard("sent " + std::to_string(sequence) + " input frames, the server applied " +
                  std::to_string(applied));
        std::printf("my aircraft rolled to %.0f degrees\n", roll_seen_deg);
    }
    if (predicting) {
        // **The word held for the socket to run dry, put right from and
        // compared** before what was found is said: left, the last word
        // read was never counted. A pass of its own: what came before it
        // was put right in the last.
        predicting->read_dry();
        predicting->put_right();
        for (const std::string& line : predicting->report()) {
            say_heard(line);
        }
    }
    if (refused_ground) {
        std::printf("left: the server collides on other ground than this client\n");
        return 1;
    }
    // **Asked to take it back while its copilot looked, and it never did**:
    // the run did not build what it was for, and says so rather than pass.
    if (connect_copilot.take_back_while_looking && !asked_to_take_back) {
        std::fprintf(stderr, "glideslope_cli: --take-back-while-looking, and its copilot "
                             "never had a routine look out to take it back during\n");
        say_heard("never taken back: its copilot never had a routine look out");
        return 1;
    }
    return answered > 0 ? 0 : 1;
}

// **A test flag's work (`--again-when-let-go`)**: a client whose session the
// server has let go, and a copy of its initiation arriving after that - which
// is what a server slow to read its socket saw on CI, a copy sent before the
// answer came and read after the session it made had gone.
//
// It says nothing after the handshake, answering none of the server's knocks,
// so that the server lets it go after its `--timeout`. **That is waited for,
// not timed**: the server knocks once a second on every session it has, so
// three seconds without a datagram from it mean the session is gone. Then the
// same initiation goes once more, and for `seconds` it listens: an answer
// the same as the first says the session was still there and the situation
// was not built; a different one is a fresh session made from a copy; nothing
// is what a server that remembers what it has taken says. The verdict goes to
// `--heard FILE`.
int again_once_let_go(glideslope::platform::UdpSocket& socket,
                      const glideslope::platform::Address& server,
                      std::span<const std::uint8_t> initiation,
                      std::span<const std::uint8_t> first_answer, double seconds,
                      const std::string& heard_file) {
    const std::vector<std::uint8_t> answered(first_answer.begin(), first_answer.end());
    std::vector<std::uint8_t> into(glideslope::platform::largest_datagram);
    const auto since = [](std::chrono::steady_clock::time_point t) {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
    };
    constexpr double gone_after_s = 3.0;
    constexpr double most_waited_s = 300.0;
    const auto began = std::chrono::steady_clock::now();
    auto last_heard = began;
    while (since(last_heard) < gone_after_s) {
        if (since(began) > most_waited_s) {
            std::fprintf(stderr, "glideslope_cli: the server never let this client go\n");
            return 1;
        }
        glideslope::platform::Address from;
        if (socket.receive(into, from) > 0) {
            last_heard = std::chrono::steady_clock::now();
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    }
    // **Five copies, a tenth of a second apart**, as a client whose session
    // has gone goes on sending: the server must drop every one and say so
    // once, where saying each filled its dashboard's log.
    for (int copy = 0; copy < 5; ++copy) {
        if (copy > 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        (void)socket.send(server, initiation);
    }
    std::string verdict = "the initiation again was not answered";
    const auto sent = std::chrono::steady_clock::now();
    while (since(sent) < seconds) {
        glideslope::platform::Address from;
        const std::size_t got = socket.receive(into, from);
        if (got <= glideslope::net::envelope_size) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            continue;
        }
        glideslope::net::Reader r(std::span<const std::uint8_t>(into.data(), got));
        glideslope::net::Envelope envelope;
        glideslope::net::Refusal why{};
        if (!glideslope::net::read_envelope(r, envelope, why) ||
            envelope.type != glideslope::net::Type::handshake_response) {
            continue;
        }
        const bool same = got == answered.size() &&
                          std::equal(answered.begin(), answered.end(), into.begin());
        verdict = same ? "the initiation again was answered as before"
                       : "the initiation again was answered afresh";
        break;
    }
    std::printf("%s\n", verdict.c_str());
    if (!heard_file.empty()) {
        std::ofstream(heard_file, std::ios::app) << verdict << '\n';
    }
    return 0;
}

// **Goodbyes a forger could send (`--forge-leaving`), none of which is the
// session's own client saying it, from its own address, under its own keys.**
// Three of them:
//
// - this session's goodbye, sealed under its keys, sent from `other`'s
//   address - a session that is live, whose keys it does not open under;
// - `other`'s goodbye, sealed under its keys, sent from this client's address;
// - this session's goodbye again, from a third address that has no session
//   at all, which the server refuses (`BAD_HANDSHAKE`). That refusal is
//   waited for, and it is the last sent, so all three are known to have
//   reached the server before this client stays.
//
// A replay of a goodbye into a later session from the same address is the
// second of these: a later session has keys of its own. A copy within the
// same session is the sealing's replay window's to refuse, and is tested
// there.
//
// None may let anybody go. The server says, as it lets each go, how long after
// its admission that was, and a test holds that to the whole stay.
bool forge_goodbyes(glideslope::net::ClientSession& session,
                    glideslope::net::ClientSession& other, const std::string& heard_file) {
    // Said to standard output, and to `--heard FILE` for a test in a pipeline.
    const auto say = [&](const std::string& line) {
        std::printf("%s\n", line.c_str());
        if (!heard_file.empty()) {
            std::ofstream(heard_file, std::ios::app) << line << '\n';
        }
    };
    const std::vector<std::uint8_t> leaving{
        static_cast<std::uint8_t>(glideslope::net::Inside::leaving)};
    const std::span<const std::uint8_t> plain(leaving.data(), leaving.size());
    const std::vector<std::uint8_t> mine = session.sealed(plain);
    const std::span<const std::uint8_t> mine_bytes(mine.data(), mine.size());
    const glideslope::platform::Address& server = session.server();

    other.send_from_here(mine_bytes);
    say("sent this session's goodbye from another session's address");

    const std::vector<std::uint8_t> theirs = other.sealed(plain);
    session.send_from_here(std::span<const std::uint8_t>(theirs.data(), theirs.size()));
    say("sent another session's goodbye from this session's address");

    auto nowhere = glideslope::platform::UdpSocket::bound(0);
    if (!nowhere) {
        std::fprintf(stderr, "glideslope_cli: cannot open a third socket\n");
        return false;
    }
    std::vector<std::uint8_t> back(glideslope::platform::largest_datagram);
    const auto asked = std::chrono::steady_clock::now();
    double sent_at_s = -1.0;
    for (;;) {
        const double waited_s =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - asked).count();
        if (waited_s > 60.0) {
            std::fprintf(stderr, "glideslope_cli: the goodbye from an address with no "
                                 "session was never refused\n");
            return false;
        }
        // Sent again while no refusal comes, as UDP needs; every copy is the
        // same datagram, so it is a replay as well as a forgery.
        if (waited_s - sent_at_s >= 0.25) {
            (void)nowhere->send(server, mine_bytes);
            sent_at_s = waited_s;
        }
        glideslope::platform::Address from;
        const std::size_t got = nowhere->receive(back, from);
        if (got == glideslope::net::envelope_size + 1 &&
            back[glideslope::net::envelope_size - 1] ==
                static_cast<std::uint8_t>(glideslope::net::Type::refusal)) {
            say("sent this session's goodbye from an address with no session, and it "
                "was refused, reason " +
                std::to_string(static_cast<unsigned>(back[glideslope::net::envelope_size])));
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}

// **What became of a connection, said on standard error and to `--heard
// FILE`** as well, on every way out: a test in a pipeline reads the file,
// and a client that failed without writing it left the test saying only
// that it had written nothing.
void say_outcome(const std::string& heard_file, const std::string& line) {
    std::fprintf(stderr, "glideslope_cli: %s\n", line.c_str());
    if (!heard_file.empty()) {
        std::ofstream(heard_file, std::ios::app) << line << '\n';
    }
}

// **A test flag's work (`--again-from-elsewhere FILE`)**: a copy of this
// client's initiation, replayed from a port of its own while the session is
// live - what anybody who saw it on the wire could send - and kept up as a
// replayer who wanted to hold the session open would.
//
// `answered()` sends the copy every quarter of a second until the server
// answers it, a minute the most. From then on a thread goes on sending it
// every quarter of a second, faster than any `--timeout` a test uses, with a
// sealed datagram that opens under nothing beside it: while the copy's
// session lives, that is dropped without a word; once it has gone, it is
// refused, as a stranger's is. On the refusal the thread writes FILE: that the
// copy's session was let go, and how many datagrams it was sent besides its
// answer - a replayer's session should be sent none.
class CopyFromElsewhere {
public:
    CopyFromElsewhere(const glideslope::platform::Address& server,
                      std::span<const std::uint8_t> initiation, std::string file)
        : server_(server), initiation_(initiation.begin(), initiation.end()),
          file_(std::move(file)), socket_(glideslope::platform::UdpSocket::bound(0)) {}
    CopyFromElsewhere(const CopyFromElsewhere&) = delete;
    CopyFromElsewhere& operator=(const CopyFromElsewhere&) = delete;
    ~CopyFromElsewhere() {
        stop_ = true;
        if (thread_.joinable()) {
            thread_.join();
        }
    }

    bool answered() {
        if (!socket_) {
            std::fprintf(stderr, "glideslope_cli: no second port for the copy\n");
            return false;
        }
        std::vector<std::uint8_t> back(glideslope::platform::largest_datagram);
        const auto asked = std::chrono::steady_clock::now();
        double resent_at_s = -1.0;
        for (;;) {
            const double waited_s =
                std::chrono::duration<double>(std::chrono::steady_clock::now() - asked).count();
            if (waited_s > 60.0) {
                std::fprintf(stderr,
                             "glideslope_cli: the copy from elsewhere was never answered\n");
                return false;
            }
            if (waited_s - resent_at_s >= 0.25) {
                (void)socket_->send(server_, initiation_);
                resent_at_s = waited_s;
            }
            glideslope::platform::Address from;
            const std::size_t got = socket_->receive(back, from);
            if (type_of(back, got) == glideslope::net::Type::handshake_response) {
                std::printf("the copy from elsewhere, sent while the session was live, was "
                            "answered\n");
                std::fflush(stdout);
                thread_ = std::thread([this] { keep_up(); });
                return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    }

private:
    static std::optional<glideslope::net::Type> type_of(const std::vector<std::uint8_t>& d,
                                                        std::size_t got) {
        if (got < glideslope::net::envelope_size) {
            return std::nullopt;
        }
        return static_cast<glideslope::net::Type>(d[glideslope::net::envelope_size - 1]);
    }

    void keep_up() {
        glideslope::net::Writer w = glideslope::net::begin(glideslope::net::Type::sealed);
        w.bytes(std::vector<std::uint8_t>(40, 0));
        const std::vector<std::uint8_t> unopenable = w.take();
        std::vector<std::uint8_t> back(glideslope::platform::largest_datagram);
        std::uint64_t others = 0;
        auto sent_at = std::chrono::steady_clock::now() - std::chrono::seconds(1);
        while (!stop_) {
            if (std::chrono::steady_clock::now() - sent_at >= std::chrono::milliseconds(250)) {
                sent_at = std::chrono::steady_clock::now();
                (void)socket_->send(server_, initiation_);
                (void)socket_->send(server_, unopenable);
            }
            glideslope::platform::Address from;
            const std::size_t got = socket_->receive(back, from);
            const auto type = type_of(back, got);
            if (type == glideslope::net::Type::sealed) {
                ++others;
            } else if (type == glideslope::net::Type::refusal) {
                std::ofstream(file_, std::ios::app)
                    << "the copy's session was let go; it was sent " << others
                    << " datagrams besides its answer\n";
                return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    }

    glideslope::platform::Address server_;
    std::vector<std::uint8_t> initiation_;
    std::string file_;
    std::optional<glideslope::platform::UdpSocket> socket_;
    std::atomic<bool> stop_{false};
    std::thread thread_;
};

int connect_to(const std::string& where, const std::string& key_hex, double stay_s,
               bool again, bool fly, double after_s, const std::string& secret_hex = "",
               const std::string& heard_file = "", int until_flying_again = 0,
               const std::string& ready_file = "", bool predict = false,
               const std::string& track_file = "", double hand_over_at_s = -1.0,
               double take_back_at_s = -1.0, double dive_after_s = -1.0,
               bool watch_ai = false, bool again_when_let_go = false,
               bool first_from_elsewhere = false, const std::string& until_exists = "",
               double take_over_at_s = -1.0, int take_over_aircraft = -1,
               bool take_over_once_ai = false, bool long_frame_after_switch = false,
               bool late_update_after_take_over = false, bool goodbye = true,
               bool forge_leaving = false, bool stall_once_rolled = false,
               const std::string& again_from_elsewhere = "", bool leave_once_back = false) {
    // **A test flag's work**: join a session that is already running. A
    // client that connects the instant the server does learns nothing about
    // whether the server was flying before it arrived. With `--after-ready`
    // the wait begins when the server says it is flying, not when this
    // started: a debug server on a slow runner spent the whole of a five
    // second wait building its terrain. Five minutes is the most it waits for
    // that.
    if (!ready_file.empty()) {
        const auto asked = std::chrono::steady_clock::now();
        while (!std::filesystem::exists(ready_file)) {
            if (std::chrono::steady_clock::now() - asked > std::chrono::minutes(5)) {
                std::fprintf(stderr, "glideslope_cli: %s never appeared\n", ready_file.c_str());
                return 1;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    }
    if (after_s > 0.0) {
        std::this_thread::sleep_for(
            std::chrono::milliseconds(static_cast<long long>(after_s * 1000.0)));
    }
    const auto address = glideslope::platform::address_of(where);
    if (!address) {
        std::fprintf(stderr, "glideslope_cli: %s is not an address\n", where.c_str());
        return 2;
    }
    const auto theirs = glideslope::net::public_from_text(key_hex);
    if (!theirs) {
        std::fprintf(stderr, "glideslope_cli: that is not a server key\n");
        return 2;
    }
    // **A test flag's work, too**: `--key` makes this client a known player,
    // so that a test can choose which way the players' keys sort and so
    // build the order of arrival it means to, rather than hope for it.
    glideslope::net::KeyPair mine = glideslope::net::mint_key_pair();
    if (!secret_hex.empty()) {
        const auto secret = glideslope::net::secret_from_text(secret_hex);
        if (!secret) {
            std::fprintf(stderr, "glideslope_cli: --key wants 64 hexadecimal digits\n");
            return 2;
        }
        mine.secret = *secret;
        mine.publik = glideslope::net::public_from_secret(*secret);
    }
    // What a STOVL landing needs, and the ground a prediction's air is
    // flown over, read before the server is asked for a session
    // (prepare_stovl_ground).
    if (connect_stovl_land && !connect_stovl_ground) {
        connect_stovl_ground = prepare_stovl_ground();
    } else if (predict && !connect_air.own_air && !connect_stovl_ground) {
        // **Without it, said**: a prediction whose ground cannot be had -
        // the geoid not cached and no network - flies the server's air over
        // no ground, and says so, rather than not joining.
        try {
            connect_stovl_ground = prepare_stovl_ground();
        } catch (const std::exception& e) {
            std::fprintf(stderr,
                         "glideslope_cli: the collision ground could not be had (%s): the "
                         "prediction flies the server's air over no ground\n",
                         e.what());
        }
    }

    // **A test flag's work (`--first-from-elsewhere`)**: a copy of this
    // initiation from another address, answered, before this address sends
    // it at all - what somebody who saw it on the wire could inject from a
    // spoofed address to arrive first. This client must still get a session
    // of its own from its own address. The copy's answer is waited for, not
    // timed, so that it has been taken before the real one goes.
    const auto copy_first = [&](std::span<const std::uint8_t> first) {
        auto elsewhere = glideslope::platform::UdpSocket::bound(0);
        if (!elsewhere) {
            std::fprintf(stderr, "glideslope_cli: cannot open a second socket\n");
            return false;
        }
        std::vector<std::uint8_t> back(glideslope::platform::largest_datagram);
        const auto asked = std::chrono::steady_clock::now();
        double resent_at_s = -1.0;
        for (;;) {
            const double waited_s = std::chrono::duration<double>(
                                        std::chrono::steady_clock::now() - asked)
                                        .count();
            if (waited_s > 60.0) {
                std::fprintf(stderr, "glideslope_cli: the copy from elsewhere was "
                                     "never answered\n");
                return false;
            }
            if (waited_s - resent_at_s >= 0.25) {
                (void)elsewhere->send(*address, first);
                resent_at_s = waited_s;
            }
            glideslope::platform::Address from;
            const std::size_t got = elsewhere->receive(back, from);
            if (got > glideslope::net::envelope_size &&
                back[glideslope::net::envelope_size - 1] ==
                    static_cast<std::uint8_t>(glideslope::net::Type::handshake_response)) {
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        std::printf("the copy from elsewhere was answered\n");
        return true;
    };

    // **The handshake is the session's** (net::ClientSession::join), the
    // one the client with the window joins by: the initiation resent every
    // quarter of a second while nothing comes - a handshake over UDP has to
    // expect its first datagram to be lost, and a server that is not
    // listening yet answers nothing at all.
    //
    // **A minute before giving up**, not five seconds: a server builds its
    // terrain after binding its socket and answers nothing until it has, and
    // a debug server on a busy CI runner took longer than five seconds - so
    // clients started with it gave up, and tests found fewer players than
    // they had started. What arrives meanwhile waits in the socket.
    glideslope::net::ClientSession::Asking asking;
    asking.payload = connect_payload();
    asking.give_up_after_s = 60.0;
    asking.resend_every_s = 0.25;
    if (first_from_elsewhere) {
        asking.before_sending = copy_first;
    }
    // The session's clock, from now: it runs on across every stay in it.
    // **Begun again, once joined, from when the copy of the initiation the
    // server heard first was sent** (net::ClientSession::initiated_at). Its
    // prediction's steps are not numbered by this clock but by its stay's
    // (`stay`'s `up_s`): the steps owed at a join are counted from that copy
    // by handing its time to the first stay (Predicting::
    // initiation_heard_before; docs/status/
    // 2026-12-17-the-command-line-client-counts-the-steps-owed-at-a-join-from-its-initiation.md).
    auto began = std::chrono::steady_clock::now();
    const std::function<double()> session_now = [&began] {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
    };
    glideslope::net::ClientSession::NotJoined why{};
    std::optional<glideslope::net::Refusal> refused;
    std::optional<glideslope::net::ClientSession> joined =
        glideslope::net::ClientSession::join(*address, *theirs, mine, asking, &why, &refused);
    if (!joined) {
        using NotJoined = glideslope::net::ClientSession::NotJoined;
        switch (why) {
        case NotJoined::no_socket:
            std::fprintf(stderr, "glideslope_cli: cannot open a socket\n");
            return 1;
        case NotJoined::cannot_send:
            std::fprintf(stderr, "glideslope_cli: cannot send to %s\n", where.c_str());
            return 1;
        case NotJoined::held_back:
            return 1;
        case NotJoined::refused: {
            // **By its number and its name**: `WRONG_LAYOUT` says what to do
            // about it, where `8` says nothing.
            const unsigned reason = refused ? static_cast<unsigned>(*refused) : 0U;
            const char* name = glideslope::net::refusal_name(
                refused ? *refused : glideslope::net::refusal_of(0));
            std::fprintf(stderr, "glideslope_cli: refused, reason %u, %s\n", reason, name);
            // Said to the file too: a test in a pipeline reads that.
            if (!heard_file.empty()) {
                std::ofstream(heard_file, std::ios::app)
                    << "refused, reason " << reason << ", " << name << '\n';
            }
            return 1;
        }
        case NotJoined::did_not_open:
            say_outcome(heard_file, "the answer did not open");
            return 1;
        case NotJoined::no_answer:
            say_outcome(heard_file, "no answer from " + where);
            return 1;
        }
        return 1;
    }
    glideslope::net::ClientSession& session = *joined;
    began = session.initiated_at();
    // **Which copy the server heard first, said** on standard error, which
    // a test's pipeline keeps: the first copy lost, a resent one; the first
    // answer lost, the first still.
    std::fprintf(stderr, "glideslope_cli: copy %zu of its initiation heard first, %.0f ms after "
                         "the first\n",
                 session.copy_heard(),
                 std::chrono::duration<double>(session.initiated_at() -
                                               session.first_initiated_at())
                         .count() *
                     1000.0);
    // And something sealed, so the session is used and not merely agreed: a
    // pong nobody pinged for, which the session sends as it is made
    // (net::ClientSession's proof).
    std::printf("session with %s\n", session.theirs().text().c_str());
    std::printf("sealed %zu bytes to it\n", session.proof_size());
    // **A test flag's work (`--again-from-elsewhere`)**: a copy of this
    // client's initiation, replayed from another port while its session is
    // live - what anybody who saw it on the wire could send. The server
    // answers it with a session nobody can use; it must not take this one's
    // aircraft or end this session for it.
    std::optional<CopyFromElsewhere> copy;
    if (!again_from_elsewhere.empty()) {
        copy.emplace(*address, session.initiation(), again_from_elsewhere);
        if (!copy->answered()) {
            return 1;
        }
    }
    if (again_when_let_go) {
        // Quiet from here: the session is not polled, and says nothing as
        // it goes - the server let it go.
        const int rc = again_once_let_go(session.socket_for_a_test(), session.server(),
                                         session.initiation(), session.first_answer(), stay_s,
                                         heard_file);
        session.end_without_goodbye();
        return rc;
    }
    if (stay_s <= 0.0) {
        // A test's silent client, which says no goodbye either.
        session.end_without_goodbye();
        return 0;
    }
    // **A test flag's work (`--forge-leaving`)**: goodbyes that are not this
    // session's own, each from where a forger could send one. A second
    // session is made, and lives until this one has stayed - it says goodbye
    // itself when it goes, as its own client should.
    std::optional<glideslope::net::ClientSession> other =
        forge_leaving ? glideslope::net::ClientSession::connect(
                            where, key_hex, glideslope::sim::control_layout, 60.0)
                      : std::nullopt;
    if (forge_leaving) {
        if (!other || !forge_goodbyes(session, *other, heard_file)) {
            return 1;
        }
    }
    Ended ended = Ended::stayed;
    SessionStreams streams;
    int rc = stay(session, session_now, stay_s, until_exists, again, fly,
                  mine.publik.text().substr(0, 8), heard_file, until_flying_again, predict,
                  track_file, hand_over_at_s, take_back_at_s, dive_after_s, watch_ai,
                  take_over_at_s, take_over_aircraft, take_over_once_ai,
                  long_frame_after_switch, late_update_after_take_over, goodbye,
                  stall_once_rolled, false, streams, ended, false, session.initiated_at());
    // **A client the server has let go joins again by itself** - the
    // session does (net::ClientSession, by net::Rejoin), the old session
    // knocked on meanwhile and gone back to only on its answer to that knock
    // - for what is left of its stay, and flies as it did. What it was told
    // to do once - hand over, take over, stall - it has done, and does not do
    // again. One the operator dropped does not.
    using Standing = glideslope::net::ClientSession::Standing;
    while (ended == Ended::let_go) {
        const double left_s = stay_s - session_now();
        if (left_s <= 0.0) {
            break;
        }
        const int went_back = session.went_back();
        while (session.standing() == Standing::joining_again) {
            session.poll(session_now());
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        // **What opened under the old session and was not gone back for**,
        // said so that a test can tell a join made with stale updates
        // arriving from one made without.
        std::printf("while joining again, %d opened under the old session that were not its "
                    "answer\n",
                    session.stale_while_joining_again());
        if (session.standing() == Standing::refused || session.standing() == Standing::dropped) {
            const glideslope::net::Refusal reason =
                session.standing() == Standing::dropped
                    ? glideslope::net::Refusal::dropped
                    : session.refused_by().value_or(glideslope::net::Refusal::server_full);
            say_outcome(heard_file, "let go, and refused when joining again, reason " +
                                        std::to_string(static_cast<unsigned>(reason)) + ", " +
                                        glideslope::net::refusal_name(reason));
            return 1;
        }
        if (session.standing() != Standing::joined) {
            say_outcome(heard_file, "let go, and could not join again");
            return 1;
        }
        // **A session joined again counts the steps owed at its join from
        // its own initiation** - the copy of it the server heard first -
        // as the first stay counts from the first session's; gone back to
        // the old session, there was no join.
        std::optional<std::chrono::steady_clock::time_point> rejoin_heard;
        if (session.went_back() > went_back) {
            std::printf("the old session answered; staying in it, its inputs numbered on "
                        "from %u\n",
                        streams.sequence);
        } else {
            std::printf("joined again: session with %s\n", session.theirs().text().c_str());
            streams = SessionStreams{};
            rejoin_heard = session.joined_again_initiated_at();
            std::fprintf(stderr,
                         "glideslope_cli: copy %zu of its initiation joining again heard first\n",
                         session.joined_again_copy_heard());
        }
        std::fflush(stdout);
        rc = stay(session, session_now, left_s, until_exists, false, fly,
                  mine.publik.text().substr(0, 8), heard_file, until_flying_again, predict,
                  track_file, -1.0, -1.0, dive_after_s, watch_ai, -1.0, -1, false,
                  long_frame_after_switch, late_update_after_take_over, goodbye, false,
                  stall_once_rolled, streams, ended, leave_once_back, rejoin_heard);
    }
    return rc;
}

static int run_program(int argc, char** argv) {
    // First: a failed assert prints and ends the program rather than
    // waiting on a dialog nobody will answer (platform/no_crash_dialogs.hpp).
    glideslope::platform::no_crash_dialogs();
    // And a write to a pipe whose reader has gone fails, rather than ending
    // the program (platform/closed_pipes.hpp).
    glideslope::platform::outlive_closed_pipes();
    // And its lines go out whole, each in one write (platform/whole_lines.hpp).
    glideslope::platform::whole_lines_to_stderr();
    std::vector<std::string_view> args(argv + 1, argv + argc);
    try {
        std::filesystem::path data;
        if (args.size() >= 2 && args[0] == "--data") {
            data = std::filesystem::path(std::string(args[1]));
            args.erase(args.begin(), args.begin() + 2);
        } else {
            data = glideslope::platform::data_directory();
        }
        connect_air.data = data;

        if (args.size() == 1 && args[0] == "--version") {
            const std::string_view v = glideslope::sim::version();
            std::printf("glideslope_cli %.*s\n", static_cast<int>(v.size()), v.data());
            return 0;
        }
        if (args.size() == 1 && args[0] == "--help") {
            print_usage(stdout);
            return 0;
        }
        if (args.size() == 1 && args[0] == "aircraft") {
            return list_aircraft(data);
        }
        if (args.size() == 2 && args[0] == "aircraft") {
            return print_aircraft(data, std::string(args[1]));
        }
        if ((args.size() == 2 || args.size() == 3) && args[0] == "figures") {
            return fly_figures(data, std::string(args[1]),
                               args.size() == 3 ? std::string(args[2]) : "");
        }
        // **`connect --online`**, which reads the default server out of
        // `server.txt` rather than being told it (`REQUIREMENTS.md` 6.6). The
        // file names a host, a port and the server's public key - everything
        // a client needs and nothing that is a secret.
        // **`connect --server HOST PORT --server-key HEX`**, the other form
        // `REQUIREMENTS.md` 6.6 names: the same three things as `server.txt`,
        // given on the command line instead of in a file.
        if (args.size() >= 5 && args[0] == "connect" && args[1] == "--server") {
            std::string host;
            std::string port;
            std::string key;
            double stay_s = 0.0;
            bool fly = false;
            for (std::size_t i = 1; i < args.size(); ++i) {
                if (args[i] == "--server" && i + 2 < args.size()) {
                    host = std::string(args[i + 1]);
                    port = std::string(args[i + 2]);
                    i += 2;
                } else if (args[i] == "--server-key" && i + 1 < args.size()) {
                    key = std::string(args[i + 1]);
                    ++i;
                } else if (args[i] == "--fly") {
                    fly = true;
                } else if (int refused = 0; read_connect_gear(args, i, refused)) {
                    if (refused != 0) {
                        return refused;
                    }
                } else {
                    stay_s = std::strtod(std::string(args[i]).c_str(), nullptr);
                }
            }
            if (const int refused = fly_states_gear(fly); refused != 0) {
                return refused;
            }
            if (host.empty() || port.empty() || key.empty()) {
                std::fprintf(stderr, "glideslope_cli: --server wants a host and a "
                                     "port, and --server-key the key\n");
                return 2;
            }
            return connect_to(host + ":" + port, key, stay_s, false, fly, 0.0);
        }
        if (args.size() >= 2 && args[0] == "connect" && args[1] == "--online") {
            const auto server = glideslope::platform::default_server();
            if (!server) {
                std::fprintf(stderr,
                             "glideslope_cli: --online needs a server.txt naming a "
                             "host, a port and a key. None was found in "
                             "glideslope's config directory, and "
                             "GLIDESLOPE_SERVER_TXT names none either\n");
                return 2;
            }
            std::printf("server.txt: %s port %u\n", server->host.c_str(),
                        static_cast<unsigned>(server->port));
            double stay_s = 0.0;
            bool fly = false;
            for (std::size_t i = 2; i < args.size(); ++i) {
                if (args[i] == "--fly") {
                    fly = true;
                    continue;
                }
                if (int refused = 0; read_connect_gear(args, i, refused)) {
                    if (refused != 0) {
                        return refused;
                    }
                    continue;
                }
                stay_s = std::strtod(std::string(args[i]).c_str(), nullptr);
            }
            if (const int refused = fly_states_gear(fly); refused != 0) {
                return refused;
            }
            const std::string where =
                server->host + ":" + std::to_string(server->port);
            return connect_to(where, server->key_hex, stay_s, false, fly, 0.0);
        }
        if (args.size() >= 3 && args.size() <= 39 && args[0] == "connect") {
            double stay_s = 0.0;
            bool again = false;
            bool again_when_let_go = false;
            bool first_from_elsewhere = false;
            std::string again_from_elsewhere;
            std::string until_exists;
            bool fly = false;
            double after_s = 0.0;
            std::string secret_hex;
            std::string heard_file;
            int until_flying_again = 0;
            std::string ready_file;
            bool predict = false;
            double hand_over_at_s = -1.0;
            double take_back_at_s = -1.0;
            double dive_after_s = -1.0;
            bool watch_ai = false;
            double take_over_at_s = -1.0;
            int take_over_aircraft = -1;
            bool take_over_once_ai = false;
            std::string track_file;
            bool long_frame_after_switch = false;
            bool late_update_after_take_over = false;
            bool goodbye = true;
            bool forge_leaving = false;
            bool stall_once_rolled = false;
            bool leave_once_back = false;
            std::string done_file;
            for (std::size_t i = 3; i < args.size(); ++i) {
                if (args[i] == "--done" && i + 1 < args.size()) {
                    done_file = std::string(args[i + 1]);
                    ++i;
                    continue;
                }
                if (args[i] == "--stall-once-rolled") {
                    stall_once_rolled = true;
                    continue;
                }
                if (args[i] == "--leave-once-back") {
                    leave_once_back = true;
                    continue;
                }
                if (args[i] == "--until-told-ground") {
                    connect_until_told_ground = true;
                    continue;
                }
                if (args[i] == "--told-file" && i + 1 < args.size()) {
                    connect_told_file = std::string(args[i + 1]);
                    ++i;
                    continue;
                }
                if (args[i] == "--wreck-file" && i + 1 < args.size()) {
                    connect_wreck_file = std::string(args[i + 1]);
                    ++i;
                    continue;
                }
                if (args[i] == "--flood") {
                    connect_flood.on = true;
                    continue;
                }
                // **A test flag's work (`--layout WHICH`)**: another layout
                // said as it joins (read_layout_flag).
                if (args[i] == "--layout" && i + 1 < args.size()) {
                    if (const auto wrong =
                            read_layout_flag(std::string(args[++i]), connect_layout)) {
                        std::fprintf(stderr, "glideslope_cli: %s\n", wrong->c_str());
                        return 2;
                    }
                    continue;
                }
                // **A test flag's work (`--asked-payload HEX`)**: the
                // initiation's payload as given, unchecked - what a client
                // not this project's could send.
                if (args[i] == "--asked-payload" && i + 1 < args.size()) {
                    const std::string hex(args[++i]);
                    connect_asked_aircraft.clear();
                    for (std::size_t h = 0; h + 1 < hex.size(); h += 2) {
                        connect_asked_aircraft.push_back(static_cast<std::uint8_t>(
                            std::stoul(hex.substr(h, 2), nullptr, 16)));
                    }
                    continue;
                }
                if (args[i] == "--aircraft" && i + 1 < args.size()) {
                    connect_asked_id = std::string(args[++i]);
                    connect_asked_aircraft = glideslope::net::write_asked_aircraft(
                        connect_asked_id, connect_asked_loading);
                    if (connect_asked_aircraft.empty()) {
                        std::fprintf(stderr, "glideslope_cli: --aircraft wants a catalogue id: "
                                             "lower-case letters, digits, - and _, at most "
                                             "%zu\n",
                                     glideslope::net::most_asked_aircraft_bytes);
                        return 2;
                    }
                    continue;
                }
                if (args[i] == "--loading" && i + 1 < args.size()) {
                    connect_asked_loading = std::string(args[++i]);
                    connect_asked_aircraft = glideslope::net::write_asked_aircraft(
                        connect_asked_id, connect_asked_loading);
                    if (connect_asked_id.empty() || connect_asked_aircraft.empty()) {
                        std::fprintf(stderr, "glideslope_cli: --loading follows --aircraft, and "
                                             "wants a loading's name: lower-case letters, "
                                             "digits, - and _, at most %zu\n",
                                     glideslope::net::most_asked_aircraft_bytes);
                        return 2;
                    }
                    continue;
                }
                if (args[i] == "--until-law-decided") {
                    connect_until_law_decided = true;
                    continue;
                }
                if (args[i] == "--until-compared-on-law" && i + 1 < args.size()) {
                    connect_until_compared_on_law =
                        static_cast<std::size_t>(std::stoul(std::string(args[++i])));
                    continue;
                }
                if (args[i] == "--until-compared" && i + 1 < args.size()) {
                    connect_until_compared =
                        static_cast<std::size_t>(std::stoul(std::string(args[++i])));
                    continue;
                }
                if (args[i] == "--unpaced") {
                    connect_unpaced = true;
                    continue;
                }
                if (args[i] == "--test-begin-held" && i + 1 < args.size()) {
                    connect_begin_held_s = std::strtod(std::string(args[++i]).c_str(), nullptr);
                    if (!(connect_begin_held_s >= 0.0)) {
                        std::fprintf(stderr, "glideslope_cli: --test-begin-held wants seconds, "
                                             "none or more\n");
                        return 2;
                    }
                    continue;
                }
                if (args[i] == "--stopped-once" && i + 2 < args.size()) {
                    connect_stopped_once_at_s =
                        std::strtod(std::string(args[i + 1]).c_str(), nullptr);
                    connect_stopped_once_ms =
                        std::strtod(std::string(args[i + 2]).c_str(), nullptr);
                    i += 2;
                    continue;
                }
                if (args[i] == "--slow-write" && i + 2 < args.size()) {
                    connect_slow_write_after_s =
                        std::strtod(std::string(args[i + 1]).c_str(), nullptr);
                    connect_slow_write_ms =
                        std::strtod(std::string(args[i + 2]).c_str(), nullptr);
                    i += 2;
                    continue;
                }
                if (args[i] == "--stopped-sending" && i + 2 < args.size()) {
                    connect_stopped_sending_at_s =
                        std::strtod(std::string(args[i + 1]).c_str(), nullptr);
                    connect_stopped_sending_ms =
                        std::strtod(std::string(args[i + 2]).c_str(), nullptr);
                    i += 2;
                    continue;
                }
                if (args[i] == "--slow-steps" && i + 1 < args.size()) {
                    connect_slow_step_s =
                        std::strtod(std::string(args[++i]).c_str(), nullptr) / 1e6;
                    if (!(connect_slow_step_s >= 0.0)) {
                        std::fprintf(stderr, "glideslope_cli: --slow-steps wants microseconds, "
                                             "none or more\n");
                        return 2;
                    }
                    continue;
                }
                if (args[i] == "--test-nan-at" && i + 1 < args.size()) {
                    connect_nan_at_s = std::strtod(std::string(args[++i]).c_str(), nullptr);
                    if (!(connect_nan_at_s >= 0.0)) {
                        std::fprintf(stderr, "glideslope_cli: --test-nan-at wants seconds, "
                                             "none or more\n");
                        return 2;
                    }
                    continue;
                }
                if (args[i] == "--trap-nan") {
                    connect_trap_nan = true;
                    continue;
                }
                if (args[i] == "--stovl-land") {
                    connect_stovl_land = true;
                    continue;
                }
                if (args[i] == "--stovl-at-once") {
                    connect_stovl_at_once = true;
                    continue;
                }
                if (args[i] == "--spend-requests-first") {
                    connect_spend_requests_first = true;
                    continue;
                }
                if (args[i] == "--test-keep-ground") {
                    connect_keep_ground = true;
                    continue;
                }
                if (args[i] == "--slow-preparation" && i + 1 < args.size()) {
                    connect_slow_preparation_ms = std::strtod(std::string(args[++i]).c_str(), nullptr);
                    continue;
                }
                if (args[i] == "--stovl-level") {
                    connect_stovl_level = true;
                    continue;
                }
                if (args[i] == "--stovl-bank-at" && i + 1 < args.size()) {
                    connect_stovl_bank_at = std::stol(std::string(args[++i]));
                    continue;
                }
                if (args[i] == "--hand-over-when-slowing") {
                    connect_hand_over_when_slowing = true;
                    continue;
                }
                if (args[i] == "--when-hovering") {
                    connect_when_hovering = true;
                    continue;
                }
                if (args[i] == "--when-converting-back") {
                    connect_when_converting_back = true;
                    continue;
                }
                if (args[i] == "--selector-off-once-handed-over") {
                    connect_selector_off_once_handed_over = true;
                    continue;
                }
                if (args[i] == "--stovl-off-braked-at" && i + 1 < args.size()) {
                    connect_stovl_off_braked_at = std::stol(std::string(args[++i]));
                    continue;
                }
                if (args[i] == "--stovl-off-braked-below" && i + 1 < args.size()) {
                    connect_stovl_off_braked_below_kcas = std::stod(std::string(args[++i]));
                    continue;
                }
                if (args[i] == "--stovl-braked-at" && i + 1 < args.size()) {
                    connect_stovl_off_braked_at = std::stol(std::string(args[++i]));
                    connect_stovl_selector_stays = true;
                    continue;
                }
                if (args[i] == "--leave-once-braked") {
                    connect_leave_once_braked = true;
                    continue;
                }
                if (args[i] == "--leave-once-bank-held") {
                    connect_leave_once_bank_held = true;
                    continue;
                }
                if (args[i] == "--until-rolled" && i + 2 < args.size()) {
                    connect_until_rolled = std::atoi(std::string(args[++i]).c_str());
                    connect_until_rolled_then_s =
                        std::strtod(std::string(args[++i]).c_str(), nullptr);
                    if (connect_until_rolled < 1 || !(connect_until_rolled_then_s >= 0.0)) {
                        std::fprintf(stderr, "glideslope_cli: --until-rolled wants a number of "
                                             "players, one or more, and seconds\n");
                        return 2;
                    }
                    continue;
                }
                if (args[i] == "--from-held") {
                    connect_from_held = true;
                    continue;
                }
                if (args[i] == "--nudge") {
                    connect_nudge = true;
                    continue;
                }
                if (int refused = 0; read_connect_gear(args, i, refused)) {
                    if (refused != 0) {
                        return refused;
                    }
                    continue;
                }
                if (args[i] == "--flap-lever-at" && i + 2 < args.size()) {
                    connect_flap_lever_at_s =
                        std::strtod(std::string(args[++i]).c_str(), nullptr);
                    connect_flap_lever = std::strtod(std::string(args[++i]).c_str(), nullptr);
                    if (!(connect_flap_lever_at_s >= 0.0) || !(connect_flap_lever >= 0.0) ||
                        !(connect_flap_lever <= 1.0)) {
                        std::fprintf(stderr, "glideslope_cli: --flap-lever-at wants seconds "
                                             "and a lever from 0 to 1\n");
                        return 2;
                    }
                    continue;
                }
                if (args[i] == "--swaps-since-lever") {
                    connect_swaps_since_lever = true;
                    continue;
                }
                if (args[i] == "--until-held" && i + 1 < args.size()) {
                    connect_held.for_s = std::strtod(std::string(args[++i]).c_str(), nullptr);
                    if (!(connect_held.for_s > 0.0)) {
                        std::fprintf(stderr, "glideslope_cli: --until-held wants seconds "
                                             "more than nothing\n");
                        return 2;
                    }
                    continue;
                }
                if (args[i] == "--until-compared-on-ground" && i + 1 < args.size()) {
                    connect_until_compared_on_ground =
                        static_cast<std::size_t>(std::stoul(std::string(args[++i])));
                    continue;
                }
                if (args[i] == "--until-engine-compared" && i + 1 < args.size()) {
                    connect_until_engine_compared =
                        static_cast<std::size_t>(std::stoul(std::string(args[++i])));
                    continue;
                }
                if (args[i] == "--no-goodbye") {
                    goodbye = false;
                    continue;
                }
                if (args[i] == "--forge-leaving") {
                    forge_leaving = true;
                    continue;
                }
                if (args[i] == "--late-update-after-take-over") {
                    late_update_after_take_over = true;
                    continue;
                }
                if (args[i] == "--long-frame-after-switch") {
                    long_frame_after_switch = true;
                    continue;
                }
                if (args[i] == "--own-air") {
                    connect_air.own_air = true;
                    continue;
                }
                if (args[i] == "--no-ground-lift") {
                    connect_air.no_ground_lift = true;
                    continue;
                }
                if (args[i] == "--test-ground-held-steps" && i + 1 < args.size()) {
                    connect_air.ground_held_steps =
                        static_cast<std::size_t>(std::stoul(std::string(args[i + 1])));
                    ++i;
                    continue;
                }
                if (args[i] == "--track" && i + 1 < args.size()) {
                    track_file = std::string(args[i + 1]);
                    ++i;
                    continue;
                }
                if (args[i] == "--predict") {
                    predict = true;
                    continue;
                }
                // **Its copilot** (`--copilot AIRCRAFT TASK`), asked with the
                // player's own key; `--copilot-provider`, `--copilot-model`,
                // `--copilot-record FILE` or `--copilot-playback FILE`,
                // `--copilot-at S` on the session's clock, `--copilot-answers N`
                // and `--copilot-stay S` after the last route sent - or, with
                // `--copilot-until-at-rest`, once its route has her at rest,
                // S the most it waits.
                if (args[i] == "--copilot" && i + 2 < args.size()) {
                    glideslope::frontend::PlayersCopilotOptions c;
                    if (connect_copilot.options) {
                        c = *connect_copilot.options;
                    }
                    c.aircraft = std::string(args[i + 1]);
                    c.task = std::string(args[i + 2]);
                    connect_copilot.options = c;
                    i += 2;
                    continue;
                }
                // A flag, taking no value: read before the `--copilot-` words
                // that take one.
                if (args[i] == "--copilot-until-at-rest") {
                    connect_copilot.until_at_rest = true;
                    continue;
                }
                if (args[i].starts_with("--copilot-") && i + 1 < args.size()) {
                    const std::string v(args[i + 1]);
                    const bool of_the_model = args[i] == "--copilot-provider" ||
                                              args[i] == "--copilot-routine" ||
                                              args[i] == "--copilot-thinking" ||
                                              args[i] == "--copilot-model" ||
                                              args[i] == "--copilot-record" ||
                                              args[i] == "--copilot-playback";
                    if (of_the_model && !connect_copilot.options) {
                        connect_copilot.options.emplace();
                    }
                    glideslope::frontend::PlayersCopilotOptions scratch;
                    glideslope::frontend::PlayersCopilotOptions& c =
                        of_the_model ? *connect_copilot.options : scratch;
                    if (args[i] == "--copilot-provider") {
                        c.provider = v;
                        connect_copilot.provider_given = true;
                    } else if (args[i] == "--copilot-model") {
                        c.model = v;
                        connect_copilot.provider_given = true;
                    } else if (args[i] == "--copilot-record") {
                        c.record = v;
                    } else if (args[i] == "--copilot-playback") {
                        c.playback = v;
                    } else if (args[i] == "--copilot-thinking") {
                        // For tests: how long, on the session's clock, an
                        // answer is taken after its question - a slow
                        // machine's copilot, built.
                        char* end = nullptr;
                        c.thinking_s = std::strtod(v.c_str(), &end);
                        if (end == v.c_str() || *end != '\0' || !(c.thinking_s >= 0.0) ||
                            !std::isfinite(c.thinking_s)) {
                            std::fprintf(stderr,
                                         "glideslope_cli: --copilot-thinking wants a number of "
                                         "seconds, not '%s'\n",
                                         v.c_str());
                            return 2;
                        }
                    } else if (args[i] == "--copilot-routine") {
                        char* end = nullptr;
                        c.routine_s = std::strtod(v.c_str(), &end);
                        if (end == v.c_str() || *end != '\0' || !(c.routine_s > 0.0) ||
                            !std::isfinite(c.routine_s)) {
                            std::fprintf(stderr,
                                         "glideslope_cli: --copilot-routine wants a number of "
                                         "seconds more than nought, not '%s'\n",
                                         v.c_str());
                            return 2;
                        }
                    } else if (args[i] == "--copilot-at") {
                        connect_copilot.at_s = std::strtod(v.c_str(), nullptr);
                    } else if (args[i] == "--copilot-answers") {
                        connect_copilot.answers = std::atoi(v.c_str());
                    } else if (args[i] == "--copilot-stay") {
                        connect_copilot.stay_s = std::strtod(v.c_str(), nullptr);
                    } else {
                        std::fprintf(stderr, "glideslope_cli: what is %s?\n",
                                     std::string(args[i]).c_str());
                        return 2;
                    }
                    ++i;
                    continue;
                }
                // **A route sent as it is** (`--send-route FILE`), at
                // `--copilot-at`: what a client could send that its copilot
                // never checked, for the server to refuse.
                // ...for another player's aircraft (`--route-for-another`),
                // or once its own is a wreck (`--route-when-wrecked`).
                if (args[i] == "--route-for-another") {
                    connect_copilot.route_for_another = true;
                    continue;
                }
                if (args[i] == "--route-when-wrecked") {
                    connect_copilot.route_when_wrecked = true;
                    continue;
                }
                if (args[i] == "--send-route" && i + 1 < args.size()) {
                    connect_copilot.route_file = std::string(args[i + 1]);
                    ++i;
                    continue;
                }
                if (args[i] == "--learnt-landing-at" && i + 1 < args.size()) {
                    connect_learnt.at_s = std::strtod(std::string(args[i + 1]).c_str(), nullptr);
                    ++i;
                    continue;
                }
                if (args[i] == "--until-landed") {
                    connect_learnt.until_landed = true;
                    continue;
                }
                if (args[i] == "--until-answered") {
                    connect_learnt.until_answered = true;
                    continue;
                }
                if (args[i] == "--ask-lesson-at" && i + 2 < args.size()) {
                    connect_lesson.at_s = std::strtod(std::string(args[i + 1]).c_str(), nullptr);
                    connect_lesson.id = std::string(args[i + 2]);
                    i += 2;
                    continue;
                }
                if (args[i] == "--ask-lesson-times" && i + 1 < args.size()) {
                    connect_lesson.times =
                        std::strtoul(std::string(args[i + 1]).c_str(), nullptr, 10);
                    ++i;
                    continue;
                }
                if (args[i] == "--hand-over-at" && i + 1 < args.size()) {
                    hand_over_at_s = std::strtod(std::string(args[i + 1]).c_str(), nullptr);
                    ++i;
                    continue;
                }
                // **The model that plans it handed over**: anthropic, openai
                // or none, either model with `:MODEL`.
                if (args[i] == "--hand-over-model" && i + 1 < args.size()) {
                    try {
                        connect_copilot.hand_over =
                            glideslope::frontend::read_hand_over_model(args[i + 1]);
                    } catch (const std::invalid_argument& e) {
                        std::fprintf(stderr, "glideslope_cli: %s\n", e.what());
                        return 2;
                    }
                    ++i;
                    continue;
                }
                if (args[i] == "--take-over-aircraft" && i + 1 < args.size()) {
                    take_over_aircraft = std::atoi(std::string(args[i + 1]).c_str());
                    ++i;
                    continue;
                }
                if (args[i] == "--once-the-ai-flies-it") {
                    take_over_once_ai = true;
                    continue;
                }
                if (args[i] == "--take-over-at" && i + 1 < args.size()) {
                    take_over_at_s = std::strtod(std::string(args[i + 1]).c_str(), nullptr);
                    ++i;
                    continue;
                }
                if (args[i] == "--watch-ai") {
                    watch_ai = true;
                    continue;
                }
                if (args[i] == "--dive-after" && i + 1 < args.size()) {
                    dive_after_s = std::strtod(std::string(args[i + 1]).c_str(), nullptr);
                    ++i;
                    continue;
                }
                if (args[i] == "--take-back-while-looking") {
                    connect_copilot.take_back_while_looking = true;
                    continue;
                }
                if (args[i] == "--take-back-at" && i + 1 < args.size()) {
                    take_back_at_s = std::strtod(std::string(args[i + 1]).c_str(), nullptr);
                    ++i;
                    continue;
                }
                if (args[i] == "--until-flying-again" && i + 1 < args.size()) {
                    until_flying_again = std::atoi(std::string(args[i + 1]).c_str());
                    ++i;
                    continue;
                }
                if (args[i] == "--key" && i + 1 < args.size()) {
                    secret_hex = std::string(args[i + 1]);
                    ++i;
                    continue;
                }
                if (args[i] == "--heard" && i + 1 < args.size()) {
                    heard_file = std::string(args[i + 1]);
                    ++i;
                    continue;
                }
                if (args[i] == "--after-ready" && i + 1 < args.size()) {
                    ready_file = std::string(args[i + 1]);
                    ++i;
                    continue;
                }
                if (args[i] == "--after" && i + 1 < args.size()) {
                    after_s = std::strtod(std::string(args[i + 1]).c_str(), nullptr);
                    ++i;
                    continue;
                }
                if (args[i] == "--again") {
                    again = true;
                    continue;
                }
                if (args[i] == "--again-when-let-go") {
                    again_when_let_go = true;
                    continue;
                }
                if (args[i] == "--again-from-elsewhere" && i + 1 < args.size()) {
                    again_from_elsewhere = std::string(args[i + 1]);
                    ++i;
                    continue;
                }
                if (args[i] == "--first-from-elsewhere") {
                    first_from_elsewhere = true;
                    continue;
                }
                if (args[i] == "--until-exists" && i + 1 < args.size()) {
                    until_exists = std::string(args[i + 1]);
                    ++i;
                    continue;
                }
                if (args[i] == "--fly") {
                    fly = true;
                    continue;
                }
                stay_s = std::strtod(std::string(args[i]).c_str(), nullptr);
                if (!(stay_s > 0.0)) {
                    std::fprintf(stderr,
                                 "glideslope_cli: connect's seconds must be more "
                                 "than nothing\n");
                    return 2;
                }
            }
            // **Taken back while its copilot looks** needs a copilot that
            // looks: one asked a task, with a routine.
            if (connect_copilot.take_back_while_looking &&
                (!connect_copilot.options || connect_copilot.options->task.empty() ||
                 !(connect_copilot.options->routine_s > 0.0))) {
                std::fprintf(stderr, "glideslope_cli: --take-back-while-looking takes the "
                                     "aircraft back while its copilot has a routine look out, "
                                     "and there is no --copilot with a --copilot-routine\n");
                return 2;
            }
            if ((connect_copilot.route_for_another || connect_copilot.route_when_wrecked) &&
                connect_copilot.route_file.empty()) {
                std::fprintf(stderr, "glideslope_cli: --route-for-another and "
                                     "--route-when-wrecked say how --send-route FILE is sent, "
                                     "and there is none\n");
                return 2;
            }
            // **A hand-over's model is the only copilot**: its aircraft is
            // the server's to say, its words the data's, and its provider
            // the flag's - `--copilot-record`, `--copilot-playback` and
            // `--copilot-routine` say how it is asked.
            if (connect_copilot.hand_over) {
                if (hand_over_at_s < 0.0) {
                    std::fprintf(stderr, "glideslope_cli: --hand-over-model chooses what "
                                         "plans a hand-over, and there is no --hand-over-at\n");
                    return 2;
                }
                const auto& c = connect_copilot.options;
                if (connect_copilot.provider_given || (c && !c->aircraft.empty())) {
                    std::fprintf(stderr, "glideslope_cli: --hand-over-model is its copilot: "
                                         "not with --copilot, --copilot-provider or "
                                         "--copilot-model\n");
                    return 2;
                }
            } else if (connect_copilot.options) {
                if (connect_copilot.options->aircraft.empty()) {
                    std::fprintf(stderr, "glideslope_cli: --copilot-* needs --copilot AIRCRAFT TASK\n");
                    return 2;
                }
                connect_copilot.seat = std::make_unique<glideslope::frontend::PlayersCopilot>(
                    data, *connect_copilot.options);
            }
            if (again_when_let_go && (stay_s <= 0.0 || again || fly)) {
                std::fprintf(stderr, "glideslope_cli: --again-when-let-go needs "
                                     "seconds to listen for, and neither --again "
                                     "nor --fly\n");
                return 2;
            }
            if (again && stay_s <= 0.0) {
                std::fprintf(stderr, "glideslope_cli: --again needs seconds to "
                                     "stay for, or there is nothing to watch\n");
                return 2;
            }
            if (fly && stay_s <= 0.0) {
                std::fprintf(stderr, "glideslope_cli: --fly needs seconds to fly "
                                     "for\n");
                return 2;
            }
            // **Its gear stated, wherever its own pilot flies her**
            // (`connect_gear`), and only there.
            const bool own_pilot = (fly || predict) && !connect_from_held && !connect_stovl_land;
            if (own_pilot && !connect_gear) {
                std::fprintf(stderr, "glideslope_cli: a client that flies her states her "
                                     "gear: --gear up or --gear down\n");
                return 2;
            }
            if (!own_pilot && connect_gear) {
                std::fprintf(stderr, "glideslope_cli: --gear is for its own pilot, with --fly "
                                     "or --predict: --from-held flies the gear the server "
                                     "held her on, and --stovl-land lands her on hers\n");
                return 2;
            }
            if (connect_stovl_off_braked_below_kcas >= 0.0 && connect_stovl_off_braked_at < 0) {
                std::fprintf(stderr, "glideslope_cli: --stovl-off-braked-below needs "
                                     "--stovl-off-braked-at or --stovl-braked-at\n");
                return 2;
            }
            if (connect_until_rolled > 0 && (stay_s <= 0.0 || !fly)) {
                std::fprintf(stderr, "glideslope_cli: --until-rolled needs --fly "
                                     "and seconds to fly for at the most\n");
                return 2;
            }
            if (connect_swaps_since_lever &&
                (connect_flap_lever_at_s < 0.0 || !predict ||
                 (hand_over_at_s < 0.0 && take_back_at_s < 0.0))) {
                std::fprintf(stderr, "glideslope_cli: --swaps-since-lever needs --predict, "
                                     "--flap-lever-at, and a --hand-over-at or --take-back-at\n");
                return 2;
            }
            if (stall_once_rolled && (stay_s <= 0.0 || !fly)) {
                std::fprintf(stderr, "glideslope_cli: --stall-once-rolled needs --fly "
                                     "and seconds to fly for\n");
                return 2;
            }
            if (connect_flood.on && (stay_s <= 0.0 || !fly)) {
                std::fprintf(stderr, "glideslope_cli: --flood needs --fly and seconds to "
                                     "fly for\n");
                return 2;
            }
            if (leave_once_back && (stay_s <= 0.0 || !fly)) {
                std::fprintf(stderr, "glideslope_cli: --leave-once-back needs --fly "
                                     "and seconds to fly for\n");
                return 2;
            }
            if ((forge_leaving || !goodbye) && stay_s <= 0.0) {
                std::fprintf(stderr, "glideslope_cli: --forge-leaving and --no-goodbye "
                                     "need seconds to stay for\n");
                return 2;
            }
            if (connect_nan_at_s >= 0.0 && !predict) {
                std::fprintf(stderr, "glideslope_cli: --test-nan-at needs --predict\n");
                return 2;
            }
            if (connect_begin_held_s > 0.0 && !(predict && connect_from_held)) {
                std::fprintf(stderr,
                             "glideslope_cli: --test-begin-held needs --predict --from-held\n");
                return 2;
            }
            if (connect_air.ground_held_steps > 0 && !predict) {
                std::fprintf(stderr,
                             "glideslope_cli: --test-ground-held-steps needs --predict\n");
                return 2;
            }
            // Before any thread is started, which takes its floating-point
            // environment from this one (platform/nan_trap.hpp).
            if (connect_trap_nan) {
                const bool invalid = glideslope::platform::trap_nan(say_trapped_aircraft);
                std::fprintf(stderr, "glideslope_cli: the NaN trap is set: %s\n",
                             invalid ? "the first NaN made, and an abort"
                                     : "an abort only (no invalid-operation trap here)");
            }
            const int connected = connect_to(std::string(args[1]), std::string(args[2]), stay_s,
                                             again, fly, after_s, secret_hex, heard_file,
                                             until_flying_again, ready_file, predict, track_file,
                                             hand_over_at_s, take_back_at_s, dive_after_s, watch_ai,
                                             again_when_let_go, first_from_elsewhere, until_exists,
                                             take_over_at_s, take_over_aircraft, take_over_once_ai,
                                             long_frame_after_switch, late_update_after_take_over,
                                             goodbye, forge_leaving, stall_once_rolled,
                                             again_from_elsewhere, leave_once_back);
            // **Said when it has gone** (`--done FILE`), for another client
            // in a test to wait on with `--until-exists`.
            if (!done_file.empty()) {
                std::ofstream(done_file, std::ios::app) << "done " << connected << '\n';
            }
            return connected;
        }
        if (args.size() == 1 && args[0] == "air") {
            return air();
        }
        if ((args.size() == 4 || args.size() == 5) && args[0] == "sky") {
            return sky(data, args[1], args[2], args[3], args.size() == 5 ? args[4] : "");
        }
        if (args.size() >= 4 && args[0] == "plan") {
            return plan_command(data, args);
        }
        if (args.size() >= 2 && args[0] == "land") {
            return land(data, args);
        }
        if ((args.size() == 2 || args.size() == 3) && args[0] == "plan-speeds") {
            return plan_speeds(data, args);
        }
        if (args.size() == 1 && args[0] == "lessons") {
            return lessons_command(data);
        }
        if ((args.size() == 2 || args.size() == 3) && args[0] == "lesson") {
            return lesson_command(data, args);
        }
        if (args.size() == 2 && args[0] == "glide-speeds") {
            return glide_speeds(data, args);
        }
        if ((args.size() == 2 || args.size() == 3) && args[0] == "takeoff-speeds") {
            return takeoff_speeds(data, args);
        }
        if (args.size() >= 2 && args[0] == "fly-plan") {
            return fly_plan(data, args);
        }
        if (args.size() >= 8 && args[0] == "fly-copilot") {
            return fly_copilot(data, args);
        }
        if (args.size() == 2 && args[0] == "weather") {
            return weather(std::string(args[1]));
        }
        if ((args.size() == 2 || args.size() == 3) && args[0] == "lakes") {
            return lakes_command(data, std::string(args[1]),
                                 args.size() == 3 ? std::string(args[2]) : std::string());
        }
        if (args.size() == 3 && args[0] == "height") {
            return height(data, args[1], args[2]);
        }
        if ((args.size() == 1 || args.size() == 2) && args[0] == "selftest") {
            return selftest(data, args.size() == 2 ? std::string(args[1]) : "c172p");
        }
    } catch (const std::exception& e) {
        std::fprintf(stderr, "glideslope_cli: %s\n", e.what());
        return 1;
    }

    // No arguments, the wrong number, or a command it does not know: say how to
    // use it, on the error stream, and fail, so a script that typed it wrong
    // finds out.
    print_usage(stderr);
    return 2;
}

int main(int argc, char** argv) {
    // The process ends with its C runtime whole until every other thread has
    // stopped - Windows' own threads too (platform/end_process.hpp).
    const int code = run_program(argc, argv);
    // **Let go of before it ends**: a global, it would otherwise be destroyed
    // only after exit()'s other cleanup, its tile fetcher's thread alive
    // through the TLS library's own (frontend::no_fetcher_left).
    // `--test-keep-ground` keeps it, for the test that sees the check fail
    // without this.
    if (!connect_keep_ground) {
        connect_stovl_ground.reset();
    }
    // And its copilot's seat, a global too, whose ground and model's request
    // fetch on threads of their own.
    connect_copilot.seat.reset();
    glideslope::platform::end_process(
        glideslope::frontend::no_fetcher_left(code, "glideslope_cli"));
}
