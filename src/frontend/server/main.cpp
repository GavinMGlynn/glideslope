// glideslope_server - the server, which owns every aircraft.
//
// **What is not here yet.** The server accepts a handshake, gives the client
// a slot and opens what it seals - but nothing is done with what is opened:
// no input reaches an aircraft and no state goes back. `--store` keeps
// nothing. So a client can connect and be counted, and cannot yet fly.
//
// **`--key` is the server's static X25519 secret.** Given, it is checked and
// used; not given, one is minted. Either way the public half is printed at
// startup, because a client cannot begin an `IK` handshake without it.

#include "copilot/copilot.hpp"
#include "frontend/briefs.hpp"
#include "frontend/held_levers.hpp"
#include "frontend/given_told.hpp"
#include "frontend/law_told.hpp"
#include "frontend/taken_over.hpp"
#include "frontend/players_copilot.hpp"
#include "frontend/route_file.hpp"
#include "frontend/fetchers_left.hpp"
#include "frontend/same_air.hpp"
#include "frontend/server/dashboard.hpp"
#include "frontend/server/window.hpp"
#include "net/asking_read.hpp"
#include "net/budget.hpp"
#include "net/handshake.hpp"
#include "platform/end_process.hpp"
#include "platform/closed_pipes.hpp"
#include "platform/whole_lines.hpp"
#include "platform/no_crash_dialogs.hpp"
#include "net/held_inputs.hpp"
#include "net/inputs.hpp"
#include "net/inside.hpp"
#include "net/keys.hpp"
#include "net/messages.hpp"
#include "net/protocol.hpp"
#include "net/reliable.hpp"
#include "net/sealing.hpp"
#include "net/slots.hpp"
#include "net/state.hpp"
#include "copilot/planner.hpp"
#include "copilot/provider.hpp"
#include "platform/http.hpp"
#include "platform/paths.hpp"
#include "platform/socket.hpp"
#include "platform/store.hpp"
#include "sim/aircraft.hpp"
#include "sim/catalogue.hpp"
#include "sim/crash.hpp"
#include "sim/departure.hpp"
#include "sim/figures.hpp"
#include "sim/lander.hpp"
#include "sim/controller.hpp"
#include "sim/navigator.hpp"
#include "sim/separation.hpp"
#include "sim/fixed_step.hpp"
#include "sim/instructor.hpp"
#include "sim/lesson.hpp"
#include "sim/terrain.hpp"
#include "sim/version.hpp"
#include "world/dem.hpp"
#include "world/geodesy.hpp"
#include "world/download.hpp"
#include "world/runway_ground.hpp"
#include "world/runways.hpp"
#include "world/metar.hpp"
#include "world/weather.hpp"
#include "world/winds_aloft.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cctype>
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <iterator>
#include <limits>
#include <memory>
#include <map>
#include <mutex>
#include <numbers>
#include <optional>
#include <random>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <variant>
#include <vector>

namespace {

// The port the server listens on unless told otherwise. It is this project's
// own, high and unassigned; `docs/REQUIREMENTS.md` names no number.
constexpr std::uint16_t default_port = 47801;
// How many people may fly unless told otherwise.
constexpr int default_players = 4;
// How long a client may be silent before it is let go, seconds.
constexpr double default_timeout_s = 10.0;
// **How often a station's weather is fetched again, and how long a new one
// blends in over**: the client's own, when it flies alone
// (client/flight.hpp) - fifteen minutes, as METARs come at most twice an
// hour, and five, so that no change in the wind is a step.
constexpr double default_weather_refresh_s = 15 * 60.0;
constexpr double default_weather_blend_s = 5 * 60.0;
// A server secret is 32 bytes, written as hexadecimal.
constexpr std::size_t key_hex_length = 64;

// What the server's secret is called in the store. One name, forever: change
// it and every kept key is orphaned and a fresh one minted in its place.
constexpr const char* kept_key_name = "server-secret";
// How often the dashboard is drawn, and how often the settings line is
// repeated when there is no dashboard.
constexpr double dashboard_every_s = 1.0;
// And how often the window is drawn, which answers a click.
constexpr double window_every_s = 0.1;
// The most aircraft a server flies, which is a session's four players.
constexpr std::size_t most_flown = 4;
// How many AI aircraft a server runs unless told otherwise
// (CLAUDE.md: "How many AI aircraft a server runs is a server setting,
// default 4").
constexpr int default_ai = 4;
// The most it will run, so that a number typed wrong cannot ask for
// thousands of flight models.
constexpr int most_ai = 16;
// How far apart the AI aircraft are stacked when they fly one plan, feet:
// twice the vertical minimum they are kept apart by (sim/separation.hpp), so
// that two holding their heights are nowhere near it.
constexpr double ai_stack_ft = glideslope::sim::Separation::layer_ft;

// **How far apart in time AI aircraft planned to take off go**, simulated
// seconds, unless the server is told otherwise (`--ai-spacing`). Two planned
// by different models may well choose the same runway - the CBD orbit's
// recordings both do - and two standing on one threshold collide before
// either has moved. The second is not in the sky until then.
constexpr double default_departure_spacing_s = 90.0;

// An aircraft the server is to fly, and where it starts.
struct Flown {
    std::string id;
    double latitude_deg = 0.0;
    double longitude_deg = 0.0;
    double heading_deg = 0.0; // true; north unless given
};

// **Who plans an AI aircraft's flight**: a language model, asked with the
// server owner's own key, or nobody - and then it flies the plan file.
struct Planner {
    std::string provider; // "openai" or "anthropic"; empty: none
    std::string model;    // empty: the provider's own default
    // A recording to play the answers back from instead of asking, for tests.
    std::filesystem::path playback;
    // Or a file to keep what was asked and answered in (`--hand-over-record`).
    std::filesystem::path record;
};

struct Options {
    int players = default_players;
    std::filesystem::path data;
    std::vector<Flown> fly;
    std::string on_final; // AIRPORT/RUNWAY, or empty
    // How far out the first player on final starts, in nautical miles
    // (`--players-on-final AIRPORT/RUNWAY@MILES`), or, unless said, where
    // her learnt landing's gate holds her thirty seconds
    // (sim::learnt_gate_start_m) - two miles for one with none.
    std::optional<double> on_final_out_nm;
    std::string ai_on_final; // AIRPORT/RUNWAY, or empty
    std::string ai_route;    // a route file for the first AI aircraft, or empty
    int ai = default_ai;
    std::filesystem::path plan;
    // Which AI aircraft, numbered from 1, are planned by a model, and by which;
    // and the task each is given to plan.
    std::map<int, Planner> planners;
    std::filesystem::path task;
    // **Who plans an aircraft the AI is given in the air** - one left by a
    // player who goes (`--on-leave ai`) or by a take-over - with the
    // server's key (`--hand-over-planner`): none unless said.
    Planner hand_over_planner;
    // Simulated seconds between one planned AI aircraft's departure and the
    // next's.
    double ai_spacing_s = default_departure_spacing_s;
    // **A failure to give** (`--fail-engine-at S`): at S seconds on the
    // simulation's clock every player's aircraft flying loses its first
    // engine - what a player's copilot is tested gliding from. Below nought:
    // never.
    double fail_engine_at_s = -1.0;
    // For a test: take this many steps as fast as they go, with nobody
    // joining, and stop - simulated time, not the machine's.
    long long steps = 0;
    // How long to run before stopping, or nothing to run until killed.
    double seconds = 0.0;
    std::uint16_t port = default_port;
    std::filesystem::path store;
    std::string key_hex;
    double timeout_s = default_timeout_s;
    bool headless = false;
    bool dry_run = false;
    bool plain = false;
    // The dashboard in a window instead of the terminal, and the window's
    // test flags.
    bool window = false;
    // Stop once everybody who joined has gone, for tests.
    bool until_empty = false;
    // No fleet at all (`--test-nothing-to-fly`): nobody is given an aircraft
    // and nothing is stepped, so that a test of sessions needs no data.
    bool nothing_to_fly = false;
    // Written once the aircraft are flying, for a test that joins late.
    std::string ready_file;
    // For a test (`--test-converting-file S FILE`): written once a player's
    // STOVL law has been converting her for this long on the session's clock.
    std::string converting_file;
    double converting_for_s = 0.0;
    // For a test that counts a hand-over in steps (`--steps-after-hand-over`):
    // stop once the AI has flown an aircraft in a player's slot for this many
    // steps, and write `stopped_file` as the run ends, for its clients to
    // leave by. Below nought, never.
    std::int64_t steps_after_hand_over = -1;
    std::string stopped_file;
    bool window_dump = false;
    std::string window_shot;
    std::string window_press;
    // A test's operator (`--drop-once-flown`): drops the first player whose
    // input it has flown, as the window's drop button would.
    bool drop_once_flown = false;
    // For a test: the operator's drop sends no goodbye, as though every copy
    // of it were lost on the way.
    bool lose_goodbyes = false;
    // For a test: stop, telling nobody, once a player's input has been
    // flown and the clock is this far on - a server that falls over or is
    // restarted under its players; below nought, never.
    double stop_once_flown_s = -1.0;
    // What becomes of an aircraft when the person flying it goes.
    bool hand_to_ai_on_leave = false;
    // For a test: the least wall time each step takes, so that a server can
    // be put behind real time on any machine, as a loaded runner puts one.
    double test_step_ms = 0.0;
    // For a test: say each step a player's controls change at
    // (`--test-say-controls`), so that a test counts in the server's own
    // steps how long an input it sent was flown.
    bool test_say_controls = false;
    // For a test: **every session's first state update lost on the way**
    // (`--test-first-update-lost`) - not sent, while the reliable messages
    // that go with it are - as a datagram can be: a client then hears what
    // it was told at that moment, a reason it waits among it, before any
    // update.
    bool test_first_update_lost = false;
    // For a test: say each time steps owed are let slip (`--test-say-slipped`,
    // net::CatchingUp), and how many in all.
    bool test_say_slipped = false;
    // For a test: **the backlog each word leaves with** (`--test-say-owed`):
    // as each state update is sent, the steps the server still owes - due
    // by its clock and not yet flown, which it flies on after the word - and
    // those let slip in all. A client placing her first words cannot see
    // them; a test subtracts them from her placement.
    bool test_say_owed = false;
    // For a test: **held up unevenly** (`--test-held-up EVERY_S MS`) - every
    // EVERY_S seconds on the session's clock it runs nothing for a quarter,
    // a half, three quarters and then all of MS milliseconds in turn, as a
    // busy machine holds a server up now and then; zero is never.
    double test_held_up_every_s = 0.0;
    double test_held_up_ms = 0.0;
    // For a test: **a real slip** (`--test-slip EVERY_S STEPS`) - every
    // EVERY_S seconds on the session's clock it runs nothing for a quarter, a
    // half, three quarters and then all of STEPS steps' time in turn, and lets
    // those steps slip rather than catching them up, as a loaded server too
    // slow to catch up does (net::CatchingUp); zero is never.
    double test_slip_every_s = 0.0;
    std::int64_t test_slip_steps = 0;
    // For a test: **a slip at each join** (`--test-slip-at-join`) - with
    // `--test-slip`, one of its slips held as a player given her aircraft on
    // joining first asks for its levers (`WATCH`), before any word with
    // them, as well as those on its clock: a client beginning its prediction
    // on her levers begins on a word the slip has put behind its own clock,
    // however soon it begins. A turn on final given later,
    // while she waited, is not; nor a client that never asks for her levers.
    bool test_slip_at_join = false;
    // For a test: **slips kept past joins** (`--test-slip-past-joins`) -
    // with `--test-slip`, a slip falling due waits until a client that
    // joined on a key with an aircraft already has flown her ten seconds
    // past its join, and while any client is joining (no input of hers
    // applied yet, or admitted under ten seconds ago) or has gone quiet
    // half a second (about to join again). So the slips a test builds fall
    // on the joined client flying - not on the client before her, and not
    // inside the count of a join's steps owed, which is a join test's to
    // build (`--test-slip-at-join`). A 100-step slip in a rejoin's join
    // placed her 98 steps off.
    bool test_slip_past_joins = false;
    // For a test: **a slow giving built** (`--test-hold-giving STEPS`) - as
    // a joining player is given her aircraft, the server runs nothing for
    // STEPS steps' time more, as a debug build loading her terrain does
    // (2.6 s here), whatever the build. What is owed for it is caught up or
    // let slip as any hold-up's is (net::CatchingUp). 0, unset, is no hold.
    std::int64_t test_hold_giving_steps = 0;
    // For a test: **a large correction built** (`--test-move-taken-back S
    // M`) - S simulated seconds after a player takes her aircraft back from
    // the AI, the server moves it M metres up, once each take-back, so that
    // her client's prediction is put right by about that much, away from any
    // switch. Never in play: the server moves no person's aircraft. Below
    // nought, never.
    double test_move_taken_back_s = -1.0;
    double test_move_taken_back_m = 0.0;
    // For a test: **an AI's flap lever moved** (`--test-ai-flap-lever S
    // LEVER`) - from S simulated seconds, every aircraft of the server's own
    // AI (never a player's, handed over or not) is flown with its flap lever
    // at LEVER, so that an S.23's motor is winding her flaps when a client
    // takes her over. Below nought, never.
    double test_ai_flap_lever_s = -1.0;
    double test_ai_flap_lever = 0.0;
    // For a test: **an AI's gear cycled** (`--test-ai-gear-cycles`) - every
    // aircraft of the server's own AI (never a player's) whose gear retracts
    // has her gear lever put down when her gear is up, and up when it is
    // down, so that it is always moving: her lever up says she is
    // retracting it, for a client to take her over then.
    bool test_ai_gear_cycles = false;
    // For a test: how fast the simulation's clock runs against real time,
    // set - a server behind real time by a fixed factor, the same on every
    // machine fast enough to keep up with it, where one put behind by
    // sleeping (`test_step_ms`) is as far behind as the machine is slow.
    double test_pace = 1.0;
    // For a test: putting her back where a lesson begins, for her own turn,
    // fails as a trim can (`--test-put-back-fails`).
    bool test_put_back_fails = false;
    // For a test: at S seconds on the session's clock, run nothing for MS
    // milliseconds, as a machine that stops it does (`--test-stopped-once S
    // MS`), and a client told the same moment is stopped with it; negative
    // is never.
    double test_stopped_at_s = -1.0;
    double test_stopped_ms = 0.0;
    // For a test: the fleet's first steps take at least MS milliseconds more,
    // as a debug server's start does on a loaded machine
    // (`--test-slow-start MS`).
    double test_slow_start_ms = 0.0;
    // For a test: nowhere to teach a lesson found until the server ends
    // (`--test-hold-lesson-places`).
    bool test_hold_lesson_places = false;
    // For a test: a wreck does not fly again until this many players have
    // been given aircraft (`--test-wreck-waits-for-joins N`), so that a
    // join during a wreck is built on that event, not on its five seconds.
    int test_wreck_waits_for_joins = 0;
    // Whether a player may take over an aircraft the AI is flying.
    bool take_over = true;
    // **The weather the server flies, and sends every client** (REQUIREMENTS
    // 6.3): a station's, fetched and fetched again (`--weather`), or a METAR
    // given whole, observed at `--station` (`--metar`), or none - still air.
    std::string weather_station;
    // `--weather around`: the stations around every aircraft, wherever it
    // goes (world::fetch_stations_weather).
    bool weather_around = false;
    std::string metar;
    std::optional<std::array<double, 3>> station; // latitude, longitude, metres
    // For a test: at `metar_then_s` on the session's clock, this METAR
    // instead, as a fetch again would bring (`--metar-then S REPORT`).
    double metar_then_s = -1.0;
    std::string metar_then;
    // For a test: written once that METAR has taken over, so that a client
    // can join while it blends in (`--changed-file FILE`).
    std::string changed_file;
    // For a test: the air flown, said at the points in `say_air_points` to
    // `say_air` as the server stops (`--test-say-air POINTS FILE`,
    // frontend::air_at_points) - to compare with a client's to the last bit.
    std::string say_air_points;
    std::string say_air;
    double weather_blend_s = default_weather_blend_s;
    double weather_refresh_s = default_weather_refresh_s;
};

void print_usage(std::FILE* out) {
    std::fputs(
        "usage: glideslope_server [OPTION]...\n"
        "\n"
        "  --players N        how many people may fly, 1 to 4 (default 4)\n"
        "  --port N           the UDP port to listen on (default 47801). 0 asks\n"
        "                     the system for any free port, and the server prints\n"
        "                     the one it got, which is what a test wants\n"
        "  --store FILE       an SQLite file where the server's key is kept, so\n"
        "                     that it survives a restart. Made if absent.\n"
        "  --key HEX          the server's secret, 64 hexadecimal characters. Without\n"
        "                     one a fresh key is minted; either way the public half is\n"
        "                     printed at startup, which is what a client needs\n"
        "  --timeout SECONDS  how long a client may be silent (default 10)\n"
        "  --headless         no dashboard; print the settings and run\n"
        "  --data DIR         read data from DIR instead of data/ beside the program\n"
        "  --fly ID@LAT,LON[,HEADING]  fly this aircraft from here, pointing north\n"
        "                     or HEADING; may be given up to four\n"
        "                     times, and the server flies them all at 120 Hz over\n"
        "                     the collision terrain wherever on Earth they are\n"
        "  --players-on-final AIRPORT/RUNWAY[@MILES]  each player starts on the\n"
        "                     final approach to that runway end - 'YSSY/16R' -\n"
        "                     trimmed at the aeroplane's approach speed with the\n"
        "                     landing flap: the first MILES out (0.5 to 10), or\n"
        "                     by default where the gate the learnt landing is\n"
        "                     offered at holds her for 30 s left alone (its\n"
        "                     middle, two miles, for an aeroplane without one);\n"
        "                     a player joining while another player's aircraft is\n"
        "                     flying within 3 miles of where she would start waits,\n"
        "                     with no aircraft, until it is 3 miles on or landed\n"
        "  --ai-route FILE    the first AI aircraft flying the plan file is given\n"
        "                     this route at once, as a player's copilot's route\n"
        "                     is: checked against it and flown, or refused and\n"
        "                     said (for tests; a route file as the command-line\n"
        "                     client sends one)\n"
        "  --ai-on-final AIRPORT/RUNWAY  the first AI aircraft flying the plan file\n"
        "                     starts on final to that runway end instead, three\n"
        "                     miles out, and is landed: handed to the learnt landing\n"
        "                     at its gate if its aeroplane has one, or else by the\n"
        "                     approach autopilot. The rest fly the plan\n"
        "  --ai N             how many AI aircraft the server runs (default 4); with\n"
        "                     0 it flies its players alone\n"
        "  --plan FILE        the flight plan they fly (default plans/ in the data)\n"
        "  --ai-planner N=WHO[:MODEL]  AI aircraft N, from 1, is planned by WHO:\n"
        "                     'anthropic' or 'openai', asked with the server's own\n"
        "                     key, or 'none', the plan file. A model with no key is\n"
        "                     refused, said, and the aircraft flies the plan file.\n"
        "                     May be given once for each AI aircraft\n"
        "  --hand-over-planner WHO[:MODEL]  an aircraft the AI is given in the\n"
        "                     air - left by a player who goes (--on-leave ai) or\n"
        "                     by a take-over - is planned from where it is by\n"
        "                     WHO, 'anthropic' or 'openai', asked with the\n"
        "                     server's own key, or 'none' (the default): it flies\n"
        "                     the plan file, left by a player, or holds its\n"
        "                     course, left by a take-over. A model with no key is\n"
        "                     refused, said, and it flies as with none\n"
        "  --hand-over-playback FILE  that model is not asked: its answers are\n"
        "                     played back from FILE, a recording, for tests\n"
        "  --hand-over-record FILE  what that model is asked and answers is kept\n"
        "                     in FILE, a recording\n"
        "  --ai-task FILE     what the models are asked to plan (default\n"
        "                     tasks/sydney-cbd-orbit.task in the data)\n"
        "  --ai-playback N=FILE  AI aircraft N's model is not asked: its answers\n"
        "                     are played back from FILE, a recording, for tests\n"
        "  --fail-engine-at S at S simulated seconds, every player's aircraft\n"
        "                     flying loses its first engine (for tests)\n"
        "  --ai-spacing S     simulated seconds between one planned AI aircraft's\n"
        "                     take-off and the next's (default 90)\n"
        "  --weather STATION  fly the weather now at STATION, an airfield's four\n"
        "                     letters: its METAR and the forecast above it, fetched\n"
        "                     again every --weather-refresh seconds (default 900)\n"
        "                     and blended in over --weather-blend (default 300).\n"
        "                     Every client is sent it, and flies it\n"
        "  --weather around   fly the weather of the stations around every\n"
        "                     aircraft, the nearer's: those within 200 km of each,\n"
        "                     found again every --weather-refresh and whenever an\n"
        "                     aircraft has flown 50 km from where they were found\n"
        "  --metar REPORT     fly the weather this METAR reports, observed on the\n"
        "                     ground at --station LAT,LON[,METRES] (by default where\n"
        "                     the first aircraft is, or with none the plan starts,\n"
        "                     at sea level)\n"
        "  --metar-then S REPORT  with --metar: at S seconds on the session's clock,\n"
        "                     this METAR instead, as a fetch again would bring\n"
        "                     (for tests). Without --weather or --metar, still air\n"
        "  --changed-file FILE  write FILE once --metar-then's METAR has taken\n"
        "                     over - for a test that joins while it blends in\n"
        "  --test-say-air POINTS FILE  as it stops, write to FILE the air flown at\n"
        "                     each of POINTS' lines, TIME LAT LON HEIGHT, to the\n"
        "                     last bit - for a test comparing a client's with it\n"
        "  --seconds N        stop after N seconds instead of running until killed\n"
        "  --until-empty      stop once every client that joined has gone and been\n"
        "                     let go - for a test, which then waits on its clients\n"
        "                     rather than on the machine's speed\n"
        "  --ready-file FILE  write FILE once the aircraft are built and flying -\n"
        "                     for a test that must join a session under way\n"
        "  --test-converting-file S FILE  write FILE once a player's STOVL law has\n"
        "                     been converting her for S seconds of the session's\n"
        "                     clock, for a test that takes her back then\n"
        "  --no-take-over     players may not take over an AI's aircraft (they\n"
        "                     may, unless told this)\n"
        "  --on-leave WHAT    what becomes of an aircraft when the person flying\n"
        "                     it goes: 'remove' takes it out of the sky (the\n"
        "                     default), 'ai' hands it to an AI pilot flying the\n"
        "                     server's plan\n"
        "  --plain            draw the dashboard as plain text, without the escape\n"
        "                     codes that clear the screen, so that a test can read\n"
        "                     it. Not with --headless, which has no dashboard\n"
        "  --window           draw the dashboard in a window instead of the\n"
        "                     terminal, with a button to drop each player; closing\n"
        "                     it stops the server. Needs a display: without this\n"
        "                     the server needs none, as a host in the cloud has\n"
        "  --window-dump      with --window: at the end, print what the window\n"
        "                     drew and what the terminal would have, for tests\n"
        "  --window-shot FILE with --window: at the end, write its last frame as a\n"
        "                     BMP\n"
        "  --window-press LABEL  with --window: press this button - 'drop 0' - the\n"
        "                     first time it is drawn, for tests\n"
        "  --drop-once-flown  drop the first player whose input has been flown, as\n"
        "                     the drop button would, for tests\n"
        "  --lose-goodbyes    send no goodbye at a drop, as though every copy were\n"
        "                     lost on the way, for tests\n"
        "  --stop-once-flown S  stop, telling nobody, once a player's input has\n"
        "                     been flown and S seconds of the simulation have gone,\n"
        "                     as a server restarted under its players, for tests\n"
        "  --steps-after-hand-over N  stop once the AI has flown a player's\n"
        "                     aircraft for N steps, for tests\n"
        "  --stopped-file FILE  write FILE as the run ends, for tests\n"
        "  --steps N          take N steps as fast as they go, with nobody joining,\n"
        "                     then stop - simulated time, for a test\n"
        "  --test-say-controls  say each step a player's controls change at,\n"
        "                     for a test to count steps flown on an input\n"
        "  --test-nothing-to-fly  fly nothing at all, nobody given an aircraft, for\n"
        "                     a test of sessions alone (with --ai 0 and no --fly)\n"
        "  --test-first-update-lost  send no session its first state update,\n"
        "                     as though it were lost, for a test\n"
        "  --test-step-ms MS  make every step take at least MS milliseconds, so\n"
        "                     that a test can put the server behind real time\n"
        "  --test-pace F      run the simulation's clock at F times real time, above\n"
        "                     0 and at most 16: a server behind by a set factor,\n"
        "                     or ahead, for tests - until a lesson is handed\n"
        "                     over to its person, then at real time\n"
        "  --test-put-back-fails  putting her back where a lesson begins, for\n"
        "                     her own turn, fails as a trim can (for tests)\n"
        "  --test-stopped-once S MS  run nothing for MS milliseconds at S\n"
        "                     seconds on the session's clock, as a machine\n"
        "                     that stops it does, for tests\n"
        "  --test-hold-lesson-places  find nowhere to teach a lesson until the\n"
        "                     server ends, as the slowest of tiles would, for\n"
        "                     tests\n"
        "  --test-slow-start MS  make the fleet's first steps take MS\n"
        "                     milliseconds more, as a slow machine's start\n"
        "                     does, for tests\n"
        "  --test-wreck-waits-for-joins N  no wreck flies again until N players\n"
        "                     have been given aircraft, for tests\n"
        "  --test-held-up EVERY_S MS  every EVERY_S seconds on the session's\n"
        "                     clock run nothing for a quarter, a half, three\n"
        "                     quarters, then all of MS milliseconds in turn, as\n"
        "                     a busy machine holds it up, for tests\n"
        "  --test-slip EVERY_S STEPS  every EVERY_S seconds on the session's\n"
        "                     clock run nothing for a quarter, a half, three\n"
        "                     quarters, then all of STEPS steps' time in turn,\n"
        "                     and let them slip, for tests\n"
        "  --test-slip-past-joins  with --test-slip, hold its slips until a\n"
        "                     client joined on a key with an aircraft flies\n"
        "                     ten seconds past its join, and while any is\n"
        "                     joining or quiet, for tests\n"
        "  --test-slip-at-join  with --test-slip, hold one of its slips too\n"
        "                     as each player joining first asks for her own\n"
        "                     aircraft's levers, before any word with them,\n"
        "                     for tests\n"
        "  --test-hold-giving STEPS  as a joining player is given her aircraft,\n"
        "                     or joins on a key that has one already, run\n"
        "                     nothing for STEPS steps' time more, for tests\n"
        "  --test-say-slipped  say each time steps owed are let slip, for tests\n"
        "  --test-say-owed   say the steps owed as each state update is sent,\n"
        "                     for tests\n"
        "  --test-move-taken-back S M  S simulated seconds after a player takes\n"
        "                     her aircraft back, move it M metres up, once: a\n"
        "                     correction built for her prediction, for tests\n"
        "  --test-ai-flap-lever S LEVER  from S simulated seconds, fly every AI\n"
        "                     aircraft of the server's own (never a player's)\n"
        "                     with its flap lever at LEVER, 0 to 1, for tests\n"
        "  --test-ai-gear-cycles  fly every AI aircraft of the server's own\n"
        "                     (never a player's) with her gear lever down when\n"
        "                     her gear is up and up when it is down, for tests\n"
        "  --dry-run          print the settings and exit without binding\n"
        "  --version          print the version\n"
        "  --help             print this\n"
        "\n"
        "A fifth player is refused: the session is full at --players.\n",
        out);
}

// What is wrong with an option, in words a person can act on, or empty if
// nothing is.
std::string wrong_with(const Options& o) {
    if (o.players < 1 || o.players > 4) {
        return "--players is " + std::to_string(o.players) +
               ", and a session is 1 to 4 players";
    }
    if (o.fly.size() > most_flown) {
        return "--fly was given " + std::to_string(o.fly.size()) +
               " times, and a session holds at most " + std::to_string(most_flown) +
               " aircraft";
    }
    if (o.ai < 0 || o.ai > most_ai) {
        return "--ai is " + std::to_string(o.ai) + ", and a server runs 0 to " +
               std::to_string(most_ai) + " AI aircraft";
    }
    for (const auto& [n, p] : o.planners) {
        if (n < 1 || n > o.ai) {
            return "--ai-planner names AI aircraft " + std::to_string(n) + ", and there are " +
                   std::to_string(o.ai) + ", numbered from 1";
        }
        if (p.provider.empty() && !p.playback.empty()) {
            return "--ai-playback " + std::to_string(n) +
                   " plays back a model's answers, and --ai-planner gives that aircraft none";
        }
    }
    if (!o.task.empty() && std::none_of(o.planners.begin(), o.planners.end(), [](const auto& p) {
            return !p.second.provider.empty();
        })) {
        return "--ai-task is what a model is asked to plan, and --ai-planner gives no AI "
               "aircraft a model";
    }
    if (o.hand_over_planner.provider.empty() &&
        (!o.hand_over_planner.playback.empty() || !o.hand_over_planner.record.empty())) {
        return "--hand-over-playback and --hand-over-record are a model's answers, and "
               "--hand-over-planner gives none";
    }
    if (!o.hand_over_planner.provider.empty() && !o.hand_to_ai_on_leave && !o.take_over) {
        return "--hand-over-planner plans an aircraft left to the AI by a player who goes "
               "(--on-leave ai) or by a take-over, and this server allows neither";
    }
    if (!o.hand_over_planner.playback.empty() && !o.hand_over_planner.record.empty()) {
        return "--hand-over-playback asks nobody, so there is nothing for --hand-over-record "
               "to keep";
    }
    if (!std::isfinite(o.ai_spacing_s) || o.ai_spacing_s < 0.0) {
        return "--ai-spacing is " + std::to_string(o.ai_spacing_s) +
               ", and a length of time is a number, not negative";
    }
    if ((!o.weather_station.empty() || o.weather_around) && !o.metar.empty()) {
        return "--weather fetches a station's METAR and --metar gives one; the server "
               "flies one weather";
    }
    if (o.station && o.metar.empty()) {
        return "--station says where a --metar is observed";
    }
    if (!o.metar_then.empty() && o.metar.empty()) {
        return "--metar-then changes a --metar, and there is none";
    }
    if (o.weather_refresh_s <= 0.0 && (!o.weather_station.empty() || o.weather_around)) {
        return "--weather-refresh is how often the weather is fetched again, and it is "
               "more than nought seconds";
    }
    if (o.steps < 0) {
        return "--steps is " + std::to_string(o.steps) + ", and a number of steps is not negative";
    }
    if (o.steps > 0 && (o.seconds > 0.0 || o.until_empty || o.window)) {
        return "--steps runs with nobody joining and stops, so --seconds, --until-empty "
               "and --window say nothing with it";
    }
    if (o.window && o.headless) {
        return "--window draws the dashboard in a window and --headless has none, "
               "so the two together say nothing";
    }
    if (o.window && o.plain) {
        return "--plain is how the terminal's dashboard is drawn, and --window draws "
               "it in a window instead";
    }
    if (o.nothing_to_fly && (o.ai > 0 || !o.fly.empty())) {
        return "--test-nothing-to-fly flies nothing, so it wants --ai 0 and no --fly";
    }
    if (o.test_slip_past_joins && o.test_slip_every_s <= 0.0) {
        return "--test-slip-past-joins keeps --test-slip's slips clear of joins, and there "
               "is none without it";
    }
    if (o.test_slip_at_join && o.test_slip_every_s <= 0.0) {
        return "--test-slip-at-join holds one of --test-slip's slips at each join, and there "
               "is none without it";
    }
    // **A held giving under the timeout, beside other players**: nothing is
    // read while it is held, so a hold as long as `--timeout` can let
    // another client go for a silence the server made. With one player
    // there is no other, and the joiner's own silence is counted from her
    // answer: a hold past the timeout is how a test builds that.
    if (o.test_hold_giving_steps > 0 && o.players > 1 &&
        static_cast<double>(o.test_hold_giving_steps) >=
            o.timeout_s * static_cast<double>(glideslope::sim::steps_per_second)) {
        return "--test-hold-giving holds the server up as long as its --timeout or longer, "
               "and every other client would be let go: that wants --players 1";
    }
    if (o.lose_goodbyes && !o.drop_once_flown) {
        return "--lose-goodbyes loses the goodbyes of --drop-once-flown's drop, and there is "
               "none without it";
    }
    if (!o.window && (o.window_dump || !o.window_shot.empty() || !o.window_press.empty())) {
        return "--window-dump, --window-shot and --window-press are about the window, "
               "and there is none without --window";
    }
    if (o.plain && o.headless) {
        return "--plain draws the dashboard and --headless has none, so the two "
               "together say nothing";
    }
    if (o.seconds < 0.0) {
        return "--seconds is " + std::to_string(o.seconds) +
               ", and a length of time is not negative";
    }
    if (o.timeout_s <= 0.0) {
        return "--timeout is " + std::to_string(o.timeout_s) +
               " seconds, and it must be more than nothing";
    }
    if (!o.key_hex.empty()) {
        if (o.key_hex.size() != key_hex_length) {
            return "--key is " + std::to_string(o.key_hex.size()) +
                   " characters, and a server secret is " +
                   std::to_string(key_hex_length);
        }
        for (const char c : o.key_hex) {
            if (std::isxdigit(static_cast<unsigned char>(c)) == 0) {
                return std::string("--key has '") + c +
                       "' in it, which is not a hexadecimal digit";
            }
        }
    }
    return {};
}

// Reads a whole number, or nothing if the text is not one.
std::optional<long long> whole(std::string_view text) {
    if (text.empty()) {
        return std::nullopt;
    }
    std::string s(text);
    char* end = nullptr;
    const long long v = std::strtoll(s.c_str(), &end, 10);
    if (end == nullptr || *end != '\0') {
        return std::nullopt;
    }
    return v;
}

std::optional<double> number(std::string_view text) {
    if (text.empty()) {
        return std::nullopt;
    }
    std::string s(text);
    char* end = nullptr;
    const double v = std::strtod(s.c_str(), &end);
    if (end == nullptr || *end != '\0') {
        return std::nullopt;
    }
    return v;
}

// Reads the options. `why` says what was wrong when it answers nothing.
std::optional<Options> parse(const std::vector<std::string_view>& args,
                             std::string& why) {
    Options o;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string_view a = args[i];
        const auto next = [&](std::string_view& out) {
            if (i + 1 >= args.size()) {
                why = std::string(a) + " wants a value after it";
                return false;
            }
            out = args[++i];
            return true;
        };
        std::string_view value;
        if (a == "--headless") {
            o.headless = true;
        } else if (a == "--drop-once-flown") {
            o.drop_once_flown = true;
        } else if (a == "--lose-goodbyes") {
            o.lose_goodbyes = true;
        } else if (a == "--stop-once-flown") {
            if (!next(value)) return std::nullopt;
            const auto n = number(value);
            if (!n || !(*n >= 0.0)) {
                why = "--stop-once-flown wants a number of seconds, not '" + std::string(value) +
                      "'";
                return std::nullopt;
            }
            o.stop_once_flown_s = *n;
        } else if (a == "--window") {
            o.window = true;
        } else if (a == "--until-empty") {
            o.until_empty = true;
        } else if (a == "--test-nothing-to-fly") {
            o.nothing_to_fly = true;
        } else if (a == "--ready-file") {
            if (!next(value)) return std::nullopt;
            o.ready_file = std::string(value);
        } else if (a == "--test-converting-file") {
            if (!next(value)) return std::nullopt;
            const auto n = number(value);
            if (!n || !(*n >= 0.0) || !std::isfinite(*n)) {
                why = "--test-converting-file wants seconds converting, and a file";
                return std::nullopt;
            }
            o.converting_for_s = *n;
            if (!next(value)) return std::nullopt;
            o.converting_file = std::string(value);
        } else if (a == "--steps-after-hand-over") {
            if (!next(value)) return std::nullopt;
            const auto n = whole(value);
            if (!n) {
                why = "--steps-after-hand-over wants a whole number, not '" +
                      std::string(value) + "'";
                return std::nullopt;
            }
            o.steps_after_hand_over = static_cast<std::int64_t>(*n);
        } else if (a == "--stopped-file") {
            if (!next(value)) return std::nullopt;
            o.stopped_file = std::string(value);
        } else if (a == "--changed-file") {
            if (!next(value)) return std::nullopt;
            o.changed_file = std::string(value);
        } else if (a == "--test-say-air") {
            if (!next(value)) return std::nullopt;
            o.say_air_points = std::string(value);
            if (!next(value)) return std::nullopt;
            o.say_air = std::string(value);
        } else if (a == "--test-say-controls") {
            o.test_say_controls = true;
        } else if (a == "--test-first-update-lost") {
            o.test_first_update_lost = true;
        } else if (a == "--test-say-slipped") {
            o.test_say_slipped = true;
        } else if (a == "--test-say-owed") {
            o.test_say_owed = true;
        } else if (a == "--test-slip-past-joins") {
            o.test_slip_past_joins = true;
        } else if (a == "--test-slip-at-join") {
            o.test_slip_at_join = true;
        } else if (a == "--test-hold-giving") {
            if (!next(value)) return std::nullopt;
            const auto steps = whole(value);
            // At most 6,000, 50 s: the longest a debug build here was seen
            // to take is 2.6 s, and a hold must also be under `--timeout`
            // (below).
            if (!steps || *steps < 1 || *steps > 6000) {
                why = "--test-hold-giving wants the steps a giving is held up for, 1 to 6000";
                return std::nullopt;
            }
            o.test_hold_giving_steps = *steps;
        } else if (a == "--test-move-taken-back") {
            if (!next(value)) return std::nullopt;
            const auto after = number(value);
            if (!next(value)) return std::nullopt;
            const auto metres = number(value);
            if (!after || !(*after >= 0.0) || !std::isfinite(*after) || !metres ||
                !(*metres > 0.0) || !(*metres <= 100.0)) {
                why = "--test-move-taken-back wants simulated seconds after a take-back, and "
                      "metres up, more than 0 and at most 100";
                return std::nullopt;
            }
            o.test_move_taken_back_s = *after;
            o.test_move_taken_back_m = *metres;
        } else if (a == "--test-ai-flap-lever") {
            if (!next(value)) return std::nullopt;
            const auto from = number(value);
            if (!next(value)) return std::nullopt;
            const auto lever = number(value);
            if (!from || !(*from >= 0.0) || !std::isfinite(*from) || !lever ||
                !(*lever >= 0.0) || !(*lever <= 1.0)) {
                why = "--test-ai-flap-lever wants simulated seconds, and a lever from 0 to 1";
                return std::nullopt;
            }
            o.test_ai_flap_lever_s = *from;
            o.test_ai_flap_lever = *lever;
        } else if (a == "--test-ai-gear-cycles") {
            o.test_ai_gear_cycles = true;
        } else if (a == "--test-slip") {
            if (!next(value)) return std::nullopt;
            const auto every = number(value);
            if (!next(value)) return std::nullopt;
            const auto steps = number(value);
            if (!every || *every <= 0.0 || !steps || *steps < 1.0 || *steps > 400.0) {
                why = "--test-slip wants seconds between and the most steps let slip, 1 to 400";
                return std::nullopt;
            }
            o.test_slip_every_s = *every;
            o.test_slip_steps = static_cast<std::int64_t>(*steps);
        } else if (a == "--test-held-up") {
            if (!next(value)) return std::nullopt;
            const auto every = number(value);
            if (!next(value)) return std::nullopt;
            const auto ms = number(value);
            if (!every || *every <= 0.0 || !ms || *ms < 0.0) {
                why = "--test-held-up wants seconds between and milliseconds held up";
                return std::nullopt;
            }
            o.test_held_up_every_s = *every;
            o.test_held_up_ms = *ms;
        } else if (a == "--test-step-ms") {
            if (!next(value)) return std::nullopt;
            const auto n = number(value);
            if (!n || *n < 0.0) {
                why = "--test-step-ms wants a number of milliseconds, not '" +
                      std::string(value) + "'";
                return std::nullopt;
            }
            o.test_step_ms = *n;
        } else if (a == "--test-put-back-fails") {
            o.test_put_back_fails = true;
        } else if (a == "--test-pace") {
            if (!next(value)) return std::nullopt;
            const auto n = number(value);
            if (!n || !(*n > 0.0) || *n > 16.0) {
                why = "--test-pace wants a factor of real time above 0 and at most 16, not '" +
                      std::string(value) + "'";
                return std::nullopt;
            }
            o.test_pace = *n;
        } else if (a == "--test-stopped-once") {
            if (!next(value)) return std::nullopt;
            const auto at = number(value);
            if (!next(value)) return std::nullopt;
            const auto ms = number(value);
            if (!at || *at < 0.0 || !ms || *ms < 0.0) {
                why = "--test-stopped-once wants seconds in and milliseconds stopped";
                return std::nullopt;
            }
            o.test_stopped_at_s = *at;
            o.test_stopped_ms = *ms;
        } else if (a == "--test-wreck-waits-for-joins") {
            if (!next(value)) return std::nullopt;
            const auto n = number(value);
            if (!n || *n < 0.0 || *n > 1000.0 || *n != std::floor(*n)) {
                why = "--test-wreck-waits-for-joins wants a whole number of joins";
                return std::nullopt;
            }
            o.test_wreck_waits_for_joins = static_cast<int>(*n);
        } else if (a == "--test-hold-lesson-places") {
            o.test_hold_lesson_places = true;
        } else if (a == "--test-slow-start") {
            if (!next(value)) return std::nullopt;
            const auto ms = number(value);
            if (!ms || *ms < 0.0) {
                why = "--test-slow-start wants milliseconds";
                return std::nullopt;
            }
            o.test_slow_start_ms = *ms;
        } else if (a == "--window-dump") {
            o.window_dump = true;
        } else if (a == "--window-shot") {
            if (!next(value)) return std::nullopt;
            o.window_shot = std::string(value);
        } else if (a == "--window-press") {
            if (!next(value)) return std::nullopt;
            o.window_press = std::string(value);
        } else if (a == "--dry-run") {
            o.dry_run = true;
        } else if (a == "--no-take-over") {
            o.take_over = false;
        } else if (a == "--on-leave") {
            if (!next(value)) return std::nullopt;
            if (value == "remove") {
                o.hand_to_ai_on_leave = false;
            } else if (value == "ai") {
                o.hand_to_ai_on_leave = true;
            } else {
                why = "--on-leave wants 'remove' or 'ai', not '" +
                      std::string(value) + "'";
                return std::nullopt;
            }
        } else if (a == "--plain") {
            o.plain = true;
        } else if (a == "--players") {
            if (!next(value)) return std::nullopt;
            const auto n = whole(value);
            if (!n) {
                why = "--players wants a whole number, not '" + std::string(value) + "'";
                return std::nullopt;
            }
            o.players = static_cast<int>(std::clamp<long long>(*n, -1000, 1000));
        } else if (a == "--port") {
            if (!next(value)) return std::nullopt;
            const auto n = whole(value);
            if (!n || *n < 0 || *n > 65535) {
                why = "--port wants a number from 0 to 65535, not '" +
                      std::string(value) + "'";
                return std::nullopt;
            }
            o.port = static_cast<std::uint16_t>(*n);
        } else if (a == "--store") {
            if (!next(value)) return std::nullopt;
            o.store = std::filesystem::path(std::string(value));
        } else if (a == "--key") {
            if (!next(value)) return std::nullopt;
            o.key_hex = std::string(value);
        } else if (a == "--data") {
            if (!next(value)) return std::nullopt;
            o.data = std::filesystem::path(std::string(value));
        } else if (a == "--ai") {
            if (!next(value)) return std::nullopt;
            const auto n = whole(value);
            if (!n) {
                why = "--ai wants a whole number, not '" + std::string(value) + "'";
                return std::nullopt;
            }
            o.ai = static_cast<int>(std::clamp<long long>(*n, -1000, 1000));
        } else if (a == "--plan") {
            if (!next(value)) return std::nullopt;
            o.plan = std::filesystem::path(std::string(value));
        } else if (a == "--ai-planner" || a == "--ai-playback") {
            if (!next(value)) return std::nullopt;
            const std::string spec(value);
            const std::size_t equals = spec.find('=');
            const auto n = whole(spec.substr(0, equals == std::string::npos ? 0 : equals));
            if (!n || equals + 1 >= spec.size()) {
                why = std::string(a) + " wants N=" +
                      (a == "--ai-planner" ? "WHO[:MODEL]" : "FILE") + ", not '" + spec + "'";
                return std::nullopt;
            }
            const int number = static_cast<int>(std::clamp<long long>(*n, -1000, 1000));
            const std::string what = spec.substr(equals + 1);
            if (a == "--ai-playback") {
                o.planners[number].playback = std::filesystem::path(what);
            } else {
                const std::size_t colon = what.find(':');
                const std::string who = what.substr(0, colon);
                if (who != "anthropic" && who != "openai" && who != "none") {
                    why = "--ai-planner wants anthropic, openai or none, not '" + who + "'";
                    return std::nullopt;
                }
                Planner& p = o.planners[number];
                p.provider = who == "none" ? std::string() : who;
                p.model = colon == std::string::npos ? std::string() : what.substr(colon + 1);
            }
        } else if (a == "--hand-over-planner") {
            if (!next(value)) return std::nullopt;
            try {
                const glideslope::frontend::HandOverModel m =
                    glideslope::frontend::read_hand_over_model(value);
                o.hand_over_planner.provider = m.provider;
                o.hand_over_planner.model = m.model;
            } catch (const std::invalid_argument& e) {
                why = std::string("--hand-over-planner: ") + e.what();
                return std::nullopt;
            }
        } else if (a == "--hand-over-playback") {
            if (!next(value)) return std::nullopt;
            o.hand_over_planner.playback = std::filesystem::path(std::string(value));
        } else if (a == "--hand-over-record") {
            if (!next(value)) return std::nullopt;
            o.hand_over_planner.record = std::filesystem::path(std::string(value));
        } else if (a == "--ai-task") {
            if (!next(value)) return std::nullopt;
            o.task = std::filesystem::path(std::string(value));
        } else if (a == "--weather") {
            if (!next(value)) return std::nullopt;
            o.weather_station = std::string(value);
            if (o.weather_station == "around") {
                o.weather_station.clear();
                o.weather_around = true;
            } else if (o.weather_station.size() != 4 ||
                !std::all_of(o.weather_station.begin(), o.weather_station.end(), [](char c) {
                    return std::isalnum(static_cast<unsigned char>(c)) != 0;
                })) {
                why = "--weather wants a station's four letters, not '" + std::string(value) + "'";
                return std::nullopt;
            }
        } else if (a == "--metar" || a == "--metar-then") {
            if (a == "--metar-then") {
                if (!next(value)) return std::nullopt;
                const auto n = number(value);
                if (!n || !(*n >= 0.0)) {
                    why = "--metar-then wants a number of seconds, not '" + std::string(value) + "'";
                    return std::nullopt;
                }
                o.metar_then_s = *n;
            }
            if (!next(value)) return std::nullopt;
            try {
                (void)glideslope::world::parse_metar(value);
            } catch (const glideslope::world::MetarError& e) {
                why = std::string(a) + " is not a METAR: " + e.what();
                return std::nullopt;
            }
            (a == "--metar" ? o.metar : o.metar_then) = std::string(value);
        } else if (a == "--station") {
            if (!next(value)) return std::nullopt;
            std::array<double, 3> at{0.0, 0.0, 0.0};
            std::string rest(value);
            std::size_t got = 0;
            for (; got < 3 && !rest.empty(); ++got) {
                const std::size_t comma = rest.find(',');
                const auto n = number(rest.substr(0, comma));
                if (!n) {
                    got = 0;
                    break;
                }
                at[got] = *n;
                rest = comma == std::string::npos ? "" : rest.substr(comma + 1);
            }
            if (got < 2 || !rest.empty() || std::abs(at[0]) > 90.0 || std::abs(at[1]) > 180.0) {
                why = "--station wants LAT,LON or LAT,LON,METRES, not '" + std::string(value) + "'";
                return std::nullopt;
            }
            o.station = at;
        } else if (a == "--weather-blend" || a == "--weather-refresh") {
            if (!next(value)) return std::nullopt;
            const auto n = number(value);
            if (!n || !(*n >= 0.0) || !std::isfinite(*n)) {
                why = std::string(a) + " wants a number of seconds, not '" + std::string(value) + "'";
                return std::nullopt;
            }
            (a == "--weather-blend" ? o.weather_blend_s : o.weather_refresh_s) = *n;
        } else if (a == "--fail-engine-at") {
            if (!next(value)) return std::nullopt;
            const auto n = number(value);
            if (!n || !(*n >= 0.0)) {
                why = "--fail-engine-at wants a number of seconds, not '" + std::string(value) + "'";
                return std::nullopt;
            }
            o.fail_engine_at_s = *n;
        } else if (a == "--ai-spacing") {
            if (!next(value)) return std::nullopt;
            const auto n = number(value);
            if (!n) {
                why = "--ai-spacing wants a number of seconds, not '" + std::string(value) + "'";
                return std::nullopt;
            }
            o.ai_spacing_s = *n;
        } else if (a == "--steps") {
            if (!next(value)) return std::nullopt;
            const auto n = whole(value);
            if (!n) {
                why = "--steps wants a whole number, not '" + std::string(value) + "'";
                return std::nullopt;
            }
            o.steps = *n;
        } else if (a == "--seconds") {
            if (!next(value)) return std::nullopt;
            const auto n = number(value);
            if (!n) {
                why = "--seconds wants a number of seconds, not '" +
                      std::string(value) + "'";
                return std::nullopt;
            }
            o.seconds = *n;
        } else if (a == "--players-on-final") {
            if (!next(value)) return std::nullopt;
            std::string spec(value);
            // **And how far out, if said** (`@MILES`): half a mile to ten.
            // A test that flies her thirty seconds down the final and asks
            // whether she is still at the learnt landing's gate starts her
            // near its far edge, since from its middle she has flown out of
            // its near one by then (client_stays_at_gate.cmake).
            if (const std::size_t at = spec.find('@'); at != std::string::npos) {
                const auto miles = number(std::string_view(spec).substr(at + 1));
                if (!miles || !(*miles >= 0.5 && *miles <= 10.0)) {
                    why = "--players-on-final wants its miles out from 0.5 to 10, "
                          "'YSSY/16R@2.35', not '" + spec + "'";
                    return std::nullopt;
                }
                o.on_final_out_nm = *miles;
                spec.resize(at);
            }
            const std::size_t slash = spec.find('/');
            if (slash == std::string::npos || slash == 0 || slash + 1 == spec.size()) {
                why = "--players-on-final wants AIRPORT/RUNWAY, 'YSSY/16R', not '" + spec + "'";
                return std::nullopt;
            }
            o.on_final = spec;
        } else if (a == "--ai-route") {
            if (!next(value)) return std::nullopt;
            o.ai_route = value;
        } else if (a == "--ai-on-final") {
            if (!next(value)) return std::nullopt;
            const std::string spec(value);
            const std::size_t slash = spec.find('/');
            if (slash == std::string::npos || slash == 0 || slash + 1 == spec.size()) {
                why = "--ai-on-final wants AIRPORT/RUNWAY, 'YSSY/16R', not '" + spec + "'";
                return std::nullopt;
            }
            o.ai_on_final = spec;
        } else if (a == "--fly") {
            if (!next(value)) return std::nullopt;
            // ID@LAT,LON[,HEADING] - the aircraft, where it starts, and which
            // way it points: north unless told.
            const std::string spec(value);
            const std::size_t at = spec.find('@');
            const std::size_t comma = spec.find(',', at == std::string::npos ? 0 : at);
            if (at == std::string::npos || comma == std::string::npos || at == 0) {
                why = "--fly wants ID@LAT,LON[,HEADING], not '" + spec + "'";
                return std::nullopt;
            }
            Flown f;
            f.id = spec.substr(0, at);
            const std::size_t third = spec.find(',', comma + 1);
            const auto lat = number(spec.substr(at + 1, comma - at - 1));
            const auto lon = number(spec.substr(
                comma + 1, third == std::string::npos ? std::string::npos : third - comma - 1));
            if (third != std::string::npos) {
                const auto heading = number(spec.substr(third + 1));
                if (!heading || *heading < 0.0 || *heading >= 360.0) {
                    why = "--fly wants a heading from 0 to 360, not '" + spec + "'";
                    return std::nullopt;
                }
                f.heading_deg = *heading;
            }
            if (!lat || !lon || *lat < -90.0 || *lat > 90.0 || *lon < -180.0 ||
                *lon > 180.0) {
                why = "--fly wants a latitude and longitude on Earth, not '" + spec + "'";
                return std::nullopt;
            }
            f.latitude_deg = *lat;
            f.longitude_deg = *lon;
            o.fly.push_back(std::move(f));
        } else if (a == "--timeout") {
            if (!next(value)) return std::nullopt;
            const auto n = number(value);
            if (!n) {
                why = "--timeout wants a number of seconds, not '" +
                      std::string(value) + "'";
                return std::nullopt;
            }
            o.timeout_s = *n;
        } else {
            why = "there is no option '" + std::string(a) + "'";
            return std::nullopt;
        }
    }
    why = wrong_with(o);
    if (!why.empty()) {
        return std::nullopt;
    }
    return o;
}

// The settings, as one block, so that a person reading a log can see what the
// server was actually told.
void print_settings(const Options& o, std::FILE* out) {
    std::fprintf(out, "players   %d\n", o.players);
    std::fprintf(out, "port      %u\n", static_cast<unsigned>(o.port));
    std::fprintf(out, "store     %s\n",
                 o.store.empty() ? "(none: a fresh key at every start)"
                                 : o.store.string().c_str());
    std::fprintf(out, "key       %s\n",
                 o.key_hex.empty() ? "(none given: taken from the store, or minted)"
                                   : "given, 64 hexadecimal characters");
    std::fprintf(out, "timeout   %.3f s\n", o.timeout_s);
    std::fprintf(out, "on-leave  %s\n",
                 o.hand_to_ai_on_leave ? "hand the aircraft to an AI pilot"
                                       : "remove the aircraft");
    std::fprintf(out, "dashboard %s\n",
                 o.headless ? "no (--headless)"
                            : (o.window ? "in a window (--window)"
                                        : (o.plain ? "in the terminal, plain text (--plain)"
                                                   : "in the terminal")));
    std::fprintf(out, "seconds   %s\n",
                 o.seconds > 0.0 ? std::to_string(o.seconds).c_str()
                                 : "(until killed)");
    if (o.on_final.empty()) {
        std::fprintf(out, "on final  (no: players start where the plan does)\n");
    } else {
        if (o.on_final_out_nm) {
            std::fprintf(out, "on final  %s, the first %.2f miles out\n", o.on_final.c_str(),
                         *o.on_final_out_nm);
        } else {
            std::fprintf(out, "on final  %s, the first where her gate holds her 30 s\n",
                         o.on_final.c_str());
        }
    }
    std::fprintf(out, "ai final  %s\n",
                 o.ai_on_final.empty() ? "(no: the AI flies its plan)" : o.ai_on_final.c_str());
    std::fprintf(out, "ai route  %s\n",
                 o.ai_route.empty() ? "(no: the AI flies its plan)" : o.ai_route.c_str());
    std::fprintf(out, "ai        %d aircraft\n", o.ai);
    std::fprintf(out, "plan      %s\n",
                 o.plan.empty() ? "(the data's plans/sydney-harbour.plan)"
                                : o.plan.string().c_str());
    for (int n = 1; n <= o.ai; ++n) {
        const auto p = o.planners.find(n);
        if (p == o.planners.end() || p->second.provider.empty()) {
            continue;
        }
        const std::string how = p->second.playback.empty()
                                    ? ", asked with the server's key"
                                    : ", played back from " + p->second.playback.string();
        std::fprintf(out, "planner   AI %d by %s%s%s%s\n", n, p->second.provider.c_str(),
                     p->second.model.empty() ? "" : ", ", p->second.model.c_str(), how.c_str());
    }
    if (std::any_of(o.planners.begin(), o.planners.end(),
                    [](const auto& p) { return !p.second.provider.empty(); })) {
        std::fprintf(out, "task      %s\n",
                     o.task.empty() ? "(the data's tasks/sydney-cbd-orbit.task)"
                                    : o.task.string().c_str());
        std::fprintf(out, "spacing   %.0f s between planned take-offs\n", o.ai_spacing_s);
    }
    if (!o.hand_over_planner.provider.empty()) {
        std::fprintf(out, "hand-over planned by %s%s%s%s\n", o.hand_over_planner.provider.c_str(),
                     o.hand_over_planner.model.empty() ? "" : ", ",
                     o.hand_over_planner.model.c_str(),
                     o.hand_over_planner.playback.empty()
                         ? ", asked with the server's key"
                         : (", played back from " + o.hand_over_planner.playback.string()).c_str());
    }
    if (o.fail_engine_at_s >= 0.0) {
        std::fprintf(out, "engines   every player's first engine stops %.0f s in\n",
                     o.fail_engine_at_s);
    }
    if (o.test_move_taken_back_s >= 0.0) {
        std::fprintf(out, "test      a player's aircraft taken back is moved %.1f m up %.1f s "
                          "later\n",
                     o.test_move_taken_back_m, o.test_move_taken_back_s);
    }
    if (o.test_ai_flap_lever_s >= 0.0) {
        std::fprintf(out, "test      the AI's own aircraft fly with their flap lever at %.2f "
                          "from %.1f s\n",
                     o.test_ai_flap_lever, o.test_ai_flap_lever_s);
    }
    if (o.test_ai_gear_cycles) {
        std::fprintf(out, "test      the AI's own aircraft cycle their gear\n");
    }
    if (o.steps > 0) {
        std::fprintf(out, "steps     %lld, as fast as they go\n", o.steps);
    }
    if (o.fly.empty()) {
        std::fprintf(out, "flying    (nothing by hand)\n");
    }
    for (const Flown& f : o.fly) {
        std::fprintf(out, "flying    %s from %.6f, %.6f\n", f.id.c_str(),
                     f.latitude_deg, f.longitude_deg);
    }
}

// **Who is connected, and what is sealed to them.** One entry per address
// that has completed a handshake: the keys agreed, the slot given, and when
// it was last heard from, so that a silent client can be let go.
//
// **The address is how a datagram is matched to a session**, which is what
// every UDP protocol does and is why the sealing matters: an address is
// trivially forged, and what stops a forged datagram is that it does not
// open.
struct Connection {
    glideslope::net::PublicKey who;
    // `--test-slip-at-join`: given her aircraft as she joined, and not yet
    // asked for its levers (`WATCH`); and asked, the slip for it not yet
    // held - held before the pass sends any word with them.
    bool slip_at_join = false;
    bool slip_now = false;
    std::unique_ptr<glideslope::net::Sealer> sealing;
    std::unique_ptr<glideslope::net::Unsealer> opening;
    double last_heard_s = 0.0;
    // When it was admitted, on the server's clock: what a goodbye is measured
    // from.
    double admitted_s = 0.0;
    std::uint64_t datagrams = 0;
    // **How often it may send** (net/budget.hpp), and how much past it was
    // dropped or ignored - said when the session is let go.
    glideslope::net::Budget datagram_budget{glideslope::net::session_datagrams_per_second};
    glideslope::net::Budget request_budget{glideslope::net::session_requests_per_second};
    std::uint64_t datagrams_past_budget = 0;
    std::uint64_t requests_past_budget = 0;
    std::uint64_t requests = 0;
    // When its first and last requests were read, on the server's clock: a
    // second's worth may be taken at once, and the rate's worth of the time
    // between them more - what a test of the rate holds it to.
    double first_request_s = -1.0;
    double last_request_s = -1.0;
    // What the dashboard shows. Bytes are whole datagrams, envelope and all,
    // because that is what the link carries.
    std::uint64_t bytes_in = 0;
    std::uint64_t bytes_out = 0;
    // The round trip, in seconds, and nothing until one has come back. One
    // ping is outstanding at a time: a second would need a queue of tokens to
    // tell the answers apart, and one a second is enough to draw.
    double ping_s = -1.0;
    std::uint64_t token = 0;
    double token_sent_at_s = -1.0;
    double pinged_at_s = -1.0;
    // **The initiation this session came from, and the answer that was sent
    // back.** A client whose answer went missing sends the same initiation
    // again, and it must get the same answer: a second `Responder` would
    // agree different keys and leave the client sealing under the first set.
    // Kept whole rather than hashed - an initiation is 102 bytes, and a hash
    // would be a second thing to get right for nothing.
    std::vector<std::uint8_t> initiation;
    std::vector<std::uint8_t> answer;
    // **The aircraft this client flies**, by the server's number for it, or
    // `no_aircraft` if the server had none to give - which is what a server
    // with nothing to fly has, since it has loaded no terrain to put one over.
    std::uint8_t aircraft = glideslope::net::no_aircraft;
    // **Waiting for her turn on final** (`--players-on-final`): the slot
    // admitted and what it asked for, given its aircraft once the one ahead
    // is three miles on or landed (Fleet::final_wait); until then its state
    // updates say `no_aircraft`.
    struct WaitsOnFinal {
        std::uint8_t slot = 0;
        std::optional<glideslope::net::AskedAircraft> asked;
        bool unreadable = false;
        bool told = false; // why, in a TRAFFIC_INSTRUCTION to `no_aircraft`
        std::uint8_t told_ahead = glideslope::net::no_aircraft; // whom it named
        bool told_no_runway = false; // and whether that no other runway would do
    };
    std::optional<WaitsOnFinal> waits_on_final;
    // **Why her aircraft was not put on final**, told her once this session
    // is proven; empty, nothing to tell.
    std::string told_later;
    // Their inputs, and how far through them the server has got. The number
    // goes back in every state update so the client knows what to reconcile.
    glideslope::net::InputReceiver inputs;
    std::uint32_t last_input_applied = 0;
    // Joined on a key that had an aircraft already (`--test-slip-past-joins`).
    bool joined_on_key = false;
    // **How many steps the aircraft has been flown on that input**, which
    // goes back with it: an input is flown from when it arrives until the next
    // does, and the client places the server's word on its own clock by it
    // (sim::Prediction).
    std::int64_t steps_into_input = 0;
    // **And how many steps the server let slip while it flew them** (since
    // protocol 41), which goes back with them: due on its clock, never
    // flown. A client joining under her law counts the steps owed on its
    // own clock from her initiation, and without this flew those as well
    // (glideslope_cli's `start`, the window's join).
    std::int64_t slipped_into_input = 0;
    // **The newest input heard and let go** - the AI flying her - for a
    // take-back or a take-over to count from (`counted_from_let_go`), and how
    // many steps have been flown since it was let go.
    std::uint32_t newest_let_go = 0;
    std::int64_t steps_since_let_go = 0;
    std::int64_t slipped_since_let_go = 0;
    void let_go_input(std::uint32_t sequence) {
        if (sequence > newest_let_go) {
            newest_let_go = sequence;
            steps_since_let_go = 0;
            slipped_since_let_go = 0;
        }
    }
    // **Steps let slip**: counted on the input it is flying and the one let
    // go, as the steps flown are.
    void let_slip(std::int64_t steps) {
        slipped_into_input += steps;
        slipped_since_let_go += steps;
    }
    // The controls last flown from one of its inputs, for `--test-say-controls`.
    std::optional<glideslope::net::ControlList> controls_flown;
    // **The inputs heard and not yet applied**, oldest first, each flown
    // from **the step that was due when it was read** (net::HeldInputs),
    // at most `net::most_steps_held` on. Applied as it was read, a server
    // held up for 50 ms flew six steps of a new input early, and put its
    // clients off by two metres (2026-09-27); applied once the pass's steps
    // were flown but not the rest owed, a server held up flew the inputs that
    // came in meanwhile early by the steps owed, and its clients' prediction
    // was put right by 14.9 m (macOS debug, run 37759639784).
    glideslope::net::HeldInputs inputs_heard;
    // **What must arrive**: the reliable messages to this client, and what
    // each aircraft has been introduced to it as - its id, model and
    // loading, and how many times it has been loaded, by number - so that
    // one is introduced once, and again if its number comes to mean another
    // aircraft or it is loaded again (`introduce`).
    glideslope::net::Reliable reliable;
    std::map<std::uint8_t, std::pair<std::array<std::string, 3>, std::uint32_t>> introduced;
    // **The aircraft this client is watching** (`WATCH`), whose controls go
    // in its own state updates, or `no_aircraft`.
    std::uint8_t watching = glideslope::net::no_aircraft;
    // And the number of the asking that said it (net::Watch::asking), which
    // the watched controls carry back (since protocol 38).
    std::uint16_t watching_asked = 0;
    // **Where that asking was read, on the server's clock** (since protocol
    // 40, net::AskingRead): said with the watched controls.
    glideslope::net::AskingRead asking_read;
    // **Whether anything sealed under this session has opened yet.** Until
    // it has, the session proves nothing about who made it: anybody can
    // replay a captured initiation from any address, and the server answers
    // it with keys the replayer cannot use. The first datagram that opens
    // shows the sender holds the initiation's ephemeral secret - that it is
    // the client itself, now - and that is when a second session for a key
    // takes over from the first (`take`, the `sealed` arm). Until then it is
    // sent nothing but its handshake answer - no state, no pings, no reliable
    // messages - and nothing but a sealed datagram that opens counts as
    // hearing from it, so it is let go `--timeout` after it was admitted.
    bool proven = false;
    // **What this client has been told of the session** (REQUIREMENTS.md
    // 6.3): the terrain dataset and the session, once; the lobby as last
    // sent, sent again whenever it changes; and the newest weather of each
    // slot it has been sent, by the fleet's count of them: -1 before any.
    bool told_session = false;
    // Its first state update not sent (`--test-first-update-lost`), once.
    bool first_update_lost = false;
    // When an update was last sent without the watched aircraft's levers,
    // which could not be written, and said so (server up-time).
    double unwritten_levers_said_s = -1.0e9;
    std::vector<std::uint8_t> lobby_told;
    std::vector<int> weathers_told;
    std::vector<int> runway_conditions_told;
    // **The aircraft this client was last seen flying as a person**, given
    // her, taken over or taken back - `no_aircraft` while it flies none:
    // when it changes, and a law flies her lift system, her law's whole
    // state is said once (`LAW_STATE`).
    std::uint8_t flying_as_given = glideslope::net::no_aircraft;
};

// **An aircraft as it is introduced**: its `AIRCRAFT`, and how many times
// the server has loaded her - each time her tanks filled to her loading
// again, a lesson's put-back too, whose name may be the one she had - and
// given her back to a person, which says her tanks again. Her tanks
// themselves are not compared: they change every step she burns fuel.
struct Introduction {
    glideslope::net::AircraftDefinition d;
    std::uint32_t loaded = 0;
};

// **Every aircraft introduced to `c`**, and again if its number has come to
// mean another. Numbers no longer flying are forgotten here, every update: a
// number taken out of the sky and given to another aircraft later is always
// introduced again, whatever that aircraft is, because between the two it
// was not flying. The id and the model are compared as well, for a number
// that changed hands between two updates - and the loading and how many
// times she was loaded, for an aircraft loaded again, as a lesson loads her
// (Fleet::take_lesson_loading), or given back to a person. Called before
// her `LESSON` is sent too, so that her client has her loading and her
// tanks before it hears the hand-over.
void introduce(Connection& c, const std::vector<Introduction>& who) {
    std::map<std::uint8_t, std::pair<std::array<std::string, 3>, std::uint32_t>> now_flying;
    for (const Introduction& i : who) {
        const glideslope::net::AircraftDefinition& d = i.d;
        now_flying[d.aircraft] = {{d.id, d.model, d.loading}, i.loaded};
        const auto was = c.introduced.find(d.aircraft);
        if (was == c.introduced.end() || was->second != now_flying[d.aircraft]) {
            const std::vector<std::uint8_t> body = glideslope::net::write(d);
            (void)c.reliable.send(std::span<const std::uint8_t>(body.data(), body.size()));
        }
    }
    c.introduced = std::move(now_flying);
}

// **Every initiation that has made a session, remembered after the session
// has gone, with the address it came from**: the initiator's ephemeral key -
// its first 32 bytes, which an honest client never uses twice - and the
// address, as text.
//
// **Why.** A client resends its initiation every quarter of a second until it
// is answered, so a server slow to answer has several copies of it on the way.
// While the session they made is live, a copy gets that session's answer
// again. But a copy read after that session was let go used to be taken for a
// new handshake: a new session, a new aircraft, and an answer the client -
// holding the keys of the first - ignored. Nothing it sealed opened under the
// new keys, so the server heard nothing, let the new session go after
// `--timeout`, and counted a player's aircraft that nobody had flown. The
// four-player test on CI counted six (run 36140964489).
//
// **A copy from the address that already took it is now dropped in silence**,
// live session or not. **From any other address it is answered as it always
// was**, with a session its sender cannot read: dropped from every address, a
// copy injected from a spoofed address to arrive first would have kept the
// real client out, its own initiation and every resend dropped (review of
// PR #25). A client that means to start again makes a new initiation, with a
// new ephemeral key, and that is taken as ever.
//
// **What it costs**: a flat ring of `most_remembered` entries, 80 bytes each,
// and a `std::set` of the same keys, a tree node of about 112 bytes each - some
// 3 MiB when full, the oldest forgotten first. Forgetting one only brings back
// what a copy did before: a session nobody can read, from one more address.
class Taken {
public:
    static constexpr std::size_t most_remembered = 16384;
    static constexpr std::size_t address_bytes = 48; // "[v6 address]:port", padded
    using Key = std::array<std::uint8_t, glideslope::net::key_bytes + address_bytes>;

    // The key for `initiation` from `from`, or nothing if it is too short to
    // hold an ephemeral key.
    static std::optional<Key> key_of(std::span<const std::uint8_t> initiation,
                                     const std::string& from) {
        if (initiation.size() < glideslope::net::key_bytes) {
            return std::nullopt;
        }
        Key k{};
        std::copy_n(initiation.begin(), glideslope::net::key_bytes, k.begin());
        const std::size_t n = std::min(from.size(), address_bytes);
        for (std::size_t i = 0; i < n; ++i) {
            k[glideslope::net::key_bytes + i] = static_cast<std::uint8_t>(from[i]);
        }
        return k;
    }
    bool has(const Key& k) const { return set_.count(k) > 0; }
    void remember(const Key& k) {
        if (!set_.insert(k).second) {
            return;
        }
        if (ring_.size() < most_remembered) {
            ring_.push_back(k);
            return;
        }
        set_.erase(ring_[next_]);
        said_.erase(ring_[next_]);
        ring_[next_] = k;
        next_ = (next_ + 1) % most_remembered;
    }
    // **Whether a copy of `k` dropped is yet to be said**: true the first
    // time only. A client dropped by the operator goes on sending its
    // initiation, and saying every copy filled the dashboard's log with them
    // until the drop itself was pushed out of it.
    bool first_said(const Key& k) { return set_.count(k) > 0 && said_.insert(k).second; }

private:
    std::set<Key> set_;
    std::set<Key> said_;
    std::vector<Key> ring_;
    std::size_t next_ = 0;
};

// **How often the server says where everybody is: 25 times for every second
// the simulation flies.** `REQUIREMENTS.md` 6.6 asks for 20 to 30 Hz, and 25
// is the middle of it. An update goes out on the first step at or after each
// twenty-fifth of a simulated second - steps 5, 10, 15, 20, 24, 29, ... since
// 120 / 25 is 4.8 - so it is always a state the simulation reached, never one
// between two steps.
//
// **Counted in simulated time, not on the wall clock.** It used to be once
// per 1/25 s of wall clock, checked once per pass of the loop - and a pass
// took every step that had fallen due in one go. A debug server sharing a
// runner fell behind, its passes grew, and it said where everybody was nine
// times in three seconds (CI run 35857600253). A client cannot use an update
// the simulation has not moved on for anyway.
constexpr std::int64_t states_per_second = 25;

// **At most this many steps between two looks at the network**, and fewer
// than 4.8, so that no pass crosses two twenty-fifths of a second and every
// update is sent. Steps due beyond it are owed, not dropped: a server behind
// real time catches up over the passes after, answering its clients all the
// while, rather than going quiet for as long as the catching up takes.
constexpr std::int64_t most_steps_between_looks = 4;

static_assert(glideslope::net::most_steps_held * 4 == glideslope::sim::steps_per_second,
              "an input is held at most a quarter of a second");
static_assert(most_steps_between_looks * states_per_second <
                  glideslope::sim::steps_per_second,
              "a pass must not cross two state updates");

// **How many sessions a key may have that have sealed nothing yet**
// (`Connection::proven`). Two: an honest restart needs one beside the old,
// proven session, and a second lets a restart be made while one replayed copy
// is waiting out its timeout.
constexpr int most_unproven_per_key = 2;

// How often the server knocks on a connection. Twice within one `--timeout`
// at the default of ten seconds, and often enough that a number on the
// dashboard is not stale.
constexpr double ping_every_s = 1.0;

// **At least `ms` milliseconds, and not many more**, for `--test-step-ms`. A
// sleep alone is Windows' timer's 15.6 ms at the least, so that 4 ms a step
// slept was 62 ms a pass of four - half real time, a server always behind and
// not the one a test asked for (2026-10-28). It sleeps while more than a
// timer's tick is left and waits out the rest.
void take_at_least(double ms) {
    const auto until = std::chrono::steady_clock::now() +
                       std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                           std::chrono::duration<double, std::milli>(ms));
    constexpr auto tick = std::chrono::milliseconds(20);
    for (auto now = std::chrono::steady_clock::now(); now < until;
         now = std::chrono::steady_clock::now()) {
        if (until - now > tick) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        } else {
            std::this_thread::yield();
        }
    }
}

// A sealed datagram to one connection, counting what it cost. The sealer's
// sequence number moves whether or not the datagram arrives, which is what
// the replay window on the other end expects.
void send_sealed(glideslope::platform::UdpSocket& socket,
                 const glideslope::platform::Address& to, Connection& c,
                 std::span<const std::uint8_t> plain) {
    glideslope::net::Writer w = glideslope::net::begin(glideslope::net::Type::sealed);
    w.bytes(c.sealing->seal(plain));
    const std::vector<std::uint8_t> out = w.take();
    if (socket.send(to, std::span<const std::uint8_t>(out.data(), out.size()))) {
        c.bytes_out += out.size();
    }
}

// Feet in a metre, for putting an aircraft above the ground the DEM gives.
constexpr double feet_per_metre = 3.280839895013123;

// **How a model's plan went**, for the end of the run to say: the take-off
// handed over, and the orbit it last flew, how often round and how close.
// **Its height round the orbit is the height it holds there**, from the turn
// it first comes within `level_ft` of it: an aircraft whose layer is higher
// than it could climb to on the way joins the orbit still climbing - a
// layer's 1,000 ft at the autopilot's 700 ft a minute is most of a minute and
// a half - and climbs on in it, as a pilot does; how far round it was by then
// is said, so that one that never gets there is seen.
struct PlanProgress {
    static constexpr double level_ft = 10.0;
    bool departing = false;
    // The speed its take-off climbed out at, in the air it was in
    // (Departure::climb_kts), until it handed over.
    double climb_out_kts = 0.0;
    double handed_over_ft = -1.0; // above the runway; below nought: not yet
    std::size_t leg = 0;
    std::string orbit;
    double turns = 0.0;
    double nearest_m = 1e18;
    double farthest_m = 0.0;
    double level_from_turns = -1.0; // below nought: not yet at its height
    double lowest_ft = 1e18;
    double highest_ft = -1e18;
};

// **An AI aircraft that cannot be planned** for want of something the model
// is not to blame for - the airport's runways - rather than refused by it.
struct Unplannable : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// **What a planner is told of the wet runways at its airport** - the
// first of `airport`'s ends, from the runways `all` - for plan_by_model:
// the one `--weather` station's, or under `--weather around` the station
// nearest that airport (frontend::wet_runways_around). Empty: none.
using PlannersWet = std::function<std::optional<glideslope::world::WetRunways>(
    const glideslope::world::RunwayEnd& airport,
    const std::vector<glideslope::world::RunwayEnd>& all)>;

// **A model's plan for an AI aircraft**, asked when the server starts, before
// its clock does: the server owner's key, the task file's words, and the
// airport's runways as OurAirports gives them. What comes back is only a
// flight plan, checked (copilot/planner.hpp), and the autopilot flies it.
// Throws copilot::ProviderError for a provider with no key - refused, not
// faked - or for one whose plans were each refused; Unplannable when the
// airport's runways cannot be had.
glideslope::copilot::Planned plan_by_model(const std::filesystem::path& data,
                                           const Planner& planner,
                                           const glideslope::copilot::Task& task,
                                           const PlannersWet& planners_wet,
                                           std::string& said_by) {
    const glideslope::sim::CatalogueEntry entry =
        glideslope::sim::find_aircraft(data, task.aircraft);
    glideslope::copilot::PlanRequest request =
        glideslope::frontend::plan_request_for(data, entry.id, std::nullopt);
    request.command = task.command;
    request.airport = task.airport;
    const bool played_back = !planner.playback.empty();
    const std::string key = played_back                    ? std::string()
                            : planner.provider == "openai" ? glideslope::platform::openai_key()
                                                           : glideslope::platform::anthropic_key();
    // The key first: a provider that cannot be asked is refused before
    // anything is fetched for it.
    glideslope::copilot::Post post = played_back
                                         ? glideslope::copilot::playback(planner.playback)
                                         : glideslope::copilot::http_post();
    const auto provider = glideslope::copilot::make_provider(planner.provider, key, planner.model,
                                                             std::move(post), played_back);
    // **The runways, which may not be had** - OurAirports unreachable with no
    // whole copy in the cache (one that is not the pinned file is fetched
    // again): the aircraft cannot be planned, which is said, and it flies
    // the plan file. Not the server stopped.
    std::vector<glideslope::world::RunwayEnd> all;
    try {
        all = glideslope::world::world_runways(glideslope::platform::cache_directory(),
                                               glideslope::world::http_fetch());
        request.runways = glideslope::world::runways_at(all, task.airport);
        request.fields = glideslope::frontend::landing_fields(all, request.runways);
    } catch (const std::exception& e) {
        throw Unplannable(std::string("the runways cannot be read: ") + e.what());
    }
    if (request.runways.empty()) {
        throw Unplannable("OurAirports has no runways at " + task.airport);
    }
    // **Where its runways are wet**, told once they are had: under
    // `--weather around` the station nearest the airport (PlannersWet).
    if (planners_wet) {
        request.wet_runways = planners_wet(request.runways.front(), all);
    }
    said_by = provider->name() + ", " + provider->model() + (played_back ? ", played back" : "");
    return glideslope::copilot::plan_from_words(*provider, request);
}

// **Where a lesson is taught, found off the step loop**: the longest runway
// within 50 km of her, of the runways the collision ground is made from,
// from the end nearer her - its elevation the ground's there, as a runway
// named is - or, for a flying boat, water under her whose approach and
// departure are clear of the ground (sim::water_lane). None, and why, where
// there is none.
//
// **On a thread of its own, over a collision ground of its own**: a water
// lane reads the ground out to eight miles each way, 91 to 205 ms with its
// tiles cold, and the server's step loop is not to wait on it. A Dem is not
// thread-safe, so this one is never the server's: the same pinned tiles,
// from the same cache, read through its own Dem - the same DEM, and so the
// same ground - and every figure the lesson's beginning reads with it
// (sim::read_lesson_figures). One place is found at a time; each is a future the server
// polls between steps (Fleet::begin_lessons_found), never waits for.
class LessonPlaces {
public:
    struct Place {
        std::optional<glideslope::sim::Runway> runway;
        std::string why; // where there is none
        // And every figure the lesson's beginning reads, read here too.
        glideslope::sim::LessonFigures figures;
        double took_s = 0.0;
    };
    LessonPlaces(std::filesystem::path data, glideslope::world::DemCoverage coverage,
                 glideslope::world::Fetch fetch, const glideslope::world::Geoid* geoid,
                 const std::atomic<bool>& held)
        : data_(std::move(data)), coverage_(std::move(coverage)), fetch_(std::move(fetch)),
          geoid_(geoid), held_(held) {}
    LessonPlaces(const LessonPlaces&) = delete;
    LessonPlaces& operator=(const LessonPlaces&) = delete;

    // Begun now, for her where she is, in `entry`'s aeroplane - a flying
    // boat's, water - and `lesson`'s figures read. The future must not
    // outlive this.
    std::future<Place> find(double latitude_deg, double longitude_deg,
                            glideslope::sim::CatalogueEntry entry, glideslope::sim::Lesson lesson) {
        return std::async(std::launch::async, [this, latitude_deg, longitude_deg,
                                               entry = std::move(entry),
                                               lesson = std::move(lesson)] {
            const bool seaplane = entry.seaplane;
            const std::lock_guard<std::mutex> alone(one_at_a_time_);
            held_.wait(true);
            const auto began = std::chrono::steady_clock::now();
            Place out;
            try {
                if (!ground_) {
                    ground_ = std::make_unique<Ground>(data_, coverage_, fetch_, geoid_);
                }
                out.runway = seaplane ? glideslope::sim::water_lane(*ground_->terrain, latitude_deg,
                                                                    longitude_deg, out.why)
                                      : runway_near(latitude_deg, longitude_deg, out.why);
                if (out.runway) {
                    out.figures = glideslope::sim::read_lesson_figures(data_, entry, lesson);
                }
            } catch (const std::exception& e) {
                out.runway.reset();
                out.why = std::string("where it is taught could not be found: ") + e.what();
            }
            out.took_s = std::chrono::duration<double>(std::chrono::steady_clock::now() - began)
                             .count();
            return out;
        });
    }

private:
    // Its own collision ground, made on its thread the first time.
    struct Ground {
        Ground(const std::filesystem::path& data, const glideslope::world::DemCoverage& coverage,
               const glideslope::world::Fetch& fetch, const glideslope::world::Geoid* geoid)
            : tiles(glideslope::platform::cache_directory(), fetch),
              collision(std::make_shared<glideslope::world::CollisionGround>(
                  std::make_shared<glideslope::world::Dem>(coverage, tiles, geoid),
                  glideslope::world::runway_surfaces(data))),
              terrain(std::make_shared<glideslope::sim::FunctionTerrain>(
                  [c = collision](double lat, double lon) {
                      return c->height_above_ellipsoid(lat, lon);
                  },
                  [c = collision](double lat, double lon) {
                      return c->water(lat, lon) != glideslope::world::Water::none;
                  })) {}
        glideslope::world::DownloadedTiles tiles;
        std::shared_ptr<glideslope::world::CollisionGround> collision;
        std::shared_ptr<glideslope::sim::FunctionTerrain> terrain;
    };

    std::optional<glideslope::sim::Runway> runway_near(double lat, double lon, std::string& why) {
        const auto surfaces = glideslope::world::runway_surfaces(data_);
        std::optional<glideslope::sim::Runway> best;
        double best_m = 0.0;
        for (const glideslope::sim::Runway& end :
             glideslope::world::runway_ends_within(*surfaces, lat, lon, 50000.0)) {
            glideslope::sim::Traffic her;
            her.latitude_deg = lat;
            her.longitude_deg = lon;
            glideslope::sim::Traffic at;
            at.latitude_deg = end.threshold_lat_deg;
            at.longitude_deg = end.threshold_lon_deg;
            const double m = glideslope::sim::horizontal_m(her, at);
            if (!best || end.length_m > best->length_m + 1.0 ||
                (std::abs(end.length_m - best->length_m) <= 1.0 && m < best_m)) {
                best = end;
                best_m = m;
            }
        }
        if (!best) {
            why = "no runway within 50 km of her to teach it at";
            return std::nullopt;
        }
        best->elevation_ft = ground_->collision->height_above_ellipsoid(best->threshold_lat_deg,
                                                                        best->threshold_lon_deg) *
                             feet_per_metre;
        return best;
    }

    const std::filesystem::path data_;
    const glideslope::world::DemCoverage coverage_; // a copy: its Dem reads it
    const glideslope::world::Fetch fetch_;
    const glideslope::world::Geoid* geoid_;
    // For a test (`--test-hold-lesson-places`): nothing is found while set.
    const std::atomic<bool>& held_;
    std::mutex one_at_a_time_;
    std::unique_ptr<Ground> ground_;
};

// **The aircraft the server flies, and the ground under them.** One `Dem`
// serves them all: it caches tiles as it goes, so two aircraft on opposite
// sides of the world each pull their own and neither waits for the other's.
// `PROJECT_STATUS.md` says a `Dem` is not thread-safe; the server steps every
// aircraft on this one thread, so nothing here shares it.
class Fleet {
public:
    struct Aircraft; // below, with what it holds
    // Every hand-over's question given up first, so that what is still
    // running ends as soon as giving up takes, not when its model answers.
    ~Fleet() {
        for (Aircraft& a : flown_) {
            if (a.hand_over_copilot) {
                a.hand_over_copilot->give_up();
            }
        }
    }
    Fleet(const Fleet&) = delete;
    Fleet& operator=(const Fleet&) = delete;
    Fleet(const std::filesystem::path& data, const std::vector<Flown>& fly, int ai,
          const std::filesystem::path& plan_file, const std::map<int, Planner>& planners,
          const std::filesystem::path& task_file, double departure_spacing_s,
          const PlannersWet& planners_wet, const Planner& hand_over_planner = {})
        : departure_spacing_s_(departure_spacing_s),
          hand_over_planner_(hand_over_planner),
          hand_over_words_(hand_over_planner.provider.empty()
                               ? std::string()
                               : glideslope::frontend::hand_over_task(data)),
          hand_over_playback_(hand_over_planner.playback.empty()
                                  ? std::optional<glideslope::copilot::Post>{}
                                  : glideslope::copilot::playback(
                                        hand_over_planner.playback,
                                        glideslope::copilot::Match::but_numbers)),
          coverage_(read_coverage(data)),
          fetch_(glideslope::world::http_fetch()),
          tiles_(glideslope::platform::cache_directory(), fetch_),
          geoid_(glideslope::world::egm2008_geoid(
              glideslope::platform::cache_directory(), fetch_)),
          collision_(std::make_shared<glideslope::world::CollisionGround>(
              std::make_shared<glideslope::world::Dem>(coverage_, tiles_, &geoid_),
              glideslope::world::runway_surfaces(data))) {
        // The DEM, with every runway its own surface (world/runway_ground.hpp):
        // what every client's prediction meets too.
        const std::shared_ptr<glideslope::world::CollisionGround> collision = collision_;
        ground_ = std::make_shared<glideslope::sim::FunctionTerrain>(
            [collision](double lat, double lon) {
                return collision->height_above_ellipsoid(lat, lon);
            },
            [collision](double lat, double lon) {
                return collision->water(lat, lon) != glideslope::world::Water::none;
            });
        const auto ground = ground_;
        data_ = data;
        // **The catalogue, read once**: an aeroplane asked for at admission
        // is looked up here, not read from the disk for every initiation.
        for (glideslope::sim::CatalogueEntry& entry : glideslope::sim::read_catalogue(data)) {
            // **And every loading her figures name**, read with it: a
            // loading asked for at admission is looked up here too.
            const std::filesystem::path figures = data / "figures" / (entry.model + ".xml");
            if (std::filesystem::exists(figures)) {
                loadings_[entry.model] = glideslope::sim::read_published_figures(figures).loadings;
            }
            std::string id = entry.id;
            catalogue_.emplace(std::move(id), std::move(entry));
        }
        // **And the lessons**, which a player may ask for (`ASK_LESSON`).
        for (glideslope::sim::Lesson& lesson : glideslope::sim::read_lessons(data)) {
            std::string id = lesson.id;
            lessons_.emplace(std::move(id), std::move(lesson));
        }
        for (const Flown& f : fly) {
            const glideslope::sim::CatalogueEntry entry =
                glideslope::sim::find_aircraft(data, f.id);
            auto aircraft = std::make_unique<glideslope::sim::Aircraft>(
                data / "jsbsim", entry.model);
            aircraft->set_terrain(ground);
            if (session_air_) {
                aircraft->set_weather(session_air_);
            }
            glideslope::sim::InitialConditions ic;
            ic.latitude_deg = f.latitude_deg;
            ic.longitude_deg = f.longitude_deg;
            // Above the ground under it, wherever on Earth that is.
            ic.terrain_elevation_ft =
                collision->height_above_ellipsoid(f.latitude_deg, f.longitude_deg) *
                feet_per_metre;
            ic.altitude_ft = ic.terrain_elevation_ft + 3000.0;
            ic.heading_deg = f.heading_deg;
            ic.airspeed_kts = entry.start_airspeed_kts;
            ic.engine_running = true;
            ic.gear = 0.0;
            aircraft->initialize(ic);
            // **Nobody is flying it and no plan is either, so its autopilot
            // holds the course it started on**: its heading, its height and its
            // speed. Held controls alone - enough power to stay up and nothing
            // else - let a Cessna roll off into a slow turn, 58 degrees of bank
            // in half a minute, so that two set on a collision course circled
            // apart instead.
            glideslope::sim::Controls idling;
            idling.throttle = 0.6;
            flown_.push_back(
                {f.id, std::move(aircraft), nullptr, *free_number(), -1, idling});
            remember_start(flown_.back(), ic, entry.seaplane);
            flown_.back().catalogue_id = f.id;
            flown_.back().model = entry.model;
            flown_.back().operators_course = true;
            learn_speeds(flown_.back());
            hold_course(flown_.back());
        }

        // **The AI aircraft the server runs.** They fly one plan, stacked
        // `ai_stack_ft` apart so that they are not all in the same piece of
        // sky - one plan is what there is to fly, and a server that put four
        // aeroplanes in one place would be hiding that rather than saying it.
        {
            const std::filesystem::path where =
                plan_file.empty() ? data / "plans" / "sydney-harbour.plan" : plan_file;
            std::ifstream in(where, std::ios::binary);
            if (!in) {
                throw std::runtime_error("cannot read the flight plan " +
                                         where.string());
            }
            glideslope::sim::FlightPlan plan = glideslope::sim::parse_plan_file(
                std::string(std::istreambuf_iterator<char>(in), {}));
            ground_the_landing(plan);
            const glideslope::sim::CatalogueEntry entry =
                glideslope::sim::find_aircraft(data, plan.aircraft);
            // Held to its aircraft's speeds, as a model's plan is.
            glideslope::sim::refuse_what_it_cannot_fly(data, plan, entry.id);
            // A plan may say where to start; one that does not begins at its
            // first waypoint, heading for the next. `parse_plan_file`
            // refuses a plan with no waypoints, so there is always one.
            glideslope::sim::FlightPlan::Start from;
            if (plan.start) {
                from = *plan.start;
            } else {
                const glideslope::sim::Waypoint& first = plan.waypoints.front();
                from.latitude_deg = first.latitude_deg;
                from.longitude_deg = first.longitude_deg;
                from.altitude_ft = first.altitude_ft;
                from.airspeed_kts = first.airspeed_kts;
                from.heading_deg =
                    plan.waypoints.size() > 1
                        ? glideslope::sim::bearing_deg(
                              first.latitude_deg, first.longitude_deg,
                              plan.waypoints[1].latitude_deg,
                              plan.waypoints[1].longitude_deg)
                        : 0.0;
            }
            // **Each AI aircraft's planner**, if the server gave it one: the
            // task, asked of that model. Asked here, before the clock starts,
            // so nothing waits on a model while aircraft are flying.
            std::optional<glideslope::copilot::Task> task;
            int departures = 0;
            for (int i = 0; i < ai; ++i) {
                const auto planner = planners.find(i + 1);
                if (planner == planners.end() || planner->second.provider.empty()) {
                    continue;
                }
                const std::string name = "AI " + std::to_string(i + 1);
                try {
                    if (!task) {
                        const std::filesystem::path task_at =
                            task_file.empty() ? data / "tasks" / "sydney-cbd-orbit.task"
                                              : task_file;
                        std::ifstream task_in(task_at, std::ios::binary);
                        if (!task_in) {
                            throw std::runtime_error("cannot read the task " + task_at.string());
                        }
                        task = glideslope::copilot::parse_task(
                            std::string(std::istreambuf_iterator<char>(task_in), {}));
                        std::printf("the task: %s, a %s at %s\n", task->command.c_str(),
                                    task->aircraft.c_str(), task->airport.c_str());
                    }
                    std::string by;
                    const glideslope::copilot::Planned planned =
                        plan_by_model(data, planner->second, *task, planners_wet, by);
                    std::printf("%s planned by %s, in %d answer%s\n", name.c_str(), by.c_str(),
                                planned.attempts, planned.attempts == 1 ? "" : "s");
                    for (const std::string& why : planned.refused) {
                        std::printf("%s refused an answer: %s\n", name.c_str(), why.c_str());
                    }
                    std::istringstream lines(planned.text);
                    for (std::string line; std::getline(lines, line);) {
                        std::printf("%s plan: %s\n", name.c_str(), line.c_str());
                    }
                    std::fflush(stdout);
                    add_planned(i, planned.plan, planner->second.provider, departures);
                } catch (const glideslope::copilot::ProviderError& e) {
                    // **Refused, and said**: the aircraft flies the plan
                    // file, as one given no planner does.
                    std::printf("%s: %s is refused: %s; it flies the plan file instead\n",
                                name.c_str(), planner->second.provider.c_str(), e.what());
                    std::fflush(stdout);
                } catch (const Unplannable& e) {
                    std::printf("%s cannot be planned: %s; it flies the plan file instead\n",
                                name.c_str(), e.what());
                    std::fflush(stdout);
                }
            }
            // **Stacked downwards in the order they take off**: the first
            // away flies its plan highest, `ai_stack_ft` above the next, so
            // that each climbs to its own height below every one already
            // gone and, on their first departures in turn, none climbs
            // through another's on the way. Stacked upwards, the second
            // climbed through the first's orbit. One that flies again after
            // a wreck, or is held on the ground past the next one's turn,
            // does climb through: then the monitor holds the others clear.
            for (std::size_t n = 0; n < waiting_.size(); ++n) {
                Aircraft& a = waiting_[n];
                const double stack_ft =
                    static_cast<double>(waiting_.size() - 1 - n) * ai_stack_ft;
                for (glideslope::sim::Waypoint& w : a.own_plan->waypoints) {
                    w.altitude_ft += stack_ft;
                }
                fly_plan(a);
            }
            for (int i = 0; i < ai; ++i) {
                if (std::any_of(waiting_.begin(), waiting_.end(),
                                [&](const Aircraft& w) { return w.ai_number == i + 1; }) ||
                    std::any_of(flown_.begin(), flown_.end(),
                                [&](const Aircraft& w) { return w.ai_number == i + 1; })) {
                    continue;
                }
                auto aircraft = std::make_unique<glideslope::sim::Aircraft>(
                    data / "jsbsim", entry.model);
                // **At the plan's loading** (`loading NAME`), before she is
                // put anywhere: her figures name it, or the plan was refused
                // above (refuse_what_it_cannot_fly).
                std::optional<glideslope::sim::FigureLoading> loading;
                if (!plan.loading.empty()) {
                    loading = loadings_.at(entry.model).at(plan.loading);
                    aircraft->load(loading->loading);
                }
                aircraft->set_terrain(ground);
                if (session_air_) {
                    aircraft->set_weather(session_air_);
                }
                glideslope::sim::InitialConditions ic;
                ic.latitude_deg = from.latitude_deg;
                ic.longitude_deg = from.longitude_deg;
                ic.altitude_ft = from.altitude_ft +
                                 static_cast<double>(i) * ai_stack_ft;
                ic.heading_deg = from.heading_deg;
                ic.airspeed_kts = from.airspeed_kts;
                ic.engine_running = true;
                ic.gear = 0.0;
                aircraft->initialize(ic);
                auto controller =
                    controller_for(*aircraft, entry.model, glideslope::sim::Controls{});
                // **Its plan flown at its own layer**, not only begun there:
                // stacked at the start alone, every one came down to the
                // plan's heights at its first waypoint and they flew the tour
                // on top of one another, 37 m apart.
                const double stack_ft = static_cast<double>(i) * ai_stack_ft;
                controller->to_ai(stacked(plan, stack_ft));
                flown_.push_back({plan.aircraft + " (AI " + std::to_string(i + 1) + ")",
                                  std::move(aircraft), std::move(controller),
                                  *free_number(), -1, {}});
                remember_start(flown_.back(), ic, entry.seaplane);
                flown_.back().catalogue_id = plan.aircraft;
                flown_.back().model = entry.model;
                learn_speeds(flown_.back());
                flown_.back().on_plan = true;
                flown_.back().stack_ft = stack_ft;
                flown_.back().ai_number = i + 1;
                if (loading) {
                    flown_.back().loading_name = plan.loading;
                    flown_.back().loading = loading->loading;
                    std::printf("AI %d flies the plan's %s loading, %.0f lb\n", i + 1,
                                plan.loading.c_str(), loading->total_lbs);
                    std::fflush(stdout);
                }
                ++ai_;
            }
            // Kept so that a player joining later starts where the AI did,
            // and so that an aircraft left behind can be handed to an AI
            // pilot to fly the same plan.
            start_ = from;
            plan_ = plan;
            player_model_ = entry.model;
            player_id_ = plan.aircraft;
            player_airspeed_kts_ = entry.start_airspeed_kts;
            player_seaplane_ = entry.seaplane;
        }
    }

    // **A player joining is given an aircraft**, at the place the flight plan
    // starts and stacked clear of everything already in that piece of sky.
    //
    // **Its number is the lowest no player's aircraft is flying under**, not
    // the player's slot. It was the slot, and a slot is the rank of a key
    // among those present (net/slots.hpp): a player whose key sorts first
    // moves everyone after them down one, while their aircraft keep the
    // numbers they were given - so the next to arrive could be handed a number
    // already flying, and two clients each took the other's line of the state
    // update for their own. A number is the aircraft's for as long as it
    // flies; the state update tells each client which is its own.
    //
    // Nothing chooses the aeroplane yet: a player flies whatever the plan
    // flies. `REQUIREMENTS.md` asks for an aircraft the player picks, and
    // that is a session setting nobody has written.
    //
    // **The aeroplane the player asked for** (`asked`, the initiation's
    // payload), if the catalogue has it - looked up among its ids, never
    // joined to a path - and the plan's otherwise, said so. Where it starts
    // is the plan's either way, at the aeroplane's own starting speed.
    // A payload that asked for something unreadable (`unreadable`) gives the
    // plan's, said so.
    //
    // **At the loading she asked for** (net::AskedAircraft, since protocol
    // 14), where the aeroplane given is the one asked for and her figures
    // file names it - an F-35B light enough to hover, `vertical_landing` -
    // and otherwise at her model's own, said so. Loadings are content: the
    // figures file's, never a weight made up here. Every client is told it
    // with her `AIRCRAFT`, so that a prediction flies her as heavy as she is.
    std::uint8_t give(std::uint8_t slot,
                      const std::optional<glideslope::net::AskedAircraft>& asked = std::nullopt,
                      bool unreadable = false,
                      const std::optional<glideslope::sim::Runway>& final_to_given = std::nullopt) {
        std::string model = player_model_;
        std::string id = player_id_;
        double airspeed_kts = player_airspeed_kts_;
        bool seaplane = player_seaplane_;
        if (unreadable) {
            std::printf("slot %d asked for an aeroplane in a payload that does not read: it "
                        "flies %s\n",
                        static_cast<int>(slot), id.c_str());
            std::fflush(stdout);
        }
        std::optional<glideslope::sim::FigureLoading> loading;
        std::string loading_name;
        if (asked) {
            if (const auto entry = catalogue_.find(asked->id); entry != catalogue_.end()) {
                model = entry->second.model;
                id = entry->second.id;
                airspeed_kts = entry->second.start_airspeed_kts;
                seaplane = entry->second.seaplane;
                std::printf("slot %d asked for %s, and flies it\n", static_cast<int>(slot),
                            id.c_str());
                if (!asked->loading.empty()) {
                    if (const auto hers = loadings_.find(model); hers != loadings_.end()) {
                        if (const auto named = hers->second.find(asked->loading);
                            named != hers->second.end()) {
                            loading = named->second;
                        }
                    }
                    if (loading) {
                        loading_name = asked->loading;
                        std::printf("slot %d asked for the %s loading, %.0f lb, and flies it\n",
                                    static_cast<int>(slot), loading_name.c_str(),
                                    loading->total_lbs);
                    } else {
                        std::printf("slot %d asked for a loading %s, which the %s's figures do "
                                    "not name: she flies her model's own\n",
                                    static_cast<int>(slot), asked->loading.c_str(), id.c_str());
                    }
                }
            } else {
                std::printf("slot %d asked for %s, which this server does not have: it "
                            "flies %s\n",
                            static_cast<int>(slot), asked->id.c_str(), id.c_str());
            }
            std::fflush(stdout);
        }
        // **The plan's aeroplane, with no loading asked, at the plan's**
        // (`loading NAME`): a player flies what the plan flies.
        if (!loading && model == player_model_ && !plan_.loading.empty() &&
            (!asked || asked->loading.empty())) {
            loading = loadings_.at(model).at(plan_.loading);
            loading_name = plan_.loading;
            std::printf("slot %d flies the plan's %s loading, %.0f lb\n", static_cast<int>(slot),
                        loading_name.c_str(), loading->total_lbs);
            std::fflush(stdout);
        }
        auto aircraft = std::make_unique<glideslope::sim::Aircraft>(data_ / "jsbsim", model);
        if (loading) {
            aircraft->load(loading->loading);
        }
        aircraft->set_terrain(ground_);
        if (session_air_) {
            aircraft->set_weather(session_air_);
        }
        glideslope::sim::InitialConditions ic;
        ic.latitude_deg = start_.latitude_deg;
        ic.longitude_deg = start_.longitude_deg;
        // **The lowest free layer at or above one over everything flying**:
        // one layer over the count of aircraft in the sky, as ever, and up
        // from there past any layer an aircraft holds near the start -
        // within 1.5 nm of it and 700 ft of the layer's height. Counted
        // alone, the layer was taken by another (each wrecks at once or
        // flies on top of the other):
        // - a planned aircraft not yet away leaves the plan-file aircraft,
        //   stacked by their AI number, higher than the count reaches (CI,
        //   #337's run 41961819690);
        // - two players joining then both went one over those (review of
        //   b97ec439);
        // - a player who left was taken out of the sky, and the next to join
        //   was put on the layer of a player still at the start (review of
        //   700a9049; so before #337 too).
        const std::size_t layer = free_layer();
        ++joins_;
        ic.altitude_ft = start_.altitude_ft + static_cast<double>(layer) * ai_stack_ft;
        // And when, on the session's clock: how long she has flown by any
        // update after is that update's clock less this.
        std::printf("a player's aircraft starts on layer %zu, %.0f ft over the plan's start, "
                    "at %.3f s on the session's clock\n",
                    layer, static_cast<double>(layer) * ai_stack_ft,
                    static_cast<double>(steps_) /
                        static_cast<double>(glideslope::sim::steps_per_second));
        std::fflush(stdout);
        ic.heading_deg = start_.heading_deg;
        ic.airspeed_kts = airspeed_kts;
        ic.engine_running = true;
        ic.gear = 0.0;
        // **Trimmed level, wings and all**, for what she holds until her
        // player's first input (held_until_moved): a slow join left an F-35B
        // held at six tenths and the stick neutral, in a dive before she was
        // touched, and a C172P trimmed in pitch alone rolled off on her
        // engine's torque.
        ic.trim = true;
        ic.trim_lateral = true;
        // **Or on final** (`--players-on-final`), trimmed down the glidepath
        // at her approach speed with the landing flap and the gear down - an
        // aeroplane whose figures give no approach speed starts where the
        // plan does, said so.
        std::optional<glideslope::sim::ApproachSpeeds> final_speeds;
        if (on_final_) {
            try {
                final_speeds = glideslope::sim::landing_speeds(data_, model);
            } catch (const std::exception&) {
                final_speeds.reset();
            }
            if (!final_speeds) {
                std::printf("slot %d's %s has no approach speed: it starts where the plan does, "
                            "not on final\n", static_cast<int>(slot), id.c_str());
                std::fflush(stdout);
            }
        }
        // **Only in light wind** (the owner's ruling, 2026-11-11): a player
        // is put on final only where the wind there is inside what she,
        // left alone, stays at her gate in for thirty seconds - measured,
        // in her figures (sim::on_final_wind_refuses); in any other she
        // starts where the plan does, and is told why.
        std::string wind_refused;
        if (on_final_ && final_speeds) {
            const glideslope::sim::Runway& to = final_to_given ? *final_to_given : *on_final_;
            wind_refused = on_final_refused(model, to);
            if (!wind_refused.empty()) {
                wind_refused = "not put on final to " + to.name + ": " + wind_refused;
                std::printf("slot %d's %s is %s; it starts where the plan does\n",
                            static_cast<int>(slot), id.c_str(), wind_refused.c_str());
                std::fflush(stdout);
            }
        }
        double final_kts = 0.0;
        if (on_final_ && final_speeds && wind_refused.empty()) {
            // **Every player where her gate holds her thirty seconds** left
            // alone, unless told (`@MILES`): from the gate's middle she flew
            // out of its near edge in seventeen (client_stays_at_gate.cmake).
            // Every one, not the first alone: a player after the first waits
            // for her turn (`final_wait`) rather than starting further out,
            // past the gate (2.9, 3.4 and 3.9 miles, until 2026-11-11).
            const double out_m = first_on_final_m(model, aircraft->loaded_weight_lbs());
            final_kts = final_start_kts(model, *final_speeds, *aircraft);
            const glideslope::sim::Runway& final_to =
                final_to_given ? *final_to_given : *on_final_;
            ic = glideslope::sim::final_approach_start(
                final_to, out_m, final_kts, final_speeds->flap, final_speeds->aim_m, 3.0);
            std::printf("slot %d's %s starts on final to %s %.2f miles out\n",
                        static_cast<int>(slot), id.c_str(), final_to.name.c_str(),
                        out_m / 1852.0);
            std::fflush(stdout);
            // **Trimmed wings and all, as level**: trimmed in pitch alone
            // and her client keeping that trim (frontend::keep_held), a
            // C172P on final banked 5.9 degrees in her first 1.3 s and was
            // 5 degrees off the runway's heading by 2.8 s - outside the
            // learnt landing's gate (client_learnt_landing.cmake).
            ic.trim_lateral = true;
            ic.terrain_elevation_ft =
                collision_->height_above_ellipsoid(ic.latitude_deg, ic.longitude_deg) *
                feet_per_metre;
            // **Crabbed into the wind** (sim::on_final_crab_deg), at most a
            // degree inside her gate's heading: pointed down the runway she
            // drifted out of the gate in 4 kt across; crabbed, in up to her
            // measured on_final_crosswind_kts. Her true airspeed is had from
            // her trim down the runway, in her air. **Only an aeroplane
            // whose learnt landing the crab was measured for**, at a weight
            // it was trained at: any other starts down the runway, as
            // before - no crab is measured for her.
            if (const auto crabbed_for = learnt_for(model);
                session_air_ && crabbed_for &&
                crabbed_for->trained_for(aircraft->loaded_weight_lbs())) {
                aircraft->initialize(ic);
                const glideslope::sim::Conditions air = session_air_->at(
                    ic.latitude_deg, ic.longitude_deg, ic.altitude_ft / feet_per_metre,
                    static_cast<double>(steps_) /
                        static_cast<double>(glideslope::sim::steps_per_second));
                ic.heading_deg = final_to.heading_deg +
                                 glideslope::sim::on_final_crab_deg(
                                     final_to.heading_deg, air.wind_north_mps,
                                     air.wind_east_mps,
                                     aircraft->property("velocities/vtrue-kts"));
            }
        }
        aircraft->initialize(ic);
        // **A trim that failed, said**: she is held on what it left her.
        if (const auto why = aircraft->trim_fallback()) {
            std::printf("slot %d's %s was not trimmed as asked: %s\n", static_cast<int>(slot),
                        id.c_str(), why->c_str());
            std::fflush(stdout);
        }
        std::uint8_t index = 0;
        while (std::any_of(flown_.begin(), flown_.end(), [&](const Aircraft& a) {
            return a.index == index;
        })) {
            ++index;
        }
        // **Until their first input arrives they hold what the trim found** -
        // level, or on final down the glidepath - and her gear where she was
        // started with it: a player whose aircraft appeared with the throttle
        // shut would be gliding before they had touched anything, and one
        // held at six tenths with the stick neutral, as these were until
        // 2026-10-20, put an F-35B in a dive.
        //
        // **And held as her levers tell them** (`WATCH`): each control a
        // 16-bit fraction, as an input is, so that what a client is told
        // she is held on is what she is held on to the bit. A client's
        // prediction seeds a law made on her first input - STOVL mode
        // selected - from what it is told (sim::Prediction::held_by_server),
        // and the server's law from what it held her on.
        const glideslope::sim::Controls idling = glideslope::sim::Controls::from_list(
            glideslope::net::as_sent(glideslope::sim::held_until_moved(*aircraft).as_list()));
        flown_.push_back({id + " (slot " + std::to_string(slot) + ")",
                          std::move(aircraft), nullptr, index, static_cast<int>(slot),
                          idling});
        remember_start(flown_.back(), ic, seaplane);
        flown_.back().given_unflown = true;
        flown_.back().catalogue_id = id;
        flown_.back().model = model;
        if (loading) {
            flown_.back().loading_name = loading_name;
            flown_.back().loading = loading->loading;
        }
        // Her tanks as her client is given her, which it starts from.
        for (std::size_t i = 0; i < aircraft_tanks(flown_.back()); ++i) {
            flown_.back().tanks_loaded_lbs.push_back(tank_lbs(flown_.back(), i));
        }
        learn_speeds(flown_.back());
        // Said to her session, not to her aircraft's number: a number is
        // given again once its aircraft has gone (Connection::told_later).
        not_on_final_said_ = wind_refused;
        // **On final since now**, for the next player's turn (`final_wait`).
        if (final_kts > 0.0) {
            flown_.back().on_final_since_s =
                static_cast<double>(steps_) / static_cast<double>(glideslope::sim::steps_per_second);
            flown_.back().on_final_kts = final_kts;
            flown_.back().on_final_start_ft = ic.altitude_ft;
        }
        return index;
    }

    // **What becomes of an aircraft when the person flying it goes**, which
    // `REQUIREMENTS.md` 6.5 makes a session setting: it is taken out of the
    // sky, or handed to an AI pilot flying the server's plan. Returns what
    // was done, so that the server can say so.
    //
    // **Handed over, it is renumbered.** A player's aircraft has a player's
    // number, which is about to be free for somebody else; an aircraft keeping
    // it would be mistaken for the new player's.
    bool take(std::uint8_t index, bool hand_to_ai) {
        for (auto it = flown_.begin(); it != flown_.end(); ++it) {
            if (it->slot < 0 || it->index != index) {
                continue;
            }
            end_lesson(*it, "her person has gone");
            said_mode_since_take_over(*it);
            const std::optional<std::uint8_t> number = free_number();
            if (!hand_to_ai || plan_.waypoints.empty() || !number) {
                // Said as it goes, as the end of the run says it of the rest:
                // a test that waits for its clients to leave finds their
                // aircraft gone by the end.
                std::printf("  number %d, a player's, banked as far as %.0f degrees\n",
                            static_cast<int>(it->index), it->most_roll_deg);
                retire(std::move(it->hand_over_copilot));
                flown_.erase(it);
                return false;
            }
            it->slot = -1;
            it->index = *number;
            it->id = plan_.aircraft + " (AI, was slot " + std::to_string(index) + ")";
            it->controller =
                controller_for(*it->aircraft, it->model, glideslope::sim::Controls{});
            // On a layer of its own, above every plan-file AI aircraft's.
            it->stack_ft = static_cast<double>(ai_) * ai_stack_ft;
            it->controller->to_ai(stacked(plan_, it->stack_ft));
            ++ai_;
            plan_hand_over(*it, "left by its player", "flies the plan file");
            return true;
        }
        return false;
    }

    // **What the aircraft numbered `index` is being flown by**, held until
    // something says otherwise. False if there is no such aircraft, or if an
    // AI pilot is flying it - a client's inputs must not reach an aeroplane
    // that is not theirs, and that check is here rather than at the caller
    // because this is where the answer is known.
    bool fly(std::uint8_t index, const glideslope::sim::Controls& controls) {
        for (Aircraft& a : flown_) {
            // **Her person's STOVL selector, kept while the AI flies her**,
            // and nothing else of the input: a switch, it decides at the
            // take-back whether she is held hovering or let convert
            // (sim::Controller::to_pilot), where her levers are caught up
            // from the AI's at a hand's pace to whatever arrives. Kept from
            // before the hand-over, a selector put off since was taken back
            // on, asked a hover until her first input since (2026-12-04).
            if (a.index == index && a.slot >= 0 && ai_flying(a) &&
                a.aircraft->has_lift_system()) {
                a.selector_while_ai = controls.stovl;
                return false;
            }
            if (a.index == index && !ai_flying(a)) {
                // **Her first input since a take-over, said** with the gear
                // command she was held on until it and the one it brings:
                // a test holds both to her lever (client_take_over_stick.cmake).
                if (a.taken_over_unflown) {
                    a.taken_over_unflown = false;
                    // And her STOVL selector and brakes, held and sent
                    // (client_take_over_selector.cmake).
                    std::printf("aircraft %u's first input since the take-over: her STOVL "
                                "selector %.0f until it, %.0f in it; her brakes %.4f %.4f "
                                "until it\n",
                                static_cast<unsigned>(a.index), a.held.stovl, controls.stovl,
                                a.held.left_brake, a.held.right_brake);
                    if (a.aircraft->gear_retracts()) {
                        std::printf("aircraft %u's first input since the take-over: her gear "
                                    "command %.4f until it, %.4f in it\n",
                                    static_cast<unsigned>(a.index),
                                    a.aircraft->property("gear/gear-cmd-norm"), controls.gear);
                        std::fflush(stdout);
                    }
                }
                // **And her first since she was given**, joining or joining
                // again: a test holds the gear she was started with to the
                // input that first reaches her (client_rejoin_stick.cmake).
                if (a.given_unflown) {
                    a.given_unflown = false;
                    if (a.aircraft->gear_retracts()) {
                        std::printf("aircraft %u's first input since she was given: her gear "
                                    "command %.4f until it, %.4f in it\n",
                                    static_cast<unsigned>(a.index),
                                    a.aircraft->property("gear/gear-cmd-norm"), controls.gear);
                        std::fflush(stdout);
                    }
                }
                a.held = controls;
                if (a.mode_at_take_over && !a.mode_left_s &&
                    glideslope::frontend::selector_held(a.controller->law_state()) !=
                        *a.mode_at_take_over) {
                    a.mode_left_s = a.aircraft->state().sim_time_s - a.taken_over_at_s;
                }
                return true;
            }
        }
        return false;
    }

    // **What her law did first since she was taken back**, said once: let
    // her go, converted wing-borne, or asked a hover where it was asked
    // none at the take-back. Her person's selector says which: off, she
    // converts; on, she goes to the hover (2026-12-04). What
    // server_stovl_take_over.cmake's converting-back scenes read.
    static void said_law_since_take_back(Aircraft& a) {
        if (!a.law_since_take_back_s) {
            return;
        }
        const glideslope::sim::Transition* law = a.controller->transition();
        const bool hover = law && law->state().last_asked_hover.value_or(false) &&
                           !a.law_asked_at_take_back.value_or(false);
        if (law && !hover) {
            return;
        }
        std::printf("aircraft %u, taken back, %s %.1f s after\n", static_cast<unsigned>(a.index),
                    law ? "asked a hover by her law" : "let go by her law, converted",
                    a.aircraft->state().sim_time_s - *a.law_since_take_back_s);
        std::fflush(stdout);
        a.law_since_take_back_s.reset();
    }

    // **Whether she stayed in the STOVL mode she was taken over in**, said
    // as her person goes: in it (1) while a law flies her lift system and
    // asks a hover, out of it (0) while it converts her back or none flies
    // her, held selected since the take-over counted in it
    // (frontend::selector_held), at the take-over, and whether every input
    // of her person's since found her so, or when one first did not. What
    // client_take_over_selector.cmake reads.
    void said_mode_since_take_over(const Aircraft& a) const {
        if (!a.mode_at_take_over || !a.aircraft->has_lift_system()) {
            return;
        }
        const double since_s = a.aircraft->state().sim_time_s - a.taken_over_at_s;
        if (a.mode_left_s) {
            std::printf("aircraft %u, taken over in STOVL mode %.0f, left that mode %.1f s "
                        "after, of %.1f s\n",
                        static_cast<unsigned>(a.index), *a.mode_at_take_over, *a.mode_left_s,
                        since_s);
        } else {
            std::printf("aircraft %u, taken over in STOVL mode %.0f, stayed in that mode "
                        "%.1f s, to her person's going\n",
                        static_cast<unsigned>(a.index), *a.mode_at_take_over, since_s);
        }
        std::fflush(stdout);
    }

    // **A lesson asked for a player's own aircraft** (`ASK_LESSON`): the
    // instructor (sim::Instructor) wraps her and her controller - the AI is
    // the instructor, and handing her over is a controller swap - puts her
    // where the lesson begins at the runway it is taught at, and flies it
    // first; or it is refused. Either way her client is told (`LESSON`,
    // take_lesson_news). **She is moved only because her person asked**: a
    // lesson begins where it begins. A lesson asked while one is flown ends
    // that one first, as the new one begins.
    //
    // **Where it is taught is found off the step loop** (LessonPlaces), and
    // the lesson begun on the first step after it is found
    // (begin_lessons_found): until then she flies on as she was, and her
    // client is told nothing. What the step loop spent on the asking, and
    // on the beginning, is said (said_lesson_cost), for a test to count.
    void teach(std::uint8_t index, const std::string& id) {
        const LessonCost began;
        Aircraft* found = nullptr;
        for (Aircraft& a : flown_) {
            if (a.index == index && a.slot >= 0) {
                found = &a;
            }
        }
        if (found == nullptr) {
            refuse_lesson(index, id, "no such player's aircraft");
            return;
        }
        Aircraft& a = *found;
        if (a.wrecked_at_s >= 0.0) {
            refuse_lesson(index, id, "she is a wreck");
            return;
        }
        if (!lessons_.contains(id)) {
            refuse_lesson(index, id, "this server has no lesson " + id);
            return;
        }
        const auto entry = catalogue_.find(a.catalogue_id);
        if (entry == catalogue_.end()) {
            refuse_lesson(index, id, "the " + a.catalogue_id + " is not in this server's catalogue");
            return;
        }
        // **At most `most_places_found_at_once` being found for her**: each
        // is a thread, and one dropped is found all the same. Unbounded, as
        // until 2027-01-02, a client asking as fast as it is let to (eight a
        // second) where the tiles are slow piled up threads for as long as
        // it asked. The lesson already asked for stands.
        if (std::count_if(lessons_asked_.begin(), lessons_asked_.end(), [&](const LessonAsked& l) {
                return l.index == index;
            }) >= most_places_found_at_once) {
            refuse_lesson(index, id, "where her last lessons are taught is still being found");
            return;
        }
        drop_lesson_asked(a, "another lesson was asked for");
        if (!lesson_places_) {
            lesson_places_ = std::make_unique<LessonPlaces>(data_, coverage_, fetch_, &geoid_,
                                                            lesson_places_held_);
        }
        const glideslope::sim::AircraftState s = a.aircraft->state();
        LessonAsked asked;
        asked.index = index;
        asked.number = ++lessons_asked_n_;
        asked.lesson = id;
        asked.at_step = steps_;
        asked.place = lesson_places_->find(s.latitude_deg, s.longitude_deg, entry->second,
                                           lessons_.at(id));
        a.lesson_asked = asked.number;
        a.lesson_asked_id = id;
        lessons_asked_.push_back(std::move(asked));
        std::printf("aircraft %u's lesson %s asked at step %lld: where it is taught is found "
                    "off the step loop\n",
                    static_cast<unsigned>(index), id.c_str(), static_cast<long long>(steps_));
        said_lesson_cost(index, id, "asking", began);
    }

    // **What a lesson cost the step loop**, said: its asking, or its
    // beginning - the steps of any aircraft it flew there and the figures
    // files it parsed there, counted from `began`, and on the machine's
    // clock.
    struct LessonCost {
        std::chrono::steady_clock::time_point at = std::chrono::steady_clock::now();
        std::uint64_t steps = glideslope::sim::steps_on_this_thread();
        std::uint64_t parsed = glideslope::sim::figures_files_parsed_on_this_thread();
    };
    static void said_lesson_cost(std::uint8_t index, const std::string& id, const char* what,
                                 const LessonCost& began) {
        const double ms = std::chrono::duration<double, std::milli>(
                              std::chrono::steady_clock::now() - began.at)
                              .count();
        std::printf("aircraft %u's lesson %s: its %s flew %llu steps and parsed %llu figures "
                    "files on the step loop, in %.3f ms\n",
                    static_cast<unsigned>(index), id.c_str(), what,
                    static_cast<unsigned long long>(glideslope::sim::steps_on_this_thread() -
                                                    began.steps),
                    static_cast<unsigned long long>(
                        glideslope::sim::figures_files_parsed_on_this_thread() - began.parsed),
                    ms);
        std::fflush(stdout);
    }

    // **A lesson refused**, and her client told why.
    void refuse_lesson(std::uint8_t index, const std::string& id, const std::string& why) {
        glideslope::net::LessonTold told;
        told.aircraft = index;
        told.lesson = id;
        told.part = glideslope::net::LessonPart::refused;
        const auto lesson = lessons_.find(id);
        told.stages = lesson == lessons_.end()
                          ? 0
                          : static_cast<std::uint8_t>(
                                std::min<std::size_t>(lesson->second.stages.size(), 255));
        told.lines = {why};
        lesson_news_.push_back(told);
        std::printf("aircraft %u's lesson %s refused: %s\n", static_cast<unsigned>(index),
                    id.c_str(), why.c_str());
        std::fflush(stdout);
    }

    // **A lesson asked and not yet begun, dropped** - another asked, her
    // person gone, or anything else that would end one begun (end_lesson) -
    // and her client told why, as a lesson ended is. Where it is taught is
    // still being found: it is let be, and not begun when it is.
    void drop_lesson_asked(Aircraft& a, const std::string& why) {
        if (a.lesson_asked == 0) {
            return;
        }
        a.lesson_asked = 0;
        glideslope::net::LessonTold told;
        told.aircraft = a.index;
        told.lesson = a.lesson_asked_id;
        told.part = glideslope::net::LessonPart::ended;
        const auto lesson = lessons_.find(a.lesson_asked_id);
        told.stages = lesson == lessons_.end()
                          ? 0
                          : static_cast<std::uint8_t>(
                                std::min<std::size_t>(lesson->second.stages.size(), 255));
        told.lines = {why};
        std::printf("aircraft %u's lesson %s ended before it began: %s\n",
                    static_cast<unsigned>(a.index), told.lesson.c_str(), why.c_str());
        std::fflush(stdout);
        lesson_news_.push_back(std::move(told));
    }

    // Nowhere found until the server ends (`--test-hold-lesson-places`).
    void hold_lesson_places() {
        lesson_places_held_ = true;
    }

    // **Each lesson whose place has been found, begun**, between steps -
    // or refused where there is none - and one dropped meanwhile let go.
    // Said with how many steps the loop flew while it was found.
    void begin_lessons_found() {
        for (auto it = lessons_asked_.begin(); it != lessons_asked_.end();) {
            if (it->place.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
                ++it;
                continue;
            }
            LessonAsked asked = std::move(*it);
            it = lessons_asked_.erase(it);
            const LessonPlaces::Place place = asked.place.get();
            Aircraft* found = nullptr;
            for (Aircraft& a : flown_) {
                if (a.index == asked.index && a.slot >= 0 && a.lesson_asked == asked.number) {
                    found = &a;
                }
            }
            std::printf("aircraft %u's lesson %s: where it is taught found off the step loop "
                        "in %.3f s, %lld steps flown meanwhile%s\n",
                        static_cast<unsigned>(asked.index), asked.lesson.c_str(), place.took_s,
                        static_cast<long long>(steps_ - asked.at_step),
                        found == nullptr ? "; dropped meanwhile, not begun" : "");
            std::fflush(stdout);
            if (found == nullptr) {
                continue;
            }
            found->lesson_asked = 0;
            const LessonCost began;
            begin_lesson(*found, asked.lesson, place);
            said_lesson_cost(asked.index, asked.lesson, "beginning", began);
        }
    }

    // **The lesson begun where it is taught**, or refused where there is
    // nowhere, or the instructor cannot teach her it.
    void begin_lesson(Aircraft& a, const std::string& id, const LessonPlaces::Place& place) {
        const std::uint8_t index = a.index;
        const auto lesson = lessons_.find(id);
        const auto entry = catalogue_.find(a.catalogue_id);
        if (!place.runway) {
            refuse_lesson(index, id, place.why);
            return;
        }
        if (lesson == lessons_.end() || entry == catalogue_.end()) {
            refuse_lesson(index, id, "this server has no lesson " + id + " for the " +
                                         a.catalogue_id);
            return;
        }
        const glideslope::sim::Runway& runway = *place.runway;
        end_lesson(a, "another lesson was asked for");
        try {
            // Taught at her figures' loading, and so a loading asked for at
            // joining is hers no longer: she flies again after a wreck at
            // the lesson's, not the one asked (take_lesson_loading).
            a.lesson = std::make_unique<glideslope::sim::Instructor>(
                data_, entry->second, lesson->second, runway, *a.aircraft, a.controller,
                place.figures);
            a.lesson->put_back_for_her_turn(true);
            if (test_put_back_fails_) {
                a.lesson->fail_the_put_back_for_a_test();
            }
        } catch (const std::exception& e) {
            refuse_lesson(index, id, e.what());
            return;
        }
        a.copilot_route.clear();
        a.copilot_route_lands_alone = false;
        retire(std::move(a.hand_over_copilot));
        a.lesson_loads_taken = 0;
        take_lesson_loading(a);
        a.on_final_since_s = -1.0;
        a.lesson_part_told.reset();
        a.lesson_stage_told = 0;
        a.judge.reset();
        announced_.push_back({index, glideslope::net::Controller::ai, now_s()});
        std::printf("aircraft %u is taught %s at %s, heading %.0f: the instructor has her\n",
                    static_cast<unsigned>(index), id.c_str(), runway.name.c_str(),
                    runway.heading_deg);
        std::fflush(stdout);
        tell_lesson(a);
    }

    // **Her loading, the lesson's**: the loading the instructor loaded her
    // at, by its name in her figures file, made hers - so that every
    // client is told it with her `AIRCRAFT` (who), and her own client's
    // prediction flies her as heavy as the server does from the hand-over
    // on; and so that she flies again after a wreck at it (fly_again).
    // Nothing where the lesson loaded none, or the one she has. Not a move:
    // the lesson loads her where it begins, as it always did; this only
    // says so.
    void take_lesson_loading(Aircraft& a) {
        if (!a.lesson || a.lesson->loads() == a.lesson_loads_taken) {
            return;
        }
        a.lesson_loads_taken = a.lesson->loads();
        // **Moved by it**, where it begins or put back there for her own
        // turn: her crash judge begins again where she is, and does not
        // read the move as a strike - a flying boat put back on the water
        // settles 3,600 steps before her hand-over, which reset it before.
        a.judge.reset();
        if (a.lesson->loading().empty()) {
            // An unnamed loading, or none: nothing a client can be told -
            // an empty name is her model's own on the wire - so said here,
            // for the hand-over's weights to be read against.
            std::printf("aircraft %u's lesson %s loads her at no named loading: her client "
                        "cannot be told it\n",
                        static_cast<unsigned>(a.index), a.lesson->lesson().id.c_str());
            std::fflush(stdout);
            return;
        }
        ++a.loaded_times;
        const auto hers = loadings_.find(a.model);
        const glideslope::sim::FigureLoading* named = nullptr;
        if (hers != loadings_.end()) {
            if (const auto it = hers->second.find(a.lesson->loading()); it != hers->second.end()) {
                named = &it->second;
            }
        }
        if (named == nullptr) {
            // Not one this server read: she is not said to be at a loading
            // her clients would look up and not find, nor at the one she had.
            a.loading_name.clear();
            std::printf("aircraft %u's lesson %s loads her at the %s loading, which this "
                        "server's figures do not name: her loading is said to be her "
                        "model's own\n",
                        static_cast<unsigned>(a.index), a.lesson->lesson().id.c_str(),
                        a.lesson->loading().c_str());
            std::fflush(stdout);
            return;
        }
        a.loading_name = a.lesson->loading();
        a.loading = named->loading;
        // As the instructor loaded her, before a flying boat's settling.
        // A tank it does not name her client has as it was given her.
        const std::vector<double>& at_load = a.lesson->tanks_at_load_lbs();
        if (a.tanks_loaded_lbs.size() != at_load.size()) {
            a.tanks_loaded_lbs = at_load;
        }
        for (std::size_t i = 0; i < at_load.size(); ++i) {
            if (named->loading.tank_lbs.count(static_cast<int>(i)) != 0) {
                a.tanks_loaded_lbs[i] = at_load[i];
            }
        }
        std::printf("aircraft %u's lesson %s loads her at the %s loading, %.0f lb\n",
                    static_cast<unsigned>(a.index), a.lesson->lesson().id.c_str(),
                    a.loading_name.c_str(), named->total_lbs);
        std::fflush(stdout);
    }

    // How many fuel tanks she has.
    static std::size_t aircraft_tanks(const Aircraft& a) {
        return a.aircraft->tank_capacities_lbs().size();
    }

    // A tank's contents, pounds, by JSBSim's index.
    static double tank_lbs(const Aircraft& a, std::size_t i) {
        return a.aircraft->property("propulsion/tank[" + std::to_string(i) + "]/contents-lbs");
    }

    // **The fuel she has burned since she was last loaded**: from each
    // tank since then (tanks_loaded_lbs) - what her `AIRCRAFT` at the
    // hand-over tells her client of, with the rest of her tanks.
    static double burned_since_loaded_lbs(const Aircraft& a) {
        double out = 0.0;
        for (std::size_t i = 0; i < a.tanks_loaded_lbs.size(); ++i) {
            out += a.tanks_loaded_lbs[i] - tank_lbs(a, i);
        }
        return out;
    }

    // **Given back to a person**: counted, so that her `AIRCRAFT` is said
    // again with her tanks as they are (who, introduce), and said here with
    // what she weighs, for a test to hold her client's against.
    static void given_back(Aircraft& a, const char* how) {
        ++a.given_back_times;
        std::printf("aircraft %u given back to a person, %s, at %.0f lb\n",
                    static_cast<unsigned>(a.index), how, a.aircraft->loaded_weight_lbs());
        std::fflush(stdout);
    }

    // **Her client told how far her lesson has got**, when that has changed:
    // settling, each stage as it begins, and the hand-over with the debrief.
    void tell_lesson(Aircraft& a) {
        if (!a.lesson) {
            return;
        }
        const glideslope::sim::Instructor& in = *a.lesson;
        glideslope::net::LessonTold told;
        told.aircraft = a.index;
        told.lesson = in.lesson().id;
        told.stages = static_cast<std::uint8_t>(std::min<std::size_t>(in.lesson().stages.size(), 255));
        switch (in.part()) {
        case glideslope::sim::Instructor::Part::settling:
            told.part = glideslope::net::LessonPart::settling;
            break;
        case glideslope::sim::Instructor::Part::demonstrating:
            // **Its last stage flown, the hand-over comes on the next
            // step**: nothing is said meanwhile - a stage at the count is
            // one TRANSPORT.md's reader refuses.
            if (in.run().finished()) {
                return;
            }
            told.part = glideslope::net::LessonPart::demonstrating;
            told.stage = static_cast<std::uint8_t>(std::min<std::size_t>(in.run().stage(), 254));
            break;
        case glideslope::sim::Instructor::Part::handed_over:
            // **The hand-over first**, with the demonstration's debrief;
            // then her own flying, each stage as she begins it, and her
            // debrief once it is over - kept apart.
            if (a.lesson_part_told != glideslope::net::LessonPart::handed_over &&
                a.lesson_part_told != glideslope::net::LessonPart::flying) {
                told.part = glideslope::net::LessonPart::handed_over;
                told.stage =
                    static_cast<std::uint8_t>(std::min<std::size_t>(in.run().completed(), 255));
                told.lines = in.run().debrief_lines();
                break;
            }
            if (in.attempt_over()) {
                told.part = glideslope::net::LessonPart::debriefed;
                told.stage =
                    static_cast<std::uint8_t>(std::min<std::size_t>(in.attempt_flown(), 255));
                told.lines = in.attempt().debrief_lines();
                // **A wreck is said**, last, and kept within the six lines
                // `LESSON` carries: the lesson ended in it.
                if (in.attempt_wrecked()) {
                    told.lines = glideslope::net::debrief_ending_with(
                        std::move(told.lines), "She was wrecked before the end of the lesson");
                }
                break;
            }
            told.part = glideslope::net::LessonPart::flying;
            told.stage =
                static_cast<std::uint8_t>(std::min<std::size_t>(in.attempt().stage(), 254));
            break;
        }
        if (a.lesson_part_told == told.part &&
            ((told.part != glideslope::net::LessonPart::demonstrating &&
              told.part != glideslope::net::LessonPart::flying) ||
             a.lesson_stage_told == told.stage)) {
            return;
        }
        a.lesson_part_told = told.part;
        a.lesson_stage_told = told.stage;
        if (told.part == glideslope::net::LessonPart::demonstrating && in.stage() != nullptr) {
            std::printf("aircraft %u's lesson %s: stage %u of %u, %s, at %.1f s\n",
                        static_cast<unsigned>(a.index), told.lesson.c_str(),
                        static_cast<unsigned>(told.stage) + 1U,
                        static_cast<unsigned>(told.stages), in.stage()->name.c_str(), now_s());
        } else if (told.part == glideslope::net::LessonPart::settling) {
            std::printf("aircraft %u's lesson %s: the instructor settles her, at %.1f s\n",
                        static_cast<unsigned>(a.index), told.lesson.c_str(), now_s());
        } else if (told.part == glideslope::net::LessonPart::handed_over) {
            announced_.push_back({a.index, glideslope::net::Controller::person, now_s()});
            given_back(a, "handed over by her lesson");
            handed_a_lesson_over_ = true;
            // Put back where the lesson began, perhaps: her crash judge
            // begins again there, as at the lesson's start, and does not
            // read the move as a strike.
            a.judge.reset();
            std::printf("aircraft %u's lesson %s: handed over at %.1f s, %u of %u stages "
                        "flown; debrief: %s\n",
                        static_cast<unsigned>(a.index), told.lesson.c_str(), now_s(),
                        static_cast<unsigned>(told.stage), static_cast<unsigned>(told.stages),
                        told.lines.empty() ? "flown to the book"
                                           : (std::to_string(told.lines.size()) + " to do "
                                              "differently").c_str());
            // **And at what loading she is handed over**: hers, the
            // lesson's, as every client is told it (take_lesson_loading).
            std::printf("aircraft %u's lesson %s: handed over at %s%s, %.0f lb, %.0f lb "
                        "burned since the lesson loaded her\n",
                        static_cast<unsigned>(a.index), told.lesson.c_str(),
                        a.loading_name.empty() ? "her model's own loading" : "the ",
                        a.loading_name.empty() ? "" : (a.loading_name + " loading").c_str(),
                        a.aircraft->loaded_weight_lbs(), burned_since_loaded_lbs(a));
        } else if (told.part == glideslope::net::LessonPart::flying) {
            std::printf("aircraft %u's lesson %s: she flies stage %u of %u herself, %s, at "
                        "%.1f s\n",
                        static_cast<unsigned>(a.index), told.lesson.c_str(),
                        static_cast<unsigned>(told.stage) + 1U,
                        static_cast<unsigned>(told.stages),
                        in.lesson().stages[told.stage].name.c_str(), now_s());
        } else if (told.part == glideslope::net::LessonPart::debriefed) {
            std::string said;
            for (const std::string& line : told.lines) {
                said += (said.empty() ? "" : "; ") + line;
            }
            std::printf("aircraft %u's lesson %s: her own flying debriefed at %.1f s, %u of %u "
                        "stages flown; debrief: %s\n",
                        static_cast<unsigned>(a.index), told.lesson.c_str(), now_s(),
                        static_cast<unsigned>(told.stage), static_cast<unsigned>(told.stages),
                        said.empty() ? "flown to the book" : said.c_str());
        }
        std::fflush(stdout);
        const bool over = told.part == glideslope::net::LessonPart::debriefed;
        lesson_news_.push_back(std::move(told));
        if (over) {
            a.lesson.reset();
            a.lesson_part_told.reset();
        }
    }

    // **The instructor has her**: the lesson begun and not yet handed over.
    // Once handed over she flies it herself, a person's aircraft like any.
    static bool instructed(const Aircraft& a) {
        return a.lesson && a.lesson->part() != glideslope::sim::Instructor::Part::handed_over;
    }

    // **A lesson ended before its hand-over** - her person took her back,
    // asked for something else, or she was wrecked - and her client told
    // why. Her controller stays: whoever has her now flies it.
    void end_lesson(Aircraft& a, const std::string& why) {
        drop_lesson_asked(a, why);
        if (!a.lesson) {
            return;
        }
        // **Her own flying stopped**: debriefed on what she flew - a
        // wreck's stage judged as it stood (sim::Instructor::stop_the_attempt).
        if (!instructed(a)) {
            std::printf("aircraft %u's lesson %s: her own flying stopped: %s\n",
                        static_cast<unsigned>(a.index), a.lesson->lesson().id.c_str(),
                        why.c_str());
            a.lesson->stop_the_attempt(why == wrecked_why);
            tell_lesson(a);
            return;
        }
        glideslope::net::LessonTold told;
        told.aircraft = a.index;
        told.lesson = a.lesson->lesson().id;
        told.part = glideslope::net::LessonPart::ended;
        told.stages = static_cast<std::uint8_t>(
            std::min<std::size_t>(a.lesson->lesson().stages.size(), 255));
        told.lines = {why};
        std::printf("aircraft %u's lesson %s ended: %s\n", static_cast<unsigned>(a.index),
                    told.lesson.c_str(), why.c_str());
        std::fflush(stdout);
        lesson_news_.push_back(std::move(told));
        a.lesson.reset();
        a.lesson_part_told.reset();
    }

    // **A lesson handed over to its person**, on this server, ever: from
    // then her client predicts her, at real time (`--test-pace`).
    bool handed_a_lesson_over() const { return handed_a_lesson_over_; }
    void put_back_fails_for_a_test(bool on) { test_put_back_fails_ = on; }

    // **What each person's client is to be told of her lesson**, since
    // last asked.
    std::vector<glideslope::net::LessonTold> take_lesson_news() {
        std::vector<glideslope::net::LessonTold> out;
        out.swap(lesson_news_);
        return out;
    }

    // **A player's aircraft handed to an AI pilot, or taken back** - Phase 7.
    // It keeps its number and its slot; only who flies it changes. The AI
    // holds what the aircraft is doing (sim::Controller::to_ai), and the
    // controller carries the controls across in either direction, which is
    // what makes a swap no step (the user/AI swap, Phase 4). Returns whether
    // anything changed: a player's aircraft, not already in those hands.
    bool hand(std::uint8_t index, bool to_ai) {
        for (Aircraft& a : flown_) {
            if (a.index != index || a.slot < 0 || a.wrecked_at_s >= 0.0) {
                continue;
            }
            // Her mode since a take-over is no longer what is asked of her
            // once she is handed over or taken back (said_mode_since_take_over).
            a.mode_at_take_over.reset();
            // **A lesson ended by it**: handed to the AI, the AI holds what
            // she is doing (to_ai), not what the instructor last asked - a
            // stall's entry flown on to the stall. Its controller is the AI's
            // already, so nothing else changes hands and no swap is said.
            if (instructed(a) && to_ai) {
                end_lesson(a, "handed to the AI");
                a.law_since_take_back_s.reset();
                a.selector_while_ai.reset();
                a.controller->to_ai();
                std::printf("aircraft %u handed to the AI\n", static_cast<unsigned>(index));
                std::fflush(stdout);
                return true;
            }
            if (instructed(a)) {
                end_lesson(a, "taken back from the instructor");
            } else if (to_ai) {
                // Flying it herself, and handed to the AI: she stopped.
                end_lesson(a, "handed to the AI");
            }
            if (to_ai == ai_flying(a)) {
                return false;
            }
            // **Cleared only once hands change**: a hand-over asked again
            // while the AI already flies her keeps the selector heard since.
            a.law_since_take_back_s.reset();
            const std::optional<double> selector_while_ai = a.selector_while_ai;
            a.selector_while_ai.reset();
            if (!a.controller) {
                a.controller = controller_for(*a.aircraft, a.model, a.held);
            }
            a.copilot_route.clear();
            a.copilot_route_lands_alone = false;
            if (to_ai) {
                a.controller->to_ai();
            } else {
                if (selector_while_ai) {
                    a.held.stovl = *selector_while_ai;
                }
                a.controller->set_pilot(a.held);
                a.controller->to_pilot();
                given_back(a, "taken back from the AI");
                // **Taken back while her law flies her**: her selector, and
                // what her law was last asked, said - the situation a test
                // builds - and what her law does next watched for
                // (said_law_since_take_back): taken back converting back
                // with her selector on, she was held converting until it
                // moved off and on (2026-12-04).
                if (const glideslope::sim::Transition* law = a.controller->transition()) {
                    const std::optional<bool> asked = law->state().last_asked_hover;
                    std::printf("aircraft %u taken back on her STOVL selector %.0f, her law "
                                "last asked %s\n",
                                static_cast<unsigned>(index), a.held.stovl,
                                !asked ? "nothing" : *asked ? "a hover" : "wing-borne flight");
                    std::fflush(stdout);
                    a.law_since_take_back_s = a.aircraft->state().sim_time_s;
                    a.law_asked_at_take_back = asked;
                }
                if (move_taken_back_s_ >= 0.0) {
                    a.move_at_steps =
                        steps_ + static_cast<std::int64_t>(std::llround(
                                     move_taken_back_s_ *
                                     static_cast<double>(glideslope::sim::steps_per_second)));
                }
            }
            announced_.push_back(
                {index, to_ai ? glideslope::net::Controller::ai : glideslope::net::Controller::person,
                 static_cast<double>(steps_) /
                     static_cast<double>(glideslope::sim::steps_per_second)});
            std::printf("aircraft %u handed to %s\n", static_cast<unsigned>(index),
                        to_ai ? "the AI" : "its pilot");
            std::fflush(stdout);
            return true;
        }
        return false;
    }

    // **How far out a player in `model` starts on final**: `@MILES` if
    // said; where her learnt landing's gate holds her thirty seconds left
    // alone, at a weight it was trained at (sim::learnt_gate_start_m);
    // two miles otherwise, as before.
    double first_on_final_m(const std::string& model, std::optional<double> lbs) {
        if (on_final_out_nm_) {
            return *on_final_out_nm_ * 1852.0;
        }
        if (const auto policy = learnt_for(model);
            policy && (!lbs || policy->trained_for(*lbs))) {
            return glideslope::sim::learnt_gate_start_m(*policy);
        }
        return 2.0 * 1852.0;
    }

    // **Whether a player asking for `asked` must wait for her turn on
    // final** (`--players-on-final`), and why; or, if she may start now,
    // what let her (sim::turn_on_final, judged against every aircraft ahead:
    // three miles on, landed, gone around, off the final, moved, or waited
    // out).
    struct FinalWait {
        std::string why;       // empty: she may start
        std::string let_by;    // what let her, when she may
        std::uint8_t ahead = glideslope::net::no_aircraft; // whom she waits on
        // She starts on final to another runway end than the session's.
        std::optional<glideslope::sim::Runway> final_to;
        // Held past the bound with no other runway end to start on.
        bool no_runway = false;
    };
    // **Whether two runway ends are one**: the same threshold, within 50 m,
    // pointing the same way, within 5 degrees - a plan names its own.
    static bool same_end(const glideslope::sim::Runway& a, const glideslope::sim::Runway& b) {
        glideslope::sim::Traffic x;
        x.latitude_deg = a.threshold_lat_deg;
        x.longitude_deg = a.threshold_lon_deg;
        glideslope::sim::Traffic y;
        y.latitude_deg = b.threshold_lat_deg;
        y.longitude_deg = b.threshold_lon_deg;
        return glideslope::sim::horizontal_m(x, y) < 50.0 &&
               std::abs(std::remainder(a.heading_deg - b.heading_deg, 360.0)) < 5.0;
    }
    // **Whether an AI aircraft's own plan ends in a landing on `end`**: the
    // server's plan it flies, a model's or a copilot's own, or an approach
    // it is flying straight in.
    bool lands_on(const Aircraft& a, const glideslope::sim::Runway& end) const {
        if (a.slot >= 0 || !ai_flying(a)) {
            return false;
        }
        if (a.on_plan && plan_.landing && same_end(*plan_.landing, end)) {
            return true;
        }
        if (a.own_plan && a.own_plan->landing && same_end(*a.own_plan->landing, end)) {
            return true;
        }
        const auto straight = a.controller->straight_in();
        return straight && same_end(*straight, end);
    }

    // **Why a player in `model` is not put on final to `end` in the wind
    // there now** (sim::on_final_wind_refuses, her measured limits), or
    // empty: where she has no learnt landing, or the air is still, nothing.
    std::string on_final_refused(const std::string& model, const glideslope::sim::Runway& end) {
        const auto policy = learnt_for(model);
        if (!policy || !session_air_) {
            return {};
        }
        const glideslope::sim::InitialConditions at = glideslope::sim::final_approach_start(
            end, first_on_final_m(model, std::nullopt), 0.0, 0.0, 0.0, 3.0);
        const glideslope::sim::Conditions air = session_air_->at(
            at.latitude_deg, at.longitude_deg, at.altitude_ft / feet_per_metre,
            static_cast<double>(steps_) / static_cast<double>(glideslope::sim::steps_per_second));
        return glideslope::sim::on_final_wind_refuses(*policy, end.heading_deg, air.wind_north_mps,
                                                      air.wind_east_mps);
    }

    // **Judged against one runway end's start**: every aircraft ahead -
    // a player's, or an AI's put on final (`--ai-on-final`) - and whether
    // the one that holds her has held her past the bound.
    struct EndJudged {
        FinalWait wait;
        bool past_bound = false;
    };
    // `bound`: whether the one holding her may have held her past the bound,
    // eased to the lateral minimum; not for another end she is put on
    // instead, which must be clear by three miles.
    EndJudged judge_end(const glideslope::sim::Runway& end, const std::string& model,
                        bool bound = true) {
        EndJudged out;
        const glideslope::sim::InitialConditions at = glideslope::sim::final_approach_start(
            end, first_on_final_m(model, std::nullopt), 0.0, 0.0, 0.0, 3.0);
        glideslope::sim::Traffic here;
        here.latitude_deg = at.latitude_deg;
        here.longitude_deg = at.longitude_deg;
        const double now_s =
            static_cast<double>(steps_) / static_cast<double>(glideslope::sim::steps_per_second);
        for (Aircraft& a : flown_) {
            if ((a.slot < 0 && !a.on_final_to && !lands_on(a, end)) || a.wrecked_at_s >= 0.0) {
                continue;
            }
            const glideslope::sim::AircraftState st = a.aircraft->state();
            glideslope::sim::Traffic t;
            t.latitude_deg = st.latitude_deg;
            t.longitude_deg = st.longitude_deg;
            glideslope::sim::AheadOnFinal ahead;
            ahead.from_start_m = glideslope::sim::horizontal_m(here, t);
            // **An AI whose own plan lands here**, on final from when it
            // first comes within three miles of the start.
            if (a.on_final_since_s < 0.0 &&
                ahead.from_start_m < glideslope::sim::TurnOnFinalRule::in_trail_m) {
                a.on_final_since_s = now_s;
                a.on_final_start_ft = st.altitude_ft;
            }
            ahead.height_above_ground_ft = st.height_above_ground_ft;
            ahead.above_her_start_ft =
                a.on_final_since_s >= 0.0 ? st.altitude_ft - a.on_final_start_ft : 0.0;
            ahead.across_m = glideslope::sim::on_final(*a.aircraft, end).across_m;
            ahead.on_final_s =
                bound && a.on_final_since_s >= 0.0 ? now_s - a.on_final_since_s : 0.0;
            ahead.approach_kts = a.on_final_kts > 0.0 ? a.on_final_kts : 60.0;
            const glideslope::sim::TurnOnFinal turn = glideslope::sim::turn_on_final(ahead);
            char text[160];
            if (turn == glideslope::sim::TurnOnFinal::holds) {
                const double left_s =
                    glideslope::sim::longest_behind_s(ahead.approach_kts) - ahead.on_final_s;
                std::snprintf(text, sizeof text,
                              "waiting for the aircraft ahead: aircraft %u, %.2f miles from "
                              "where she starts, until it is 3 miles on or landed, at most "
                              "%.0f s more",
                              static_cast<unsigned>(a.index), ahead.from_start_m / 1852.0,
                              std::max(left_s, 0.0));
                out.wait.why = text;
                out.wait.let_by.clear();
                out.wait.ahead = a.index;
                out.past_bound = left_s <= 0.0;
                return out;
            }
            std::snprintf(text, sizeof text, "%saircraft %u %s, %.2f miles from her start",
                          out.wait.let_by.empty() ? "" : "; ", static_cast<unsigned>(a.index),
                          glideslope::sim::said(turn), ahead.from_start_m / 1852.0);
            out.wait.let_by += text;
        }
        if (out.wait.let_by.empty()) {
            out.wait.let_by = "nobody ahead";
        }
        return out;
    }

    // **Whether a player asking for `asked` must wait for her turn on
    // final** (`--players-on-final`), and why; or, if she may start now,
    // what let her (sim::turn_on_final, judged against every aircraft ahead:
    // three miles on, landed, gone around, off the final, or waited out).
    // **Held past the bound by one that stays over the start** - circling
    // there, or flying the final back and forth - the one holding it is told
    // to leave it (a TRAFFIC_INSTRUCTION, if a person's), and she starts on
    // final to another runway end at that airfield instead: the most into
    // the wind first, of those whose wind her learnt landing's gate admits
    // and whose start is clear by the same rule - as a tower turns the next
    // arrival to another runway rather than keep it waiting. **The server
    // never moves a person's aircraft** (REQUIREMENTS 6.5; the owner's
    // ruling of 2026-11-11): where no other end will do, she waits, told why,
    // until the one holding the final goes.
    FinalWait final_wait(const std::optional<glideslope::net::AskedAircraft>& asked) {
        if (!on_final_) {
            return {};
        }
        std::string model = player_model_;
        if (asked) {
            if (const auto entry = catalogue_.find(asked->id); entry != catalogue_.end()) {
                model = entry->second.model;
            }
        }
        // Not put on final in this wind, she waits for nobody's turn.
        if (!on_final_refused(model, *on_final_).empty()) {
            return {};
        }
        EndJudged here = judge_end(*on_final_, model);
        if (here.wait.why.empty() || !here.past_bound || on_final_ends_.empty()) {
            return here.wait;
        }
        for (Aircraft& a : flown_) {
            if (a.index == here.wait.ahead && a.slot >= 0 && !a.told_to_leave_final) {
                a.told_to_leave_final = true;
                instructions_.push_back(
                    {a.index, "leave the final to " + on_final_->name +
                                  ": go around and clear it; traffic has waited behind you "
                                  "past its time, and is put on another runway if one will "
                                  "take her"});
            }
        }
        // **The other ends, the most into the wind first**, each only into a
        // wind her gate admits there: a southerly at Sydney is a tailwind
        // down 34L and 34R, and the gate refuses more than 5 kt of it.
        const auto policy = learnt_for(model);
        // Ranked by the whole knots behind (most ahead first), the session's
        // runway's other end first among equals.
        std::vector<std::pair<double, const glideslope::sim::Runway*>> ends;
        std::string refusals;
        for (const glideslope::sim::Runway& end : on_final_ends_) {
            double behind_kts = 0.0;
            if (session_air_) {
                const glideslope::sim::InitialConditions there_at =
                    glideslope::sim::final_approach_start(
                        end, first_on_final_m(model, std::nullopt), 0.0, 0.0, 0.0, 3.0);
                const glideslope::sim::Conditions air = session_air_->at(
                    there_at.latitude_deg, there_at.longitude_deg,
                    there_at.altitude_ft / feet_per_metre,
                    static_cast<double>(steps_) /
                        static_cast<double>(glideslope::sim::steps_per_second));
                // Her gate's limits, and the lighter ones she is put on
                // final in (sim::on_final_wind_refuses): only an end she
                // stays at the gate on, left alone.
                std::string refused = glideslope::sim::learnt_gate_wind_refuses(
                    policy.get(), end.heading_deg, air.wind_north_mps, air.wind_east_mps);
                if (refused.empty() && policy) {
                    refused = glideslope::sim::on_final_wind_refuses(
                        *policy, end.heading_deg, air.wind_north_mps, air.wind_east_mps);
                }
                if (!refused.empty()) {
                    refusals += (refusals.empty() ? "" : "; ") + end.name + " " + refused;
                    continue;
                }
                const double h = end.heading_deg * std::numbers::pi / 180.0;
                behind_kts = (air.wind_east_mps * std::sin(h) + air.wind_north_mps * std::cos(h)) /
                             0.514444;
            }
            ends.push_back({std::round(behind_kts), &end});
        }
        std::stable_sort(ends.begin(), ends.end(),
                         [](const auto& x, const auto& y) { return x.first < y.first; });
        for (const auto& [behind_kts, end] : ends) {
            EndJudged there = judge_end(*end, model, false);
            if (!there.wait.why.empty()) {
                refusals += (refusals.empty() ? "" : "; ") + end->name + " not clear";
                continue;
            }
            there.wait.final_to = *end;
            there.wait.let_by = "aircraft " + std::to_string(here.wait.ahead) +
                                " held the final to " + on_final_->name +
                                " past the bound; she starts on final to " + end->name + " (" +
                                there.wait.let_by + ")";
            return there.wait;
        }
        // **None will do**: she waits, told why.
        if (other_ends_refused_said_ != refusals) {
            other_ends_refused_said_ = refusals;
            std::printf("held past the bound, and no other runway will take her: %s\n",
                        refusals.c_str());
            std::fflush(stdout);
        }
        // (The runways' reasons the server says; what she is told is cut at
        // 160 bytes, and says only that none will.)
        char text[160];
        std::snprintf(text, sizeof text,
                      "waiting for aircraft %u ahead, past its time over where she starts: no "
                      "other runway here will take her",
                      static_cast<unsigned>(here.wait.ahead));
        here.wait.why = text;
        here.wait.no_runway = true;
        return here.wait;
    }

    // **Every player starts on the final approach to `spec`'s runway end**
    // (`--players-on-final AIRPORT/RUNWAY[@MILES]`), as the CLI's landings
    // do: `first_out_nm` out on the centreline and the glidepath - unless
    // said, where her learnt landing's gate holds her thirty seconds left
    // alone (sim::learnt_gate_start_m), or two miles for one with none -
    // each in her turn (`final_wait`), so that no two are put in one place.
    // Why not, or nothing.
    std::string players_on_final(const std::string& spec, std::optional<double> first_out_nm) {
        std::string why;
        on_final_out_nm_ = first_out_nm;
        on_final_ = runway_end_named(spec, why);
        if (!on_final_) {
            return why;
        }
        on_final_ends_ = other_ends_of(spec);
        std::printf("players start on final to %s, heading %.0f, threshold %.0f ft\n",
                    on_final_->name.c_str(), on_final_->heading_deg, on_final_->elevation_ft);
        std::fflush(stdout);
        return {};
    }

    // **The first plan-file AI aircraft on the final approach to `spec`'s
    // runway end, landed** (`--ai-on-final AIRPORT/RUNWAY`): three miles out
    // on the centreline and the glidepath - outside the learnt landing's gate
    // - trimmed at its approach speed with the landing flap, and flown down
    // by the approach autopilot; if its model has a learnt landing it is
    // handed to it at its gate (sim::Controller::to_ai_approach with the
    // policy), and otherwise landed by the approach autopilot. **One, not
    // all**: put on one point, two would be put into each other; the rest
    // fly their plan, and a plan that ends at the same runway lands once
    // this one has left it (`runway_clear_of_others`). An aeroplane whose figures give
    // no approach speed flies its plan, said. Why not, or nothing.
    std::string ai_on_final(const std::string& spec) {
        std::string why;
        const std::optional<glideslope::sim::Runway> runway = runway_end_named(spec, why);
        if (!runway) {
            return why;
        }
        const double out_nm = 3.0;
        for (Aircraft& a : flown_) {
            if (a.ai_number <= 0 || !a.on_plan) {
                continue;
            }
            std::optional<glideslope::sim::ApproachSpeeds> speeds;
            try {
                speeds = glideslope::sim::landing_speeds(data_, a.model);
            } catch (const std::exception&) {
                speeds.reset();
            }
            if (!speeds) {
                std::printf("aircraft %u's %s has no approach speed: it flies its plan, not "
                            "on final\n", static_cast<unsigned>(a.index), a.model.c_str());
                continue;
            }
            glideslope::sim::InitialConditions ic =
                glideslope::sim::final_approach_start(
                    *runway, out_nm * 1852.0,
                    final_start_kts(a.model, *speeds, *a.aircraft), speeds->flap,
                    speeds->aim_m, 3.0);
            ic.terrain_elevation_ft =
                collision_->height_above_ellipsoid(ic.latitude_deg, ic.longitude_deg) *
                feet_per_metre;
            a.aircraft->initialize(ic);
            remember_start(a, ic, player_seaplane_);
            a.on_plan = false;
            a.on_final_to = *runway;
            // **On final since now**, a leader for a player's turn
            // (`final_wait`), as a player started there is.
            a.on_final_since_s =
                static_cast<double>(steps_) / static_cast<double>(glideslope::sim::steps_per_second);
            a.on_final_kts = final_start_kts(a.model, *speeds, *a.aircraft);
            a.on_final_start_ft = ic.altitude_ft;
            land_on_final(a);
            std::printf("aircraft %u, an AI's %s, starts on final to %s %.1f miles out, %s\n",
                        static_cast<unsigned>(a.index), a.model.c_str(), runway->name.c_str(),
                        out_nm,
                        learnt_for(a.model) ? "to be handed to the learnt landing at its gate"
                                            : "landed by the approach autopilot");
            break;
        }
        std::fflush(stdout);
        return {};
    }

    // **A route given to the first AI aircraft flying its plan, as a
    // player's copilot's is** (`--ai-route FILE`, for tests): checked against
    // it as it is and flown (fly_route_on), or refused - and either way said.
    // A server stepping by itself (`--steps`) flies it in simulated time.
    void ai_route(const std::string& file) {
        for (Aircraft& a : flown_) {
            if (a.ai_number <= 0 || !a.on_plan) {
                continue;
            }
            std::string refused;
            glideslope::net::CopilotRoute route;
            try {
                route = glideslope::frontend::route_from_file(file);
                refused = fly_route_on(a, route);
            } catch (const std::exception& e) {
                refused = e.what();
            }
            if (refused.empty()) {
                std::string names;
                for (const glideslope::net::RouteWaypoint& w : route.waypoints) {
                    names += " " + w.name;
                }
                if (route.landing) {
                    names += ", landing on " + route.landing->name;
                }
                if (route.vertical_landing) {
                    names += ", landing vertically on " + route.vertical_landing->name;
                }
                std::printf("aircraft %u, an AI's, flies the route of %zu:%s\n",
                            static_cast<unsigned>(a.index), route.waypoints.size(),
                            names.c_str());
            } else {
                std::printf("aircraft %u, an AI's, is refused the route: %s\n",
                            static_cast<unsigned>(a.index), refused.c_str());
            }
            break;
        }
        std::fflush(stdout);
    }

    // An AI aircraft on final (`--ai-on-final`), flown down from where it
    // is: by the approach autopilot, handing her to the learnt landing at
    // its gate where her model has one.
    void land_on_final(Aircraft& a) {
        a.controller = controller_for(*a.aircraft, a.model, trimmed_controls(*a.aircraft));
        // **Said: the controls she begins on**, her trim's, for a test to
        // hold against the trim she was started with.
        {
            const glideslope::sim::Controls& begins = a.controller->pilot();
            std::printf("aircraft %u, an AI's %s on final, begins on throttle %.4f, elevator "
                        "%.4f, pitch trim %.4f\n",
                        static_cast<unsigned>(a.index), a.model.c_str(), begins.throttle,
                        begins.elevator, begins.pitch_trim);
            std::fflush(stdout);
        }
        const auto speeds = figures_.find(a.model);
        if (speeds == figures_.end() || !speeds->second.lands) {
            hold_course(a);
            return;
        }
        if (const auto policy = learnt_for(a.model)) {
            a.controller->to_ai_approach(*a.on_final_to, *speeds->second.lands, policy);
        } else {
            a.controller->to_ai_approach(*a.on_final_to, *speeds->second.lands);
        }
        // **Said: the speed she is flown down at, for what she weighs**
        // (sim::for_weight), and her figures' speed and the weight it is for.
        if (const glideslope::sim::Lander* lander = a.controller->lander()) {
            std::printf("aircraft %u, an AI's %s at %.0f lb, is flown down final at %.1f kt; "
                        "her figures give %.1f kt for %.0f lb\n",
                        static_cast<unsigned>(a.index), a.model.c_str(),
                        a.aircraft->property("inertia/weight-lbs"), lander->speeds().vref_kts,
                        speeds->second.lands->vref_kts, speeds->second.lands->reference_lbs);
            std::fflush(stdout);
        }
        a.learnt_runway = a.on_final_to->name;
        a.learnt_said = false;
        a.learnt_announced = false;
    }

    // **A runway end by `AIRPORT/RUNWAY`** - 'YSSY/16R' - from the strips
    // the collision ground is made from, its threshold's elevation that
    // ground's; or none, with why.
    // **Every other runway end at the airfield `spec` names**: at Sydney,
    // for 16R, 34L, 16L, 34R, 07 and 25 - as the runways the ground is made
    // from have them.
    std::vector<glideslope::sim::Runway> other_ends_of(const std::string& spec) {
        const std::size_t slash = spec.find('/');
        const std::string airport = spec.substr(0, slash);
        const std::string ident = spec.substr(slash + 1);
        std::vector<glideslope::sim::Runway> out;
        const auto surfaces = glideslope::world::runway_surfaces(data_);
        for (std::size_t i = 0; i < surfaces->size(); ++i) {
            const glideslope::world::RunwayStrip& strip = surfaces->at(i).strip;
            if (strip.airport != airport) {
                continue;
            }
            const bool ours = strip.le_ident == ident || strip.he_ident == ident;
            for (const bool he : {false, true}) {
                if ((he ? strip.he_ident : strip.le_ident) == ident) {
                    continue;
                }
                const double lat = he ? strip.he_latitude_deg : strip.le_latitude_deg;
                const double lon = he ? strip.he_longitude_deg : strip.le_longitude_deg;
                const auto end = glideslope::world::runway_end(
                    *surfaces, i, he,
                    collision_->height_above_ellipsoid(lat, lon) * feet_per_metre);
                // Its own runway's other end first.
                if (ours) {
                    out.insert(out.begin(), end);
                } else {
                    out.push_back(end);
                }
            }
        }
        return out;
    }

    std::optional<glideslope::sim::Runway> runway_end_named(const std::string& spec,
                                                            std::string& why) {
        const std::size_t slash = spec.find('/');
        const std::string airport = spec.substr(0, slash);
        const std::string ident = spec.substr(slash + 1);
        const auto surfaces = glideslope::world::runway_surfaces(data_);
        for (std::size_t i = 0; i < surfaces->size(); ++i) {
            const glideslope::world::RunwayStrip& strip = surfaces->at(i).strip;
            if (strip.airport != airport) {
                continue;
            }
            for (const bool he : {false, true}) {
                if ((he ? strip.he_ident : strip.le_ident) != ident) {
                    continue;
                }
                const double lat = he ? strip.he_latitude_deg : strip.le_latitude_deg;
                const double lon = he ? strip.he_longitude_deg : strip.le_longitude_deg;
                return glideslope::world::runway_end(
                    *surfaces, i, he, collision_->height_above_ellipsoid(lat, lon) * feet_per_metre);
            }
        }
        why = "no runway " + ident + " at " + airport + " in the runways the ground is made from";
        return std::nullopt;
    }

    // **A player's aircraft handed to the learnt landing** (`CONTROLLER_SWAP`
    // to `LEARNT_LANDING`): only where its model has one
    // (sim::learnt_landing) and it is at that landing's gate on the final
    // approach to a runway of the world's (world::learnt_gate_runway) - the
    // gate the CLI hands it over at. Then the policy flies it down to the
    // touch and the approach autopilot rolls it out, as `glideslope_cli land
    // --learnt` does, through the same controller every hand-over goes
    // through, so the swap steps nothing; taking it back is `hand(index,
    // false)`, as from any AI. Returns why not, or nothing if it was handed
    // over.
    std::string hand_to_learnt(std::uint8_t index) {
        for (Aircraft& a : flown_) {
            if (a.index != index || a.slot < 0) {
                continue;
            }
            if (a.wrecked_at_s >= 0.0) {
                return "it is a wreck";
            }
            if (a.controller && a.controller->learnt()) {
                return "the learnt landing has it already";
            }
            const std::shared_ptr<const glideslope::sim::LearntPolicy> policy =
                learnt_for(a.model);
            if (!policy) {
                return "the " + a.model + " has no learnt landing";
            }
            const glideslope::world::LearntGateFound gate = glideslope::world::learnt_gate_runway(
                *glideslope::world::runway_surfaces(data_), *a.aircraft, *policy,
                [this](double lat, double lon) {
                    return collision_->height_above_ellipsoid(lat, lon);
                });
            if (!gate.runway) {
                return "not at the learnt landing's gate: " + gate.why;
            }
            if (!a.controller) {
                a.controller = controller_for(*a.aircraft, a.model, a.held);
            }
            const auto speeds = figures_.find(a.model);
            if (speeds == figures_.end() || !speeds->second.lands) {
                return "the " + a.model + " has no approach speeds to roll out at";
            }
            // Accepted: a lesson the instructor was flying ends here.
            end_lesson(a, "the learnt landing was asked for");
            a.copilot_route.clear();
            a.copilot_route_lands_alone = false;
            // From what she flies now: the pilot's held controls, if the
            // pilot has her.
            if (!ai_flying(a)) {
                a.controller->set_pilot(a.held);
            }
            a.controller->to_ai_learnt_approach(*gate.runway, *speeds->second.lands, policy);
            a.learnt_runway = gate.runway->name;
            a.learnt_said = false;
            announced_.push_back({index, glideslope::net::Controller::learnt_landing,
                                  static_cast<double>(steps_) /
                                      static_cast<double>(glideslope::sim::steps_per_second)});
            // **And how far inside the gate's near edge**, for a test that
            // judges how much she had to spare (client_stays_at_gate.cmake).
            const double along_m =
                glideslope::sim::learnt_gate_along_m(*a.aircraft, *gate.runway);
            std::printf("aircraft %u handed to the learnt landing, on final to %s, %.3f miles "
                        "out, %.0f m before the gate's near edge\n",
                        static_cast<unsigned>(index), gate.runway->name.c_str(),
                        along_m / 1852.0, along_m - glideslope::sim::LearntGate::nearest_m);
            std::fflush(stdout);
            return {};
        }
        return "it is not a player's aircraft";
    }

    // **The speed one put on final starts at**: her learnt landing's own,
    // where her model has one trained at her weight - its gate admits her
    // only near the speed it was trained at (sim::Controller::to_ai_approach)
    // - and otherwise her approach speed for what she weighs as loaded
    // (sim::for_weight), which is what her approach autopilot will fly.
    double final_start_kts(const std::string& model, const glideslope::sim::ApproachSpeeds& speeds,
                           const glideslope::sim::Aircraft& aircraft) {
        const double lbs = aircraft.loaded_weight_lbs();
        if (const auto policy = learnt_for(model); policy && policy->trained_for(lbs)) {
            return policy->vref_kts;
        }
        return glideslope::sim::for_weight(speeds, lbs).vref_kts;
    }

    // The learnt landing for a model, read once; null for none, and for one
    // that cannot be read - said, not swallowed.
    std::shared_ptr<const glideslope::sim::LearntPolicy> learnt_for(const std::string& model) {
        auto it = learnt_.find(model);
        if (it == learnt_.end()) {
            std::shared_ptr<const glideslope::sim::LearntPolicy> policy;
            try {
                policy = glideslope::sim::learnt_landing(data_, model);
            } catch (const std::exception& e) {
                std::fprintf(stderr, "  %s: its learnt landing cannot be read (%s)\n",
                             model.c_str(), e.what());
            }
            it = learnt_.emplace(model, std::move(policy)).first;
        }
        return it->second;
    }

    // **A plan's landing on the ground it is flown over** (`land`): its
    // threshold's elevation the collision ground's, as a take-off's runway's
    // is - what the wheels meet, so that the flare is flown to it.
    void ground_the_landing(glideslope::sim::FlightPlan& plan) {
        if (plan.landing) {
            plan.landing->elevation_ft =
                collision_->height_above_ellipsoid(plan.landing->threshold_lat_deg,
                                                   plan.landing->threshold_lon_deg) *
                feet_per_metre;
        }
    }

    // **An AI's approach handed to the learnt landing at its gate**
    // (`--ai-on-final`): its controller did it, the step she was inside it;
    // said here and announced to every client, once, as a player's is.
    void learnt_at_gate(Aircraft& a) {
        if (a.slot >= 0 || a.learnt_announced || !a.controller || !a.controller->learnt() ||
            !a.controller->learnt_runway()) {
            return;
        }
        a.learnt_announced = true;
        a.learnt_runway = a.controller->learnt_runway()->name;
        a.learnt_said = false;
        announced_.push_back({a.index, glideslope::net::Controller::learnt_landing,
                              static_cast<double>(steps_) /
                                  static_cast<double>(glideslope::sim::steps_per_second)});
        std::printf("aircraft %u, an AI's, handed to the learnt landing at its gate, on final "
                    "to %s\n",
                    static_cast<unsigned>(a.index), a.learnt_runway.c_str());
        std::fflush(stdout);
    }

    // **What the learnt landing did**, said once when it has stopped her:
    // where she touched and how hard, and where she stopped.
    void learnt_landed(Aircraft& a, std::vector<std::string>& happened) {
        const glideslope::sim::LearntLander* l = a.controller ? a.controller->learnt() : nullptr;
        if (l == nullptr || a.learnt_said || l->stage() != glideslope::sim::LearntLander::Stage::stopped) {
            return;
        }
        a.learnt_said = true;
        char text[256];
        std::snprintf(text, sizeof text,
                      "aircraft %u: the learnt landing touched down on %s at %.0f ft/min, "
                      "%+.2f m across the centreline, and stopped %.0f m along, %+.2f m across, "
                      "%.0f s in",
                      static_cast<unsigned>(a.index), l->rollout().runway().name.c_str(),
                      l->touchdown_sink_fpm(), l->touchdown_across_m(),
                      -l->rollout().along_m(), l->rollout().across_m(), now_s());
        happened.emplace_back(text);
    }

    // **A copilot's route for a player's own aircraft** (`COPILOT_ROUTE`,
    // REQUIREMENTS.md section 5 as decided 2026-09-30): planned on the
    // player's client with the player's key, and here an input like any
    // other - **trusted no further than a plan**. It is read as a flight plan
    // from where the aircraft is (sim::parse_flight_plan refuses what it
    // cannot read, and an orbit too tight for its speed), and checked against
    // the aircraft as this server has it, by the checks a copilot's answer is
    // held to (copilot::change_refusal): heights above the ground under it,
    // airspeeds the aircraft flies, nothing more than 200 km away, a glide
    // only with its engine stopped. Refused, nothing changes, and why is
    // returned. Taken, the aircraft is handed to the AI if its player was
    // flying it - announced as any hand-over is - and flies the route from
    // here: its heights above the sea, as the aircraft's are above the
    // ellipsoid. Empty when flown.
    //
    // **Nothing a route holds, and nothing an aircraft lacks, ends the
    // server**: whatever a check throws is a refusal, saying what it was.
    std::string fly_route(std::uint8_t index, const glideslope::net::CopilotRoute& route) {
        std::string refused;
        try {
            refused = fly_route_checked(index, route);
        } catch (const std::exception& e) {
            refused = std::string("it could not be checked: ") + e.what();
        }
        // **Flown, a lesson the instructor was flying ends**; refused, it
        // goes on.
        if (refused.empty()) {
            for (Aircraft& a : flown_) {
                if (a.index == index && a.slot >= 0) {
                    end_lesson(a, "her copilot's route was sent");
                }
            }
        }
        return refused;
    }

    std::string fly_route_checked(std::uint8_t index, const glideslope::net::CopilotRoute& route) {
        Aircraft* found = nullptr;
        for (Aircraft& a : flown_) {
            if (a.index == index && a.slot >= 0) {
                found = &a;
            }
        }
        if (found == nullptr) {
            return "no player's aircraft is number " + std::to_string(index);
        }
        return fly_route_on(*found, route);
    }

    // The checks and the flying, for an aircraft found: a player's, or one
    // given to the AI in the air and planned by the server's model.
    std::string fly_route_on(Aircraft& a, const glideslope::net::CopilotRoute& route) {
        const std::uint8_t index = a.index;
        if (a.wrecked_at_s >= 0.0) {
            return "it is a wreck";
        }
        const glideslope::sim::Aircraft& craft = *a.aircraft;
        const double lat = craft.property("position/lat-geod-deg");
        const double lon = craft.property("position/long-gc-deg");
        const double undulation_ft = geoid_.undulation(lat, lon) * feet_per_metre;
        if (!a.brief) {
            return "its speeds are not known, so no route can be checked for it: " + a.no_brief;
        }
        const glideslope::copilot::Brief& brief = *a.brief;
        glideslope::copilot::Situation now;
        const glideslope::frontend::StationWet told = wet_nearest(lat, lon);
        now.wet_runways = told.wet;
        // Which station's runways the route is checked against, said.
        if (!told.station.empty()) {
            std::printf("the route check for aircraft %u %s\n", static_cast<unsigned>(index),
                        glideslope::frontend::told_by_nearest(told).c_str());
            std::fflush(stdout);
        }
        now.latitude_deg = lat;
        now.longitude_deg = lon;
        now.altitude_ft = craft.property("position/h-sl-ft") - undulation_ft;
        // The ground as the aircraft meets it: the collision ground, every
        // runway its own surface - what the player's copilot is told too.
        now.ground_ft = collision_->height_above_geoid(lat, lon) * feet_per_metre;
        now.heading_deg = craft.property("attitude/psi-deg");
        now.airspeed_kts = craft.property("velocities/vc-kts");
        now.engine_running = !engine_stopped(a);
        now.weight_lbs = craft.property("inertia/weight-lbs");
        if (a.controller) {
            now.gliding_kts = a.controller->glide();
        }
        // The route as a plan's lines, read by the plan's own reader.
        std::string text = "aircraft " + a.catalogue_id + "\n";
        char line[256];
        std::snprintf(line, sizeof line, "start %.7f %.7f %.1f %.1f %.1f\n", lat, lon,
                      now.altitude_ft, now.heading_deg, std::max(now.airspeed_kts, 1.0));
        text += line;
        for (const glideslope::net::RouteWaypoint& w : route.waypoints) {
            if (w.orbit) {
                std::snprintf(line, sizeof line, " %.7f %.7f %.1f %.1f %.1f %u %s\n", w.latitude_deg,
                              w.longitude_deg, w.orbit->radius_m, w.altitude_ft, w.airspeed_kts,
                              static_cast<unsigned>(w.orbit->turns), w.orbit->right ? "right" : "left");
                text += "orbit " + w.name + line;
            } else {
                std::snprintf(line, sizeof line, " %.7f %.7f %.1f %.1f%s\n", w.latitude_deg,
                              w.longitude_deg, w.altitude_ft, w.airspeed_kts,
                              w.fly_over ? " flyover" : "");
                text += "waypoint " + w.name + line;
            }
        }
        if (route.landing) {
            const glideslope::net::RouteLanding& l = *route.landing;
            std::snprintf(line, sizeof line, " %.7f %.7f %.1f %.1f %.1f\n", l.latitude_deg,
                          l.longitude_deg, l.elevation_ft, l.heading_deg, l.length_m);
            text += "land " + l.name + line;
            // **Landed only on a runway of this server's own ground**: the
            // runways of the collision ground near the landing's threshold
            // are what it is held to (copilot::landing_field), and what it is
            // landed on, not the route's numbers for it.
            now.fields = ends_near(l.latitude_deg, l.longitude_deg);
        }
        if (route.vertical_landing) {
            const glideslope::net::RouteVerticalLanding& v = *route.vertical_landing;
            std::snprintf(line, sizeof line, " %.7f %.7f %.1f\n", v.latitude_deg,
                          v.longitude_deg, v.hover_s);
            text += "land_vertically " + v.name + line;
        }
        glideslope::copilot::Change change;
        change.keep = false;
        change.glide_kts = route.glide_kts;
        try {
            change.plan = glideslope::sim::parse_flight_plan(text);
        } catch (const glideslope::sim::FlightPlanError& e) {
            return e.what();
        }
        if (std::string why = glideslope::copilot::change_refusal(brief, now, change); !why.empty()) {
            return why;
        }
        // The runway it lands on, the server's own: never none past the check
        // above, and refused, not followed, if it ever were.
        const glideslope::world::RunwayEnd* landing_end =
            change.plan.landing ? glideslope::copilot::landing_field(now, *change.plan.landing)
                                : nullptr;
        if (change.plan.landing && landing_end == nullptr) {
            return "its landing is on none of this server's runways";
        }
        if (!ai_flying(a)) {
            (void)hand(index, true);
        }
        glideslope::sim::FlightPlan plan = change.plan;
        for (glideslope::sim::Waypoint& w : plan.waypoints) {
            w.altitude_ft += geoid_.undulation(w.latitude_deg, w.longitude_deg) * feet_per_metre;
        }
        if (landing_end != nullptr) {
            plan.landing = glideslope::world::as_runway(*landing_end, 0.0);
            ground_the_landing(plan);
        }
        a.controller->replan(std::move(plan));
        a.controller->set_glide(route.glide_kts);
        // **The player's copilot's route replaces any plan it had**, on
        // purpose: an AI's aircraft a player took over was still marked as
        // flying the server's plan, and a wreck would have started it on
        // that plan again. Now its player's route is what it flies, and
        // wrecked it flies again holding the course it started on, as any
        // player's aircraft the AI flies does (fly_again) - the route gone
        // with the wreck.
        a.on_plan = false;
        a.copilot_route.clear();
        a.copilot_route_lands_alone = false;
        for (const glideslope::net::RouteWaypoint& w : route.waypoints) {
            a.copilot_route.push_back(w.name);
        }
        a.copilot_route_lands_alone = route.waypoints.empty() && route.landing.has_value();
        a.route_leg = 0;
        a.route_leg_nearest_m = std::numeric_limits<double>::infinity();
        return {};
    }

    // **The runway ends of the collision ground near a place**, within a
    // kilometre of it - both ends of every runway there, each its threshold,
    // its heading and length along the runway to the other end, and the
    // ground's elevation there above the sea - as a copilot is told the
    // runways near it.
    std::vector<glideslope::world::RunwayEnd> ends_near(double lat, double lon) {
        std::vector<glideslope::world::RunwayEnd> out;
        const glideslope::world::RunwaySurfaces& surfaces = collision_->runways();
        for (std::size_t i = 0; i < surfaces.size(); ++i) {
            const glideslope::world::RunwayStrip& strip = surfaces.at(i).strip;
            for (const bool he : {false, true}) {
                const double end_lat = he ? strip.he_latitude_deg : strip.le_latitude_deg;
                const double end_lon = he ? strip.he_longitude_deg : strip.le_longitude_deg;
                if (glideslope::sim::distance_m(lat, lon, end_lat, end_lon) > 1000.0) {
                    continue;
                }
                const glideslope::sim::Runway r = glideslope::world::runway_end(
                    surfaces, i, he,
                    collision_->height_above_geoid(end_lat, end_lon) * feet_per_metre);
                glideslope::world::RunwayEnd e;
                e.airport = strip.airport;
                e.ident = he ? strip.he_ident : strip.le_ident;
                e.latitude_deg = r.threshold_lat_deg;
                e.longitude_deg = r.threshold_lon_deg;
                e.elevation_ft = r.elevation_ft;
                e.heading_deg = r.heading_deg;
                e.length_m = r.length_m;
                out.push_back(std::move(e));
            }
        }
        return out;
    }

    // **The runway ends the server knows of, for a diversion**
    // (world::diversion_runways): both ends of every runway of its
    // collision ground's world within reach, by distance - a distance each -
    // and the ground's elevation looked up only for an end judged.
    glideslope::world::DiversionRunways known_runway_ends() {
        return glideslope::world::diversion_runways(
            collision_->runways(), [this](double end_lat, double end_lon) {
                return collision_->height_above_geoid(end_lat, end_lon) * feet_per_metre;
            });
    }

    // The simulation's clock.
    double now_s() const {
        return static_cast<double>(steps_) / static_cast<double>(glideslope::sim::steps_per_second);
    }

    // **The weather every aircraft flies** (REQUIREMENTS.md 6.3), and every
    // client is sent: a report, on the session's clock
    // (frontend::SessionClocked) - so that two aircraft side by side meet the
    // same gust whenever each was made. Every aircraft flying now and every
    // one made later flies it.
    //
    // **Over the collision ground**, on the server and every client alike:
    // the thermals stand on it, and the ground's lift is made from it - over
    // a lattice (world::GroundLift), each place's 256 heights and transform
    // made once, cheap enough for a predicting client to fly every step
    // again. Made exactly at every step it was not: a sanitized build fell
    // 4.7 s behind (2026-10-06). **Its tiles fetched ahead, never waited
    // for** (frontend::air_ground): a step never waits on the network.
    void fly_in(std::vector<glideslope::world::WeatherReport> stations, double blend_s) {
        if (!air_tiles_) {
            air_tiles_ = std::make_shared<glideslope::world::TilesAhead>(
                coverage_, glideslope::platform::cache_directory(), fetch_);
        }
        air_ = std::make_shared<glideslope::world::StationSlots>(
            &geoid_, glideslope::frontend::air_ground(collision_, air_tiles_, &geoid_),
            glideslope::frontend::air_water(collision_, air_tiles_, &geoid_));
        session_air_ = std::make_shared<glideslope::frontend::SessionClocked>(
            air_, [this] { return now_s(); });
        for (std::vector<Aircraft>* each : {&flown_, &waiting_}) {
            for (Aircraft& a : *each) {
                a.aircraft->set_weather(session_air_);
            }
        }
        weather_blend_s_ = blend_s;
        stations_change(std::move(stations));
        // **Started again in it, once it is had**: one started in the air
        // and not yet flown, so that she is trimmed in the session's air
        // (sim::Aircraft::set_weather) - its stations set, not the empty
        // slots before them.
        for (std::vector<Aircraft>* each : {&flown_, &waiting_}) {
            for (Aircraft& a : *each) {
                if (!a.aircraft->started_unstepped()) {
                    continue;
                }
                a.aircraft->initialize(a.start);
                const glideslope::sim::Controls trim = trimmed_controls(*a.aircraft);
                std::printf("aircraft %u, %s, started again in the session's air: trimmed at "
                            "throttle %.4f, elevator %.4f, pitch trim %.4f\n",
                            static_cast<unsigned>(a.index), a.id.c_str(), trim.throttle,
                            trim.elevator, trim.pitch_trim);
                std::fflush(stdout);
                // **And her controller with it**: one put on final began on
                // the trim she had in standard air (land_on_final).
                if (a.on_final_to && !a.on_plan) {
                    land_on_final(a);
                }
            }
        }
    }
    // **A new report for the first station**, blended in from now over the
    // blend `fly_in` was given (`--metar-then`).
    void weather_changes(glideslope::world::WeatherReport report) {
        set_slot(0, std::move(report));
    }
    // **The stations found now** (world::stations_around), each kept in the
    // slot it had: a station still found has its new report blended in, one
    // found anew takes an empty slot, and one no longer found empties its
    // own - which changes the stations, blended from now (world::StationSlots).
    void stations_change(std::vector<glideslope::world::WeatherReport> stations) {
        for (glideslope::world::SlotChange& c :
             glideslope::world::slot_changes(*air_, std::move(stations))) {
            set_slot(c.slot, std::move(c.report));
        }
    }
    // **A report's runway states laid on its station's runways once they
    // are had** (frontend::StationRunways), so that an aircraft on a runway
    // reported contaminated brakes on it as reported. Looked at before every
    // step and never waited for: until the runways come - fetched on a
    // thread of their own - the state lies on no runway. Said once if they
    // cannot be had; told every client again when laid.
    void lay_runways_when_had() {
        if (!air_) {
            return;
        }
        for (std::size_t i = 0; i < air_->slots().size(); ++i) {
            if (!air_->slots()[i]) {
                continue;
            }
            std::string why;
            if (station_runways_.lay(*air_->slots()[i], &why)) {
                ++slots_[i].runway_conditions;
                std::printf("runways laid at %.3f s: %zu reported contaminated\n", now_s(),
                            air_->slots()[i]->report().contaminated.size());
                std::fflush(stdout);
            }
            if (!why.empty()) {
                std::fprintf(stderr, "glideslope_server: %s\n", why.c_str());
            }
        }
    }
    // **What the clients are told of a slot's runways** (net::RunwayConditions),
    // and how many times it has changed: after every weather, and when the
    // runways are laid. None for an empty slot.
    std::optional<glideslope::net::RunwayConditions> runway_conditions_said(std::size_t i) const {
        if (!air_ || i >= air_->slots().size() || !air_->slots()[i]) {
            return std::nullopt;
        }
        return glideslope::frontend::runway_conditions_said(
            *air_->slots()[i], slots_[i].changed_at_s, now_s(), static_cast<std::uint8_t>(i));
    }
    // How many slots there are: every one there has ever been.
    std::size_t weather_slots() const { return slots_.size(); }
    int runway_conditions(std::size_t i) const { return slots_[i].runway_conditions; }
    // What a slot flies, for the clients: none is still air there.
    const glideslope::world::WeatherReport* weather(std::size_t i) const {
        return air_ && i < air_->slots().size() && air_->slots()[i] ? &air_->slots()[i]->report()
                                                                    : nullptr;
    }
    // The first station's, for what is said of the weather.
    const glideslope::world::WeatherReport* weather() const { return weather(0); }
    // **Where the station flown nearest a place wets the runways**
    // (frontend::wet_runways_nearest): what a copilot there is told, judged
    // as it is asked - not the first slot's station.
    glideslope::frontend::StationWet wet_nearest(double latitude_deg, double longitude_deg) const {
        std::vector<const glideslope::world::WeatherReport*> flown;
        if (air_) {
            for (const auto& slot : air_->slots()) {
                flown.push_back(slot ? &slot->report() : nullptr);
            }
        }
        return glideslope::frontend::wet_runways_nearest(flown, latitude_deg, longitude_deg);
    }
    double weather_changed_at_s(std::size_t i) const { return slots_[i].changed_at_s; }
    // When the stations last changed (world::StationSlots).
    double stations_changed_at_s() const {
        return air_ && std::isfinite(air_->set_changed_at_s()) ? air_->set_changed_at_s() : 0.0;
    }
    // **Everything a slot's weather blends from**, oldest first
    // (world::ReportedWeather::blending_chain): empty when nothing blends.
    std::vector<const glideslope::world::ReportedWeather*> weather_blending_chain(
        std::size_t i) const {
        return air_ && i < air_->slots().size() && air_->slots()[i]
                   ? air_->slots()[i]->blending_chain(now_s())
                   : std::vector<const glideslope::world::ReportedWeather*>{};
    }
    // **Everything a client joining is told of the weather**
    // (frontend::weather_said_on_joining): mid-change, the stations it
    // blends from first.
    std::vector<std::vector<std::uint8_t>> weather_said_on_joining() const {
        const glideslope::world::StationSlots none(nullptr);
        return glideslope::frontend::weather_said_on_joining(air_ ? *air_ : none, slots_.size(),
                                                             weather_blend_s_, now_s());
    }
    double weather_blend_s() const { return weather_blend_s_; }
    // How many weathers a slot has had: a client told an older count is told again.
    int weathers(std::size_t i) const { return slots_[i].weathers; }
    // **The stations flown**, as every aircraft flies them on the session's
    // clock; null before any weather.
    const std::shared_ptr<glideslope::world::StationSlots>& stations() const { return air_; }
    // **The stations flown now** (world::StationSlots::stations_flown).
    std::vector<glideslope::world::WeatherReport> stations_flown() const {
        return air_ ? air_->stations_flown() : std::vector<glideslope::world::WeatherReport>{};
    }
    // **Where every aircraft is**, for the stations around them.
    std::vector<std::pair<double, double>> places() const {
        std::vector<std::pair<double, double>> out;
        for (const std::vector<Aircraft>* each : {&flown_, &waiting_}) {
            for (const Aircraft& a : *each) {
                out.emplace_back(a.aircraft->property("position/lat-geod-deg"),
                                 a.aircraft->property("position/long-gc-deg"));
            }
        }
        return out;
    }
    // Where the first aircraft is, for a METAR given with no --station: the
    // AI's, where its plan starts - or where that plan starts the players, on
    // a server with no aircraft yet.
    std::optional<std::pair<double, double>> first_place() const {
        for (const std::vector<Aircraft>* each : {&flown_, &waiting_}) {
            if (!each->empty()) {
                const Aircraft& a = each->front();
                return std::make_pair(a.aircraft->property("position/lat-geod-deg"),
                                      a.aircraft->property("position/long-gc-deg"));
            }
        }
        return std::make_pair(start_.latitude_deg, start_.longitude_deg);
    }

    // **An aircraft given to the AI in the air, planned by the server's
    // model** (`--hand-over-planner`; REQUIREMENTS.md section 5, decided
    // 2026-10-02): asked with the server's key, off the stepping thread
    // (copilot::Copilot), from where the aircraft is - told what it is, how
    // it flies, the runways near it, and the data's hand-over words. What
    // it answers is checked again here as a player's copilot's route is
    // (fly_route_on) and flown. With no planner, or one refused for want of
    // its key, the aircraft goes on as it was given: `as_before`, said.
    void plan_hand_over(Aircraft& a, const std::string& because, const std::string& as_before) {
        retire(std::move(a.hand_over_copilot));
        a.copilot_route.clear();
        a.copilot_route_lands_alone = false;
        a.planned_route_seen = 0;
        a.handed_because = because;
        if (hand_over_planner_.provider.empty()) {
            std::printf("aircraft %u, %s, is planned by no model: it %s\n",
                        static_cast<unsigned>(a.index), because.c_str(), as_before.c_str());
            std::fflush(stdout);
            return;
        }
        try {
            if (!a.brief) {
                throw std::runtime_error("its speeds are not known: " + a.no_brief);
            }
            const bool played_back = hand_over_playback_.has_value();
            const std::string key =
                played_back                                ? std::string()
                : hand_over_planner_.provider == "openai" ? glideslope::platform::openai_key()
                                                           : glideslope::platform::anthropic_key();
            glideslope::copilot::Post post =
                played_back ? *hand_over_playback_
                : hand_over_planner_.record.empty()
                    ? glideslope::copilot::http_post()
                    : glideslope::copilot::recording(glideslope::copilot::http_post(),
                                                     hand_over_planner_.record);
            auto provider = glideslope::copilot::make_provider(
                hand_over_planner_.provider, key, hand_over_planner_.model, std::move(post),
                played_back);
            glideslope::copilot::Brief brief = *a.brief;
            brief.aircraft_name = glideslope::sim::find_aircraft(data_, a.catalogue_id).name;
            brief.task = hand_over_words_;
            const std::string who = provider->name() + ", " + provider->model() +
                                    (played_back ? ", played back" : "");
            a.hand_over_copilot =
                std::make_shared<glideslope::copilot::Copilot>(std::move(provider), brief);
            // Asked now if the world's runways have been read, or as soon as
            // they have (hand_over_answers): the question never waits on
            // them, so giving it up is never held up by their download.
            a.hand_over_asked = false;
            if (runways_ready()) {
                ask_hand_over(a);
            }
            std::printf("aircraft %u, %s, is planned by %s, asked from where it is\n",
                        static_cast<unsigned>(a.index), because.c_str(), who.c_str());
        } catch (const glideslope::copilot::ProviderError& e) {
            std::printf("aircraft %u, %s: %s is refused: %s; it %s instead\n",
                        static_cast<unsigned>(a.index), because.c_str(),
                        hand_over_planner_.provider.c_str(), e.what(), as_before.c_str());
        } catch (const std::exception& e) {
            std::printf("aircraft %u, %s, cannot be planned: %s; it %s instead\n",
                        static_cast<unsigned>(a.index), because.c_str(), e.what(),
                        as_before.c_str());
        }
        std::fflush(stdout);
    }

    bool runways_ready() const {
        return runways_.valid() &&
               runways_.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
    }

    // **The hand-over's question, asked**: what it is told read here on the
    // stepping thread - the aircraft's properties are for this thread alone -
    // but for the runways near it, looked up on the question's own, from
    // the world's runways, read by now.
    void ask_hand_over(Aircraft& a) {
        glideslope::frontend::StationWet told;
        glideslope::copilot::Situation now = situation_of(a, &told);
        now.event = "the aircraft has been handed to you, " + a.handed_because;
        // Which station's runways it was told, said.
        if (!told.station.empty()) {
            std::printf("the hand-over's copilot for aircraft %u %s\n",
                        static_cast<unsigned>(a.index),
                        glideslope::frontend::told_by_nearest(told).c_str());
            std::fflush(stdout);
        }
        const std::shared_future<std::shared_ptr<const std::vector<glideslope::world::RunwayEnd>>>
            runways = runways_;
        a.hand_over_copilot->ask([now, runways]() mutable {
            now.fields = fields_near(*runways.get(), now.latitude_deg, now.longitude_deg);
            return now;
        });
        a.hand_over_asked = true;
    }

    // **A hand-over's question let go**: given up at once, and destroyed now
    // only if nothing of it is running - else kept in `retiring_` until it
    // is (hand_over_answers), so that the stepping thread never waits.
    void retire(std::shared_ptr<glideslope::copilot::Copilot> copilot) {
        if (!copilot) {
            return;
        }
        copilot->give_up();
        if (!copilot->settled()) {
            retiring_.push_back(std::move(copilot));
        }
    }

    // The flight as the server has it, for a model to be told.
    // `told`, where given, is the station whose runways it was told.
    glideslope::copilot::Situation situation_of(const Aircraft& a,
                                                glideslope::frontend::StationWet* told = nullptr) {
        const glideslope::sim::Aircraft& craft = *a.aircraft;
        glideslope::copilot::Situation now;
        now.latitude_deg = craft.property("position/lat-geod-deg");
        now.longitude_deg = craft.property("position/long-gc-deg");
        const glideslope::frontend::StationWet nearest =
            wet_nearest(now.latitude_deg, now.longitude_deg);
        now.wet_runways = nearest.wet;
        if (told != nullptr) {
            *told = nearest;
        }
        now.altitude_ft = craft.property("position/h-sl-ft") -
                          geoid_.undulation(now.latitude_deg, now.longitude_deg) * feet_per_metre;
        now.ground_ft =
            collision_->height_above_geoid(now.latitude_deg, now.longitude_deg) * feet_per_metre;
        now.heading_deg = craft.property("attitude/psi-deg");
        now.airspeed_kts = craft.property("velocities/vc-kts");
        now.vertical_speed_fpm = craft.property("velocities/h-dot-fps") * 60.0;
        now.engine_running = !engine_stopped(a);
        now.weight_lbs = craft.property("inertia/weight-lbs");
        if (a.controller) {
            now.gliding_kts = a.controller->glide();
            // **The route it flies, told**: an aircraft left by its player
            // flies the server's plan file until the model answers, and the
            // model is asked about that flight, not one holding its course.
            if (const glideslope::sim::Navigator* navigating = a.controller->navigator()) {
                now.route = navigating->still_to_fly();
            }
        }
        return now;
    }

    // Runway ends within 40 km that say their elevation, nearest first: at
    // most six, as a player's copilot is told.
    static std::vector<glideslope::world::RunwayEnd>
    fields_near(const std::vector<glideslope::world::RunwayEnd>& runways, double lat, double lon) {
        std::vector<std::pair<double, const glideslope::world::RunwayEnd*>> nearby;
        for (const glideslope::world::RunwayEnd& end : runways) {
            if (std::isnan(end.elevation_ft)) {
                continue;
            }
            const double d = glideslope::sim::distance_m(lat, lon, end.latitude_deg, end.longitude_deg);
            if (d <= 40000.0) {
                nearby.emplace_back(d, &end);
            }
        }
        std::sort(nearby.begin(), nearby.end(),
                  [](const auto& x, const auto& y) { return x.first < y.first; });
        std::vector<glideslope::world::RunwayEnd> out;
        for (std::size_t i = 0; i < nearby.size() && i < 6; ++i) {
            out.push_back(*nearby[i].second);
        }
        return out;
    }

    // **The answers come in**, between two steps, never waited for: each
    // route checked again against the aircraft as it is now and flown, or
    // refused, and said.
    void hand_over_answers(std::vector<std::string>& happened) {
        // Questions let go, destroyed once nothing of them runs.
        retiring_.erase(std::remove_if(retiring_.begin(), retiring_.end(),
                                       [](const auto& c) { return c->settled(); }),
                        retiring_.end());
        for (Aircraft& a : flown_) {
            if (!a.hand_over_copilot) {
                continue;
            }
            char line[512];
            if (a.wrecked_at_s >= 0.0 || a.slot >= 0) {
                // Wrecked, or a player's again: its question is let go.
                retire(std::move(a.hand_over_copilot));
                continue;
            }
            if (!a.hand_over_asked) {
                if (runways_ready()) {
                    ask_hand_over(a);
                }
                continue;
            }
            std::optional<glideslope::copilot::Change> change;
            try {
                change = a.hand_over_copilot->answered();
            } catch (const std::exception& e) {
                std::snprintf(line, sizeof line, "aircraft %u's model did not plan it: %s",
                              static_cast<unsigned>(a.index), e.what());
                happened.emplace_back(line);
                retire(std::move(a.hand_over_copilot));
                continue;
            }
            if (!change) {
                continue;
            }
            retire(std::move(a.hand_over_copilot));
            for (const std::string& why : change->refused) {
                happened.push_back("aircraft " + std::to_string(a.index) +
                                   "'s model's answer refused: " + why);
            }
            if (change->keep) {
                std::snprintf(line, sizeof line, "aircraft %u's model answered keep",
                              static_cast<unsigned>(a.index));
                std::string kept = line;
                // **What it keeps, said**: the plan it was told it flies,
                // and the waypoint it flies on to - or that it holds.
                const glideslope::sim::Navigator* n =
                    a.controller ? a.controller->navigator() : nullptr;
                if (n != nullptr && !n->finished()) {
                    std::snprintf(line, sizeof line, ": it flies on to %s, %zu of %zu",
                                  n->plan().waypoints[n->next()].name.c_str(), n->next() + 1,
                                  n->plan().waypoints.size());
                    kept += line;
                } else {
                    kept += ": it holds its course";
                }
                happened.push_back(kept);
                continue;
            }
            const glideslope::net::CopilotRoute route =
                glideslope::frontend::route_of(change->plan, change->glide_kts);
            std::string names;
            for (const glideslope::sim::Waypoint& w : change->plan.waypoints) {
                names += " " + w.name;
            }
            if (const auto& l = change->plan.landing) {
                names += ", landing on " + l->name;
            }
            if (const auto& v = change->plan.vertical_landing) {
                names += ", landing vertically on " + v->name;
            }
            std::string refused;
            try {
                refused = fly_route_on(a, route);
            } catch (const std::exception& e) {
                refused = std::string("it could not be checked: ") + e.what();
            }
            if (refused.empty()) {
                // And how far its first waypoint is, for the half-minute
                // lines after to be measured from - or, for a landing alone,
                // the runway's threshold.
                std::string to_name;
                double to_lat = 0.0;
                double to_lon = 0.0;
                if (!route.waypoints.empty()) {
                    to_name = route.waypoints.front().name;
                    to_lat = route.waypoints.front().latitude_deg;
                    to_lon = route.waypoints.front().longitude_deg;
                } else {
                    to_name = route.landing->name;
                    to_lat = route.landing->latitude_deg;
                    to_lon = route.landing->longitude_deg;
                }
                std::snprintf(line, sizeof line,
                              "aircraft %u, %s, flies its model's route of %zu:%s, %.0f s in, "
                              "%.0f m from %s",
                              static_cast<unsigned>(a.index), a.handed_because.c_str(),
                              route.waypoints.size(), names.c_str(), now_s(),
                              glideslope::sim::distance_m(
                                  a.aircraft->property("position/lat-geod-deg"),
                                  a.aircraft->property("position/long-gc-deg"), to_lat, to_lon),
                              to_name.c_str());
            } else {
                std::snprintf(line, sizeof line, "aircraft %u: its model's route refused: %s",
                              static_cast<unsigned>(a.index), refused.c_str());
            }
            happened.emplace_back(line);
        }
    }

    // **Whether an aircraft flies a copilot's route**: waypoints, or a
    // landing alone.
    static bool on_copilot_route(const Aircraft& a) {
        return !a.copilot_route.empty() || a.copilot_route_lands_alone;
    }

    // **Whether every aircraft given to the AI in the air with a model to
    // plan it is settled**: its question answered, and a route it flies said
    // to be under way at five half-minute lines. What `--until-empty` waits
    // for, besides its clients, when the server has a hand-over planner.
    bool hand_overs_settled() const {
        return std::none_of(flown_.begin(), flown_.end(), [](const Aircraft& a) {
            return a.hand_over_copilot ||
                   (on_copilot_route(a) && a.slot < 0 && a.planned_route_seen < 5);
        });
    }

    // **Where each aircraft on a copilot's route has got to**, a line each:
    // the waypoint it is flying to, and how far off it is.
    std::vector<std::string> copilot_progress() {
        std::vector<std::string> out;
        for (Aircraft& a : flown_) {
            if (!on_copilot_route(a) || !a.controller || a.controller->navigator() == nullptr) {
                continue;
            }
            const glideslope::sim::Navigator& n = *a.controller->navigator();
            const double lat = a.aircraft->property("position/lat-geod-deg");
            const double lon = a.aircraft->property("position/long-gc-deg");
            char line[256];
            if (n.finished()) {
                std::snprintf(line, sizeof line,
                              "aircraft %u has flown its copilot's route of %zu",
                              static_cast<unsigned>(a.index), a.copilot_route.size());
            } else {
                const glideslope::sim::Waypoint& to = n.plan().waypoints[n.next()];
                // **An orbit's radius said too, and where round it she is**
                // - the bearing of her from its centre: an aircraft flying
                // its circle comes no nearer the centre, but goes round it.
                char round[96] = "";
                if (to.orbit) {
                    std::snprintf(round, sizeof round, ", an orbit of %.0f m, %.0f degrees round",
                                  to.orbit->radius_m,
                                  glideslope::sim::bearing_deg(to.latitude_deg, to.longitude_deg,
                                                               lat, lon));
                }
                std::snprintf(line, sizeof line,
                              "aircraft %u on its copilot's route: to %s, %zu of %zu, %.0f m "
                              "from it at %.0f kt, %.0f s in%s",
                              static_cast<unsigned>(a.index), to.name.c_str(), n.next() + 1,
                              n.plan().waypoints.size(),
                              glideslope::sim::distance_m(lat, lon, to.latitude_deg,
                                                          to.longitude_deg),
                              a.aircraft->property("velocities/vc-kts"), now_s(), round);
            }
            out.emplace_back(line);
            ++a.planned_route_seen;
        }
        return out;
    }

    // **One step of every aircraft**, which is what "the server owns them"
    // means - and **the collisions resolved**, which is the server's to decide
    // (sim/crash.hpp): each aircraft judged against the ground, and every two
    // still flying against each other. A wreck stays where it hit, not
    // stepped, for `wreck_s` of simulated time, then flies again from where it
    // started. What happened is returned, a line each, for the log.
public:
    // **Steps measured with an aircraft in a player's slot flown by the
    // AI** (`measure_apart`): what a test counts a hand-over in.
    std::int64_t handed_steps() const { return handed_steps_; }

    // **What each person has been told to do for other traffic since last
    // asked** (`TRAFFIC_INSTRUCTION`): her aircraft's number, and the words.
    // **Why the aircraft last given was not put on final**, or empty: for
    // the session it was given to, told once that session is proven.
    std::string take_not_on_final() {
        std::string out;
        out.swap(not_on_final_said_);
        return out;
    }
    std::vector<std::pair<std::uint8_t, std::string>> take_instructions() {
        std::vector<std::pair<std::uint8_t, std::string>> out;
        out.swap(instructions_);
        return out;
    }

    std::vector<std::string> step() {
        begin_lessons_found();
        ++steps_;
        const double now_s =
            static_cast<double>(steps_) / static_cast<double>(glideslope::sim::steps_per_second);
        std::vector<std::string> happened;
        // **The failure it was told to give** (`--fail-engine-at`), once.
        if (fail_engines_at_s_ >= 0.0 && !engines_failed_ && now_s >= fail_engines_at_s_) {
            engines_failed_ = true;
            for (Aircraft& a : flown_) {
                if (a.slot >= 0 && a.wrecked_at_s < 0.0) {
                    a.aircraft->fail_engine(0, false);
                    happened.push_back("aircraft " + std::to_string(a.index) +
                                       "'s engine has stopped");
                }
            }
        }
        // **A large correction built, for a test** (`--test-move-taken-back`):
        // a player's aircraft, taken back, moved up once - along the line
        // from the Earth's centre, within a fifth of a degree of the local
        // vertical - and nothing else about it touched.
        for (Aircraft& a : flown_) {
            if (a.move_at_steps < 0 || steps_ < a.move_at_steps) {
                continue;
            }
            a.move_at_steps = -1;
            if (a.slot < 0 || a.wrecked_at_s >= 0.0 || ai_flying(a)) {
                continue;
            }
            glideslope::sim::Motion m = a.aircraft->motion();
            const double r = std::sqrt(m.location_ecef_m[0] * m.location_ecef_m[0] +
                                       m.location_ecef_m[1] * m.location_ecef_m[1] +
                                       m.location_ecef_m[2] * m.location_ecef_m[2]);
            for (double& x : m.location_ecef_m) {
                x += x / r * move_taken_back_m_;
            }
            a.aircraft->set_motion(m);
            char said[128];
            std::snprintf(said, sizeof said, "aircraft %u moved %.1f m up, for a test",
                          static_cast<unsigned>(a.index), move_taken_back_m_);
            happened.emplace_back(said);
        }
        // **A planned aircraft whose turn to depart has come** is put on its
        // runway, under the lowest number free - into clear sky. Two due in
        // one step are not kept from each other: told to depart together
        // (`--ai-spacing 0`), the server puts them on their runways together.
        const std::size_t flying_before = flown_.size();
        for (auto it = waiting_.begin(); it != waiting_.end();) {
            const std::optional<std::uint8_t> number = free_number();
            if (it->departs_at_s > now_s || !number || !clear_to_depart(*it, flying_before, happened)) {
                ++it;
                continue;
            }
            it->index = *number;
            happened.push_back("aircraft " + std::to_string(it->index) + ", " + it->id +
                               ", takes off from " + it->own_plan->takeoff->runway.name);
            flown_.push_back(std::move(*it));
            it = waiting_.erase(it);
        }
        // **Every AI aircraft kept clear of the others' heights**, through
        // its autopilot, before anything is flown this step.
        keep_apart(happened);
        for (Aircraft& a : flown_) {
            if (a.wrecked_at_s >= 0.0) {
                if (now_s - a.wrecked_at_s >= wreck_s && joins_ >= wrecks_wait_for_joins_ &&
                    may_fly_again(a, happened)) {
                    fly_again(a);
                    happened.push_back("aircraft " + std::to_string(a.index) + ", " + a.id +
                                       ", flies again");
                }
                continue;
            }
            // **A player's STOVL mode selector is flown by a controller**:
            // her lift system is her flight-control laws', never the
            // player's (sim/controller.hpp), so selecting it gives her
            // one, as the client's prediction always has.
            if (!a.controller && a.slot >= 0 && a.held.stovl >= 0.5 &&
                a.aircraft->has_lift_system()) {
                a.controller = controller_for(*a.aircraft, a.model, a.flown_on.value_or(a.held));
            }
            // **Her turn that could not begin**: putting her back where the
            // lesson begins is a start, and a start can fail - a trim in
            // the air there, JSBSim refusing it. The lesson ends, told her
            // why, and whoever has her flies on; the server goes on.
            if (instructed(a)) {
                try {
                    a.lesson_flown = a.lesson->fly();
                } catch (const std::exception& e) {
                    end_lesson(a, std::string("her own turn could not begin: ") + e.what());
                }
            }
            if (instructed(a)) {
                // **The instructor's**: the lesson's step, through her own
                // controller, which the instructor hands to her person the
                // step after the lesson ends.
                const glideslope::sim::Controls flown = a.lesson_flown;
                a.aircraft->set_controls(flown);
                // The instructor's stick is her stabilator's, as her AI's.
                a.aircraft->set_pitch_law_armed(false);
                if (const glideslope::sim::LiftSystem* lift = a.controller->lift()) {
                    (void)glideslope::sim::put_lift_system(*a.aircraft, *lift);
                }
                a.flown_on = flown;
            } else if (a.controller) {
                // The AI pilot: its autopilot and navigator decide the
                // controls, which is what "the LLM plans, the controllers
                // fly" means at this end. A player's aircraft given back to
                // them has one too, flying their inputs, and carrying the
                // controls across from the AI's without a step.
                if (a.slot >= 0) {
                    a.controller->set_pilot(a.held);
                }
                const bool had_a_law = a.controller->transition() != nullptr;
                a.flown_on = glideslope::sim::apply(*a.aircraft, *a.controller);
                // **An AI's flap lever moved, for a test**
                // (`--test-ai-flap-lever`): the server's own AI's alone.
                if (a.slot < 0 && ai_flying(a) && ai_flap_lever_s_ >= 0.0 &&
                    now_s >= ai_flap_lever_s_ && a.flown_on) {
                    a.flown_on->flaps = ai_flap_lever_;
                    a.aircraft->set_controls(*a.flown_on);
                }
                // **And her gear cycled** (`--test-ai-gear-cycles`): down
                // once up, up once down, and held between.
                if (a.slot < 0 && ai_flying(a) && ai_gear_cycles_ && a.flown_on &&
                    a.aircraft->gear_retracts()) {
                    const double at = a.aircraft->property("gear/gear-pos-norm");
                    double& lever = ai_gear_lever_[a.index];
                    lever = at <= 0.01 ? 1.0 : at >= 0.99 ? 0.0 : lever;
                    a.flown_on->gear = lever;
                    a.aircraft->set_controls(*a.flown_on);
                    a.controller->gear_put(a.flown_on->gear);
                }
                said_law_since_take_back(a);
                // **Her STOVL law made**, and what it was seeded with, for a
                // test to hold her client's prediction's against.
                if (const glideslope::sim::Transition* law = a.controller->transition();
                    law && !had_a_law && a.slot >= 0) {
                    std::printf("aircraft %u's STOVL law made at step %lld: throttle "
                                "integral %.17g; pitch trim %.17g\n",
                                static_cast<unsigned>(a.index), static_cast<long long>(steps_),
                                law->throttle_integral_made_with(), a.flown_on->pitch_trim);
                    std::fflush(stdout);
                }
            } else {
                a.aircraft->set_controls(a.held);
                a.flown_on = a.held;
                // **A person's aircraft with no controller is her person's**
                // - no STOVL selector yet, nothing taken over - so her pitch
                // law is armed, as sim::apply arms it for a controller
                // flying her pilot (sim::Controller::pitch_law_armed). Left
                // to apply alone, it was never armed through a server.
                a.aircraft->set_pitch_law_armed(a.slot >= 0);
            }
            // **Her pitch law's arming said when it changes**, for a test to
            // hold her client's prediction's against.
            if (a.aircraft->has_property("fcs/pitch-law-armed")) {
                const int armed = a.aircraft->property("fcs/pitch-law-armed") >= 0.5 ? 1 : 0;
                if (armed != a.pitch_law_armed_said) {
                    std::printf("aircraft %u's pitch law %s at step %lld\n",
                                static_cast<unsigned>(a.index), armed ? "armed" : "disarmed",
                                static_cast<long long>(steps_));
                    std::fflush(stdout);
                    a.pitch_law_armed_said = armed;
                }
            }
            a.aircraft->step();
            if (a.lesson) {
                a.lesson->stepped();
                // **Handed over** (said once, by tell_lesson): a controller
                // swap, said to every client as any is - her controller
                // flies her person's inputs from the next step - and the
                // lesson goes on, judging her own flying of it until it is
                // over. The hand-over told first, then the first stage she
                // flies, on the same step.
                take_lesson_loading(a);
                tell_lesson(a);
                tell_lesson(a);
            }
            a.most_roll_deg =
                std::max(a.most_roll_deg, std::abs(a.aircraft->state().roll_deg));
            if (const auto why = a.judge.judge(*a.aircraft)) {
                wreck(a, now_s, *why, happened);
            }
            if (a.own_plan && a.on_plan) {
                follow(a);
            }
            learnt_at_gate(a);
            learnt_landed(a, happened);
            runway_news(a, happened);
        }
        // What the hand-overs' models have answered, if they have.
        hand_over_answers(happened);
        // Where each copilot's route has got to, every half minute.
        if (steps_ % (30 * glideslope::sim::steps_per_second) == 0) {
            for (std::string& line : copilot_progress()) {
                happened.push_back(std::move(line));
            }
        }
        // **A person in the circuit is told to leave it** for an AI
        // aircraft that asks.
        clear_circuits(happened);
        // How close every two AI aircraft have come, for the end to say.
        measure_apart();
        // Every two still flying, closer than the mean of their wingspans.
        for (std::size_t i = 0; i < flown_.size(); ++i) {
            for (std::size_t j = i + 1; j < flown_.size(); ++j) {
                Aircraft& a = flown_[i];
                Aircraft& b = flown_[j];
                if (a.wrecked_at_s >= 0.0 || b.wrecked_at_s >= 0.0) {
                    continue;
                }
                const glideslope::world::Ecef pa = where(a);
                const glideslope::world::Ecef pb = where(b);
                const double at_a[3] = {pa.x, pa.y, pa.z};
                const double at_b[3] = {pb.x, pb.y, pb.z};
                if (glideslope::sim::collided(at_a, a.span_ft, at_b, b.span_ft)) {
                    wreck(a, now_s, "collided with aircraft " + std::to_string(b.index),
                          happened);
                    wreck(b, now_s, "collided with aircraft " + std::to_string(a.index),
                          happened);
                }
            }
        }
        for (Aircraft& a : flown_) {
            if (a.lesson && a.wrecked_at_s >= 0.0) {
                end_lesson(a, wrecked_why);
            }
        }
        return happened;
    }

    struct Aircraft {
        std::string id; // as the dashboard names it: "c172p (AI 1)"
        std::unique_ptr<glideslope::sim::Aircraft> aircraft;
        std::unique_ptr<glideslope::sim::Controller> controller; // null: flown by hand
        // **The server's number for it**, and what a state update carries. A
        // player given an aircraft is given the lowest number no aircraft has,
        // which is below `most_slots`; an aircraft nobody is flying gets the
        // lowest free from `most_slots` up (`free_number`). A number changes
        // only when a player's aircraft goes to the AI - left, or left behind
        // by a take-over - because the player's number would be mistaken for
        // the next player's; an aircraft taken over keeps its number.
        std::uint8_t index = 0;
        int slot = -1; // -1: not a person's
        // **What it is being flown by, between one input and the next.** A
        // control is a position, not an event: a stick held over stays over
        // until it is moved, and the aircraft steps 120 times a second while
        // inputs arrive 30 times a second. So the last thing said is held
        // and applied at every step.
        glideslope::sim::Controls held;
        // **And what it was flown on last step** - `held`, or what its
        // controller made of it - which a controller made on this step for
        // her STOVL mode selector is made from: the controls she has, as the
        // client's prediction's is (sim::Prediction::held_by_server). Made
        // from `held`, already her first input's, the server's law kept the
        // input's pitch trim, nought, where her prediction's kept the trim
        // the server had held her on; flown wing-borne on trims 0.075 apart,
        // every replay pitched away from the server at 0.0055 degree a step
        // (docs/status, 2026-10-28).
        std::optional<glideslope::sim::Controls> flown_on = std::nullopt;
        // The furthest it has banked, either way: what a test reads to know
        // that the inputs meant for it were the ones it flew by.
        double most_roll_deg = 0.0;
        // Taken over, and no input of her person's applied since.
        bool taken_over_unflown = false;
        // **Her STOVL mode at the take-over** - her selector as her law
        // says it (frontend::selector_of) - and when, on her clock; and how
        // long after it an input of her person's first found her out of it.
        std::optional<double> mode_at_take_over = std::nullopt;
        double taken_over_at_s = 0.0;
        std::optional<double> mode_left_s = std::nullopt;
        // **Taken back while a law flew her**: when, on her clock, and what
        // the law was last asked then, until said_law_since_take_back says
        // what it did next.
        std::optional<double> law_since_take_back_s = std::nullopt;
        std::optional<bool> law_asked_at_take_back = std::nullopt;
        // Her person's STOVL selector in the newest input heard while the AI
        // flew her, which nothing flies: hers at the take-back (`hand`).
        std::optional<double> selector_while_ai = std::nullopt;
        // Given a player, and no input of hers applied since.
        bool given_unflown = false;
        // Her pitch law's arming as last said (-1 none yet).
        int pitch_law_armed_said = -1;
        // **Where it started, and what it crashes by**: flown again from
        // `start` after a wreck; judged against the ground by `judge`, and
        // against other aircraft by its wingspan.
        glideslope::sim::InitialConditions start{};
        double span_ft = 0.0;
        glideslope::sim::GroundJudge judge{false};
        // What it is, as the catalogue and JSBSim name it: what a client
        // is told (`AIRCRAFT`) so that it can draw it, and fly its own.
        std::string catalogue_id{};
        std::string model{};
        // **What she was loaded as**, by its name in her figures file, and
        // what that put on board - loaded again when she flies again after
        // a wreck. Empty: her model's own.
        std::string loading_name{};
        glideslope::sim::Loading loading{};
        // **How many times the server has loaded her** since she was given
        // a number, each one said with her `AIRCRAFT` (introduce); and how
        // many of her lesson's loads have been taken (take_lesson_loading).
        std::uint32_t loaded_times = 0;
        std::uint32_t lesson_loads_taken = 0;
        // **How many times she has been given back to a person** - a
        // lesson's hand-over, taken back from the AI, taken over - each
        // said with her `AIRCRAFT` again, carrying her tanks as they are
        // then, so that a prediction begun there weighs her as the server
        // does (introduce).
        std::uint32_t given_back_times = 0;
        // **Each tank as she was last loaded**: all of them as she was
        // given her client, and those her lesson's loading names at each
        // load after - what the fuel she has burned since is counted from
        // at the hand-over (burned_since_loaded_lbs), for a test to read;
        // her client is told her tanks themselves.
        std::vector<double> tanks_loaded_lbs{};
        // When it was wrecked, on the simulation's clock, or below nought
        // while it flies.
        double wrecked_at_s = -1.0;
        int wrecks = 0;
        // Flying the server's plan, as an AI aircraft does; otherwise an
        // aircraft with a controller holds the course it started on.
        bool on_plan = false;
        // Which AI aircraft it was made as, from 1; 0 for any other.
        int ai_number = 0;
        // **Its own plan, a model's**, flown instead of the server's, and
        // which model planned it; and, planned to take off, when it does, on
        // the simulation's clock.
        std::optional<glideslope::sim::FlightPlan> own_plan{};
        std::string planned_by{};
        double departs_at_s = 0.0;
        // A wreck whose time is up, kept on the ground until its runway is
        // clear, and said so once.
        bool waits_for_runway = false;
        // **Started on final** (`--players-on-final`): when, on the session's
        // clock, at what speed, and how high (above sea level), for the next
        // player's turn (sim::turn_on_final); below nought, not.
        double on_final_since_s = -1.0;
        double on_final_kts = 0.0;
        double on_final_start_ft = 0.0;
        // Told to leave the final for one held behind her past the bound.
        bool told_to_leave_final = false;
        // Her wheels' touch said, for the next's spacing behind her.
        bool touch_said = false;
        // **A plan's vertical landing** (runway_news): when her hover over
        // its point began, on her clock, below nought not yet or no longer
        // over it; and whether her landing on it has been said.
        double hovering_from_s = -1.0;
        bool landed_vertically_said = false;
        // **A copilot's route's waypoints passed** (runway_news): the one it
        // flies to, and the nearest it has come to it.
        std::size_t route_leg = 0;
        double route_leg_nearest_m = std::numeric_limits<double>::infinity();
        // The navigator `route_leg` counts in (sim::Controller::navigator_generation).
        std::uint64_t route_generation = 0;
        // **Kept apart** (sim/separation.hpp): which aircraft it is held
        // clear of, by number, while a limit on its height binds - said when
        // it begins and ends; a departure held until the sky over its runway
        // is clear, said once; and a serial, the order it was made in, which
        // its closest approaches are kept by. Who gives way to whom is not
        // this but the order in the sky, `flown_`'s.
        int held_clear_of = -1;
        // Turned away from two it is squeezed between (sim/separation.hpp),
        // and what the monitor latched for it last step.
        bool turned_away = false;
        std::optional<glideslope::sim::Squeeze> squeezed = std::nullopt;
        // How far above the plan file's heights it flies that plan.
        double stack_ft = 0.0;
        // **Put on a course by the operator** (`--fly`), which it holds
        // exactly: given way to, as a person's aircraft is, never moved off
        // it, and not measured - it is how a test builds a collision.
        bool operators_course = false;
        bool waits_to_depart = false;
        std::uint64_t serial = 0;
        glideslope::sim::DepartureSpeeds departure{};
        // How its plan went, for the end of the run to say.
        PlanProgress progress{};
        // **Flying its player's copilot's route** (`COPILOT_ROUTE`): the
        // waypoints' names, as the route gave them, for the log to say
        // where it has got to.
        std::vector<std::string> copilot_route{};
        // ... or a landing alone, with no waypoint to name (since protocol
        // 35): flying a route all the same (on_copilot_route).
        bool copilot_route_lands_alone = false;
        // **What a copilot's route is checked against**: its speeds, worked
        // out once from its published figures when it is made (learn_speeds)
        // - or why there are none, for an aircraft whose figures give no
        // stall speed or climb rate, whose routes are all refused.
        std::optional<glideslope::copilot::Brief> brief{};
        std::string no_brief{};
        // **Planned by the server's model, given to the AI in the air**
        // (`--hand-over-planner`): the question out, why it was given, and
        // whether its route has been said to be flown five times - what a server
        // waiting on its events waits for (hand_overs_settled).
        std::shared_ptr<glideslope::copilot::Copilot> hand_over_copilot{};
        bool hand_over_asked = false; // or waiting for the world's runways
        std::string handed_because{};
        int planned_route_seen = 0;
        // **Handed to the learnt landing**: the runway it lands on, and
        // whether how it landed has been said.
        std::string learnt_runway{};
        bool learnt_said = false;
        // An AI's approach handed to the learnt landing at its gate, said
        // and announced once (`--ai-on-final`).
        bool learnt_announced = false;
        // **Put on final by the operator** (`--ai-on-final`): the runway it
        // lands on, and is flown down to again if it flies again.
        std::optional<glideslope::sim::Runway> on_final_to{};
        // Going around, and off the runway after landing, as last said.
        bool circling = false;
        bool vacated = false;
        // `--test-move-taken-back`: the step it is moved up at, once; below
        // nought, none due.
        std::int64_t move_at_steps = -1;
        // **Being taught a lesson** (`ASK_LESSON`): the instructor flying
        // her first, through her own controller, until it hands her over;
        // and how far the lesson had got when it was last told her client.
        std::unique_ptr<glideslope::sim::Instructor> lesson{};
        // **A lesson asked and not yet begun** (teach): its number, 0 none,
        // and which.
        std::uint64_t lesson_asked = 0;
        std::string lesson_asked_id{};
        // What the instructor flew this step, before the aircraft steps.
        glideslope::sim::Controls lesson_flown{};
        std::optional<glideslope::net::LessonPart> lesson_part_told{};
        std::size_t lesson_stage_told = 0;
    };

    void fail_engines_at(double s) {
        fail_engines_at_s_ = s;
    }
    // `--test-move-taken-back`.
    void move_taken_back(double after_s, double metres) {
        move_taken_back_s_ = after_s;
        move_taken_back_m_ = metres;
    }
    // `--test-ai-flap-lever`.
    void ai_flap_lever(double from_s, double lever) {
        ai_flap_lever_s_ = from_s;
        ai_flap_lever_ = lever;
    }
    // `--test-ai-gear-cycles`.
    void ai_gear_cycles(bool cycles) { ai_gear_cycles_ = cycles; }
    // `--test-wreck-waits-for-joins`.
    void wrecks_wait_for_joins(int n) {
        wrecks_wait_for_joins_ = n;
    }
    // **Whether any of its engines has stopped**, as the state update says
    // (`net::Condition::engine_stopped`).
    static bool engine_stopped(const Aircraft& a) {
        return a.aircraft->any_engine_stopped();
    }
    // Whether an AI pilot has it, rather than a person - a controller of its
    // own is not enough to say: a player's aircraft given back keeps one.
    static bool ai_flying(const Aircraft& a) {
        return a.controller && a.controller->flying() == glideslope::sim::Controller::Flying::ai;
    }
    // **How long a wreck stays a wreck**, in simulated seconds, before it
    // flies again (REQUIREMENTS.md 6.4: a crash costs the flight, not the
    // session).
    static constexpr double wreck_s = 5.0;
    // Why a lesson ends when she is wrecked: her own flying of it, judged
    // as it stood (end_lesson).
    static constexpr const char* wrecked_why = "she was wrecked";
    // **How far from its threshold anything flying keeps a planned aircraft
    // from taking off again**, metres, in a straight line: an aeroplane just
    // gone is this far along its climb, not on the runway. See `may_fly_again`.
    static constexpr double runway_clear_m = 2000.0;

    const std::vector<Aircraft>& flown() const { return flown_; }

    // **A player takes over an aircraft the AI is flying** - Phase 7's ride
    // along, then take the controls. The aircraft taken becomes theirs: their
    // slot, their inputs, the controls brought from the AI's to theirs at a
    // hand's pace, as a take-back is. The aircraft they had goes to the AI
    // pilot, holding what it is doing, and - as one left behind by a player
    // who goes - takes a number of the AI's, so that a number below the
    // players' is never an AI's. Returns the player's aircraft's number now,
    // or why not: the aircraft is not an AI's, or is a wreck, or there is no
    // such player.
    std::variant<std::uint8_t, std::string> take_over(std::uint8_t player_index,
                                                      std::uint8_t ai_index) {
        Aircraft* player = nullptr;
        Aircraft* taken = nullptr;
        for (Aircraft& a : flown_) {
            if (a.index == player_index && a.slot >= 0) player = &a;
            if (a.index == ai_index) taken = &a;
        }
        if (player == nullptr) return std::string("no such player's aircraft");
        if (taken == nullptr) return std::string("no aircraft " + std::to_string(ai_index));
        if (taken->slot >= 0) return std::string("aircraft " + std::to_string(ai_index) + " is a player's");
        if (!ai_flying(*taken)) return std::string("aircraft " + std::to_string(ai_index) + " is not the AI's");
        if (taken->wrecked_at_s >= 0.0 || player->wrecked_at_s >= 0.0) {
            return std::string("a wreck cannot be taken over, or leave");
        }
        const std::optional<std::uint8_t> number = free_number();
        if (!number) {
            return std::string("no number is free for the aircraft left");
        }
        end_lesson(*player, "her person took over another aircraft");
        const double now_s =
            static_cast<double>(steps_) / static_cast<double>(glideslope::sim::steps_per_second);
        // The one taken: the player's now, flown by their inputs.
        taken->slot = player->slot;
        taken->id = taken->catalogue_id + " (slot " + std::to_string(player->slot) + ", taken over)";
        taken->on_plan = false;
        // A model's route it was flying, and a question out for it, are
        // the AI's, and go with it.
        taken->copilot_route.clear();
        taken->copilot_route_lands_alone = false;
        retire(std::move(taken->hand_over_copilot));
        // **Held on her own levers until her person's next input**, as a
        // player is held on her start's until her first (held_until_moved),
        // and as her client is told them (`WATCH`, frontend::levers_of),
        // each a 16-bit fraction as an input is: her client puts its stick
        // at them and sends nothing until it has. Held on the player's whole
        // stick, as until 2026-12-02, she was flown on the levers of the
        // aircraft left: her gear lowered as she retracted it. **And on her
        // own brakes and STOVL selector**, which her levers do not say
        // (frontend::held_at_take_over): on the player's, as until
        // 2026-12-03, a wing-borne F-35B taken over from one hovering was
        // converted. Her client puts its selector where her law says it
        // (frontend::selector_of), as told.
        if (taken->aircraft->gear_retracts()) {
            std::printf("aircraft %u taken over with her gear lever at %.4f and her gear at "
                        "%.4f\n",
                        static_cast<unsigned>(taken->index),
                        taken->aircraft->property("gear/gear-cmd-norm"),
                        taken->aircraft->property("gear/gear-pos-norm"));
        }
        taken->held = glideslope::frontend::held_at_take_over(
            player->held, glideslope::frontend::levers_of(*taken->aircraft, taken->index),
            taken->controller->applied(), taken->controller->law_state());
        std::printf("aircraft %u taken over held on her STOVL selector %.0f and brakes %.4f "
                    "%.4f; the player's were %.0f and %.4f %.4f\n",
                    static_cast<unsigned>(taken->index), taken->held.stovl,
                    taken->held.left_brake, taken->held.right_brake, player->held.stovl,
                    player->held.left_brake, player->held.right_brake);
        taken->controller->set_pilot(taken->held);
        taken->controller->to_pilot();
        taken->taken_over_unflown = true;
        taken->mode_at_take_over = taken->held.stovl;
        taken->taken_over_at_s = taken->aircraft->state().sim_time_s;
        taken->mode_left_s.reset();
        given_back(*taken, "taken over");
        // The one left: the AI's now, holding what it is doing, and numbered as
        // the AI's are.
        player->slot = -1;
        player->id = player->catalogue_id + " (AI, left by a take-over)";
        if (!player->controller) {
            player->controller =
                controller_for(*player->aircraft, player->model, player->held);
        }
        player->controller->to_ai();
        player->index = *number;
        plan_hand_over(*player, "left by a take-over", "holds its course");
        announced_.push_back({taken->index, glideslope::net::Controller::person, now_s});
        announced_.push_back({player->index, glideslope::net::Controller::ai, now_s});
        std::printf("aircraft %u taken over; aircraft %u, left, now the AI's\n",
                    static_cast<unsigned>(taken->index), static_cast<unsigned>(player->index));
        std::fflush(stdout);
        return taken->index;
    }

    // **The swaps made since last asked**, for every client to be told.
    std::vector<glideslope::net::ControllerSwap> announced() {
        std::vector<glideslope::net::ControllerSwap> out;
        out.swap(announced_);
        return out;
    }

    // **What every aircraft is**, by its number: what each client is told,
    // once, as a reliable `AIRCRAFT` message - and again when she is loaded
    // again, and when she is given back to a person (introduce). **With
    // her tanks as they are now**: what a client given her - joining,
    // handed her by a lesson, taking her back or taking her over - puts on
    // her prediction, so that it weighs her as the server does.
    std::vector<Introduction> who() const {
        std::vector<Introduction> out;
        for (const Aircraft& a : flown_) {
            glideslope::net::AircraftDefinition d{a.index, a.catalogue_id, a.model,
                                                  a.loading_name, {}};
            if (a.aircraft) {
                for (std::size_t i = 0;
                     i < aircraft_tanks(a) && i < glideslope::net::most_tanks; ++i) {
                    d.tank_lbs.push_back(std::max(0.0, tank_lbs(a, i)));
                }
            }
            out.push_back({std::move(d), a.loaded_times + a.given_back_times});
        }
        return out;
    }

    // **Where the controls of the aircraft numbered `index` are**, as its
    // flight model has them, for a client riding along in it; nothing if
    // there is no such aircraft.
    std::optional<glideslope::net::Watched> controls_of(std::uint8_t index) const {
        for (const Aircraft& a : flown_) {
            if (a.index != index) {
                continue;
            }
            return glideslope::frontend::levers_of(*a.aircraft, index);
        }
        return std::nullopt;
    }

    // **What the aircraft numbered `index` is held on until her client's
    // next input**, as `GIVEN_STATE` tells it. **While a STOVL law flies
    // her**, her levers where `held` has them (frontend::levers_held): her
    // model's are the law's own commands, which `LAW_STATE` carries, and a
    // client joining her on her key flew its law on them where the server
    // flew the input before (docs/status/2026-12-14-the-f35b-lost-join-flew-
    // her-law-on-a-stick-of-its-own.md). **Otherwise her model's**
    // (frontend::levers_of): what her controller has applied, which a
    // client's own begins from. Told `held` there too, a C172P taken over
    // while the controller ran her flap lever from the AI's at a hand's
    // pace had her prediction's flaps begun at the lever, 0.3333, where the
    // server's, on 0.0167 of it, were running in
    // (the_client_with_the_window_taking_over_an_ais_c172p_with_her_flaps_out_...).
    std::optional<glideslope::net::Watched> held_levers_of(std::uint8_t index) const {
        for (const Aircraft& a : flown_) {
            if (a.index == index) {
                const glideslope::net::Watched model =
                    glideslope::frontend::levers_of(*a.aircraft, index);
                if (a.controller && a.controller->law_state()) {
                    return glideslope::frontend::levers_held(model, a.held);
                }
                return model;
            }
        }
        return std::nullopt;
    }

    // **The brakes and STOVL selector the aircraft numbered `index` is held
    // on** until her client's next input (`held`'s), as `GIVEN_STATE` tells
    // them for every aircraft (since protocol 36): her levers do not say
    // them, and joined again on her key, a client flew its first steps on
    // brakes off and a selector worked out from her law, where the server
    // flew the client before's.
    std::optional<glideslope::sim::Controls> held_of(std::uint8_t index) const {
        for (const Aircraft& a : flown_) {
            if (a.index == index) {
                return a.held;
            }
        }
        return std::nullopt;
    }

    // **What a replay of the aircraft numbered `index` begins from besides
    // her motion** (sim::Aircraft::replay_state): her engines, flight
    // controls and tanks, as her client is given her (`GIVEN_STATE`).
    std::optional<glideslope::sim::ReplayState> replay_state_of(std::uint8_t index) const {
        for (const Aircraft& a : flown_) {
            if (a.index == index) {
                return a.aircraft->replay_state();
            }
        }
        return std::nullopt;
    }

    // **Her STOVL law's whole state**, while one flies the aircraft numbered
    // `index` (sim::Controller::law_state); else nothing.
    std::optional<glideslope::sim::Controller::LawState> law_of(std::uint8_t index) const {
        for (const Aircraft& a : flown_) {
            if (a.index == index && a.controller) {
                return a.controller->law_state();
            }
        }
        return std::nullopt;
    }

    // **The motion of the aircraft numbered `index`**, for its client's
    // prediction to be put right by, or nothing if there is no such aircraft.
    std::optional<glideslope::net::OwnMotion> motion_of(std::uint8_t index) const {
        for (const Aircraft& a : flown_) {
            if (a.index != index) {
                continue;
            }
            const glideslope::sim::Motion m = a.aircraft->motion();
            glideslope::net::OwnMotion out;
            out.x_m = m.location_ecef_m[0];
            out.y_m = m.location_ecef_m[1];
            out.z_m = m.location_ecef_m[2];
            for (std::size_t i = 0; i < 4; ++i) {
                out.attitude[i] = static_cast<float>(m.attitude_local[i]);
            }
            for (std::size_t i = 0; i < 3; ++i) {
                out.uvw_mps[i] = static_cast<float>(m.uvw_mps[i]);
                out.pqr_radps[i] = static_cast<float>(m.pqr_radps[i]);
            }
            // **And the height her STOVL law is asked to hold**, taken with
            // the motion: the prediction seeds its own from her height as it
            // saw her at the selector, and the stick moves both alike, so
            // what it was off by then it held - 108 mm at the median, metres
            // at worst - for as long as the law flew her (PROJECT_STATUS,
            // 2026-10-15). None while no law flies her lift system. **Never
            // below nought**: seeded on her wheels from her height above the
            // ground, a hair under it would be a height the wire refuses,
            // and the client would be told nothing more. What the clamp
            // costs: a law seeded with her a hair below the ground (a
            // negative height above it) is told as asking nought, so a
            // prediction holding the negative is put to nought - and -1 is
            // kept for "no law", never a height.
            //
            // **And her wing-borne autopilot's pitch integral**
            // (sim::Transition::Carried), seeded a step apart when her
            // selector reached the server a step off and kept apart by the
            // same motion: 21 mm at the median, nearly 3 degrees of pitch
            // (PROJECT_STATUS, 2026-10-16). And what its speed capture holds,
            // which a hair of her speed's trend decides.
            if (a.controller && a.controller->transition()) {
                out.stovl_height_asked_ft = static_cast<float>(
                    std::max(0.0, a.controller->stovl_height_asked_ft()));
                glideslope::frontend::say_carried(a.controller->transition()->carried(), out);
            }
            // **And what of her flight controls her catalogue tells**
            // (sim::Aircraft::told): an F-35B's pitch law's integrator,
            // which her prediction flew on from its own (docs/status,
            // 2026-12-17).
            out.told = glideslope::frontend::told_said(a.aircraft->told());
            return out;
        }
        return std::nullopt;
    }
    int ai() const { return ai_; }
    const std::vector<Aircraft>& waiting() const { return waiting_; }

    // **How a model's plan went**, in a line, or empty for an aircraft not
    // flying one. Heights are above sea level, as the plan's are.
    static std::string progress_of(const Aircraft& a) {
        if (!a.own_plan) {
            return {};
        }
        const PlanProgress& p = a.progress;
        char line[512];
        std::string out = "planned by " + a.planned_by;
        if (p.handed_over_ft >= 0.0) {
            std::snprintf(line, sizeof line, "; took off from %s, handed over %.0f ft above it",
                          a.own_plan->takeoff->runway.name.c_str(), p.handed_over_ft);
            out += line;
        }
        if (!p.orbit.empty() && p.farthest_m > 0.0) {
            std::snprintf(line, sizeof line, "; round %s %.2f turns, %.0f to %.0f m from its centre",
                          p.orbit.c_str(), p.turns, p.nearest_m, p.farthest_m);
            out += line;
            if (p.level_from_turns >= 0.0) {
                std::snprintf(line, sizeof line, ", level from %.2f turns at %.0f to %.0f ft",
                              p.level_from_turns, p.lowest_ft, p.highest_ft);
            } else {
                std::snprintf(line, sizeof line, ", never level at its height");
            }
            out += line;
        }
        return out;
    }
    int tiles_fetched() const { return tiles_.downloads(); }

private:
    // **An AI aircraft flying a model's plan**, standing on the runway the
    // plan takes off from - its height the DEM's at the threshold, which is
    // what it stands on - and departing `departure_spacing_s_` after the one
    // planned before it. The plan's heights are above sea level; the
    // aircraft's are above the ellipsoid, so the geoid is added. **Stacked**
    // once every one is planned, and given its plan then (the constructor):
    // the first away highest, so that two models' orbits of one place are
    // not flown in one piece of sky and, departing in turn, none climbs
    // through another's.
    void add_planned(int i, glideslope::sim::FlightPlan plan, const std::string& provider,
                     int& departures) {
        const glideslope::sim::CatalogueEntry entry =
            glideslope::sim::find_aircraft(data_, plan.aircraft);
        // **Landed only on a runway of this server's own ground**, as a
        // copilot's route is: the planner held the landing to the runways it
        // told the model of, and the server lands it on the collision
        // ground's end there - its threshold, heading, length and the
        // ground's elevation - or refuses the plan, which is said, and the
        // aircraft flies the plan file.
        if (plan.landing) {
            const std::vector<glideslope::world::RunwayEnd> ends =
                ends_near(plan.landing->threshold_lat_deg, plan.landing->threshold_lon_deg);
            const glideslope::world::RunwayEnd* end =
                glideslope::copilot::landing_field(ends, *plan.landing);
            if (end == nullptr) {
                throw Unplannable("its landing " + plan.landing->name +
                                  " is on none of this server's runways");
            }
            plan.landing = glideslope::world::as_runway(*end, 0.0);
        }
        for (glideslope::sim::Waypoint& w : plan.waypoints) {
            w.altitude_ft += geoid_.undulation(w.latitude_deg, w.longitude_deg) * feet_per_metre;
        }
        ground_the_landing(plan);
        auto aircraft = std::make_unique<glideslope::sim::Aircraft>(data_ / "jsbsim", entry.model);
        // **At the loading the model's plan names** (`loading NAME`), before
        // she is put anywhere, as the plan file's AI are: the planner held it
        // to the loadings it told the model of - an F-35B light enough to
        // hover, for a vertical landing - and one her figures do not name is
        // refused, which is said, and she flies the plan file.
        std::optional<glideslope::sim::FigureLoading> loading;
        if (!plan.loading.empty()) {
            const auto hers = loadings_.find(entry.model);
            if (hers == loadings_.end() || !hers->second.contains(plan.loading)) {
                throw Unplannable("its loading " + plan.loading + " is not one the " +
                                  plan.aircraft + "'s figures name");
            }
            loading = hers->second.at(plan.loading);
            aircraft->load(loading->loading);
        }
        aircraft->set_terrain(ground_);
        if (session_air_) {
            aircraft->set_weather(session_air_);
        }
        glideslope::sim::InitialConditions ic;
        if (plan.takeoff) {
            glideslope::sim::Runway& runway = plan.takeoff->runway;
            runway.elevation_ft =
                collision_->height_above_ellipsoid(runway.threshold_lat_deg, runway.threshold_lon_deg) *
                feet_per_metre;
            ic.latitude_deg = runway.threshold_lat_deg;
            ic.longitude_deg = runway.threshold_lon_deg;
            ic.altitude_ft = runway.elevation_ft;
            ic.terrain_elevation_ft = runway.elevation_ft;
            ic.heading_deg = runway.heading_deg;
            ic.airspeed_kts = 0.0;
            ic.gear = 1.0;
        } else {
            // A plan checked by the planner always takes off; one that did
            // not would start at its first waypoint, as the plan file's do.
            const glideslope::sim::Waypoint& first = plan.waypoints.front();
            ic.latitude_deg = first.latitude_deg;
            ic.longitude_deg = first.longitude_deg;
            ic.altitude_ft = first.altitude_ft;
            ic.airspeed_kts = first.airspeed_kts;
            ic.gear = 0.0;
        }
        ic.engine_running = true;
        aircraft->initialize(ic);
        Aircraft a{plan.aircraft + " (AI " + std::to_string(i + 1) + ", " + provider + "'s plan)",
                   std::move(aircraft), nullptr, 0, -1, {}};
        remember_start(a, ic, entry.seaplane);
        a.catalogue_id = plan.aircraft;
        a.model = entry.model;
        learn_speeds(a);
        a.on_plan = true;
        a.ai_number = i + 1;
        a.planned_by = provider;
        if (loading) {
            a.loading_name = plan.loading;
            a.loading = loading->loading;
            std::printf("AI %d flies its plan's %s loading, %.0f lb\n", i + 1,
                        plan.loading.c_str(), loading->total_lbs);
            std::fflush(stdout);
        }
        a.departure = glideslope::sim::departure_speeds(data_, entry.model);
        a.departs_at_s = static_cast<double>(departures) * departure_spacing_s_;
        a.own_plan = std::move(plan);
        a.controller = controller_for(*a.aircraft, a.model, glideslope::sim::Controls{});
        ++departures;
        ++ai_;
        waiting_.push_back(std::move(a));
    }

    // A plan with every height `ft` higher.
    static glideslope::sim::FlightPlan stacked(glideslope::sim::FlightPlan plan, double ft) {
        for (glideslope::sim::Waypoint& w : plan.waypoints) {
            w.altitude_ft += ft;
        }
        return plan;
    }

    // **Its plan given to its AI pilot** from the beginning: its own, taking
    // off if it does, or the server's.
    void fly_plan(Aircraft& a) {
        a.progress = {};
        if (!a.own_plan) {
            a.controller->to_ai(stacked(plan_, a.stack_ft));
        } else if (a.own_plan->takeoff) {
            // Climbed out half the air's gust factor faster in gusts, as
            // she flies (Departure::climb_kts): the weather is flown in
            // after the plans are given.
            a.controller->to_ai_flying(*a.own_plan, a.departure);
            a.progress.departing = true;
        } else {
            a.controller->to_ai(*a.own_plan);
        }
    }

    // **How its plan is going**, a step at a time: when the take-off
    // autopilot hands over, and how round an orbit is flown once on its
    // circle: its height from the quarter turn, once level at it, and its
    // circle from the half turn joining it (sim::OrbitFlown says why).
    void follow(Aircraft& a) {
        PlanProgress& p = a.progress;
        const glideslope::sim::AircraftState s = a.aircraft->state();
        if (p.departing && a.controller->departure() != nullptr) {
            p.climb_out_kts = a.controller->departure()->climb_kts();
        }
        if (p.departing && a.controller->departure() == nullptr) {
            p.departing = false;
            p.handed_over_ft = s.altitude_ft - a.own_plan->takeoff->runway.elevation_ft;
            std::printf("aircraft %u, an AI's %s, climbed out at %.1f kt (%.1f in still air)\n",
                        static_cast<unsigned>(a.index), a.model.c_str(), p.climb_out_kts,
                        a.departure.initial_climb_kts);
        }
        const glideslope::sim::Navigator* navigator = a.controller->navigator();
        if (p.departing || navigator == nullptr || navigator->finished()) {
            return;
        }
        const std::vector<glideslope::sim::Waypoint>& legs = a.own_plan->waypoints;
        if (navigator->next() >= legs.size()) {
            return;
        }
        const glideslope::sim::Waypoint& to = legs[navigator->next()];
        if (!to.orbit || !navigator->circling() || navigator->turns_flown() < 0.25) {
            return;
        }
        if (p.orbit != to.name || p.leg != navigator->next()) {
            const double handed_over_ft = p.handed_over_ft;
            p = {};
            p.handed_over_ft = handed_over_ft;
            p.leg = navigator->next();
            p.orbit = to.name;
        }
        const double d =
            glideslope::sim::distance_m(s.latitude_deg, s.longitude_deg, to.latitude_deg,
                                        to.longitude_deg);
        const double ft =
            s.altitude_ft - geoid_.undulation(s.latitude_deg, s.longitude_deg) * feet_per_metre;
        p.turns = navigator->turns_flown();
        if (p.turns >= 0.5) {
            p.nearest_m = std::min(p.nearest_m, d);
            p.farthest_m = std::max(p.farthest_m, d);
        }
        if (p.level_from_turns < 0.0 &&
            std::abs(s.altitude_ft - to.altitude_ft) <= PlanProgress::level_ft) {
            p.level_from_turns = p.turns;
        }
        if (p.level_from_turns >= 0.0) {
            p.lowest_ft = std::min(p.lowest_ft, ft);
            p.highest_ft = std::max(p.highest_ft, ft);
        }
    }

    // **A controller for an aircraft, told how she lands and takes off** (from her
    // figures, once a model): a landing a player made with no approach given
    // to the AI, handed to it on its roll, is landed to the stop rather than
    // held by the plain autopilot. An aeroplane that publishes no stall speed
    // has none to tell, and keeps the plain autopilot there.
    std::unique_ptr<glideslope::sim::Controller>
    controller_for(const glideslope::sim::Aircraft& aircraft, const std::string& model,
                   const glideslope::sim::Controls& controls) {
        auto controller = std::make_unique<glideslope::sim::Controller>(aircraft, controls);
        // **Told how she lands and takes off, from her figures**
        // (sim::her_figures, read once a model): a landing a player made,
        // handed over on its roll, is landed to the stop, and a take-off
        // handed over at lift-off is climbed away, rather than either held
        // by the plain autopilot. What her figures do not give is said once.
        auto it = figures_.find(model);
        if (it == figures_.end()) {
            it = figures_.emplace(model, glideslope::sim::her_figures(data_, model)).first;
            for (const std::string& why : it->second.unread) {
                std::fprintf(stderr, "  %s: %s\n", model.c_str(), why.c_str());
            }
        }
        controller->told(it->second);
        // And the learnt landing, where she has one, for a plan that ends in
        // a landing (`land`).
        controller->lands_learnt(learnt_for(model));
        // **And on which runway**, from the world's (the collision ground's
        // own), braked for what is left of it.
        controller->finds_runways_with(
            [this](const glideslope::sim::Aircraft& rolling) {
                return glideslope::world::runway_rolled_on(
                    collision_->runways(), rolling, [this](double lat, double lon) {
                        return collision_->height_above_ellipsoid(lat, lon);
                    });
            });
        // **No faster than her fastest a plan may ask**, whatever a climb
        // the nose cannot give asks of the autopilot (Autopilot::limit_speed).
        try {
            const glideslope::sim::PlanSpeeds plannable = glideslope::sim::plan_speeds(data_, model);
            controller->limit_speed(plannable.fastest_kts);
            // And no slower than her slowest for what she weighs.
            controller->plans_within(plannable);
        } catch (const std::exception& e) {
            std::fprintf(stderr, "  %s: no plan speeds, so no speed raised for a climb (%s)\n",
                         model.c_str(), e.what());
        }
        // **Landed, off the runway; and on to it only when it is clear**
        // (sim/vacate.hpp): an AI landing goes around from short final if
        // anything else the server flies is on its runway.
        controller->vacates_runways(
            [this, &aircraft](const glideslope::sim::Runway& runway, double along_m,
                              double side) {
                return spot_free_of_others(runway, along_m, side, aircraft);
            });
        controller->clears_with([this, &aircraft](const glideslope::sim::Runway& runway) {
            return runway_clear_of_others(runway, aircraft);
        });
        // **Round a go-around's circuit, number two follows** (sim/circuit.hpp):
        // the circuit ahead of her to her runway, of every aircraft the
        // server flies, wrecks aside.
        // Her place taken by the server's clock, which every aircraft shares.
        controller->follows_with([this, &aircraft] { return circuit_ahead_of(aircraft); },
                                 [this] { return now_s(); });
        // **Behind a person who stays in the circuit, she leaves it**
        // (Controller::leaves_with, sim::behind_a_person).
        controller->leaves_with([this, &aircraft] { return behind_a_person(aircraft); });
        // **Her hold out of her reach, she diverts** (Controller::diverts_with,
        // sim::choose_diversion): to the nearest suitable of the runway ends
        // the server knows within her fuel's reach, long enough for her
        // landing's need.
        double needs_m = 0.0;
        try {
            needs_m = glideslope::sim::landing_need_m(data_, model);
        } catch (const std::exception& e) {
            std::fprintf(stderr, "  %s: no landing distance, so no runway refused a diversion "
                                 "for length (%s)\n",
                         model.c_str(), e.what());
        }
        {
            glideslope::world::DiversionRunways known = known_runway_ends();
            controller->diverts_with(std::move(known.within), std::move(known.elevation_ft),
                                     needs_m);
        }
        // **And with traffic straight in** (sim/circuit.hpp): a circuit
        // gives way to a straight-in on the approach to her runway, and an
        // approach with traffic close ahead goes around early.
        controller->gives_way_with([this, &aircraft](const glideslope::sim::Runway& runway) {
            return straight_in_to(runway, aircraft);
        });
        controller->spaced_with([this, &aircraft](const glideslope::sim::Runway& runway) {
            return close_ahead_of(runway, aircraft);
        });
        // **And breaks off for a person departing ahead** of her approach
        // (Controller::breaks_off_with): nothing holds her take-off.
        controller->breaks_off_with([this, &aircraft](const glideslope::sim::Runway& runway) {
            for (const Aircraft& b : flown_) {
                if (b.aircraft.get() == &aircraft || b.wrecked_at_s >= 0.0 ||
                    (b.controller &&
                     b.controller->flying() != glideslope::sim::Controller::Flying::pilot)) {
                    continue;
                }
                if (glideslope::sim::ahead_of_an_approach_by_hand(runway, b.aircraft->state())) {
                    return true;
                }
            }
            return false;
        });
        // **And holds her upwind leg while a person climbs out** below it
        // (Controller::holds_upwind_with).
        controller->holds_upwind_with([this, &aircraft](const glideslope::sim::Runway& runway) {
            for (const Aircraft& b : flown_) {
                if (b.aircraft.get() == &aircraft || b.wrecked_at_s >= 0.0 ||
                    (b.controller &&
                     b.controller->flying() != glideslope::sim::Controller::Flying::pilot)) {
                    continue;
                }
                if (glideslope::sim::climbing_out_by_hand(runway, b.aircraft->state())) {
                    return true;
                }
            }
            return false;
        });
        // **And a departure held for the circuit** until everything going
        // round to its runway is clear of it (sim::departure_held).
        controller->holds_with([this](const glideslope::sim::Runway& runway) {
            std::vector<std::optional<glideslope::sim::CirclePlace>> places;
            places.reserve(flown_.size());
            for (const Aircraft& b : flown_) {
                places.push_back(b.controller && b.wrecked_at_s < 0.0 ? b.controller->circling()
                                                                      : std::nullopt);
            }
            return glideslope::sim::departure_held(runway, places);
        });
        return controller;
    }

    // **Whether another aircraft the server flies, wrecks aside, is on a
    // straight-in approach to `runway` or departing it**
    // (sim::Controller::straight_in, departing).
    bool straight_in_to(const glideslope::sim::Runway& runway,
                        const glideslope::sim::Aircraft& self) const {
        for (const Aircraft& b : flown_) {
            if (b.aircraft.get() == &self || b.wrecked_at_s >= 0.0) {
                continue;
            }
            // **A person's, judged by how she flies** (sim::using_by_hand):
            // straight in or departing, this runway or its reciprocal -
            // nothing holds her, and she is given way to.
            if (!b.controller ||
                b.controller->flying() == glideslope::sim::Controller::Flying::pilot) {
                if (glideslope::sim::using_by_hand(runway, b.aircraft->state())) {
                    return true;
                }
                continue;
            }
            const std::optional<glideslope::sim::Runway> in = b.controller->straight_in();
            const std::optional<glideslope::sim::Runway> out = b.controller->departing();
            if ((in && glideslope::sim::same_runway(*in, runway)) ||
                (out && glideslope::sim::same_runway(*out, runway))) {
                return true;
            }
        }
        return false;
    }

    // **Whether any other aircraft the server flies, wrecks aside, is close
    // ahead of `self` on her approach to `runway`**
    // (sim::close_ahead_on_approach) - every one looked at.
    bool close_ahead_of(const glideslope::sim::Runway& runway,
                        const glideslope::sim::Aircraft& self) const {
        const glideslope::sim::AircraftState me = self.state();
        for (const Aircraft& b : flown_) {
            if (b.aircraft.get() == &self || b.wrecked_at_s >= 0.0) {
                continue;
            }
            if (glideslope::sim::close_ahead_on_approach(runway, me, b.aircraft->state())) {
                return true;
            }
        }
        return false;
    }

    // **A person in the circuit told to leave it** (sim::persons_in_her_circuit)
    // when an AI aircraft there asks (Controller::asks_the_circuit_cleared):
    // once for each person and each asking, as a tower would. Nothing makes
    // her: the AI waits for her place to be dropped, or until short of fuel.
    void clear_circuits(std::vector<std::string>& happened) {
        std::vector<std::optional<glideslope::sim::CirclePlace>> places;
        places.reserve(flown_.size());
        for (const Aircraft& b : flown_) {
            places.push_back(b.controller && b.wrecked_at_s < 0.0 ? b.controller->circling()
                                                                  : std::nullopt);
        }
        for (std::size_t i = 0; i < flown_.size(); ++i) {
            const Aircraft& a = flown_[i];
            const bool asks = a.controller && a.wrecked_at_s < 0.0 &&
                              a.controller->asks_the_circuit_cleared();
            if (!asks) {
                std::erase_if(told_to_clear_, [&a](const auto& told) {
                    return told.first == a.index;
                });
                continue;
            }
            for (const std::size_t p : glideslope::sim::persons_in_her_circuit(i, places)) {
                const Aircraft& person = flown_[p];
                if (!told_to_clear_.insert({a.index, person.index}).second) {
                    continue;
                }
                const std::string what = glideslope::sim::leave_the_circuit_for(
                    "aircraft " + std::to_string(a.index) + " (" + a.catalogue_id + ")",
                    places[i]->runway);
                instructions_.emplace_back(person.index, what);
                happened.push_back("aircraft " + std::to_string(person.index) +
                                   " told to " + what);
            }
        }
    }

    // **Whether a person's aircraft is ahead of `self`** in its runway's
    // sequence (sim::behind_a_person), of every aircraft the server flies.
    bool behind_a_person(const glideslope::sim::Aircraft& self) const {
        std::vector<std::optional<glideslope::sim::CirclePlace>> places;
        places.reserve(flown_.size());
        std::size_t mine = flown_.size();
        for (const Aircraft& b : flown_) {
            if (b.aircraft.get() == &self) {
                mine = places.size();
            }
            places.push_back(b.controller && b.wrecked_at_s < 0.0 ? b.controller->circling()
                                                                  : std::nullopt);
        }
        return glideslope::sim::behind_a_person(mine, places);
    }

    // **The highest circuit ahead of `self`** in its runway's sequence
    // (sim::circuit_ahead_alt_ft), of every aircraft the server flies, in its
    // order; none, she is number one.
    std::optional<double> circuit_ahead_of(const glideslope::sim::Aircraft& self) const {
        std::vector<std::optional<glideslope::sim::CirclePlace>> places;
        places.reserve(flown_.size());
        std::size_t mine = flown_.size();
        for (const Aircraft& b : flown_) {
            if (b.aircraft.get() == &self) {
                mine = places.size();
            }
            places.push_back(b.controller && b.wrecked_at_s < 0.0 ? b.controller->circling()
                                                                  : std::nullopt);
        }
        return glideslope::sim::circuit_ahead_alt_ft(mine, places);
    }

    // **Whether nothing but `self` is on `runway`**: no other aircraft the
    // server flies, wrecks aside - one is put back where it flies from in
    // `wreck_s` - within its length and width, on it or low over it.
    bool runway_clear_of_others(const glideslope::sim::Runway& runway,
                                const glideslope::sim::Aircraft& self) const {
        for (const Aircraft& b : flown_) {
            if (b.aircraft.get() == &self || b.wrecked_at_s >= 0.0) {
                continue;
            }
            const glideslope::sim::AircraftState s = b.aircraft->state();
            if (glideslope::sim::on_runway(runway, s.latitude_deg, s.longitude_deg,
                                           s.height_above_ground_ft)) {
                return false;
            }
        }
        return true;
    }

    // **Whether the ground beside `runway` is free abeam `along_m`** for
    // `self` to turn off on to: no other aircraft the server flies, wrecks
    // aside, on the ground on that side within Vacate::spot_along_m along
    // it (sim::Vacate::SpotFree) - every aircraft it flies, each looked at.
    bool spot_free_of_others(const glideslope::sim::Runway& runway, double along_m,
                             double side, const glideslope::sim::Aircraft& self) const {
        for (const Aircraft& b : flown_) {
            if (b.aircraft.get() == &self || b.wrecked_at_s >= 0.0) {
                continue;
            }
            const glideslope::sim::AircraftState s = b.aircraft->state();
            if (glideslope::sim::beside_runway(runway, s.latitude_deg, s.longitude_deg,
                                               s.height_above_ground_ft, along_m, side)) {
                return false;
            }
        }
        return true;
    }

    // **Landed: on the ground after a landing the AI flew**, rolling out,
    // taxiing off or stopped beside the runway. Not traffic for the monitor,
    // nor for a departure waiting for clear sky: the runway has its own rule
    // (`runway_clear_of_others`).
    static bool landed(const Aircraft& a) {
        if (!a.controller || !ai_flying(a)) {
            return false;
        }
        const glideslope::sim::Controller& c = *a.controller;
        return c.vacate() != nullptr || (c.lander() != nullptr && c.lander()->touched()) ||
               (c.learnt() != nullptr && c.learnt()->touched());
    }

    // **A go-around, and a runway left**, said once each as they happen.
    void runway_news(Aircraft& a, std::vector<std::string>& happened) {
        if (!a.controller) {
            return;
        }
        const glideslope::sim::GoAroundCircuit* circuit = a.controller->circuit();
        if (circuit != nullptr && !a.circling) {
            happened.push_back("aircraft " + std::to_string(a.index) + ", " + a.id +
                               ", goes around from " + circuit->runway().name);
        }
        a.circling = circuit != nullptr;
        // **Her wheels' touch**, said as it happens - the touchdown's figures
        // are said once she has stopped.
        if (a.controller->learnt() != nullptr && a.controller->learnt()->touched() &&
            !a.touch_said) {
            a.touch_said = true;
            happened.push_back("aircraft " + std::to_string(a.index) + ", " + a.id +
                               ", touched " + a.controller->learnt()->rollout().runway().name);
        }
        // **A plan's vertical landing**, said as it goes: her hover over its
        // point begun (sim::Controller::over_point_since_s - not where her
        // conversion stopped her, which may be well short of it), and her
        // wheels on the ground after it - how far from the point, how fast
        // she sank, and how long she had hovered over it. Said again only
        // once her lift system's law has let her go, flown again.
        const glideslope::sim::Navigator* navigating = a.controller->navigator();
        const glideslope::sim::Transition* law = a.controller->transition();
        if (law == nullptr) {
            a.hovering_from_s = -1.0;
            a.landed_vertically_said = false;
        } else if (navigating != nullptr && navigating->plan().vertical_landing) {
            const glideslope::sim::FlightPlan::VerticalLanding& pad =
                *navigating->plan().vertical_landing;
            const glideslope::sim::AircraftState now = a.aircraft->state();
            const double from_m = glideslope::sim::distance_m(
                now.latitude_deg, now.longitude_deg, pad.latitude_deg, pad.longitude_deg);
            char text[256];
            const std::optional<double> over_since = a.controller->over_point_since_s();
            if (!over_since && !a.landed_vertically_said) {
                a.hovering_from_s = -1.0;
            } else if (over_since && a.hovering_from_s < 0.0) {
                a.hovering_from_s = *over_since;
                std::snprintf(text, sizeof text, "aircraft %u, %s, hovers over %s, %.1f m from it",
                              static_cast<unsigned>(a.index), a.id.c_str(), pad.name.c_str(),
                              from_m);
                happened.emplace_back(text);
            }
            if (a.hovering_from_s >= 0.0 && !a.landed_vertically_said &&
                a.aircraft->property("gear/wow") > 0.5) {
                a.landed_vertically_said = true;
                std::snprintf(text, sizeof text,
                              "aircraft %u, %s, landed vertically on %s, %.1f m from it, at "
                              "%.1f ft/s, %.1f s after her hover over it began",
                              static_cast<unsigned>(a.index), a.id.c_str(), pad.name.c_str(),
                              from_m, -now.climb_rate_fpm / 60.0,
                              now.sim_time_s - a.hovering_from_s);
                happened.emplace_back(text);
            }
        }
        // **Each waypoint of a copilot's route passed**, how near, and
        // whether it was flown over or by: as glideslope_cli fly-copilot
        // says them.
        if (on_copilot_route(a) && navigating != nullptr) {
            const std::vector<glideslope::sim::Waypoint>& route = navigating->plan().waypoints;
            // **A new navigator is a new count**: her approach to a landing
            // is flown by one of its own, its waypoints numbered from 0 -
            // the leg kept from the route before named one of them, passed
            // at no distance measured ("passed FINAL_4NM inf m off").
            if (a.controller->navigator_generation() != a.route_generation) {
                a.route_generation = a.controller->navigator_generation();
                a.route_leg = navigating->next();
                a.route_leg_nearest_m = std::numeric_limits<double>::infinity();
            }
            if (navigating->next() != a.route_leg && a.route_leg < route.size()) {
                const glideslope::sim::Waypoint& passed = route[a.route_leg];
                char text[256];
                std::snprintf(text, sizeof text, "aircraft %u, %s, passed %s %.0f m off, flown %s",
                              static_cast<unsigned>(a.index), a.id.c_str(), passed.name.c_str(),
                              a.route_leg_nearest_m, passed.fly_over ? "over" : "by");
                happened.emplace_back(text);
                a.route_leg = navigating->next();
                a.route_leg_nearest_m = std::numeric_limits<double>::infinity();
            }
            if (a.route_leg < route.size()) {
                const glideslope::sim::AircraftState at = a.aircraft->state();
                a.route_leg_nearest_m = std::min(
                    a.route_leg_nearest_m,
                    glideslope::sim::distance_m(at.latitude_deg, at.longitude_deg,
                                                route[a.route_leg].latitude_deg,
                                                route[a.route_leg].longitude_deg));
            }
        }
        const glideslope::sim::Vacate* off = a.controller->vacate();
        const bool clear = off != nullptr && off->clear();
        if (clear && !a.vacated) {
            happened.push_back("aircraft " + std::to_string(a.index) + ", " + a.id +
                               ", has left " + off->runway().name + ", stopped beside it");
        }
        a.vacated = clear;
    }

    // **An aircraft's speeds, worked out once** as it is made, and kept by
    // catalogue id - which names its model and its cruise both: reading them parses its figures, which is not for the stepping
    // thread to do at every route. An aircraft whose figures give none -
    // the 747-400 publishes no rate of climb - keeps why.
    void learn_speeds(Aircraft& a) {
        auto it = speeds_.find(a.catalogue_id);
        if (it == speeds_.end()) {
            Speeds learnt;
            try {
                learnt.brief = glideslope::frontend::brief_for(data_, a.catalogue_id);
            } catch (const std::exception& e) {
                learnt.why = e.what();
            }
            it = speeds_.emplace(a.catalogue_id, learnt).first;
        }
        a.brief = it->second.brief;
        a.no_brief = it->second.why;
    }

    void remember_start(Aircraft& a, const glideslope::sim::InitialConditions& ic,
                        bool alights_on_water) {
        a.serial = ++made_;
        a.start = ic;
        a.span_ft = a.aircraft->figures().wingspan_ft;
        a.judge = glideslope::sim::GroundJudge(alights_on_water);
    }

    static glideslope::world::Ecef where(const Aircraft& a) {
        const glideslope::sim::AircraftState s = a.aircraft->state();
        return glideslope::world::to_ecef(glideslope::world::Geodetic{
            s.latitude_deg, s.longitude_deg, s.altitude_ft / feet_per_metre});
    }

    static void wreck(Aircraft& a, double now_s, const std::string& why,
                      std::vector<std::string>& happened) {
        if (a.wrecked_at_s >= 0.0) {
            return;
        }
        a.wrecked_at_s = now_s;
        ++a.wrecks;
        happened.push_back("aircraft " + std::to_string(a.index) + ", " + a.id +
                           ", is a wreck: " + why);
    }

    // **The monitor** (sim/separation.hpp), once a step: every aircraft
    // flying, in the order they were put in the sky, as it sees them; the
    // limits it gives, put on the AI's autopilots; and an aircraft held off
    // its own height said when that begins and when it ends. A person's
    // aircraft, and one taking off or landing, is given no limit and is kept
    // clear of by the rest.
    void keep_apart(std::vector<std::string>& happened) {
        std::vector<glideslope::sim::Traffic> traffic;
        std::vector<Aircraft*> who;
        for (Aircraft& a : flown_) {
            if (a.wrecked_at_s >= 0.0 || landed(a)) {
                a.squeezed.reset();
                continue;
            }
            const glideslope::sim::AircraftState s = a.aircraft->state();
            glideslope::sim::Traffic t;
            t.latitude_deg = s.latitude_deg;
            t.longitude_deg = s.longitude_deg;
            t.altitude_ft = s.altitude_ft;
            t.north_fps = a.aircraft->property("velocities/v-north-fps");
            t.east_fps = a.aircraft->property("velocities/v-east-fps");
            t.climb_fpm = s.climb_rate_fpm;
            t.ground_ft = s.terrain_elevation_ft;
            // **Nor one being taught**: the instructor flies the lesson as
            // it is written, as a person would, and is given way to.
            t.gives_way = ai_flying(a) && a.controller->autopilot_flying() &&
                          !a.operators_course && !instructed(a);
            if (t.gives_way) {
                t.held_ft = a.controller->autopilot()->modes().altitude_ft;
                t.squeezed = a.squeezed;
            }
            traffic.push_back(t);
            who.push_back(&a);
        }
        const std::vector<glideslope::sim::HeightLimit> limits =
            glideslope::sim::separate(traffic);
        for (std::size_t k = 0; k < who.size(); ++k) {
            Aircraft& a = *who[k];
            const glideslope::sim::Traffic& t = traffic[k];
            const glideslope::sim::HeightLimit& limit = limits[k];
            if (a.controller) {
                a.controller->limit_height(limit.floor_ft, limit.ceiling_ft);
                a.controller->turn_away(limit.heading_deg);
            }
            a.squeezed = limit.squeezed;
            // Whether the limit holds it off where it would go.
            bool binds = false;
            if (t.held_ft) {
                const double h = std::clamp(*t.held_ft, limit.floor_ft.value_or(-1e9),
                                            limit.ceiling_ft.value_or(1e9));
                binds = std::abs(h - *t.held_ft) > 1.0;
            }
            binds = binds || (limit.ceiling_ft && t.altitude_ft > *limit.ceiling_ft) ||
                    (limit.floor_ft && t.altitude_ft < *limit.floor_ft);
            binds = binds || limit.heading_deg.has_value();
            const int clear_of = binds && limit.clear_of
                                     ? static_cast<int>(who[*limit.clear_of]->index)
                                     : -1;
            const bool turned = limit.heading_deg.has_value();
            if (clear_of == a.held_clear_of && turned == a.turned_away) {
                continue;
            }
            a.held_clear_of = clear_of;
            a.turned_away = turned;
            char line[256];
            if (clear_of < 0) {
                std::snprintf(line, sizeof line, "aircraft %u, %s, flies its own height again",
                              static_cast<unsigned>(a.index), a.id.c_str());
            } else {
                // Said above sea level, as plans are.
                const double undulation_ft =
                    geoid_.undulation(t.latitude_deg, t.longitude_deg) * feet_per_metre;
                const bool below = limit.ceiling_ft.has_value();
                const bool between = below && limit.floor_ft &&
                                     std::abs(*limit.floor_ft - *limit.ceiling_ft) < 1.0;
                std::snprintf(line, sizeof line,
                              "aircraft %u, %s, is held %s %.0f ft, clear of aircraft %d",
                              static_cast<unsigned>(a.index), a.id.c_str(),
                              between ? "at" : below ? "below" : "above",
                              (below ? *limit.ceiling_ft : *limit.floor_ft) - undulation_ft,
                              clear_of);
                if (turned) {
                    std::snprintf(line + std::strlen(line), sizeof line - std::strlen(line),
                                  ", turned away to heading %03d",
                                  static_cast<int>(std::lround(*limit.heading_deg)) % 360);
                }
            }
            happened.emplace_back(line);
        }
    }

    // **How close every two AI aircraft have come**, a step at a time: in a
    // straight line, in height while within the horizontal minimum, and for
    // how long within both minima at once - separation lost. A person's
    // aircraft is not measured: nothing keeps a person clear. **One handed
    // to the AI is**, every step the AI flies it while it is still in its
    // player's slot - holding its course, or flying a copilot's route - as
    // the monitor has it give way (`keep_apart`).
    void measure_apart() {
        ++measured_steps_;
        if (std::any_of(flown_.begin(), flown_.end(), [](const Aircraft& a) {
                return a.slot >= 0 && ai_flying(a) && a.wrecked_at_s < 0.0;
            })) {
            ++handed_steps_;
        }
        const double now = now_s();
        for (std::size_t i = 0; i < flown_.size(); ++i) {
            for (std::size_t j = i + 1; j < flown_.size(); ++j) {
                const Aircraft& a = flown_[i];
                const Aircraft& b = flown_[j];
                if ((a.slot >= 0 && !ai_flying(a)) || (b.slot >= 0 && !ai_flying(b)) ||
                    a.operators_course || b.operators_course ||
                    a.wrecked_at_s >= 0.0 || b.wrecked_at_s >= 0.0) {
                    continue;
                }
                const bool a_first = a.serial < b.serial;
                const Aircraft& first = a_first ? a : b;
                const Aircraft& second = a_first ? b : a;
                Approach& ap = approaches_[{first.serial, second.serial}];
                if (ap.first.empty()) {
                    ap.first = first.id;
                    ap.second = second.id;
                }
                ++ap.steps;
                const glideslope::sim::AircraftState sa = a.aircraft->state();
                const glideslope::sim::AircraftState sb = b.aircraft->state();
                const glideslope::world::Ecef pa = where(a);
                const glideslope::world::Ecef pb = where(b);
                ap.closest_m = std::min(
                    ap.closest_m, std::hypot(pa.x - pb.x, pa.y - pb.y, pa.z - pb.z));
                const double over_ground_m = glideslope::sim::distance_m(
                    sa.latitude_deg, sa.longitude_deg, sb.latitude_deg, sb.longitude_deg);
                // **Landed is not lost**: one rolling out, taxiing off or
                // stopped beside the runway is kept clear of by the
                // runway's rule, not by 500 ft (`runway_clear_of_others`).
                if (over_ground_m < glideslope::sim::Separation::minimum_m && !landed(a) &&
                    !landed(b)) {
                    const double height_ft = std::abs(sa.altitude_ft - sb.altitude_ft);
                    ap.least_ft_within = std::min(ap.least_ft_within, height_ft);
                    if (height_ft < glideslope::sim::Separation::minimum_ft) {
                        if (ap.lost_steps++ == 0) {
                            ap.first_lost_s = now;
                        }
                    }
                }
            }
        }
    }

    // **A planned aircraft takes off only into clear sky**: nothing flying
    // within the horizontal minimum of its threshold and within the vertical
    // minimum and the margin of its height. Said once while it waits.
    // Only the first `flying` of the aircraft in the sky are looked at: those
    // there before this step's departures.
    bool clear_to_depart(Aircraft& a, std::size_t flying, std::vector<std::string>& happened) {
        for (std::size_t k = 0; k < flying && k < flown_.size(); ++k) {
            const Aircraft& b = flown_[k];
            if (b.wrecked_at_s >= 0.0 || landed(b)) {
                continue;
            }
            const glideslope::sim::AircraftState s = b.aircraft->state();
            const double over_ground_m = glideslope::sim::distance_m(
                s.latitude_deg, s.longitude_deg, a.start.latitude_deg, a.start.longitude_deg);
            if (over_ground_m < glideslope::sim::Separation::minimum_m &&
                std::abs(s.altitude_ft - a.start.altitude_ft) <
                    glideslope::sim::Separation::minimum_ft +
                        glideslope::sim::Separation::margin_ft) {
                if (!a.waits_to_depart) {
                    a.waits_to_depart = true;
                    happened.push_back(a.id + " waits to take off until aircraft " +
                                       std::to_string(b.index) + " is clear of " +
                                       a.own_plan->takeoff->runway.name);
                }
                return false;
            }
        }
        return true;
    }

public:
    // **How close every two AI aircraft came**, a line each, and a line for
    // them all: what a run is checked by.
    std::vector<std::string> apart_report() const {
        std::vector<std::string> out;
        std::int64_t lost = 0;
        for (const auto& [serials, ap] : approaches_) {
            char line[512];
            char within[96];
            if (ap.least_ft_within < 1e17) {
                std::snprintf(within, sizeof within, "within 1.5 nm at least %.0f ft apart in height",
                              ap.least_ft_within);
            } else {
                std::snprintf(within, sizeof within, "never within 1.5 nm");
            }
            std::snprintf(line, sizeof line,
                          "apart: %s and %s, over %lld steps, came within %.0f m, %s, "
                          "separation lost for %.2f s",
                          ap.first.c_str(), ap.second.c_str(), static_cast<long long>(ap.steps),
                          ap.closest_m, within,
                          static_cast<double>(ap.lost_steps) /
                              static_cast<double>(glideslope::sim::steps_per_second));
            if (ap.lost_steps > 0) {
                std::snprintf(line + std::strlen(line), sizeof line - std::strlen(line),
                              ", first at %.1f s", ap.first_lost_s);
            }
            out.emplace_back(line);
            lost += ap.lost_steps;
        }
        char line[256];
        std::snprintf(line, sizeof line,
                      "kept apart: %zu pairs of AI aircraft over %lld steps, separation lost for "
                      "%lld steps",
                      approaches_.size(), static_cast<long long>(measured_steps_),
                      static_cast<long long>(lost));
        out.emplace_back(line);
        return out;
    }

private:
    // **Whether anything flying holds the height `altitude_ft` at a place**,
    // the start unless another is given: within 1.5 nm of it and 700 ft of
    // that height. A wreck holds nothing - it is not in the sky - and one
    // flying again asks this, from its own start, before it is put back, so
    // it never finds itself.
    bool held_at_start(double altitude_ft) const {
        return held_at(start_.latitude_deg, start_.longitude_deg, altitude_ft);
    }
    bool held_at(double latitude_deg, double longitude_deg, double altitude_ft) const {
        glideslope::sim::Traffic at_start;
        at_start.latitude_deg = latitude_deg;
        at_start.longitude_deg = longitude_deg;
        return std::any_of(flown_.begin(), flown_.end(), [&](const Aircraft& a) {
            if (a.wrecked_at_s >= 0.0) {
                return false;
            }
            const glideslope::sim::AircraftState s = a.aircraft->state();
            glideslope::sim::Traffic t;
            t.latitude_deg = s.latitude_deg;
            t.longitude_deg = s.longitude_deg;
            return glideslope::sim::horizontal_m(at_start, t) <
                       glideslope::sim::Separation::minimum_m &&
                   std::abs(s.altitude_ft - altitude_ft) <
                       glideslope::sim::Separation::minimum_ft +
                           glideslope::sim::Separation::margin_ft;
        });
    }

    // **The lowest free layer at or above one over everything flying**,
    // counted from the start: what a player joining is given, and a wreck
    // flown again whose own layer has been taken meanwhile (fly_again).
    // Bounded: it never climbs past one layer over everything near the
    // start.
    std::size_t free_layer() const {
        std::size_t layer = flown_.size() + 1;
        while (held_at_start(start_.altitude_ft + static_cast<double>(layer) * ai_stack_ft)) {
            ++layer;
        }
        return layer;
    }

    // **Whether a wreck whose time is up may fly again now.** Anything but a
    // planned aircraft that takes off may. That one starts again on its
    // runway's threshold, and two planned aircraft may well have the same
    // one - the CBD orbit's recordings both take off from 16R. Two wrecked
    // together, say by colliding, would be put back on one point in one
    // step and collide again, every `wreck_s`, for ever. So it waits, a
    // wreck, until nothing flying is within `runway_clear_m` of its
    // threshold. The aircraft are gone through in turn, and one that flies
    // again is flying at once, so of two due in one step the second sees the
    // first on the runway and waits for it to go.
    bool may_fly_again(Aircraft& a, std::vector<std::string>& happened) const {
        if (!a.on_plan || !a.own_plan || !a.own_plan->takeoff) {
            return true;
        }
        const glideslope::world::Ecef threshold =
            glideslope::world::to_ecef(glideslope::world::Geodetic{
                a.start.latitude_deg, a.start.longitude_deg, a.start.altitude_ft / feet_per_metre});
        for (const Aircraft& b : flown_) {
            if (&b == &a || b.wrecked_at_s >= 0.0 || landed(b)) {
                continue;
            }
            const glideslope::world::Ecef at = where(b);
            const double dx = at.x - threshold.x;
            const double dy = at.y - threshold.y;
            const double dz = at.z - threshold.z;
            if (std::sqrt(dx * dx + dy * dy + dz * dz) < runway_clear_m) {
                if (!a.waits_for_runway) {
                    a.waits_for_runway = true;
                    happened.push_back("aircraft " + std::to_string(a.index) + ", " + a.id +
                                       ", waits for " + a.own_plan->takeoff->runway.name +
                                       " to be clear of aircraft " + std::to_string(b.index) +
                                       " before it flies again");
                }
                return false;
            }
        }
        a.waits_for_runway = false;
        return true;
    }

    // **Flown again from where it started**: the flight model set back to its
    // start, the judge told it has not hit anything, and an AI pilot given
    // its plan again from the beginning. A player's inputs go on arriving and
    // fly it as before.
    void fly_again(Aircraft& a) {
        // At her loading again, her tanks as they were at her start - for
        // a named loading only: one at her model's own flies again on the
        // fuel she wrecked with, as every aircraft did before loadings.
        if (!a.loading_name.empty()) {
            a.aircraft->load(a.loading);
        }
        // **Not onto a layer taken while it was a wreck**: a player joining
        // skips a wreck when she looks for a free layer (free_layer), so
        // one flown again from the start could be put on top of her. One
        // that starts near the start, in the air, and finds its height held
        // there is given the lowest free layer instead, by the rule a join
        // uses, and keeps it from then on. One taking off from its runway
        // waits for that to be clear instead (may_fly_again).
        if (!(a.on_plan && a.own_plan && a.own_plan->takeoff)) {
            glideslope::sim::Traffic at_start;
            at_start.latitude_deg = start_.latitude_deg;
            at_start.longitude_deg = start_.longitude_deg;
            glideslope::sim::Traffic own;
            own.latitude_deg = a.start.latitude_deg;
            own.longitude_deg = a.start.longitude_deg;
            if (glideslope::sim::horizontal_m(at_start, own) <
                glideslope::sim::Separation::minimum_m) {
                // Measured from its own start, which may be up to 1.5 nm
                // from the plan's; the layer it is given instead is the
                // join's, counted from the plan's start.
                const bool taken = held_at(a.start.latitude_deg, a.start.longitude_deg,
                                           a.start.altitude_ft);
                if (taken) {
                    const std::size_t layer = free_layer();
                    const double moved_ft = start_.altitude_ft +
                                            static_cast<double>(layer) * ai_stack_ft -
                                            a.start.altitude_ft;
                    a.start.altitude_ft += moved_ft;
                    // Its plan moved with it, or the autopilot flies it
                    // back to the heights it had: a plan-file aircraft's
                    // stack, and a plan of its own's waypoints.
                    if (a.on_plan && !a.own_plan) {
                        a.stack_ft += moved_ft;
                    }
                    if (a.on_plan && a.own_plan) {
                        for (glideslope::sim::Waypoint& w : a.own_plan->waypoints) {
                            w.altitude_ft += moved_ft;
                        }
                    }
                }
                // Said, moved or not, for a test to hold against the
                // layer of whoever is at the start.
                std::printf("aircraft %u, %s, flies again %.0f ft over the plan's start%s\n",
                            static_cast<unsigned>(a.index), a.id.c_str(),
                            a.start.altitude_ft - start_.altitude_ft,
                            taken ? ": its own layer was taken while it was a wreck" : "");
                std::fflush(stdout);
            }
        }
        a.aircraft->initialize(a.start);
        a.copilot_route.clear();
        a.copilot_route_lands_alone = false;
        a.judge.reset();
        a.wrecked_at_s = -1.0;
        a.held_clear_of = -1;
        a.learnt_announced = false;
        if (a.on_plan) {
            a.controller = controller_for(*a.aircraft, a.model, glideslope::sim::Controls{});
            fly_plan(a);
        } else if (a.on_final_to && a.slot < 0) {
            land_on_final(a);
        } else if (ai_flying(a)) {
            hold_course(a);
        } else {
            // **Flown by its player, it flies again as theirs**: their inputs,
            // and no controller left over from having been handed to the AI
            // and taken back - which, kept, was taken for an AI's, and the
            // aircraft given to the AI with nobody told.
            a.controller.reset();
        }
        a.flown_on.reset();
    }

    // **The course it started on, held by its autopilot**: heading, height and
    // speed, from `start`.
    void hold_course(Aircraft& a) {
        a.controller = controller_for(*a.aircraft, a.model, a.held);
        a.controller->to_ai();
        glideslope::sim::AutopilotModes m = a.controller->autopilot()->modes();
        m.heading_deg = a.start.heading_deg;
        m.altitude_ft = a.start.altitude_ft;
        m.airspeed_kts = a.start.airspeed_kts;
        a.controller->autopilot()->set(m);
    }

    static glideslope::world::DemCoverage read_coverage(
        const std::filesystem::path& data) {
        std::ifstream in(data / "dem" / "coverage.txt", std::ios::binary);
        if (!in) {
            throw std::runtime_error("cannot read " +
                                     (data / "dem" / "coverage.txt").string());
        }
        return glideslope::world::DemCoverage(
            std::string(std::istreambuf_iterator<char>(in), {}));
    }

    double departure_spacing_s_;
    // Who plans an aircraft given to the AI in the air, and the world's
    // runways for it to be told of - read on a thread of their own, as the
    // server starts, only when there is such a planner.
    Planner hand_over_planner_;
    // Raised by `give_runways_up_` below; declared before `runways_`, so that
    // it outlives the thread that heeds it.
    std::atomic<bool> runways_given_up_{false};
    // **What a hand-over's model is told, and a recording to play back,
    // read once as the server starts** - a file not had refuses the start,
    // saying so - and never on the stepping thread at a hand-over. One
    // recording is played through in order, hand-over after hand-over.
    std::string hand_over_words_;
    std::optional<glideslope::copilot::Post> hand_over_playback_;
    std::shared_future<std::shared_ptr<const std::vector<glideslope::world::RunwayEnd>>> runways_ =
        hand_over_planner_.provider.empty()
            ? std::shared_future<std::shared_ptr<const std::vector<glideslope::world::RunwayEnd>>>{}
            : std::async(std::launch::async, [given_up = &runways_given_up_] {
                  const glideslope::world::FetchesGivenUp heeded(*given_up);
                  return std::make_shared<const std::vector<glideslope::world::RunwayEnd>>(
                      glideslope::world::world_runways(glideslope::platform::cache_directory(),
                                                       glideslope::world::http_fetch()));
              }).share();
    // **The runways' fetch given up before the future above is destroyed**,
    // which waits for its thread: declared after it, so it is destroyed
    // first, on every path - the destructor, and a constructor that throws.
    // A way a server could hang, found while placing the CI hang (a hand-over
    // test that ran out its 900 s, 2026-12-04): a server told to end by
    // `--seconds` sat through the fetch's retries.
    struct GiveUp {
        std::atomic<bool>& flag;
        ~GiveUp() { flag = true; }
    } give_runways_up_{runways_given_up_};
    glideslope::world::DemCoverage coverage_;
    glideslope::world::Fetch fetch_;
    glideslope::world::DownloadedTiles tiles_;
    glideslope::world::Geoid geoid_;
    std::shared_ptr<glideslope::world::CollisionGround> collision_;
    // The air's ground's tiles, fetched ahead (frontend::air_ground).
    std::shared_ptr<glideslope::world::TilesAhead> air_tiles_;
    // The weather (`fly_in`): none until it is given, which is still air.
    std::shared_ptr<glideslope::world::StationSlots> air_;
    // **Each slot as the clients are told it**: when its weather took over
    // and how many weathers and runway conditions it
    // has had.
    struct WeatherSlot {
        double changed_at_s = 0.0;
        int weathers = 0;
        int runway_conditions = 0;
    };
    std::vector<WeatherSlot> slots_;
    // A slot's new weather, from now: a new report of its station blended
    // in, or another station, or none (world::StationSlots::set).
    void set_slot(std::size_t i, std::optional<glideslope::world::WeatherReport> report) {
        if (slots_.size() <= i) {
            slots_.resize(i + 1);
        }
        WeatherSlot& slot = slots_[i];
        slot.changed_at_s = now_s();
        ++slot.weathers;
        ++slot.runway_conditions;
        air_->set(i, std::move(report), now_s(), weather_blend_s_, now_s());
    }
    glideslope::frontend::StationRunways station_runways_{
        glideslope::platform::cache_directory(), glideslope::world::http_fetch()};
    std::shared_ptr<glideslope::sim::Weather> session_air_;
    double weather_blend_s_ = 0.0;
    std::shared_ptr<glideslope::sim::FunctionTerrain> ground_;
    std::filesystem::path data_;
    // **Lessons asked, their places being found** (teach): made at the
    // first, and declared before what is asked of it, so that a find still
    // going when the server ends is waited for before what it reads goes.
    std::atomic<bool> lesson_places_held_{false};
    std::unique_ptr<LessonPlaces> lesson_places_;
    struct LessonAsked {
        std::uint8_t index = 0;
        std::uint64_t number = 0;
        std::string lesson;
        std::int64_t at_step = 0;
        std::future<LessonPlaces::Place> place;
    };
    // Two: the one she waits for, and one she asked for and changed her
    // mind about.
    static constexpr std::ptrdiff_t most_places_found_at_once = 2;
    std::vector<LessonAsked> lessons_asked_;
    // Let go before the futures above are destroyed, which waits for them.
    struct LetGo {
        std::atomic<bool>& held;
        ~LetGo() {
            held = false;
            held.notify_all();
        }
    } let_lesson_places_go_{lesson_places_held_};
    std::uint64_t lessons_asked_n_ = 0;
    std::vector<Aircraft> flown_;
    // Who has been told to leave a circuit for whom, by number: {the AI
    // asking, the person}; forgotten when she stops asking.
    std::set<std::pair<std::uint8_t, std::uint8_t>> told_to_clear_;
    std::vector<std::pair<std::uint8_t, std::string>> instructions_;
    std::string not_on_final_said_;
    // **Hand-over questions let go and not yet finished**: given up, and
    // kept until nothing of them is running (`Copilot::settled`), so that
    // letting one go never waits on the stepping thread - for its model, or
    // for the world's runways it may still be waiting on.
    std::vector<std::shared_ptr<glideslope::copilot::Copilot>> retiring_;
    // AI aircraft planned to take off whose turn has not come: not in the sky.
    std::vector<Aircraft> waiting_;
    // Where a player joining starts, and in what.
    glideslope::sim::FlightPlan::Start start_;
    glideslope::sim::FlightPlan plan_;
    std::string player_model_;
    std::string player_id_;
    // Every aeroplane the catalogue holds, by id, read when the fleet is
    // made (`give`).
    std::map<std::string, glideslope::sim::CatalogueEntry> catalogue_;
    // Every loading each model's figures name, by model and name, read with
    // the catalogue.
    std::map<std::string, std::map<std::string, glideslope::sim::FigureLoading>> loadings_;
    std::map<std::string, glideslope::sim::Lesson> lessons_;
    // What each person's client is to be told of her lesson (`LESSON`).
    std::vector<glideslope::net::LessonTold> lesson_news_;
    // Whether any lesson has been handed over to its person, who flies it
    // herself from then on, predicted by her client (`--test-pace`).
    bool handed_a_lesson_over_ = false;
    // For a test: putting her back for her own turn fails, as a trim can
    // (`--test-put-back-fails`).
    bool test_put_back_fails_ = false;
    double player_airspeed_kts_ = 0.0;
    bool player_seaplane_ = false;
    std::int64_t steps_ = 0;
    // Steps measured with an aircraft in a player's slot flown by the AI.
    std::int64_t handed_steps_ = 0;
    struct Speeds {
        std::optional<glideslope::copilot::Brief> brief;
        std::string why;
    };
    std::map<std::string, Speeds> speeds_;
    // How each model lands and takes off, for its controllers (`controller_for`).
    std::map<std::string, glideslope::sim::HerFigures> figures_;
    std::map<std::string, std::shared_ptr<const glideslope::sim::LearntPolicy>> learnt_;
    // Where players start, on final (`--players-on-final`), or none.
    std::optional<glideslope::sim::Runway> on_final_;
    // The airfield's other runway ends, where a player held past the bound
    // may start instead.
    std::vector<glideslope::sim::Runway> on_final_ends_;
    // Why the other end was last refused her, said once.
    std::string other_ends_refused_said_;
    std::optional<double> on_final_out_nm_; // the first player's miles out, if said
    double fail_engines_at_s_ = -1.0;
    double move_taken_back_s_ = -1.0;
    double move_taken_back_m_ = 0.0;
    double ai_flap_lever_s_ = -1.0;
    double ai_flap_lever_ = 0.0;
    bool ai_gear_cycles_ = false;
    // Each AI aircraft's gear lever as the cycling puts it, by number.
    std::map<std::uint8_t, double> ai_gear_lever_;
    // Players given aircraft so far, and how many a wreck waits for
    // (`--test-wreck-waits-for-joins`; nought, none).
    int joins_ = 0;
    int wrecks_wait_for_joins_ = 0;
    bool engines_failed_ = false;
    // **The number to give an aircraft nobody is flying**: the lowest from
    // `most_slots` up that no aircraft has, so that numbers are used again
    // rather than counted up to where they would wrap round into the
    // players' and `no_aircraft`. Nothing if every one is taken, which the
    // server's limits on aircraft keep far off.
    std::optional<std::uint8_t> free_number() const {
        for (unsigned n = glideslope::net::most_slots; n < glideslope::net::no_aircraft; ++n) {
            if (std::none_of(flown_.begin(), flown_.end(), [&](const Aircraft& a) {
                    return a.index == n;
                })) {
                return static_cast<std::uint8_t>(n);
            }
        }
        return std::nullopt;
    }
    int ai_ = 0;
    // How many aircraft have been made, for each to have a serial.
    std::uint64_t made_ = 0;
    // **How close every two AI aircraft have come**, by their serials: what
    // the end of a run says (apart_report).
    struct Approach {
        std::string first;
        std::string second;
        double closest_m = 1e18;      // in a straight line
        double least_ft_within = 1e18; // in height, while within the minimum over the ground
        std::int64_t lost_steps = 0;  // within both minima at once
        std::int64_t steps = 0;       // measured, both flying
        double first_lost_s = -1.0;
    };
    std::map<std::pair<std::uint64_t, std::uint64_t>, Approach> approaches_;
    std::int64_t measured_steps_ = 0;
    // Swaps made and not yet told to every client.
    std::vector<glideslope::net::ControllerSwap> announced_;
};

// The dashboard: who is connected, their ping and their traffic. The rows
// come from the session itself rather than from a count, so what is on
// screen is what the server would send in a `LOBBY`. Empty slots are drawn
// rather than hidden, so the table's shape is the session's player count.
// Bytes, short enough for a column: 938, 12.3k, 4.1M.
std::string in_column(std::uint64_t bytes) {
    char buffer[16];
    if (bytes < 1000) {
        std::snprintf(buffer, sizeof buffer, "%llu",
                      static_cast<unsigned long long>(bytes));
    } else if (bytes < 1000 * 1000) {
        std::snprintf(buffer, sizeof buffer, "%.1fk",
                      static_cast<double>(bytes) / 1000.0);
    } else {
        std::snprintf(buffer, sizeof buffer, "%.1fM",
                      static_cast<double>(bytes) / 1000000.0);
    }
    return buffer;
}

// **Where every aircraft is, as the wire carries it.** Positions come out of
// the flight model as latitude, longitude and height and go on the wire as
// ECEF metres; velocities come out as north, east and down and are turned
// into the same frame, because a client extrapolating between two states
// wants its velocity in the frame its positions are in.
// The two fields meant for one client - `your_aircraft` and
// `last_input_applied` - are left at their defaults here and filled in per
// connection, because the packet is sealed to each one separately anyway.
glideslope::net::StatePacket state_of(const Fleet& fleet, double clock_s) {
    glideslope::net::StatePacket packet;
    packet.simulation_time_s = clock_s;
    for (const Fleet::Aircraft& a : fleet.flown()) {
        if (packet.aircraft.size() >= glideslope::net::most_aircraft_in_a_state) {
            break;
        }
        const glideslope::sim::AircraftState s = a.aircraft->state();
        const glideslope::world::Geodetic where{s.latitude_deg, s.longitude_deg,
                                                s.altitude_ft / feet_per_metre};
        const glideslope::world::Ecef at = glideslope::world::to_ecef(where);
        // JSBSim gives the velocity in the local frame already, in feet a
        // second, so nothing here has to rotate out of body axes.
        const double north_mps =
            a.aircraft->property("velocities/v-north-fps") / feet_per_metre;
        const double east_mps =
            a.aircraft->property("velocities/v-east-fps") / feet_per_metre;
        const double down_mps =
            a.aircraft->property("velocities/v-down-fps") / feet_per_metre;
        const glideslope::world::Ecef v =
            glideslope::world::ned_to_ecef(where, north_mps, east_mps, down_mps);

        glideslope::net::AircraftState out;
        out.index = a.index;
        out.controller = Fleet::ai_flying(a) ? glideslope::net::Controller::ai
                                      : glideslope::net::Controller::person;
        out.condition = a.wrecked_at_s >= 0.0     ? glideslope::net::Condition::wrecked
                        : Fleet::engine_stopped(a) ? glideslope::net::Condition::engine_stopped
                                                   : glideslope::net::Condition::flying;
        if (out.condition == glideslope::net::Condition::engine_stopped) {
            out.stopped_engine =
                static_cast<std::uint8_t>(a.aircraft->first_stopped_engine().value_or(0));
        }
        out.x_m = at.x;
        out.y_m = at.y;
        out.z_m = at.z;
        out.vx_mps = static_cast<float>(v.x);
        out.vy_mps = static_cast<float>(v.y);
        out.vz_mps = static_cast<float>(v.z);
        out.heading_deg = static_cast<float>(s.heading_deg);
        out.pitch_deg = static_cast<float>(s.pitch_deg);
        out.roll_deg = static_cast<float>(s.roll_deg);
        // **Its control surfaces**, as its flight model has them, so that
        // every client draws them moving (net::carried_surface_properties);
        // nought for one its model does not have.
        out.surfaces = glideslope::net::surfaces_on_the_wire(
            [&](const std::string& property) -> std::optional<double> {
                if (!a.aircraft->has_property(property)) {
                    return std::nullopt;
                }
                return a.aircraft->property(property);
            });
        packet.aircraft.push_back(out);
    }
    return packet;
}

// A public key as the session knows an identity: the same thirty-two bytes.
glideslope::net::IdentityKey key_of(const glideslope::net::PublicKey& who) {
    glideslope::net::IdentityKey out{};
    std::copy(who.bytes.begin(), who.bytes.end(), out.begin());
    return out;
}

// **What the dashboard shows, gathered once** for whichever draws it - the
// terminal or the window (dashboard.hpp) - so the two cannot disagree.
glideslope::server::Dashboard gather_dashboard(
    std::uint16_t port, const glideslope::net::Slots& slots,
    const std::map<std::string, Connection>& connections, const Fleet* fleet,
    const glideslope::server::Happenings& happened, double up_s, std::uint64_t datagrams,
    std::uint64_t bytes) {
    glideslope::server::Dashboard d;
    d.heading = "glideslope_server  " + std::string(glideslope::sim::version());
    char traffic[128];
    std::snprintf(traffic, sizeof traffic, "port %u   up %.0f s   %llu datagrams, %llu bytes",
                  static_cast<unsigned>(port), up_s,
                  static_cast<unsigned long long>(datagrams),
                  static_cast<unsigned long long>(bytes));
    d.traffic = traffic;
    const glideslope::net::Lobby lobby = slots.lobby();
    for (const glideslope::net::Lobby::Slot& s : lobby.slots) {
        const bool open = s.controller == glideslope::net::Controller::nobody;
        glideslope::server::DashboardSlot row;
        row.slot = static_cast<int>(s.index);
        row.who = open ? "(open)" : s.name;
        // The connection this slot's traffic is on, if there is one. An AI
        // aircraft holds a slot with nobody at the other end of a socket.
        // Looked up by key each time, not remembered: a slot is a key's rank,
        // and moves when somebody whose key sorts first arrives.
        const Connection* c = nullptr;
        for (const auto& [address, held] : connections) {
            if (slots.slot_of(key_of(held.who)) == s.index) {
                c = &held;
                row.address = address;
                break;
            }
        }
        row.ping = "-";
        if (c != nullptr && c->ping_s >= 0.0) {
            char buffer[16];
            std::snprintf(buffer, sizeof buffer, "%.0f", c->ping_s * 1000.0);
            row.ping = buffer;
        }
        row.in = c != nullptr ? in_column(c->bytes_in) : "-";
        row.out = c != nullptr ? in_column(c->bytes_out) : "-";
        d.slots.push_back(std::move(row));
    }
    if (fleet != nullptr) {
        for (const Fleet::Aircraft& a : fleet->flown()) {
            const glideslope::sim::AircraftState s = a.aircraft->state();
            char line[160];
            std::snprintf(line, sizeof line, "  %-14s %10.5f  %11.5f  %9.0f", a.id.c_str(),
                          s.latitude_deg, s.longitude_deg,
                          a.aircraft->property("position/h-agl-ft"));
            d.flying.emplace_back(line);
        }
    }
    d.happened.assign(happened.lines().begin(), happened.lines().end());
    // Short enough for the window's seventy columns.
    d.footer = "  ping is ms, round trip. Players are dropped from --window.";
    return d;
}

// The dashboard in the terminal.
void print_dashboard(const Options& o, const glideslope::server::Dashboard& d, double up_s) {
    if (o.plain) {
        // No escape codes at all, so that what a test reads is what is drawn.
        // Each pass is marked, because they follow one another down the page
        // instead of replacing each other.
        std::printf("--- dashboard at %.0f s ---\n", up_s);
    } else {
        std::printf("\033[H\033[2J");
    }
    for (const std::string& line : glideslope::server::dashboard_lines(d)) {
        std::printf("%s\n", line.c_str());
    }
    std::fflush(stdout);
}

// **A connection let go**, for going quiet, for saying it was leaving, or by
// the operator's drop button:
// its aircraft taken out of the sky or handed to an AI pilot as `--on-leave`
// says, and its slot given back. Returns the connection after it.
std::map<std::string, Connection>::iterator let_go(
    std::map<std::string, Connection>& connections,
    std::map<std::string, Connection>::iterator it, glideslope::net::Slots& slots,
    Fleet* fleet, const Options& o) {
    // **The slot and the aircraft go with the key's last proven session.**
    // Both belong to a key, not to an address, and one key may be connected
    // from two addresses for a while - a client restarting from a fresh port
    // before the server has let its old session go, or a replayed initiation
    // answered with a session nobody can use. Every session on a key shares
    // its one aircraft.
    //
    // - **A proven session remains**: nothing more goes.
    // - **The last proven one has gone**: every unproven session left on the
    //   key goes with it, and the aircraft and slot. An unproven session has
    //   shown nothing of who holds it (`Connection::proven`), so it holds
    //   nothing once the player has gone: a replay cannot keep a player's
    //   aircraft flying after their goodbye. The price is an honest restart
    //   whose first sealed datagram had not yet arrived when the old session
    //   went; its client is refused, and joins again.
    // - **An unproven session goes and others remain**: nothing more goes.
    // - **It was the key's only session**: the aircraft and slot go.
    const glideslope::net::PublicKey going = it->second.who;
    // **What it sent past its rates**, said when there was any.
    if (it->second.datagrams_past_budget > 0 || it->second.requests_past_budget > 0) {
        std::printf("%s was held to its rates: %llu of %llu sealed datagrams dropped past %.0f "
                    "a second, %llu of %llu requests ignored past %.0f a second, read over "
                    "%.3f s\n",
                    it->first.c_str(),
                    static_cast<unsigned long long>(it->second.datagrams_past_budget),
                    static_cast<unsigned long long>(it->second.datagrams),
                    glideslope::net::session_datagrams_per_second,
                    static_cast<unsigned long long>(it->second.requests_past_budget),
                    static_cast<unsigned long long>(it->second.requests),
                    glideslope::net::session_requests_per_second,
                    it->second.requests > 0
                        ? it->second.last_request_s - it->second.first_request_s
                        : 0.0);
        std::fflush(stdout);
    }
    const std::uint8_t aircraft = it->second.aircraft;
    const bool was_proven = it->second.proven;
    const std::string address = it->first;
    connections.erase(it);
    const auto on_key = [&](const auto& other) { return other.second.who == going; };
    const bool proven_left =
        std::any_of(connections.begin(), connections.end(), [&](const auto& other) {
            return on_key(other) && other.second.proven;
        });
    const bool any_left = std::any_of(connections.begin(), connections.end(), on_key);
    if (proven_left || (!was_proven && any_left)) {
        return connections.upper_bound(address);
    }
    for (auto rest = connections.begin(); rest != connections.end();) {
        if (on_key(*rest)) {
            std::printf("let go %s, unproven, with its key's last proven session\n",
                        rest->first.c_str());
            rest = connections.erase(rest);
        } else {
            ++rest;
        }
    }
    if (fleet != nullptr && aircraft != glideslope::net::no_aircraft) {
        const bool to_ai = fleet->take(aircraft, o.hand_to_ai_on_leave);
        std::printf("their aircraft %s\n",
                    to_ai ? "is now flown by an AI pilot" : "is out of the sky");
    }
    slots.release(key_of(going));
    return connections.upper_bound(address);
}

// **The server's goodbye** to one session: `LEAVING`, sealed under it,
// `leaving_copies` times, each sealed afresh, so that its client stops at once
// rather than knocking on a session that is gone.
void tell_leaving(glideslope::platform::UdpSocket& socket, const std::string& address,
                  Connection& c) {
    // An unproven session is sent nothing but its handshake answer (see
    // `Connection::proven`), a goodbye included.
    if (!c.proven) {
        return;
    }
    if (const auto to = glideslope::platform::address_of(address)) {
        const std::vector<std::uint8_t> leaving{
            static_cast<std::uint8_t>(glideslope::net::Inside::leaving)};
        for (int copy = 0; copy < glideslope::net::leaving_copies; ++copy) {
            send_sealed(socket, *to, c,
                        std::span<const std::uint8_t>(leaving.data(), leaving.size()));
        }
    }
}

// **A player dropped by the operator**, by the window's button or a test's
// `--drop-once-flown`: told so, let go, and kept out.
//
// - **Told**: `LEAVING`, sealed under its session, `leaving_copies` times,
//   each sealed afresh - the server's goodbye, so that the client stops at
//   once rather than knocking on a session that is gone.
// - **Kept out for the rest of the run**: its static key is remembered, and
//   an initiation from it is refused `DROPPED` - whatever its address, and
//   whether or not the goodbye arrived. A client comes back by itself after
//   being let go for silence; after a drop it must not, or the drop button
//   would be a kick that lasts three seconds.
void drop(glideslope::platform::UdpSocket& socket,
          std::map<std::string, Connection>& connections,
          std::map<std::string, Connection>::iterator it, glideslope::net::Slots& slots,
          Fleet* fleet, const Options& o, std::set<std::string>& dropped,
          glideslope::server::Happenings& happened, double now_s) {
    std::printf("dropped %s by the operator\n", it->first.c_str());
    std::fflush(stdout);
    happened.add(now_s, "dropped " + it->first + " by the operator");
    // **Every session on the key goes**, not only the one on the dashboard's
    // row: a key briefly on two addresses is one player, and dropping one of
    // them would leave the player flying from the other.
    const glideslope::net::PublicKey key = it->second.who;
    dropped.insert(key.text());
    for (auto each = connections.begin(); each != connections.end();) {
        if (each->second.who == key) {
            std::printf("let go %s: its key was dropped\n", each->first.c_str());
            if (!o.lose_goodbyes) {
                tell_leaving(socket, each->first, each->second);
            }
            each = let_go(connections, each, slots, fleet, o);
        } else {
            ++each;
        }
    }
}

// **The newest input heard, flown now** whenever it was due, and every
// older one let go: before a switch, so that what the client sent is flown
// by the aircraft it sent it for. One held for steps the server owes is
// flown that much early (net::HeldInputs::take_newest). Not if an AI pilot
// flies it: the input is let go, and the client told nothing has been
// applied.
void apply_input(Connection& c, Fleet& fleet) {
    const auto newest = c.inputs_heard.take_newest();
    if (newest && fleet.fly(c.aircraft, glideslope::sim::Controls::from_list(newest->controls))) {
        c.last_input_applied = newest->sequence;
        c.steps_into_input = 0;
        c.slipped_into_input = 0;
    } else if (newest) {
        c.let_go_input(newest->sequence);
    }
}

// **Taken back, or another taken over, the steps counted from the newest
// input heard**, though
// the AI flew her and none was applied: counted from the last applied
// before the hand-over, the count - two bytes on the wire - stopped at
// 65,535 steps, 546 s, and a client catching up from it on the law told
// flew up to its four seconds of steps more than the server had
// (glideslope_cli's `start`, 2026-12-04). Its client has that input's
// step, and the server's word is placed from it. **As many steps as have been
// flown since it was let go**: a client sends none while it asks to take
// another over, and one whose asking was lost and sent again, counted from
// nought, flew on by as much more than the server had.
void counted_from_let_go(Connection& c) {
    if (c.newest_let_go > c.last_input_applied) {
        c.last_input_applied = c.newest_let_go;
        c.steps_into_input = c.steps_since_let_go;
        c.slipped_into_input = c.slipped_since_let_go;
    }
}

// **The inputs due by step `stepped`**: the newest of them flown from it,
// the older ones it overtook let go.
// With `say`, a change of its controls from the input before is said, with
// the step it is flown from (`--test-say-controls`).
void apply_due(Connection& c, Fleet& fleet, std::int64_t stepped, bool say) {
    const auto due = c.inputs_heard.due_by(stepped);
    if (due && !fleet.fly(c.aircraft, glideslope::sim::Controls::from_list(due->controls))) {
        c.let_go_input(due->sequence);
    } else if (due) {
        c.last_input_applied = due->sequence;
        c.steps_into_input = 0;
        c.slipped_into_input = 0;
        if (say) {
            if (c.controls_flown && *c.controls_flown != due->controls) {
                std::printf("a player's controls changed with input %u, flown from step %lld\n",
                            due->sequence, static_cast<long long>(stepped));
                std::fflush(stdout);
            }
            c.controls_flown = due->controls;
        }
    }
}

void refuse(glideslope::platform::UdpSocket& socket,
            const glideslope::platform::Address& to, glideslope::net::Refusal why) {
    glideslope::net::Writer w = glideslope::net::begin(glideslope::net::Type::refusal);
    w.u8(static_cast<std::uint8_t>(why));
    const std::vector<std::uint8_t> out = w.take();
    (void)socket.send(to, std::span<const std::uint8_t>(out.data(), out.size()));
}

// **One datagram, taken.** The envelope decides what it is; a handshake makes
// a session and a sealed body is opened under the one its address already
// has. Anything else is refused with a reason, in the clear, because there
// may be no session to seal a refusal with.
void take(glideslope::platform::UdpSocket& socket, const glideslope::net::KeyPair& mine,
          glideslope::net::Slots& slots,
          std::map<std::string, Connection>& connections, Taken& taken,
          glideslope::net::Budget& full_reads, const std::set<std::string>& dropped, Fleet* fleet,
          const glideslope::platform::Address& from,
          std::span<const std::uint8_t> datagram, double now_s, const Options& o,
          glideslope::server::Happenings& happened) {
    // `now_s` is this datagram's reading; what is done with it may take
    // seconds (a giving), counted from here.
    const auto taken_at = std::chrono::steady_clock::now();
    glideslope::net::Reader reader(datagram);
    glideslope::net::Envelope envelope;
    glideslope::net::Refusal why{};
    if (!glideslope::net::read_envelope(reader, envelope, why)) {
        refuse(socket, from, why);
        return;
    }
    const std::string who = from.text();
    const std::span<const std::uint8_t> body =
        datagram.subspan(glideslope::net::envelope_size);

    switch (envelope.type) {
    case glideslope::net::Type::handshake_initiation: {
        // **The Noise message, and the number of its copy** (since version
        // 37, net::read_initiation_copy): every copy is the same message,
        // and the answer says which was heard first, from which the steps a
        // joining aircraft is held are counted (`steps_into_input`). One too
        // short to carry a number is no initiation, and is refused as one
        // that does not complete.
        const auto numbered = glideslope::net::read_initiation_copy(body);
        const std::span<const std::uint8_t> noise =
            numbered ? numbered->noise : std::span<const std::uint8_t>{};
        const std::uint16_t copy_heard = numbered ? numbered->copy : 0;
        const auto already = connections.find(who);
        if (already != connections.end()) {
            // **An address that already has a session is not given another
            // one.** Two reasons, and they need different answers.
            //
            // The honest one: the client's answer was lost and it sent the
            // same initiation again. It gets the same answer back, and
            // nothing else changes - not the keys, not the slot, not the
            // sequence numbers.
            //
            // The other: anybody can make a valid `IK` initiation to a public
            // key, from any address they care to write on a datagram. If a
            // different initiation were taken here it would replace a live
            // player's keys, and that player would be off the server for the
            // price of one datagram. So a different one is dropped in
            // silence, and the address is usable again once the timeout
            // sweep has let the old session go.
            if (noise.size() == already->second.initiation.size() &&
                std::equal(noise.begin(), noise.end(),
                           already->second.initiation.begin())) {
                // **Not heard from, for this.** A copy of an initiation is
                // anybody's to send, so it keeps no session alive: an
                // unproven session goes at `--timeout` after it was admitted
                // however often its initiation is resent, and a replayer
                // resending one cannot hold a slot or an aircraft.
                already->second.bytes_in += datagram.size();
                const std::vector<std::uint8_t>& out = already->second.answer;
                if (socket.send(from,
                                std::span<const std::uint8_t>(out.data(), out.size()))) {
                    already->second.bytes_out += out.size();
                }
            }
            return;
        }
        // **An initiation already taken from this address is not taken
        // again** (see `Taken`): a copy that arrives after its session has
        // gone makes nothing. Said once for each initiation, so that a test
        // can tell a copy dropped from one that never arrived.
        const auto remembered = Taken::key_of(noise, who);
        if (remembered && taken.has(*remembered)) {
            if (!taken.first_said(*remembered)) {
                return;
            }
            happened.add(now_s, "dropped a copy of an initiation already taken from " + who);
            if (o.headless) {
                std::printf("dropped a copy of an initiation already taken from %s\n",
                            who.c_str());
                std::fflush(stdout);
            }
            return;
        }
        // **A full server reads an initiation only as far as its key**, and
        // only for a key already in: a player started again from a new port,
        // whose old session has not been let go, is let back in at once -
        // the new session sharing the key's slot and aircraft and taking over
        // at the first thing sealed under it that opens (below, in `sealed`)
        // - rather than refused until the old one's `--timeout` has run out.
        // A stranger's key costs one X25519 operation and is refused
        // `SERVER_FULL`, and a full server does at most
        // `full_server_reads_per_second` of those reads a second: past that
        // an initiation is refused unread, as every one was before.
        // **Whatever stops it, a full server says `SERVER_FULL`**, never
        // `BAD_HANDSHAKE`: which it said would tell a forger whether the key
        // it claimed is a player's here.
        const bool full = slots.full();
        if (full && !full_reads.take(now_s)) {
            refuse(socket, from, glideslope::net::Refusal::server_full);
            return;
        }
        glideslope::net::Responder responder(mine);
        if (full) {
            responder.only_for([&slots](const glideslope::net::PublicKey& theirs) {
                return slots.slot_of(key_of(theirs)).has_value();
            });
        }
        // **The payload is the client's layout and the aeroplane asked for**
        // (net::read_joining, net::read_asked_aircraft), or nothing after the
        // layout.
        std::vector<std::uint8_t> payload;
        // **The answer's payload says the copy heard first**, so that its
        // client counts from the copy it sent then; a resend is answered
        // with this same answer, so it says that copy still.
        const std::vector<std::uint8_t> says = glideslope::net::write_copy_heard(copy_heard);
        const auto answer = responder.answer(
            noise, std::span<const std::uint8_t>(says.data(), says.size()), &payload);
        if (!answer) {
            if (full) {
                refuse(socket, from, glideslope::net::Refusal::server_full);
                if (responder.unwanted() && o.headless) {
                    std::printf("refused %s: the server is full, and its key read no "
                                "further than it took to know it is no player's here "
                                "(%d X25519)\n",
                                who.c_str(), responder.x25519_done());
                    std::fflush(stdout);
                }
                return;
            }
            refuse(socket, from, glideslope::net::Refusal::bad_handshake);
            return;
        }
        // **A key the operator dropped is refused**, for the rest of the run.
        if (dropped.count(answer->session.theirs.text()) > 0) {
            refuse(socket, from, glideslope::net::Refusal::dropped);
            std::printf("refused %s from %s: dropped by the operator\n",
                        answer->session.theirs.text().substr(0, 8).c_str(), who.c_str());
            std::fflush(stdout);
            return;
        }
        // **A client of another control layout is refused, saying so**: let
        // in, every input it sent would be dropped as the wrong length, and
        // nothing would say why (docs/TRANSPORT.md, "Starting a session").
        const auto joining = glideslope::net::read_joining(
            std::span<const std::uint8_t>(payload.data(), payload.size()));
        if (!joining || joining->layout != glideslope::sim::control_layout) {
            refuse(socket, from, glideslope::net::Refusal::wrong_layout);
            char theirs[16] = "none";
            if (joining) {
                std::snprintf(theirs, sizeof theirs, "%08X",
                              static_cast<unsigned>(joining->layout));
            }
            std::printf("refused %s from %s: its controls' layout is %s, and this "
                        "server's is %08X\n",
                        answer->session.theirs.text().substr(0, 8).c_str(), who.c_str(), theirs,
                        static_cast<unsigned>(glideslope::sim::control_layout));
            std::fflush(stdout);
            return;
        }
        payload = joining->asked;
        glideslope::net::Identity identity;
        identity.key = key_of(answer->session.theirs);
        identity.name = answer->session.theirs.text().substr(0, 8);
        identity.controller = glideslope::net::Controller::person;
        const auto slot = slots.admit(identity);
        if (!slot) {
            refuse(socket, from, glideslope::net::Refusal::server_full);
            return;
        }
        if (remembered) {
            taken.remember(*remembered);
        }
        Connection c;
        c.who = answer->session.theirs;
        c.sealing = std::make_unique<glideslope::net::Sealer>(answer->session.sending);
        c.opening =
            std::make_unique<glideslope::net::Unsealer>(answer->session.receiving);
        c.last_heard_s = now_s;
        c.admitted_s = now_s;
        c.initiation.assign(noise.begin(), noise.end());
        // **A slot is not an aeroplane.** A server with nothing to fly has no
        // terrain loaded and nowhere to put one, so the client gets a slot
        // and no aircraft, and its state updates say so with `no_aircraft`.
        //
        // **And a key has one aircraft, however many sessions it has.** A
        // second session for a key already connected - a client started again
        // from a new port while its old session is live, or a replayed
        // initiation - shares the aircraft the key has rather than being
        // given another. It takes over from the old session only once
        // something sealed under it opens (`proven`), which a replayer cannot
        // do; until then both are the key's, and the old one flies on.
        const auto same_key =
            std::find_if(connections.begin(), connections.end(), [&](const auto& other) {
                return other.second.who == answer->session.theirs;
            });
        // `--test-hold-giving`: **the giving made slow**, as a debug build
        // loading her terrain makes it, and said, so that a test counts the
        // hold it built - and on a key that has an aircraft already, joined
        // on it again, so that a join under her law is held up as one given
        // her (docs/status/
        // 2026-12-20-the-server-says-what-it-let-slip-and-a-join-counts-it.md).
        const auto hold_giving = [&] {
            if (o.test_hold_giving_steps > 0) {
                std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(
                    1000.0 * static_cast<double>(o.test_hold_giving_steps) /
                    static_cast<double>(glideslope::sim::steps_per_second)));
                std::fprintf(stderr, "held the giving of a player's aircraft up for %lld "
                                     "steps\n",
                             static_cast<long long>(o.test_hold_giving_steps));
            }
        };
        if (same_key != connections.end()) {
            c.aircraft = same_key->second.aircraft;
            if (c.aircraft != glideslope::net::no_aircraft) {
                c.joined_on_key = true;
                hold_giving();
            }
            // **And her place in the turns on final**, if the key is waiting
            // one: a session begun again while she waited would otherwise
            // have no aircraft and no turn to be given one in.
            c.waits_on_final = same_key->second.waits_on_final;
            if (c.waits_on_final) {
                c.waits_on_final->told = false;
                // **Her place, not a new one**: the turns go oldest first.
                c.admitted_s = same_key->second.admitted_s;
            }
        } else if (fleet != nullptr) {
            const auto asked = glideslope::net::read_asked_aircraft(
                std::span<const std::uint8_t>(payload.data(), payload.size()));
            const bool unreadable = !payload.empty() && !asked;
            if (const auto wait = fleet->final_wait(asked); !wait.why.empty()) {
                c.waits_on_final = Connection::WaitsOnFinal{*slot, asked, unreadable, false};
                std::printf("slot %d waits for its turn on final: %s\n",
                            static_cast<int>(*slot), wait.why.c_str());
                std::fflush(stdout);
            } else {
                c.aircraft = fleet->give(*slot, asked, unreadable);
                c.told_later = fleet->take_not_on_final();
                hold_giving();
                c.slip_at_join = o.test_slip_at_join;
            }
        }

        // **Her silence counted from her answer, not from her initiation**:
        // she can say nothing more until she is answered, and the giving
        // above - her terrain loaded, 27 s of it in a debug build beside 40
        // busy loops - is the server's own silence. Counted from her
        // initiation, a giving as long as `--timeout` let her go in the same
        // pass she was admitted in, and she joined again, given her aircraft
        // twice (docs/status/2026-12-20-a-joiner-is-not-let-go-for-the-
        // servers-own-giving.md).
        c.last_heard_s =
            now_s + std::chrono::duration<double>(std::chrono::steady_clock::now() - taken_at)
                        .count();

        glideslope::net::Writer w =
            glideslope::net::begin(glideslope::net::Type::handshake_response);
        w.bytes(answer->message);
        c.answer = w.take();
        const std::vector<std::uint8_t>& out = c.answer;
        c.bytes_in += datagram.size();
        if (socket.send(from, std::span<const std::uint8_t>(out.data(), out.size()))) {
            c.bytes_out += out.size();
        }
        connections[who] = std::move(c);
        // **The copy heard first, said**, for a test that loses a copy or
        // an answer to hold the client's count to it.
        if (o.headless) {
            std::printf("the initiation from %s made its session on copy %u, the first heard\n",
                        who.c_str(), static_cast<unsigned>(copy_heard));
            std::fflush(stdout);
        }
        // **At most `most_unproven_per_key` unproven sessions on a key**, the
        // oldest let go to make room: a replayer with one captured initiation
        // and many addresses holds no more than that, and the newest - an
        // honest restart among them - is never the one refused.
        for (;;) {
            auto oldest = connections.end();
            int unproven = 0;
            for (auto each = connections.begin(); each != connections.end(); ++each) {
                if (each->second.who == answer->session.theirs && !each->second.proven) {
                    ++unproven;
                    if (each->first != who &&
                        (oldest == connections.end() ||
                         each->second.admitted_s < oldest->second.admitted_s)) {
                        oldest = each;
                    }
                }
            }
            if (unproven <= most_unproven_per_key || oldest == connections.end()) {
                break;
            }
            std::printf("let go %s, unproven, for a newer session on its key\n",
                        oldest->first.c_str());
            (void)let_go(connections, oldest, slots, fleet, o);
        }
        happened.add(now_s, "admitted " + identity.name + " to slot " +
                                std::to_string(static_cast<int>(*slot)) + " from " + who);
        if (o.headless) {
            std::printf("admitted %s to slot %d\n", identity.name.c_str(),
                        static_cast<int>(*slot));
            std::fflush(stdout);
        }
        return;
    }
    case glideslope::net::Type::sealed: {
        const auto it = connections.find(who);
        if (it == connections.end()) {
            refuse(socket, from, glideslope::net::Refusal::bad_handshake);
            return;
        }
        const auto opened = it->second.opening->open(body);
        if (!opened) {
            // A datagram that does not open is not from this client,
            // whatever its address says. It is dropped without a word: a
            // refusal would only tell a forger that the address was right.
            return;
        }
        Connection& c = it->second;
        if (!c.proven) {
            c.proven = true;
            // **A second session for a key takes over from the first here**,
            // at the first thing sealed under it that opens - proof that its
            // sender holds the initiation's ephemeral secret, which a replay
            // of a captured initiation, from any address, does not. The old
            // sessions on the key are told they are leaving, so that a client
            // still running on one stops rather than joining again and taking
            // the aircraft back; and let go, leaving the key's slot and its
            // aircraft to this one.
            for (auto other = connections.begin(); other != connections.end();) {
                if (other == it || !(other->second.who == c.who)) {
                    ++other;
                    continue;
                }
                std::printf("%s took over from %s: a new session for %s\n", who.c_str(),
                            other->first.c_str(), c.who.text().substr(0, 8).c_str());
                std::fflush(stdout);
                happened.add(now_s, who + " took over from " + other->first);
                c.aircraft = other->second.aircraft;
                tell_leaving(socket, other->first, other->second);
                other = let_go(connections, other, slots, fleet, o);
            }
        }
        c.last_heard_s = now_s;
        ++c.datagrams;
        c.bytes_in += datagram.size();
        // **What is inside the seal.** Its first byte says which kind it is:
        // one of the six in `net/inside.hpp`. A kind this version does not
        // know is ignored rather than refused - a client of a later version
        // may send one and must not be dropped for it.
        if (opened->empty() || !glideslope::net::known_inside((*opened)[0])) {
            return;
        }
        const std::span<const std::uint8_t> inside(opened->data(), opened->size());
        // **Held to its rate** (net/budget.hpp): past
        // `session_datagrams_per_second`, what opened is dropped unread. A
        // goodbye is not: it ends the session, which is what a client
        // sending too much should do.
        if (!glideslope::net::is_leaving(inside) && !c.datagram_budget.take(now_s)) {
            ++c.datagrams_past_budget;
            return;
        }
        switch (static_cast<glideslope::net::Inside>((*opened)[0])) {
        case glideslope::net::Inside::ping: {
            // Sent straight back, so that the other end can measure the trip.
            const auto token = glideslope::net::knock_token(
                glideslope::net::Inside::ping, inside);
            if (token) {
                const std::vector<std::uint8_t> pong =
                    glideslope::net::knock(glideslope::net::Inside::pong, *token);
                send_sealed(socket, from, c,
                            std::span<const std::uint8_t>(pong.data(), pong.size()));
            }
            return;
        }
        case glideslope::net::Inside::pong: {
            const auto token = glideslope::net::knock_token(
                glideslope::net::Inside::pong, inside);
            // Only the ping that is outstanding is answered. An old token, or
            // one nobody sent, says nothing about the trip and is ignored.
            if (token && c.token_sent_at_s >= 0.0 && *token == c.token) {
                c.ping_s = now_s - c.token_sent_at_s;
                c.token_sent_at_s = -1.0;
            }
            return;
        }
        case glideslope::net::Inside::inputs: {
            // **What a client is allowed to say about its own flying, and
            // the only thing.** It sends inputs, never state, so nothing here
            // can put an aircraft anywhere: the worst a client can do is fly
            // its own badly.
            if (fleet == nullptr || c.aircraft == glideslope::net::no_aircraft) {
                return;
            }
            // Each newer than the last kept, and flown from the step due
            // when it was read (Connection::inputs_heard). **More than 120
            // waiting is a flood**, and the oldest are let go: 4 s of inputs
            // at a client's 30 a second, the 4 s it keeps to fly again
            // (sim::most_unacknowledged). A server owes at most 3.5 s
            // (net::most_steps_caught_up), so about 105 wait at most behind
            // it and the round trip's jitter has the other 15, half a second.
            // An older input than that could not be placed by its client.
            const auto frames = c.inputs.received(inside.subspan(1));
            for (const glideslope::net::InputFrame& frame : frames) {
                const std::uint32_t newest =
                    c.inputs_heard.newest().value_or(c.last_input_applied);
                if (frame.sequence > newest) {
                    c.inputs_heard.heard(
                        frame.sequence, frame.controls,
                        static_cast<std::size_t>(glideslope::sim::steps_per_second),
                        frame.step);
                }
            }
            return;
        }
        case glideslope::net::Inside::reliable:
            // **What a client may ask**: its own aircraft handed to the AI
            // pilot or taken back (`CONTROLLER_SWAP`), an AI's aircraft taken
            // over, or which aircraft it rides along in (`WATCH`). Anything
            // else is acknowledged and let go: a client flies its own
            // aircraft, or one the AI was flying, and no player's.
            for (const std::vector<std::uint8_t>& message : c.reliable.received(inside.subspan(1))) {
                const std::span<const std::uint8_t> request(message.data(), message.size());
                glideslope::net::ControllerSwap swap;
                const bool is_swap = glideslope::net::read(request, swap);
                // **A take-over asked for**: another aircraft than its own, to
                // a person. **Every one is answered** - made, which the state
                // updates say, or refused (`TAKE_OVER_REFUSED`), to the client
                // that asked - so that a client can tell a take-over refused
                // from one still on its way, whatever refused it.
                const bool take_over_asked = is_swap && swap.aircraft != c.aircraft &&
                                             swap.to == glideslope::net::Controller::person;
                const auto refuse = [&](const std::string& reason) {
                    const std::vector<std::uint8_t> refusal =
                        glideslope::net::write(glideslope::net::TakeOverRefused{swap.aircraft});
                    const bool said = c.reliable.send(
                        std::span<const std::uint8_t>(refusal.data(), refusal.size()));
                    std::printf("aircraft %u not taken over: %s%s\n",
                                static_cast<unsigned>(swap.aircraft), reason.c_str(),
                                said ? "" : " (and the refusal could not be queued)");
                    std::fflush(stdout);
                };
                // **Held to its rate** (net/budget.hpp): past
                // `session_requests_per_second`, a request is acknowledged -
                // the stream needs it - and ignored; a take-over, refused.
                ++c.requests;
                if (c.first_request_s < 0.0) {
                    c.first_request_s = now_s;
                }
                c.last_request_s = now_s;
                if (!c.request_budget.take(now_s)) {
                    ++c.requests_past_budget;
                    if (take_over_asked) {
                        refuse("past this client's rate of requests");
                    }
                    continue;
                }
                // Which aircraft it rides along in: any, or none. It changes
                // only what this client is told.
                glideslope::net::Watch watch;
                if (glideslope::net::read(request, watch)) {
                    c.watching = watch.aircraft;
                    c.watching_asked = watch.asking;
                    c.asking_read.read();
                    if (c.slip_at_join && watch.aircraft == c.aircraft) {
                        c.slip_at_join = false;
                        c.slip_now = true;
                    }
                    continue;
                }
                // **Another aircraft asked for**: taking over an AI's, if the
                // server allows it, and never a player's.
                if (take_over_asked) {
                    if (fleet == nullptr || c.aircraft == glideslope::net::no_aircraft) {
                        refuse("this client has no aircraft to leave");
                        continue;
                    }
                    if (!o.take_over) {
                        refuse("this server does not allow it");
                        continue;
                    }
                    // What this client had sent is flown by the aircraft it
                    // sent it for.
                    apply_input(c, *fleet);
                    const auto result = fleet->take_over(c.aircraft, swap.aircraft);
                    if (const auto* now = std::get_if<std::uint8_t>(&result)) {
                        // **Its own flown by the AI until now**, none of its
                        // inputs since was applied: counted from the newest
                        // let go, as at a take-back.
                        counted_from_let_go(c);
                        // Every session on the key: they share its aircraft.
                        for (auto& [address, other] : connections) {
                            if (other.who == c.who) {
                                other.aircraft = *now;
                            }
                        }
                    } else {
                        refuse(std::get<std::string>(result));
                    }
                    continue;
                }
                // **A lesson**, for this client's own aircraft and no other:
                // begun by the server's instructor, or refused, and said to
                // this client either way (`LESSON`).
                glideslope::net::AskLesson ask;
                if (glideslope::net::read(request, ask)) {
                    if (fleet == nullptr || c.aircraft == glideslope::net::no_aircraft ||
                        ask.aircraft != c.aircraft) {
                        glideslope::net::LessonTold refused;
                        refused.aircraft = ask.aircraft;
                        refused.lesson = ask.lesson;
                        refused.lines = {"it is not this client's aircraft"};
                        const std::vector<std::uint8_t> said = glideslope::net::write(refused);
                        (void)c.reliable.send(std::span<const std::uint8_t>(said.data(), said.size()));
                        std::printf("aircraft %u's lesson %s refused: it is not this client's "
                                    "aircraft\n",
                                    static_cast<unsigned>(ask.aircraft), ask.lesson.c_str());
                        std::fflush(stdout);
                    } else {
                        apply_input(c, *fleet);
                        fleet->teach(c.aircraft, ask.lesson);
                    }
                    continue;
                }
                // **A copilot's route**, for this client's own aircraft and
                // no other: checked here as any plan is, and flown by the
                // server's AI, or refused.
                glideslope::net::CopilotRoute route;
                if (fleet != nullptr && c.aircraft != glideslope::net::no_aircraft &&
                    glideslope::net::read(
                        std::span<const std::uint8_t>(message.data(), message.size()), route)) {
                    std::string refused = route.aircraft != c.aircraft
                                          ? std::string("it is not this client's aircraft")
                                          : std::string();
                    if (refused.empty()) {
                        apply_input(c, *fleet);
                        refused = fleet->fly_route(c.aircraft, route);
                    }
                    if (refused.empty()) {
                        std::string names;
                        for (const glideslope::net::RouteWaypoint& w : route.waypoints) {
                            names += " " + w.name;
                        }
                        if (route.landing) {
                            names += ", landing on " + route.landing->name;
                        }
                        if (route.vertical_landing) {
                            names += ", landing vertically on " + route.vertical_landing->name;
                        }
                        std::printf("aircraft %u flies its copilot's route of %zu:%s%s, %.0f s in\n",
                                    static_cast<unsigned>(c.aircraft), route.waypoints.size(),
                                    names.c_str(),
                                    route.glide_kts
                                        ? (", gliding at " + std::to_string(std::lround(*route.glide_kts)) + " kt").c_str()
                                        : "",
                                    fleet->now_s());
                    } else {
                        std::printf("aircraft %u: a copilot's route refused: %s\n",
                                    static_cast<unsigned>(route.aircraft), refused.c_str());
                    }
                    std::fflush(stdout);
                    continue;
                }
                if (fleet != nullptr && c.aircraft != glideslope::net::no_aircraft &&
                    glideslope::net::read(
                        std::span<const std::uint8_t>(message.data(), message.size()), swap) &&
                    swap.aircraft == c.aircraft &&
                    (swap.to == glideslope::net::Controller::ai ||
                     swap.to == glideslope::net::Controller::person)) {
                    apply_input(c, *fleet);
                    if (fleet->hand(c.aircraft, swap.to == glideslope::net::Controller::ai) &&
                        swap.to == glideslope::net::Controller::person) {
                        counted_from_let_go(c);
                    }
                } else if (fleet != nullptr && c.aircraft != glideslope::net::no_aircraft &&
                           glideslope::net::read(
                               std::span<const std::uint8_t>(message.data(), message.size()),
                               swap) &&
                           swap.aircraft == c.aircraft &&
                           swap.to == glideslope::net::Controller::learnt_landing) {
                    // **The learnt landing**, for this client's own aircraft
                    // and no other: handed over at its gate, or refused,
                    // saying why here and to the client that asked
                    // (`LEARNT_LANDING_REFUSED`).
                    apply_input(c, *fleet);
                    const std::string refused = fleet->hand_to_learnt(c.aircraft);
                    if (!refused.empty()) {
                        const std::vector<std::uint8_t> refusal = glideslope::net::write(
                            glideslope::net::LearntLandingRefused{c.aircraft, refused});
                        const bool said = c.reliable.send(
                            std::span<const std::uint8_t>(refusal.data(), refusal.size()));
                        std::printf("aircraft %u not handed to the learnt landing: %s%s\n",
                                    static_cast<unsigned>(c.aircraft), refused.c_str(),
                                    said ? "" : " (and the refusal could not be queued)");
                        std::fflush(stdout);
                    }
                }
            }
            return;
        case glideslope::net::Inside::state:
            // A server's to send, and never a client's: ignored.
            return;
        case glideslope::net::Inside::leaving: {
            // **A client saying it is leaving is let go at once**, exactly as
            // the timeout would have: its aircraft as `--on-leave` says, its
            // slot back. It opened under this address's session, so it is
            // this session's own client that said it - a goodbye forged from
            // another address, or sealed under another session, opens under
            // nothing here and was dropped above. A copy of it arriving after
            // this finds no session and is refused like any stranger's.
            if (!glideslope::net::is_leaving(inside)) {
                return;
            }
            const double stayed_s = now_s - c.admitted_s;
            std::printf("let go %s after it said it was leaving, %.3f s after it was "
                        "admitted\n",
                        who.c_str(), stayed_s);
            std::fflush(stdout);
            happened.add(now_s, "let go " + who + " after it said it was leaving");
            (void)let_go(connections, it, slots, fleet, o);
            return;
        }
        }
        return;
    }
    case glideslope::net::Type::handshake_response:
    case glideslope::net::Type::refusal:
        // A server is not answered to and does not refuse a refusal.
        return;
    }
}

int run(const Options& o) {
    // **The window, if one was asked for**, before anything else: a server
    // told to draw a window that cannot is refused at once, with the reason,
    // rather than running without the thing it was asked to show.
    std::unique_ptr<glideslope::server::Window> window;
    if (o.window) {
        std::string why;
        window = glideslope::server::Window::open(why);
        if (!window) {
            std::fprintf(stderr,
                         "glideslope_server: --window needs a display, and could not "
                         "open a window: %s\n",
                         why.c_str());
            return 1;
        }
        if (o.window_dump) {
            window->keep_text();
        }
        if (!o.window_shot.empty()) {
            window->keep_frame();
        }
        if (!o.window_press.empty()) {
            window->press(o.window_press);
        }
    }
    std::optional<glideslope::platform::UdpSocket> socket =
        glideslope::platform::UdpSocket::bound(o.port);
    if (!socket) {
        std::fprintf(stderr, "glideslope_server: cannot listen on port %u\n",
                     static_cast<unsigned>(o.port));
        return 1;
    }

    // **The store**, if one was asked for. It is opened before the key,
    // because the key is the first thing kept in it.
    std::optional<glideslope::platform::Store> store;
    if (!o.store.empty()) {
        try {
            store.emplace(o.store);
        } catch (const glideslope::platform::StoreError& e) {
            std::fprintf(stderr, "glideslope_server: %s\n", e.what());
            return 2;
        }
    }

    // **The server's static key.** Given with `--key`, or read back from the
    // store, or minted. A client cannot begin an `IK` handshake without the
    // public half, and it is given the key out of band - written down, pasted
    // into a command line - so a server that minted a fresh one at every
    // start would lock out every client it had. That is what the store is
    // for: mint once, keep it, and the key survives the restart.
    //
    // `--key` wins over the store and is not written to it: a key given on
    // the command line is the operator's to manage, and quietly copying it
    // into a file they did not ask for is not this program's business.
    glideslope::net::KeyPair mine;
    const char* whence = "minted";
    if (!o.key_hex.empty()) {
        const auto secret = glideslope::net::secret_from_text(o.key_hex);
        if (!secret) {
            std::fprintf(stderr, "glideslope_server: --key is not a key\n");
            return 2;
        }
        mine.secret = *secret;
        mine.publik = glideslope::net::public_from_secret(mine.secret);
        whence = "given";
    } else if (store) {
        if (const auto kept = store->get(kept_key_name)) {
            const auto secret = glideslope::net::secret_from_text(*kept);
            if (!secret) {
                std::fprintf(stderr,
                             "glideslope_server: the key kept in %s is not a key\n",
                             o.store.string().c_str());
                return 2;
            }
            mine.secret = *secret;
            mine.publik = glideslope::net::public_from_secret(mine.secret);
            whence = "kept";
        } else {
            mine = glideslope::net::mint_key_pair();
            try {
                store->set(kept_key_name, glideslope::net::secret_for_keeping(mine.secret));
            } catch (const glideslope::platform::StoreError& e) {
                std::fprintf(stderr, "glideslope_server: %s\n", e.what());
                return 2;
            }
        }
    } else {
        mine = glideslope::net::mint_key_pair();
    }
    std::printf("server key is %s\n", whence);
    std::printf("server key %s\n", mine.publik.text().c_str());
    if (const auto said = glideslope::frontend::dem_source_said()) {
        std::printf("%s\n", said->c_str());
    }
    std::fflush(stdout);

    // The session the server keeps: its slots are what the dashboard shows
    // and what a `LOBBY` would carry.
    glideslope::net::Slots slots(static_cast<std::uint8_t>(o.players));
    std::map<std::string, Connection> connections;
    Taken taken;
    glideslope::net::Budget full_reads(glideslope::net::full_server_reads_per_second);
    std::set<std::string> dropped;
    bool dropped_once = false;
    glideslope::server::Happenings happened;
    bool anyone_joined = false;
    // What the window last drew, for --window-dump.
    glideslope::server::Dashboard last_drawn;

    // The aircraft it flies. Building this reaches the network for terrain,
    // so it is not built at all when there is nothing to fly.
    std::optional<Fleet> fleet;
    // **A station's weather, fetched before the fleet is built**, so that
    // its planners are told whether the runways are wet, as the METAR given
    // tells them (frontend::runway_wet). A station that cannot be had stops
    // the server here, saying why, rather than flying it in air its operator
    // did not ask for.
    // **A station around the aircraft whose report has no wind says what
    // stands in for it** (world::surface_wind_said): the forecast's 10 m
    // wind, or calm. The weather flown says it as it changes (say_weather).
    const auto said_wind = [](const glideslope::world::WeatherReport& r) {
        const std::string said = glideslope::world::surface_wind_said(r);
        if (!said.empty()) {
            std::printf("station %s: %s\n", r.surface.metar.station.c_str(), said.c_str());
        }
    };
    std::optional<glideslope::world::WeatherReport> station_weather;
    if (!o.nothing_to_fly && o.metar.empty() && !o.weather_station.empty()) {
        try {
            station_weather = glideslope::frontend::fit_to_send(glideslope::world::fetch_weather(
                o.weather_station, glideslope::world::utc_hour(std::chrono::system_clock::now()),
                glideslope::world::http_fetch()));
        } catch (const std::exception& e) {
            std::fprintf(stderr, "glideslope_server: the weather at %s could not be had: %s\n",
                         o.weather_station.c_str(), e.what());
            return 1;
        }
    }
    // **Built whatever `--ai` says**: a server with no AI aircraft still flies
    // its players.
    if (!o.nothing_to_fly) {
        // A --metar's station is --station, or the first aircraft's place -
        // which is not known until the fleet is: its planners are told the
        // runways are wet at --station, and only where one is given.
        glideslope::world::WeatherReport given;
        if (!o.metar.empty() && o.station) {
            given.surface.metar = glideslope::world::parse_metar(o.metar);
            given.surface.latitude_deg = (*o.station)[0];
            given.surface.longitude_deg = (*o.station)[1];
        }
        glideslope::world::WeatherReport* planned_in =
            station_weather                 ? &*station_weather
            : !o.metar.empty() && o.station ? &given
                                            : nullptr;
        // **And told the runways its runway-state groups lie on**: laid here,
        // before they plan, on the station's runways from the same file their
        // plans' runways come from (plan_by_model) - not waited for on a
        // thread, as the air's are, since the planners are asked before the
        // clock starts. Runways that cannot be had are said, and the planners
        // told none reported.
        if (planned_in != nullptr && !planned_in->surface.metar.runway_states.empty() &&
            std::any_of(o.planners.begin(), o.planners.end(),
                        [](const auto& p) { return !p.second.provider.empty(); })) {
            try {
                const std::vector<glideslope::world::RunwayEnd> all =
                    glideslope::world::world_runways(
                        glideslope::platform::cache_directory(),
                        glideslope::world::http_fetch());
                planned_in->contaminated = glideslope::world::contaminated_runways(
                    planned_in->surface.metar,
                    glideslope::world::runways_at(all,
                                                  planned_in->surface.metar.station));
                std::printf("planners told %zu runway%s reported contaminated\n",
                            planned_in->contaminated.size(),
                            planned_in->contaminated.size() == 1 ? "" : "s");
            } catch (const std::exception& e) {
                std::fprintf(stderr,
                             "glideslope_server: the runways cannot be had, and the "
                             "planners are "
                             "told of no runway reported contaminated: %s\n",
                             e.what());
            }
        }
        // **Under `--weather around`, each planner the station nearest its
        // airport** (frontend::wet_runways_around), found as it is planned:
        // the aircraft's stations are not looked for until the fleet is
        // built, and the planners are asked while it is. Stations that
        // cannot be had are said, and that planner told no runway wet.
        // **Asked once an airport**: planners at one airport share what its
        // stations said, or that they said nothing.
        PlannersWet planners_wet;
        if (o.weather_around) {
            auto asked = std::make_shared<
                std::map<std::string, std::optional<glideslope::world::WetRunways>>>();
            planners_wet = [asked](const glideslope::world::RunwayEnd& airport,
                                   const std::vector<glideslope::world::RunwayEnd>& all)
                -> std::optional<glideslope::world::WetRunways> {
                if (const auto had = asked->find(airport.airport); had != asked->end()) {
                    return had->second;
                }
                std::optional<glideslope::world::WetRunways> wet;
                try {
                    const glideslope::frontend::StationWet found =
                        glideslope::frontend::wet_runways_around(
                            airport.latitude_deg, airport.longitude_deg,
                            glideslope::world::http_fetch(), all);
                    if (found.station.empty()) {
                        std::fprintf(stderr,
                                     "glideslope_server: no station is reported around %s, and "
                                     "its planners are told no runway wet\n",
                                     airport.airport.c_str());
                    } else {
                        wet = found.wet;
                        const std::size_t contaminated = wet ? wet->contaminated.size() : 0;
                        std::printf("planners at %s told by %s, its nearest station: %s, and %zu "
                                    "runway%s reported contaminated\n",
                                    airport.airport.c_str(), found.station.c_str(),
                                    wet && wet->radius_m > 0.0 ? "the runways wet near it"
                                                               : "no runway wet by its weather",
                                    contaminated, contaminated == 1 ? "" : "s");
                        std::fflush(stdout);
                    }
                } catch (const std::exception& e) {
                    std::fprintf(stderr,
                                 "glideslope_server: the stations around %s cannot be had, and "
                                 "its planners are told no runway wet: %s\n",
                                 airport.airport.c_str(), e.what());
                }
                asked->emplace(airport.airport, wet);
                return wet;
            };
        } else {
            planners_wet = [wet = glideslope::frontend::wet_runways(planned_in)](
                               const glideslope::world::RunwayEnd&,
                               const std::vector<glideslope::world::RunwayEnd>&) { return wet; };
        }
        // `--data`, or data/ beside the program, as the usage says: given only
        // when said, the fleet looked for its data where the server was run.
        fleet.emplace(o.data.empty() ? glideslope::platform::data_directory() : o.data, o.fly, o.ai, o.plan, o.planners, o.task, o.ai_spacing_s,
                      planners_wet, o.hand_over_planner);
        fleet->fail_engines_at(o.fail_engine_at_s);
        fleet->move_taken_back(o.test_move_taken_back_s, o.test_move_taken_back_m);
        fleet->ai_flap_lever(o.test_ai_flap_lever_s, o.test_ai_flap_lever);
        fleet->ai_gear_cycles(o.test_ai_gear_cycles);
        fleet->wrecks_wait_for_joins(o.test_wreck_waits_for_joins);
        fleet->put_back_fails_for_a_test(o.test_put_back_fails);
        if (o.test_hold_lesson_places) {
            fleet->hold_lesson_places();
        }
        if (!o.ai_on_final.empty()) {
            const std::string refused = fleet->ai_on_final(o.ai_on_final);
            if (!refused.empty()) {
                std::fprintf(stderr, "glideslope_server: --ai-on-final %s: %s\n",
                             o.ai_on_final.c_str(), refused.c_str());
                return 2;
            }
        }
        if (!o.ai_route.empty()) {
            fleet->ai_route(o.ai_route);
        }
        if (!o.on_final.empty()) {
            const std::string refused = fleet->players_on_final(o.on_final, o.on_final_out_nm);
            if (!refused.empty()) {
                std::fprintf(stderr, "glideslope_server: --players-on-final %s: %s\n",
                             o.on_final.c_str(), refused.c_str());
                return 2;
            }
        }
    }

    // **What every client is told the session is** (REQUIREMENTS.md 6.3):
    // the ground it collides on, and the session itself - a number of its
    // own, drawn afresh at each start, and when it began.
    const glideslope::net::TerrainDataset dataset = glideslope::frontend::collision_dataset(
        o.data.empty() ? glideslope::platform::data_directory() : o.data);
    std::printf("collision ground: %s\n", glideslope::frontend::describe(dataset).c_str());
    glideslope::net::Session session_said;
    {
        std::random_device random;
        session_said.id = (static_cast<std::uint64_t>(random()) << 32) ^ random();
        session_said.name = "glideslope_server on port " + std::to_string(socket->port());
        session_said.began_unix_ms = static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::system_clock::now().time_since_epoch())
                .count());
    }

    // **The weather it flies**, and sends every client: a METAR given, or a
    // station's fetched, or none - still air. A station that cannot be had
    // stops the server here, saying why, rather than flying it in air its
    // operator did not ask for.
    const auto metar_report = [&o, &fleet](const std::string& metar) {
        glideslope::world::WeatherReport r;
        r.surface.metar = glideslope::world::parse_metar(metar);
        if (o.station) {
            r.surface.latitude_deg = (*o.station)[0];
            r.surface.longitude_deg = (*o.station)[1];
            r.surface.elevation_m = (*o.station)[2];
        } else if (const auto at = fleet->first_place()) {
            r.surface.latitude_deg = at->first;
            r.surface.longitude_deg = at->second;
            std::printf("no --station: the METAR's is at %.4f, %.4f\n", at->first, at->second);
        }
        r.air_seed = glideslope::world::air_seed_of(r.surface.metar);
        return glideslope::frontend::fit_to_send(std::move(r));
    };
    const auto say_weather = [](const glideslope::world::WeatherReport* r, double at_s) {
        std::fputs(glideslope::frontend::weather_logged(r, at_s).c_str(), stdout);
        std::fflush(stdout);
    };
    std::optional<glideslope::world::WeatherFetch> weather_fetch;
    double weather_fetched_at_s = 0.0;
    // **The stations around every aircraft** (`--weather around`), found
    // again as world::StationsAround says, and changed from when they came
    // (Fleet::stations_change).
    glideslope::world::StationsAround stations_around(glideslope::world::http_fetch(),
                                                      o.weather_refresh_s);
    const auto stations_due = [&]() {
        try {
            if (auto got = stations_around.found(fleet->now_s())) {
                for (const std::string& why : got->unanswered) {
                    std::printf("stations kept: %s\n", why.c_str());
                }
                std::vector<glideslope::world::WeatherReport> found = std::move(got->stations);
                for (glideslope::world::WeatherReport& r : found) {
                    r = glideslope::frontend::fit_to_send(std::move(r));
                }
                std::printf("stations at %.3f s: %zu found\n", fleet->now_s(), found.size());
                for (const glideslope::world::WeatherReport& r : found) {
                    std::printf("station %s at %.4f,%.4f: %s\n", r.surface.metar.station.c_str(),
                                r.surface.latitude_deg, r.surface.longitude_deg,
                                r.surface.metar.raw.c_str());
                    said_wind(r);
                }
                std::fflush(stdout);
                fleet->stations_change(std::move(found));
            }
        } catch (const std::exception& e) {
            std::fprintf(stderr, "glideslope_server: the stations are not updated: %s\n",
                         e.what());
        }
        stations_around.look(fleet->places(), fleet->now_s(),
                             [&] { return fleet->stations_flown(); });
    };
    bool metar_then_done = o.metar_then.empty();
    if (fleet) {
        if (!o.metar.empty()) {
            fleet->fly_in({metar_report(o.metar)}, o.weather_blend_s);
        } else if (station_weather) {
            fleet->fly_in({std::move(*station_weather)}, o.weather_blend_s);
        } else if (o.weather_around) {
            // **Found before the clock starts**, where the aircraft are, so
            // that they fly in it from the first step; a fetch that fails
            // stops the server, as a station's does.
            const std::vector<std::pair<double, double>> places = fleet->places();
            try {
                glideslope::world::StationsFound got = glideslope::world::fetch_stations_weather(
                    places, glideslope::world::utc_hour(std::chrono::system_clock::now()),
                    glideslope::world::http_fetch());
                for (const std::string& why : got.unanswered) {
                    std::printf("stations kept: %s\n", why.c_str());
                }
                std::vector<glideslope::world::WeatherReport> found = std::move(got.stations);
                for (glideslope::world::WeatherReport& r : found) {
                    r = glideslope::frontend::fit_to_send(std::move(r));
                    std::printf("station %s at %.4f,%.4f: %s\n", r.surface.metar.station.c_str(),
                                r.surface.latitude_deg, r.surface.longitude_deg,
                                r.surface.metar.raw.c_str());
                    said_wind(r);
                }
                std::printf("stations at 0.000 s: %zu found\n", found.size());
                fleet->fly_in(std::move(found), o.weather_blend_s);
            } catch (const std::exception& e) {
                std::fprintf(stderr,
                             "glideslope_server: the weather around the aircraft could not be "
                             "had: %s\n",
                             e.what());
                return 1;
            }
            stations_around.had(places, 0.0);
        }
        say_weather(fleet->weather(), 0.0);
    }
    // **The weather changes as it is due**: the test's METAR at its time, on
    // the session's clock, and a station's fetched again every
    // `--weather-refresh` - off this thread, so that the steps do not wait
    // on the network - and blended in from when it came.
    const auto weather_due = [&]() {
        if (!fleet) {
            return;
        }
        if (!metar_then_done && fleet->now_s() >= o.metar_then_s) {
            metar_then_done = true;
            fleet->weather_changes(metar_report(o.metar_then));
            if (!o.changed_file.empty()) {
                // **Unwritten, said and stopped**: a test's client waiting on
                // it would otherwise wait its five minutes and fail for
                // another reason.
                std::ofstream changed(o.changed_file);
                changed << "changed\n";
                changed.flush();
                if (!changed) {
                    std::fprintf(stderr, "glideslope_server: cannot write --changed-file %s\n",
                                 o.changed_file.c_str());
                    std::exit(1);
                }
            }
            say_weather(fleet->weather(), fleet->now_s());
        }
        if (o.weather_around) {
            stations_due();
            return;
        }
        if (o.weather_station.empty()) {
            return;
        }
        if (weather_fetch && weather_fetch->done()) {
            try {
                fleet->weather_changes(glideslope::frontend::fit_to_send(weather_fetch->get()));
                say_weather(fleet->weather(), fleet->now_s());
            } catch (const std::exception& e) {
                std::fprintf(stderr, "glideslope_server: the weather is not updated: %s\n",
                             e.what());
            }
            weather_fetch.reset();
            weather_fetched_at_s = fleet->now_s();
        }
        if (!weather_fetch && fleet->now_s() - weather_fetched_at_s >= o.weather_refresh_s) {
            weather_fetch.emplace(o.weather_station,
                                  glideslope::world::utc_hour(std::chrono::system_clock::now()),
                                  glideslope::world::http_fetch());
        }
    };

    std::printf("listening on port %u\n", static_cast<unsigned>(socket->port()));
    std::fflush(stdout);
    // **Flying from here**: the terrain is built and the clock starts. A test
    // that must join a session already under way waits on this, not on a
    // number of seconds from launch - a debug server on a slow runner took
    // all five of them to get this far.
    if (!o.ready_file.empty()) {
        std::ofstream(o.ready_file) << "flying\n";
    }

    const auto began = std::chrono::steady_clock::now();
    // `--test-converting-file`: the steps a player's law has been converting
    // her, and whether the file is written.
    std::int64_t converting_steps = 0;
    bool converting_said = o.converting_file.empty();
    // `--test-stopped-once`, until it has been.
    bool test_stopped = o.test_stopped_at_s < 0.0;
    // `--test-held-up`: when next, and how many times so far.
    double held_up_next_s = o.test_held_up_every_s;
    int held_up_times = 0;
    // `--test-slip`: when next, how many times so far, and the steps to let
    // slip once they have come due.
    double slip_next_s = o.test_slip_every_s;
    int slip_times = 0;
    std::int64_t slip_due = 0;
    std::int64_t slip_let = 0;
    auto last = began;
    glideslope::sim::FixedStep clock;
    // Steps the clock says are due and the fleet has not yet taken - caught
    // up, or let slip where the server cannot (net::CatchingUp) - and the
    // steps it has; see most_steps_between_looks.
    glideslope::net::CatchingUp owed;
    std::int64_t stepped = 0;
    // Whether the fleet has taken its first steps, its start (below).
    bool flown_first = false;
    // The steps the pass before took, for how fast the server flies flat out.
    std::int64_t steps_last_pass = 0;
    // The twenty-fifth of a simulated second the last update was for.
    std::int64_t said_where_for = -1;
    std::uint64_t datagrams = 0;
    std::uint64_t bytes = 0;
    double drawn_at_s = -1.0;
    // A datagram is at most this; anything larger is not one of ours.
    std::vector<std::uint8_t> into(glideslope::platform::largest_datagram);
    // **Simulated time, as fast as it goes** (`--steps`): nobody joins, and
    // the steps are taken as the owed steps below are.
    for (; o.steps == 0;) {
        // **Everything waiting is read on every pass**, up to a stated most.
        // One datagram a pass was 27 a second from a server behind real time
        // - four steps a pass - against four clients sending 120: the rest
        // waited in the socket or were dropped by the kernel, and a client
        // still joining went unheard long enough to be let go (CI,
        // 2026-09-26). The most keeps a flood from holding the steps up.
        constexpr std::size_t most_datagrams_a_pass = 512;
        std::size_t got = 0;
        auto now = std::chrono::steady_clock::now();
        double up_s = std::chrono::duration<double>(now - began).count();
        if (!test_stopped && fleet && fleet->now_s() >= o.test_stopped_at_s) {
            test_stopped = true;
            std::this_thread::sleep_for(
                std::chrono::duration<double, std::milli>(o.test_stopped_ms));
            now = std::chrono::steady_clock::now();
            up_s = std::chrono::duration<double>(now - began).count();
        }
        if (o.test_held_up_every_s > 0.0 && fleet &&
            fleet->now_s() >= held_up_next_s) {
            held_up_next_s = fleet->now_s() + o.test_held_up_every_s;
            // A quarter, a half, three quarters, all - and round again.
            const double held_ms =
                o.test_held_up_ms * static_cast<double>(held_up_times % 4 + 1) / 4.0;
            std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(held_ms));
            ++held_up_times;
            // Said, so that a test counts the hold-ups it built rather than
            // believing them; on the error stream, as `--test-say-slipped`.
            std::fprintf(stderr, "held up %.0f ms at %.2f s, %d times in all\n", held_ms,
                         fleet->now_s(), held_up_times);
            now = std::chrono::steady_clock::now();
            up_s = std::chrono::duration<double>(now - began).count();
        }
        const auto past_its_join = [&](const Connection& each) {
            return each.last_input_applied > 0 && up_s - each.admitted_s >= 10.0;
        };
        const bool slip_held_for_a_join =
            o.test_slip_past_joins &&
            (std::none_of(connections.begin(), connections.end(),
                          [&](const auto& each) {
                              return each.second.joined_on_key && past_its_join(each.second);
                          }) ||
             std::any_of(connections.begin(), connections.end(), [&](const auto& each) {
                 return (each.second.aircraft != glideslope::net::no_aircraft &&
                         !past_its_join(each.second)) ||
                        up_s - each.second.last_heard_s > 0.5;
             }));
        if (o.test_slip_every_s > 0.0 && fleet && fleet->now_s() >= slip_next_s &&
            !slip_held_for_a_join) {
            slip_next_s = fleet->now_s() + o.test_slip_every_s;
            slip_due = std::max<std::int64_t>(1, o.test_slip_steps * (slip_times % 4 + 1) / 4);
            std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(
                1000.0 * static_cast<double>(slip_due) /
                static_cast<double>(glideslope::sim::steps_per_second)));
            ++slip_times;
            std::fprintf(stderr, "held up to slip %lld steps at %.2f s, %d times in all\n",
                         static_cast<long long>(slip_due), fleet->now_s(), slip_times);
            now = std::chrono::steady_clock::now();
            up_s = std::chrono::duration<double>(now - began).count();
        }
        for (std::size_t read = 0; read < most_datagrams_a_pass; ++read) {
            glideslope::platform::Address from;
            const std::size_t one = socket->receive(into, from);
            if (one == 0) {
                break;
            }
            got += one;
            ++datagrams;
            bytes += one;
            now = std::chrono::steady_clock::now();
            up_s = std::chrono::duration<double>(now - began).count();
            take(*socket, mine, slots, connections, taken, full_reads, dropped, fleet ? &*fleet : nullptr,
                 from,
                 std::span<const std::uint8_t>(into.data(), one), up_s, o, happened);
        }
        // `--test-slip-at-join`: **a slip held as she joins**, when she
        // first asks for her own aircraft's levers (`WATCH`) and before this
        // pass steps or sends a word with them. A client beginning on her
        // levers begins on no word before that one, and it asks from its
        // session, its clock already running - so the slip is between her
        // clock's start and her beginning, however soon she begins. Held at
        // the handshake that gave her the aircraft, it was before her
        // clock began, and 0 steps were caught up (2026-12-16). The slips on
        // the session's clock run on as they were.
        //
        // **The time giving her the aircraft took is not let slip by this**:
        // it was (2026-12-16), because her client's catch-up counted from
        // its stay, begun after the giving, and the giving's steps outweighed
        // the slip. Her client counts from its asking for her levers now,
        // after the giving, however the server took it (docs/status/
        // 2026-12-17-a-joins-steps-owed-count-from-her-levers-asked.md).
        //
        // **Held after this pass has stamped her asking** (net::AskingRead),
        // and let slip before it sends a word (below): so the slip falls
        // between where the server read her asking and every word that says
        // her levers, which say it as let slip since. Held before the stamp,
        // as it was until 2026-12-18, the hold was counted as owed at her
        // asking and the slip before it, and a client that began on the word
        // saying her levers was a hold behind (docs/status/
        // 2026-12-18-a-joins-steps-owed-counted-beside-a-loaded-server.md).
        bool join_slips = false;
        if (fleet) {
            for (auto& connection : connections) {
                join_slips = join_slips || connection.second.slip_now;
                connection.second.slip_now = false;
            }
        }

        // **The server knocks on every connection once a second**, and the
        // answer is the round trip the dashboard draws. It is a keepalive
        // too: a client that answers is a client the timeout sweep below
        // will not let go, which is why the knock is the server's job and
        // not the client's - the server is the one deciding who has gone.
        for (auto& [address, c] : connections) {
            // **Nothing to a session that has sealed nothing** but its
            // handshake answer: an answer to a replayed initiation is all a
            // replayer can make the server send to an address of its choice.
            if (!c.proven || up_s - c.pinged_at_s < ping_every_s) {
                continue;
            }
            c.pinged_at_s = up_s;
            ++c.token;
            c.token_sent_at_s = up_s;
            const std::vector<std::uint8_t> out =
                glideslope::net::knock(glideslope::net::Inside::ping, c.token);
            const auto to = glideslope::platform::address_of(address);
            if (to) {
                send_sealed(*socket, *to, c,
                            std::span<const std::uint8_t>(out.data(), out.size()));
            }
        }

        // **A test's operator** (`--drop-once-flown`): the first player whose
        // input has been flown is dropped, once.
        if (o.drop_once_flown && !dropped_once) {
            for (auto it = connections.begin(); it != connections.end(); ++it) {
                if (it->second.last_input_applied > 0) {
                    dropped_once = true;
                    drop(*socket, connections, it, slots, fleet ? &*fleet : nullptr, o,
                         dropped, happened, up_s);
                    break;
                }
            }
        }

        // **A test's measured hand-over** (`--steps-after-hand-over`): the
        // run ends as many steps after a player's aircraft was first handed
        // to the AI as asked, whatever the machine's speed.
        if (o.steps_after_hand_over >= 0 && fleet &&
            fleet->handed_steps() >= o.steps_after_hand_over) {
            // How far behind it was, said before it is forgiven.
            std::printf("stopped after %lld steps of a player's aircraft with the AI, "
                        "%.1f s in, %lld owed and %lld let slip\n",
                        static_cast<long long>(fleet->handed_steps()), up_s,
                        static_cast<long long>(owed.owed()),
                        static_cast<long long>(owed.slipped()));
            std::fflush(stdout);
            // Not the steps a slow machine still owes, nor those it let slip:
            // they are past the count.
            owed.forgive();
            break;
        }

        // **A test's restart** (`--stop-once-flown`): once a player's input
        // has been flown, the server stops where it is, saying nothing to
        // anybody, as one that falls over or is restarted under its players
        // does - once its clock is as far on as asked, so that one started
        // again is behind where it was.
        if (o.stop_once_flown_s >= 0.0 && fleet && fleet->now_s() >= o.stop_once_flown_s &&
            std::any_of(connections.begin(), connections.end(),
                        [](const auto& each) { return each.second.last_input_applied > 0; })) {
            std::printf("stopped once a player was flown, telling nobody, %.1f s in, at %.1f s "
                        "on its clock\n",
                        up_s, fleet->now_s());
            std::fflush(stdout);
            break;
        }

        // **A client that has gone quiet is let go**, which is what
        // `--timeout` is for. Its slot goes back to the session.
        for (auto it = connections.begin(); it != connections.end();) {
            if (up_s - it->second.last_heard_s > o.timeout_s) {
                std::printf("let go %s after %.1f s of silence\n", it->first.c_str(),
                            up_s - it->second.last_heard_s);
                std::fflush(stdout);
                happened.add(up_s, "let go " + it->first + " after " +
                                       std::to_string(static_cast<int>(
                                           up_s - it->second.last_heard_s)) +
                                       " s of silence");
                it = let_go(connections, it, slots, fleet ? &*fleet : nullptr, o);
            } else {
                ++it;
            }
        }

        // **The simulation steps at a fixed rate**: every step that has
        // become due is taken, and the aircraft are stepped together so that
        // they share one clock.
        if (fleet) {
            // At a set fraction of real time, for a test (`--test-pace`) -
            // until a lesson is handed over to its person, who flies it
            // herself, her client predicting her at real time.
            const double pace = fleet->handed_a_lesson_over() ? 1.0 : o.test_pace;
            const auto gap = std::chrono::duration_cast<std::chrono::nanoseconds>(
                (now - last) * pace);
            std::int64_t slipped = owed.came_due(
                clock.advance(gap), std::chrono::duration<double>(gap).count(), steps_last_pass,
                static_cast<double>(glideslope::sim::steps_per_second));
            // `--test-slip`: the steps it was held up for, let slip.
            if (slip_due > 0) {
                const std::int64_t let = owed.let_slip(slip_due);
                slipped += let;
                slip_due -= let;
                slip_let += let;
                // Said apart from what a slow machine lets slip, so that a
                // test counts the steps its holds let go and no others.
                std::fprintf(stderr, "let %lld held-up steps slip at %.4f s, %lld in all\n",
                             static_cast<long long>(let), fleet->now_s(),
                             static_cast<long long>(slip_let));
            }
            for (auto& connection : connections) {
                connection.second.let_slip(slipped);
            }
            if (slipped > 0 && o.test_say_slipped) {
                // On the error stream: a test runs the server in a pipeline,
                // whose output goes to the next program and is not read.
                std::fprintf(stderr, "let %lld step%s slip at %.4f s, %lld in all\n",
                             static_cast<long long>(slipped), slipped == 1 ? "" : "s",
                             fleet->now_s(), static_cast<long long>(owed.slipped()));
            }
            std::int64_t n = std::min(owed.owed(), most_steps_between_looks);
            // The inputs read in this pass are due at the step due now, the
            // older of them as far before it as their client sent them.
            for (auto& connection : connections) {
                connection.second.inputs_heard.stamp(stepped, owed.owed());
                // An asking read in this pass is due where an input read
                // with it is.
                connection.second.asking_read.stamp(stepped + owed.owed(), owed.slipped());
            }
            // `--test-slip-at-join`'s hold (above), its time owed and let slip.
            if (join_slips) {
                const std::int64_t steps =
                    std::max<std::int64_t>(1, o.test_slip_steps * (slip_times % 4 + 1) / 4);
                const auto held_from = std::chrono::steady_clock::now();
                std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(
                    1000.0 * static_cast<double>(steps) /
                    static_cast<double>(glideslope::sim::steps_per_second)));
                ++slip_times;
                std::fprintf(stderr,
                             "held up to slip %lld steps at a player's join at %.2f s, %d "
                             "times in all\n",
                             static_cast<long long>(steps), fleet->now_s(), slip_times);
                now = std::chrono::steady_clock::now();
                up_s = std::chrono::duration<double>(now - began).count();
                const auto held = std::chrono::duration_cast<std::chrono::nanoseconds>(
                    (now - held_from) * pace);
                std::int64_t let = owed.came_due(
                    clock.advance(held), std::chrono::duration<double>(held).count(), 0,
                    static_cast<double>(glideslope::sim::steps_per_second));
                const std::int64_t held_let = owed.let_slip(steps);
                let += held_let;
                slip_let += held_let;
                for (auto& connection : connections) {
                    connection.second.let_slip(let);
                }
                std::fprintf(stderr, "let %lld held-up steps slip at %.4f s, %lld in all\n",
                             static_cast<long long>(held_let), fleet->now_s(),
                             static_cast<long long>(slip_let));
                if (let > 0 && o.test_say_slipped) {
                    std::fprintf(stderr, "let %lld step%s slip at %.4f s, %lld in all\n",
                                 static_cast<long long>(let), let == 1 ? "" : "s",
                                 fleet->now_s(), static_cast<long long>(owed.slipped()));
                }
                n = std::min(owed.owed(), most_steps_between_looks);
            }
            for (std::int64_t i = 0; i < n; ++i) {
                // **Counted in steps the AI has a player's aircraft**, not
                // by the clock: a slow machine hands over later in its run,
                // and a run of fixed length then measured fewer of them.
                if (o.steps_after_hand_over >= 0 &&
                    fleet->handed_steps() >= o.steps_after_hand_over) {
                    n = i;
                    break;
                }
                for (auto& connection : connections) {
                    apply_due(connection.second, *fleet, stepped + i, o.test_say_controls);
                }
                weather_due();
                fleet->lay_runways_when_had();
                for (const std::string& line : fleet->step()) {
                    std::printf("%s\n", line.c_str());
                    std::fflush(stdout);
                    happened.add(up_s, line);
                }
                if (!converting_said) {
                    const bool converting = std::any_of(
                        connections.begin(), connections.end(), [&](const auto& connection) {
                            const auto law = fleet->law_of(connection.second.aircraft);
                            return law && law->law.stage ==
                                              glideslope::sim::Transition::Stage::converting;
                        });
                    converting_steps = converting ? converting_steps + 1 : 0;
                    if (converting && static_cast<double>(converting_steps) >=
                                          o.converting_for_s *
                                              glideslope::sim::steps_per_second) {
                        converting_said = true;
                        std::ofstream(o.converting_file) << "converting\n";
                    }
                }
                // **Her turn on final**: the longest waiting first, one a
                // step, so that the next is judged with her in the sky.
                {
                    Connection* next = nullptr;
                    for (auto& [address, c] : connections) {
                        if (c.waits_on_final &&
                            (next == nullptr || c.admitted_s < next->admitted_s)) {
                            next = &c;
                        }
                    }
                    const auto wait = next != nullptr
                                          ? fleet->final_wait(next->waits_on_final->asked)
                                          : Fleet::FinalWait{};
                    if (next != nullptr && wait.why.empty()) {
                        const Connection::WaitsOnFinal w = *next->waits_on_final;
                        const glideslope::net::PublicKey who = next->who;
                        const std::uint8_t given =
                            fleet->give(w.slot, w.asked, w.unreadable, wait.final_to);
                        // Every session of her key: one begun again while she
                        // waited is hers too.
                        const std::string not_on_final = fleet->take_not_on_final();
                        for (auto& [address, c] : connections) {
                            if (c.who == who && c.waits_on_final) {
                                c.waits_on_final.reset();
                                c.aircraft = given;
                                c.told_later = not_on_final;
                            }
                        }
                        std::printf("slot %d's turn on final: aircraft %u, %.1f s on the "
                                    "session's clock: %s\n",
                                    static_cast<int>(w.slot), static_cast<unsigned>(given),
                                    static_cast<double>(stepped + i) /
                                        static_cast<double>(glideslope::sim::steps_per_second),
                                    wait.let_by.c_str());
                        std::fflush(stdout);
                    }
                    // **Told why she waits**, once each session is proven,
                    // and again when the aircraft she waits on changes: a
                    // TRAFFIC_INSTRUCTION to `no_aircraft`, hers having none.
                    for (auto& [address, c] : connections) {
                        if (!c.proven || !c.waits_on_final) {
                            continue;
                        }
                        const auto waiting = fleet->final_wait(c.waits_on_final->asked);
                        if (!c.waits_on_final->told ||
                            waiting.ahead != c.waits_on_final->told_ahead ||
                            waiting.no_runway != c.waits_on_final->told_no_runway) {
                            c.waits_on_final->told = true;
                            c.waits_on_final->told_ahead = waiting.ahead;
                            c.waits_on_final->told_no_runway = waiting.no_runway;
                            const auto& why = waiting.why;
                            const std::vector<std::uint8_t> told = glideslope::net::write(
                                glideslope::net::TrafficInstruction{
                                    glideslope::net::no_aircraft,
                                    why.empty() ? std::string("your turn on final is next")
                                                : why});
                            (void)c.reliable.send(
                                std::span<const std::uint8_t>(told.data(), told.size()));
                        }
                    }
                }
                // **Why she was not put on final**, to her session once it is
                // proven - kept on the session, so that one let go before it
                // was takes it with it, and another given the same number
                // later is never told it.
                for (auto& [address, c] : connections) {
                    if (!c.proven || c.told_later.empty()) {
                        continue;
                    }
                    const std::vector<std::uint8_t> told = glideslope::net::write(
                        glideslope::net::TrafficInstruction{c.aircraft, c.told_later});
                    (void)c.reliable.send(std::span<const std::uint8_t>(told.data(), told.size()));
                    c.told_later.clear();
                }
                // **Her lesson, told to her client**, and to no other.
                const std::vector<glideslope::net::LessonTold> lesson_news =
                    fleet->take_lesson_news();
                const std::vector<Introduction> lesson_who =
                    lesson_news.empty() ? std::vector<Introduction>{} : fleet->who();
                for (const glideslope::net::LessonTold& told : lesson_news) {
                    // What is sent, as sent: a test holds each to what
                    // TRANSPORT.md lets a reader take.
                    std::printf("aircraft %u's client told of %s: part %u, stage %u, stages %u, "
                                "%zu lines\n",
                                static_cast<unsigned>(told.aircraft), told.lesson.c_str(),
                                static_cast<unsigned>(told.part),
                                static_cast<unsigned>(told.stage),
                                static_cast<unsigned>(told.stages), told.lines.size());
                    std::fflush(stdout);
                    for (auto& [address, c] : connections) {
                        if (!c.proven || c.aircraft != told.aircraft) {
                            continue;
                        }
                        // Her loading first, where it is new: the hand-over
                        // puts her back loaded again.
                        introduce(c, lesson_who);
                        const std::vector<std::uint8_t> body = glideslope::net::write(told);
                        if (!c.reliable.send(std::span<const std::uint8_t>(body.data(), body.size()))) {
                            std::printf("aircraft %u's lesson could not be told\n",
                                        static_cast<unsigned>(told.aircraft));
                            std::fflush(stdout);
                        }
                    }
                }
                // **Told to the person it is for**, and to no other client.
                for (const auto& [number, what] : fleet->take_instructions()) {
                    for (auto& [address, c] : connections) {
                        if (!c.proven || c.aircraft != number) {
                            continue;
                        }
                        const std::vector<std::uint8_t> told = glideslope::net::write(
                            glideslope::net::TrafficInstruction{number, what});
                        if (!c.reliable.send(std::span<const std::uint8_t>(told.data(), told.size()))) {
                            std::printf("aircraft %u's instruction could not be queued\n",
                                        static_cast<unsigned>(number));
                            std::fflush(stdout);
                        }
                    }
                }
                if (o.test_step_ms > 0.0) {
                    take_at_least(o.test_step_ms);
                }
                for (auto& connection : connections) {
                    ++connection.second.steps_into_input;
                    ++connection.second.steps_since_let_go;
                }
            }
            owed.took(n);
            steps_last_pass = n;
            stepped += n;
            for (auto& connection : connections) {
                // Due by the next step: flown from it.
                apply_due(connection.second, *fleet, stepped, o.test_say_controls);
            }
        }
        // **Its start is not owed**: the first steps a fleet takes make what
        // it flies, 1.7 to 2.2 s of a debug server's on a loaded machine, and
        // counted from the pass's beginning the server then caught that up at
        // 1.4 times real time, while a client joining learnt its clocks'
        // difference from samples that rose 60 steps and fell (docs/status,
        // 2026-10-24). So the clock runs on from the end of that pass.
        if (fleet && stepped > 0 && !flown_first) {
            flown_first = true;
            if (o.test_slow_start_ms > 0.0) {
                std::this_thread::sleep_for(
                    std::chrono::duration<double, std::milli>(o.test_slow_start_ms));
            }
            last = std::chrono::steady_clock::now();
        } else {
            last = now;
        }

        // **Where everybody is, 25 times a simulated second, to everybody
        // connected.** Sent once and never repeated: a state update is worth
        // nothing once a newer one exists, so repeating a lost one would
        // deliver a stale position late.
        const std::int64_t twenty_fifth =
            stepped * states_per_second / glideslope::sim::steps_per_second;
        if (fleet && twenty_fifth > said_where_for) {
            said_where_for = twenty_fifth;
            if (o.test_say_owed) {
                // And its clock's lead: steps flown less its wall clock's
                // steps since it began, which moves only as it flies faster
                // or slower than real time - catching up, letting slip.
                const double wall_s =
                    std::chrono::duration<double>(std::chrono::steady_clock::now() - began)
                        .count();
                std::fprintf(stderr, "a word for %.3f s sent with %lld steps owed, %lld let slip "
                                     "in all, its clock %lld steps on from the wall's\n",
                             static_cast<double>(stepped) /
                                 static_cast<double>(glideslope::sim::steps_per_second),
                             static_cast<long long>(owed.owed()),
                             static_cast<long long>(owed.slipped()),
                             static_cast<long long>(stepped) -
                                 std::llround(wall_s * static_cast<double>(
                                                           glideslope::sim::steps_per_second)));
            }
            glideslope::net::StatePacket packet =
                state_of(*fleet, static_cast<double>(stepped) /
                                     static_cast<double>(glideslope::sim::steps_per_second));
            const std::vector<Introduction> who = fleet->who();
            const std::vector<glideslope::net::ControllerSwap> swaps = fleet->announced();
            const std::vector<std::uint8_t> lobby = glideslope::net::write(slots.lobby());
            for (auto& [address, c] : connections) {
                // Nothing to an unproven session (the pings above).
                if (!c.proven) {
                    continue;
                }
                const auto send = [&c](const std::vector<std::uint8_t>& body) {
                    (void)c.reliable.send(std::span<const std::uint8_t>(body.data(), body.size()));
                };
                // **What the session is, first** (REQUIREMENTS.md 6.3): the
                // ground it collides on - which a client on other ground
                // refuses, before anything is built on it - and the session.
                if (!c.told_session) {
                    c.told_session = true;
                    send(glideslope::net::write(dataset));
                    glideslope::net::Session session = session_said;
                    session.simulation_time_s = fleet->now_s();
                    send(glideslope::net::write(session));
                }
                // **The lobby**, whole, whenever it is not what was last sent.
                if (c.lobby_told != lobby) {
                    c.lobby_told = lobby;
                    send(lobby);
                }
                // **The weather it flies**, on joining and at every change,
                // with the forecast above it after it where there is one.
                // Slot by slot (world::StationSlots), in order.
                // **Joining, all of it at once**: mid-change, the stations
                // the change blends from first, so that it flies the blend
                // the server flies and not the new stations whole. More
                // than the reliable layer puts on the wire at once - 32
                // stations each blending from a few reports - is held back
                // there and goes out as the first are acknowledged
                // (net::most_in_flight), not refused.
                if (c.weathers_told.empty() && fleet->weather_slots() > 0) {
                    const std::vector<std::vector<std::uint8_t>> bodies =
                        fleet->weather_said_on_joining();
                    std::size_t refused = 0;
                    for (const std::vector<std::uint8_t>& body : bodies) {
                        refused += c.reliable.send(std::span<const std::uint8_t>(
                                       body.data(), body.size()))
                                       ? 0U
                                       : 1U;
                    }
                    // **Never silently short**: a client told part of the
                    // weather flies other air, so a refusal - past
                    // net::most_waiting - is said.
                    if (refused > 0) {
                        std::fprintf(stderr,
                                     "glideslope_server: %zu of the weather's %zu messages to a "
                                     "client joining could not be queued (%zu already waiting)\n",
                                     refused, bodies.size(), c.reliable.in_flight());
                    }
                    for (std::size_t i = 0; i < fleet->weather_slots(); ++i) {
                        c.weathers_told.push_back(fleet->weathers(i));
                    }
                }
                c.weathers_told.resize(fleet->weather_slots(), -1);
                c.runway_conditions_told.resize(fleet->weather_slots(), -1);
                for (std::size_t i = 0; i < fleet->weather_slots(); ++i) {
                    const auto slot = static_cast<std::uint8_t>(i);
                    if (c.weathers_told[i] != fleet->weathers(i)) {
                        // **Joining mid-blend, first what it blends from**:
                        // told the newest alone, a client flew it whole until
                        // the blend ended, and its air was not the server's.
                        // All of it, oldest first, as on joining
                        // (frontend::weather_said_on_joining).
                        const std::vector<const glideslope::world::ReportedWeather*> chain =
                            c.weathers_told[i] < 0
                                ? fleet->weather_blending_chain(i)
                                : std::vector<const glideslope::world::ReportedWeather*>{};
                        for (const glideslope::world::ReportedWeather* from : chain) {
                            const glideslope::frontend::WeatherSaid said_from =
                                glideslope::frontend::weather_said(
                                    &from->report(), from->changed_at_s(),
                                    fleet->weather_blend_s(), slot,
                                    fleet->stations_changed_at_s());
                            send(glideslope::net::write(said_from.weather));
                            if (said_from.aloft) {
                                send(glideslope::net::write(*said_from.aloft));
                            }
                        }
                        c.weathers_told[i] = fleet->weathers(i);
                        const glideslope::frontend::WeatherSaid said_air =
                            glideslope::frontend::weather_said(
                                fleet->weather(i), fleet->weather_changed_at_s(i),
                                fleet->weather_blend_s(), slot, fleet->stations_changed_at_s());
                        send(glideslope::net::write(said_air.weather));
                        if (said_air.aloft) {
                            send(glideslope::net::write(*said_air.aloft));
                        }
                    }
                    // **The runways its air lays a condition on**, after
                    // every weather and again when they are laid: a client
                    // has no runways of its own to lay a state on, and did
                    // not hear rain that stopped before it joined.
                    if (c.runway_conditions_told[i] != fleet->runway_conditions(i)) {
                        c.runway_conditions_told[i] = fleet->runway_conditions(i);
                        if (const auto said = fleet->runway_conditions_said(i)) {
                            send(glideslope::net::write(*said));
                        }
                    }
                }
                introduce(c, who);
                // **Every swap, to everybody**: whose aircraft, to whom, and
                // when on the simulation's clock.
                for (const glideslope::net::ControllerSwap& swap : swaps) {
                    const std::vector<std::uint8_t> body = glideslope::net::write(swap);
                    (void)c.reliable.send(std::span<const std::uint8_t>(body.data(), body.size()));
                }
                packet.your_aircraft = c.aircraft;
                packet.last_input_applied = c.last_input_applied;
                // **What it owes as it sends this, and her round trip** (since
                // protocol 42): the steps it flies after this word before an
                // input read now, and the trip there and back as its pings
                // last measured it - what a client joining without asking for
                // her levers, begun on this word, counts as hers to fly.
                packet.steps_owed = glideslope::net::steps_owed_said(owed.owed());
                packet.round_trip_steps = glideslope::net::round_trip_said(
                    c.ping_s, static_cast<double>(glideslope::sim::steps_per_second));
                // Its own aircraft's motion, which only its own packet carries.
                packet.yours = c.aircraft != glideslope::net::no_aircraft
                                   ? fleet->motion_of(c.aircraft)
                                   : std::nullopt;
                // And how far into its newest input the server had flown it.
                if (packet.yours) {
                    packet.yours->steps_into_input = static_cast<std::uint16_t>(
                        std::min<std::int64_t>(c.steps_into_input, 65535));
                    packet.yours->slipped_into_input = static_cast<std::uint16_t>(
                        std::min<std::int64_t>(c.slipped_into_input, 65535));
                }
                // **Given her while a law flies her** - joining, joining again
                // on its key, taking her over or taking her back - her law's
                // whole state at this step, self-contained, before this
                // update (`LAW_STATE`): a client begins its prediction from
                // it, and not before. Begun on a model just loaded, the
                // fan's doors shut, a prediction's own law was made
                // wing-borne whatever the server's was, and level where the
                // server's held her pilot's bank (PROJECT_STATUS.md,
                // 2026-10-22). Said once each time she is given.
                const auto own = std::find_if(
                    packet.aircraft.begin(), packet.aircraft.end(),
                    [&](const glideslope::net::AircraftState& a) { return a.index == c.aircraft; });
                const bool flying_hers = own != packet.aircraft.end() &&
                                         own->controller == glideslope::net::Controller::person;
                if (!flying_hers) {
                    c.flying_as_given = glideslope::net::no_aircraft;
                } else if (c.flying_as_given != c.aircraft && packet.yours) {
                    // **Given when this update carries her motion**: one
                    // without it - the client could not begin on it either -
                    // leaves the law owed to the next, and not forgotten.
                    c.flying_as_given = c.aircraft;
                    // **And her engines and flight controls at this step**
                    // (`GIVEN_STATE`), in as many parts as they take: a
                    // client taking her over begins her prediction from
                    // them, not from the aircraft it left's - whose
                    // propeller, manifold and actuators put her right at
                    // the first word after by 24 mm (docs/status,
                    // 2026-12-05).
                    // **Or that there is none to say**, where hers cannot be
                    // written (a number not one, a count past its limit) or
                    // sent, said here: her client begins her without it,
                    // and says so, rather than waiting for ever.
                    // Her replay state not found is said too, as "none":
                    // her client waits on one or the other.
                    // **And her levers** (since protocol 29), what she is
                    // held on until her client's first input
                    // (`Fleet::take_over`): her client puts its stick and
                    // her prediction there without asking them by a
                    // `WATCH`, which may go unanswered.
                    const auto replay = fleet->replay_state_of(c.aircraft);
                    const auto levers = fleet->held_levers_of(c.aircraft);
                    // **And her brakes and selector held** (since protocol
                    // 36), which her levers do not say.
                    const auto held = fleet->held_of(c.aircraft);
                    {
                        std::optional<std::vector<std::vector<std::uint8_t>>> parts;
                        if (replay && levers && held) {
                            glideslope::net::GivenState given = glideslope::frontend::given_said(
                                *replay, c.aircraft, packet.simulation_time_s,
                                packet.last_input_applied, *packet.yours, *levers);
                            given.left_brake = held->left_brake;
                            given.right_brake = held->right_brake;
                            given.selector = held->stovl;
                            parts = glideslope::net::write_given_state(given);
                        }
                        bool sent = parts.has_value();
                        for (std::size_t p = 0; sent && p < parts->size(); ++p) {
                            sent = c.reliable.send(std::span<const std::uint8_t>(
                                (*parts)[p].data(), (*parts)[p].size()));
                        }
                        if (!sent) {
                            const std::vector<std::uint8_t> none =
                                glideslope::net::write_given_none(c.aircraft,
                                                                  packet.simulation_time_s);
                            const bool told = c.reliable.send(
                                std::span<const std::uint8_t>(none.data(), none.size()));
                            std::printf("aircraft %u's engines and flight controls could not "
                                        "be %s to its client at %.3f s; %s\n",
                                        static_cast<unsigned>(c.aircraft),
                                        !replay || !levers || !held ? "found"
                                        : parts ? "sent"
                                                : "written",
                                        packet.simulation_time_s,
                                        told ? "said there are none" : "nor that there are none");
                            std::fflush(stdout);
                        }
                    }
                    const auto law = fleet->law_of(c.aircraft);
                    if (law &&
                        packet.yours->stovl_height_asked_ft != glideslope::net::no_stovl_law) {
                        if (const auto body = glideslope::net::write_law_state(
                                glideslope::frontend::law_said(*law, c.aircraft,
                                                               packet.simulation_time_s,
                                                               packet.last_input_applied,
                                                               *packet.yours))) {
                            (void)c.reliable.send(
                                std::span<const std::uint8_t>(body->data(), body->size()));
                            std::printf("aircraft %u's STOVL law told to its client at %.3f s: "
                                        "stage %u, bank held %.3f degrees\n",
                                        static_cast<unsigned>(c.aircraft),
                                        packet.simulation_time_s,
                                        static_cast<unsigned>(law->law.stage),
                                        law->law.bank_held_deg);
                            // **And what she is held on until its first
                            // input**, which `GIVEN_STATE` told it: a test
                            // holds the client's flown levers to these.
                            // Her brakes and selector with them (since
                            // protocol 36), from `held`.
                            if (const auto told = fleet->held_levers_of(c.aircraft);
                                told && held) {
                                std::printf("aircraft %u held until its client's first input "
                                            "on %s %s\n",
                                            static_cast<unsigned>(c.aircraft),
                                            glideslope::frontend::levers_said(*told).c_str(),
                                            glideslope::frontend::brakes_and_selector_said(
                                                held->left_brake, held->right_brake,
                                                held->stovl)
                                                .c_str());
                            }
                            std::fflush(stdout);
                        }
                    }
                }
                // And the watched aircraft's controls, if it watches one.
                packet.watched = c.watching != glideslope::net::no_aircraft
                                     ? fleet->controls_of(c.watching)
                                     : std::nullopt;
                if (packet.watched) {
                    packet.watched->asking = c.watching_asked;
                    // **Where her asking was read, from this word** (since
                    // protocol 40): due there, less what has slipped since.
                    packet.watched->asked_due_on = c.asking_read.said(stepped, owed.slipped());
                    if (o.test_say_owed) {
                        std::fprintf(stderr,
                                     "a word for %.3f s says asking %u read %d steps on from "
                                     "it: due at %lld, %lld let slip since\n",
                                     static_cast<double>(stepped) /
                                         static_cast<double>(glideslope::sim::steps_per_second),
                                     static_cast<unsigned>(c.watching_asked),
                                     static_cast<int>(packet.watched->asked_due_on),
                                     static_cast<long long>(c.asking_read.due().value_or(-1)),
                                     static_cast<long long>(
                                         c.asking_read.slipped_since(owed.slipped())));
                    }
                }
                auto said = glideslope::net::write_state(packet);
                // **A watched lever that is not a number** is refused by the
                // writer; the update goes without the watched controls
                // rather than not at all, said once a second at most.
                if (!said && packet.watched) {
                    packet.watched.reset();
                    said = glideslope::net::write_state(packet);
                    if (said && up_s - c.unwritten_levers_said_s >= 1.0) {
                        c.unwritten_levers_said_s = up_s;
                        std::printf("aircraft %u's levers could not be written to a "
                                    "client watching her; its update sent without them\n",
                                    static_cast<unsigned>(c.watching));
                        std::fflush(stdout);
                    }
                }
                const auto to = glideslope::platform::address_of(address);
                // What must arrive goes first, so that an aircraft is
                // introduced before the update that first names it - on the
                // wire at least; the network may still reorder them, and a
                // client draws nothing it has not been told the model of.
                if (to) {
                    for (const std::vector<std::uint8_t>& datagram : c.reliable.to_send(up_s)) {
                        std::vector<std::uint8_t> body{
                            static_cast<std::uint8_t>(glideslope::net::Inside::reliable)};
                        body.insert(body.end(), datagram.begin(), datagram.end());
                        send_sealed(*socket, *to, c,
                                    std::span<const std::uint8_t>(body.data(), body.size()));
                    }
                }
                if (o.test_first_update_lost && !c.first_update_lost) {
                    c.first_update_lost = true;
                    std::printf("a session's first state update is lost, as asked\n");
                    std::fflush(stdout);
                } else if (said && to) {
                    send_sealed(*socket, *to, c,
                                std::span<const std::uint8_t>(said->data(),
                                                              said->size()));
                }
            }
        }

        // **The window is pumped every pass and drawn ten times a second**,
        // so a click is answered at once; closing it stops the server.
        if (window) {
            if (!window->pump()) {
                std::printf("the window was closed\n");
                break;
            }
            if (up_s - drawn_at_s >= window_every_s) {
                last_drawn = gather_dashboard(socket->port(), slots, connections,
                                              fleet ? &*fleet : nullptr, happened, up_s,
                                              datagrams, bytes);
                const auto to_drop = window->draw(last_drawn);
                drawn_at_s = up_s;
                if (to_drop) {
                    const auto it = connections.find(*to_drop);
                    if (it != connections.end()) {
                        drop(*socket, connections, it, slots, fleet ? &*fleet : nullptr, o,
                             dropped, happened, up_s);
                    }
                }
            }
        } else if (!o.headless && up_s - drawn_at_s >= dashboard_every_s) {
            print_dashboard(o,
                            gather_dashboard(socket->port(), slots, connections,
                                             fleet ? &*fleet : nullptr, happened, up_s,
                                             datagrams, bytes),
                            up_s);
            drawn_at_s = up_s;
        }
        if (o.seconds > 0.0 && up_s >= o.seconds) {
            break;
        }
        // **Everybody who came has gone**, for a test that waits on its
        // clients: a fixed length of time was the machine's speed's to decide,
        // and a slow runner stopped the server before its last client had
        // flown. Once somebody has joined and every connection has been let
        // go, the server stops.
        if (!connections.empty()) {
            anyone_joined = true;
        }
        // **And every aircraft given to the AI in the air is planned and
        // seen flying it** (hand_overs_settled), when a model plans them.
        if (o.until_empty && anyone_joined && connections.empty() &&
            (!fleet || fleet->hand_overs_settled())) {
            std::printf("everybody who joined has gone, %.1f s in\n", up_s);
            break;
        }
        if (got == 0 && owed.owed() == 0) {
            // Nothing to do: the socket does not block, so without this the
            // server would spin a core for no reason. Not while it owes
            // steps: it is catching up, and a sleep in every pass of four
            // steps was a sleep it caught up the slower for.
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    }

    // **What the window showed**, for a test: every line it drew and every
    // button, and the lines the terminal would have printed for the same
    // moment, which must be the same text.
    // **A last frame, of how things ended**, so that what the window last
    // showed is the end and not a frame from before something the operator
    // pressed on it - which on a slow machine was the whole of the drop. A
    // press drawn now does nothing: the server has stopped.
    if (window) {
        const double end_s = std::chrono::duration<double>(
                                 std::chrono::steady_clock::now() - began)
                                 .count();
        last_drawn = gather_dashboard(socket->port(), slots, connections,
                                      fleet ? &*fleet : nullptr, happened, end_s,
                                      datagrams, bytes);
        (void)window->draw(last_drawn);
    }
    if (window && o.window_dump) {
        for (const std::string& line : window->drawn()) {
            std::printf("window: %s\n", line.c_str());
        }
        // The terminal's lines for the very facts the window's last frame
        // was drawn from, so that nothing but the drawing can differ.
        for (const std::string& line : glideslope::server::dashboard_lines(last_drawn)) {
            std::printf("terminal: %s\n", line.c_str());
        }
    }
    if (window && !o.window_shot.empty()) {
        if (window->shot(o.window_shot)) {
            // Its size as drawn, which is the window's unless the screen is
            // smaller: a small screen - macOS on CI - shrinks it to fit.
            std::printf("wrote %s, %d by %d\n", o.window_shot.c_str(),
                        window->frame_width(), window->frame_height());
        } else {
            std::fprintf(stderr, "glideslope_server: could not write %s\n",
                         o.window_shot.c_str());
        }
    }

    // **The steps still owed are taken**, with nobody left to answer, so that
    // what it says it flew below is the time it was given, however far behind
    // a busy machine left it - those it let slip too, which were owed as
    // much as the rest once nobody's inputs were waiting on them.
    if (fleet) {
        std::int64_t behind = owed.owed() + owed.slipped();
        if (o.steps > 0) {
            behind = o.steps;
            std::printf("taking %lld steps as fast as they go\n", static_cast<long long>(behind));
        } else {
            std::printf("was %lld step%s behind at the end\n", static_cast<long long>(behind),
                        behind == 1 ? "" : "s");
        }
        for (; behind > 0; --behind) {
            for (const std::string& line : fleet->step()) {
                std::printf("%s\n", line.c_str());
            }
            ++stepped;
        }
    }

    // **What it flew, so that a run can be checked.** One line per aircraft:
    // where it is, how high, and the ground under it - which is the thing
    // that differs between two aircraft on opposite sides of the world.
    std::printf("ran %.3f s, %lld steps\n",
                std::chrono::duration<double>(std::chrono::steady_clock::now() - began)
                    .count(),
                static_cast<long long>(stepped));
    if (fleet) {
        for (const Fleet::Aircraft& a : fleet->flown()) {
            const glideslope::sim::AircraftState s = a.aircraft->state();
            const double agl = a.aircraft->property("position/h-agl-ft");
            // **The ground under it**, which is the thing that differs
            // between two aircraft on opposite sides of the world. Written
            // as a whole number of feet so that a test can compare it
            // without floating-point arithmetic.
            std::printf("flew %s at %.6f, %.6f  %.0f ft agl over ground %lld ft\n",
                        a.id.c_str(), s.latitude_deg, s.longitude_deg, agl,
                        static_cast<long long>(std::llround(s.altitude_ft - agl)));
            std::printf("  number %d, %s, banked as far as %.0f degrees\n",
                        static_cast<int>(a.index),
                        a.slot >= 0 ? "a player's"
                                    : (a.on_plan ? "an AI's" : "held on its course"),
                        a.most_roll_deg);
            if (const std::string went = Fleet::progress_of(a); !went.empty()) {
                std::printf("  %s\n", went.c_str());
            }
        }
        for (const Fleet::Aircraft& a : fleet->waiting()) {
            std::printf("flew %s: not yet, still waiting its turn to take off at %.0f s\n",
                        a.id.c_str(), a.departs_at_s);
        }
        std::printf("ran %d AI aircraft\n", fleet->ai());
        for (const std::string& line : fleet->apart_report()) {
            std::printf("%s\n", line.c_str());
        }
        std::fflush(stdout);
        std::printf("fetched %d terrain tile%s\n", fleet->tiles_fetched(),
                    fleet->tiles_fetched() == 1 ? "" : "s");
    }
    std::fflush(stdout);
    // **The air flown, to the last bit** (`--test-say-air`): the stations
    // every aircraft flew, at each point and moment asked - after the clients
    // have gone, so that it is what they were told.
    if (!o.say_air.empty()) {
        std::ofstream said(o.say_air);
        try {
            if (!fleet || !fleet->stations()) {
                said << "no air flown\n";
            } else {
                said << glideslope::frontend::air_at_points(
                    *fleet->stations(), glideslope::frontend::air_points(o.say_air_points));
            }
        } catch (const std::exception& e) {
            std::fprintf(stderr, "glideslope_server: --test-say-air: %s\n", e.what());
            return 1;
        }
        said.flush();
        if (!said) {
            std::fprintf(stderr, "glideslope_server: cannot write --test-say-air %s\n",
                         o.say_air.c_str());
            return 1;
        }
    }
    if (!o.stopped_file.empty()) {
        std::ofstream(o.stopped_file) << "stopped\n";
    }
    return 0;
}

} // namespace

static int run_program(int argc, char** argv) {
    // First: a failed assert prints and ends the program rather than
    // waiting on a dialog nobody will answer (platform/no_crash_dialogs.hpp).
    glideslope::platform::no_crash_dialogs();
    // And a write to a pipe whose reader has gone fails, rather than ending
    // the program (platform/closed_pipes.hpp).
    glideslope::platform::outlive_closed_pipes();
    // And its lines go out whole, each in one write (platform/whole_lines.hpp).
    glideslope::platform::whole_lines_to_stderr();
    const std::vector<std::string_view> args(argv + 1, argv + argc);
    try {
        if (args.size() == 1 && args[0] == "--version") {
            const std::string_view v = glideslope::sim::version();
            std::printf("glideslope_server %.*s\n", static_cast<int>(v.size()),
                        v.data());
            return 0;
        }
        if (args.size() == 1 && args[0] == "--help") {
            print_usage(stdout);
            return 0;
        }
        std::string why;
        const std::optional<Options> o = parse(args, why);
        if (!o) {
            std::fprintf(stderr, "glideslope_server: %s\n", why.c_str());
            print_usage(stderr);
            return 2;
        }
        print_settings(*o, stdout);
        if (o->dry_run) {
            return 0;
        }
        return run(*o);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "glideslope_server: %s\n", e.what());
        return 1;
    }
}

int main(int argc, char** argv) {
    // The process ends with its C runtime whole until every other thread has
    // stopped - Windows' own threads too (platform/end_process.hpp).
    // And no tile fetcher outlives it (frontend::no_fetcher_left).
    glideslope::platform::end_process(
        glideslope::frontend::no_fetcher_left(run_program(argc, argv), "glideslope_server"));
}
