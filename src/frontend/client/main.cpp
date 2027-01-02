// glideslope - the simulator.
//
// It opens a window, or renders headless, on one of its screens: the flight -
// the Cessna over the DEM's terrain, seen from its cockpit, with the HUD - the
// terrain alone, from a point toward another, or a test scene.
//
//   glideslope [--headless] [--gpu-driver NAME] [--size WxH]
//              [--screen flight|terrain|sky|origin|depth]
//              [--at LAT,LON,HEIGHT | --at-ecef X,Y,Z] [--toward LAT,LON,HEIGHT]
//              [--imagery on|off] [--buildings on|off] [--terrain open|ion|google]
//              [--weather STATION [--microburst LAT,LON]...]
//              [--metar REPORT [--station LAT,LON] [--metar-then REPORT
//               [--metar-then-at S]]] [--autopilot] [--plan PLAN]
//              [--view NAME]
//              [--shot FILE] [--shot-at TICK | --shot-frame N |
//                             --shot-frames-after-terrain N] [--trace]
//              [--memory-every N]
//
// Test flags. --shot writes the frame drawn at simulation tick --shot-at
// (default 2) as a BMP and exits; while shooting, every frame advances exactly
// two ticks - a sixtieth of a second - whatever the clock says, so the same
// command draws the same frame on every machine. --shot-frame shoots frame N,
// and keeps every frame two ticks however many that is: --shot-at would make
// its frames longer to keep a long flight to 300. --shot-frames-after-terrain
// shoots the frame N after the view's terrain has all loaded, at two ticks a
// frame too. --memory-every prints the
// memory the process holds every N frames. --trace prints the flight's state
// after every tick.

#include "flight.hpp"
#include "frontend/briefs.hpp"
#include "frontend/lesson_test_pilot.hpp"
#include "frontend/lessons_screen.hpp"
#include "frontend/held_levers.hpp"
#include "frontend/law_told.hpp"
#include "frontend/taken_over.hpp"
#include "frontend/players_copilot.hpp"
#include "frontend/fetchers_left.hpp"
#include "frontend/same_air.hpp"
#include "online.hpp"
#include "pass.hpp"
#include "frontend/shown.hpp"
#include "platform/cpu_time.hpp"
#include "platform/end_process.hpp"
#include "platform/stop.hpp"
#include "platform/stdout_to_file.hpp"
#include "platform/closed_pipes.hpp"
#include "platform/whole_lines.hpp"
#include "platform/no_crash_dialogs.hpp"
#include "gfx/hud.hpp"
#include "gfx/renderer.hpp"
#include "gfx/sky.hpp"
#include "gfx/buildings.hpp"
#include "gfx/terrain_tiles.hpp"
#include "platform/input.hpp"
#include "platform/memory.hpp"
#include "net/inputs.hpp"
#include "net/session.hpp"
#include "platform/paths.hpp"
#include "scenes.hpp"
#include "sound.hpp"
#include "sim/aircraft.hpp"
#include "sim/catalogue.hpp"
#include "sim/figures.hpp"
#include "sim/fixed_step.hpp"
#include "sim/navigator.hpp"
#include "terrain.hpp"
#include "sim/version.hpp"
#include "world/buildings.hpp"
#include "world/dem.hpp"
#include "world/geodesy.hpp"
#include "world/metar.hpp"
#include "world/weather.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <thread>
#include <cmath>
#include <map>
#include <array>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <functional>
#include <fstream>
#include <set>
#include <iterator>
#include <memory>
#include <optional>
#include <stdexcept>
#include <limits>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

struct Options {
    bool headless = false;
    // **Heard** (client/sound.hpp): a window's flight is, unless
    // `--no-sound`; a headless one never.
    bool sound = true;
    std::string driver;
    std::string shot;
    std::int64_t shot_at = 2;
    // Test flag: quit at this tick of a --shot flight, before its shot, at
    // once - no frame drawn, no tile waited for - as a person quitting does.
    std::int64_t quit_at = -1;
    // Test flag: the quit at quit_at held, flying on and drawing no shot,
    // until this file exists - an event the test makes, such as a stub having
    // answered the weather refresh - for up to two minutes.
    std::string quit_once;
    // Test flags: the shot of a frame counted rather than a tick - every
    // frame two ticks, however many there are - and the memory the process
    // holds, printed every so many frames. Zero is neither.
    std::int64_t shot_frame = 0;
    // Or the shot of the frame so many after the view's terrain has all
    // loaded, whenever that is: a slow machine's late terrain is not cut
    // short by a frame fixed in advance. Zero is not.
    std::int64_t shot_frames_after_terrain = 0;
    std::int64_t memory_every = 0;
    bool trace = false;
    int width = 1280;
    int height = 720;
    std::string screen = "flight";
    std::optional<glideslope::world::Geodetic> at;
    std::optional<glideslope::world::Ecef> at_ecef;
    std::optional<glideslope::world::Geodetic> toward;
    // **The terrain screen's eye flown**, from --at to here along the great
    // circle, `route_step_m` at a time, looking at the ground ahead of it,
    // moving on once terrain is drawn there; it says what it drew all the way,
    // and quits at the end.
    std::optional<glideslope::world::Geodetic> route;
    std::int64_t route_step_m = 500;
    bool route_step_given = false;
    // **Or flown without waiting** (`--route-speed`): this many metres a
    // second of the clock, whatever is drawn; it says how much of the way
    // had terrain where the eye looked.
    std::optional<double> route_speed_mps;
    // The open terrain's bound on what its tiles hold, in bytes
    // (`--terrain-cache-mib`); gfx::terrain_cached_bytes unless given.
    long long terrain_cached_bytes = glideslope::gfx::terrain_cached_bytes;
    bool imagery = true;
    // The world's buildings on the open terrain (`--buildings`), on unless
    // GLIDESLOPE_BUILDINGS says off (platform::buildings_setting).
    bool buildings = glideslope::platform::buildings_setting() != "off";
    std::string terrain_provider = "open";
    std::string mismatch;
    // **Where the server is**, if this client is to join one. `--online`
    // reads it from server.txt; `--server`/`--server-key` say it outright.
    std::string server;     // HOST:PORT
    std::string server_key; // 64 hexadecimal digits
    // **A test's**: joins as this known player (64 hexadecimal digits), as
    // the command-line client's `--key` does, so as to be given the aircraft
    // another client left in the air; empty, a key minted afresh.
    std::string player_key;
    bool online = false;
    std::vector<glideslope::world::Microburst> microbursts;
    std::string weather_station;
    std::string metar;
    // A second report, blended in from --metar-then-at's seconds over the
    // flight's blend (weather_blend_seconds), as a flight's next report is.
    std::string metar_then;
    double metar_then_at_s = 0.0;
    std::optional<std::array<double, 2>> station;
    bool autopilot = false;
    std::string plan;
    std::string aircraft = "c172p";
    // Given on the command line, rather than the default: on a server it is
    // the aeroplane asked for (net::write_asked_aircraft).
    bool aircraft_given = false;
    // **Her loading** (`--loading NAME`), by its name in her figures file:
    // flown so alone, and on a server asked for with the aeroplane
    // (net::AskedAircraft). Empty, her model's own.
    std::string loading;
    std::string view = "cockpit";
    // The phase whose checklist is on screen; empty shows none.
    std::string checklist;
    // The controls' help on screen from the start, as F1 shows it.
    bool show_help = false;
    // A test flag, as --shot and --trace are: the same frame shot with the
    // aeroplane and without it differ in exactly its pixels, which is how a
    // test finds the outline it draws.
    bool draw_aircraft = true;
    // Test flag: the stick and pedals held here, -1 to 1 each - aileron
    // (right positive), elevator (back positive) and rudder (right positive)
    // - for the whole flight (`--hold-stick A,E,R`).
    std::optional<std::array<double, 3>> hold_stick;
    // On a server, ride along in the first AI aircraft from the start.
    bool ride_along = false;
    // Test flag: ride along in the first other aircraft a person flies, not
    // the AI (`--ride-along-person`).
    bool ride_along_person = false;
    // Test flag: at the shot, riding along, the same frame drawn three times
    // more with no HUD - the aircraft ridden in as the updates have it, with
    // its surfaces still, and not drawn - to PREFIX-moving.bmp,
    // PREFIX-still.bmp and PREFIX-without.bmp (`--shot-ridden PREFIX`): what
    // a test tells its surfaces' pixels by.
    std::string shot_ridden;
    // For tests: stand still this long after joining a server, as a slow
    // machine building its flight does, before building it.
    double slow_start_s = 0.0;
    // For tests: on a server, connect only once this file exists - the
    // server's --ready-file, written once its aircraft are flying.
    std::string after_ready;
    // For a test: written when the program has gone, however it went.
    std::string done;
    // For tests: every pass of the frame loop held this many milliseconds
    // longer, as a slow machine's frames are - CI's sanitized software
    // Vulkan draws one in 250 ms and more.
    double slow_frames_ms = 0.0;
    // For a test, with --slow-frames: each held pass stops this many ticks
    // short of the newest word placed, the rest owed to the next pass - so
    // that the newest words it reads are about steps it has not flown yet
    // (frontend::OwnWords).
    int ticks_behind = 0;
    // **(`--stopped-sending S MS`)**: at S seconds of this client's run,
    // on a server, it stops MS milliseconds between reckoning a frame's
    // ticks and sending its input - where a machine that takes the CPU away
    // part-way through a pass stops it, the input leaving that much after
    // the step it is flown from (sim::Prediction::sent). Negative: none.
    double stopped_sending_at_s = -1.0;
    double stopped_sending_ms = 0.0;
    // Test flag: with --weather around, how far she flies before the stations
    // around her are looked for again, metres.
    std::optional<double> restation_m;
    // Test flag: how often --weather is fetched again, in seconds of flight.
    double weather_refresh_s = glideslope::client::weather_refresh_seconds;
    bool weather_refresh_given = false;
    // And take it over this many seconds of flight in; below nought, never.
    std::vector<double> take_over_after_s;
    // For a test: the last update from before a take-over heard again just
    // after it, as the network reorders them.
    bool late_update_after_take_over = false;
    // For a test: a take-over asked is sent 0.3 s late, as one lost and sent
    // again (`--test-take-overs-sent-late`).
    bool take_overs_sent_late = false;
    // For a test (`--test-stovl-at-once`): STOVL mode selected with the very
    // first input, as by a player who joins holding the selector; and
    // (`--test-spend-requests-first`) the first asking for her levers
    // ignored, the server's second of requests spent just before it.
    bool stovl_at_once = false;
    bool spend_requests_first = false;
    // For a test (`--test-levers-unsaid`): her levers never taken from an
    // update after a take-over or joining again (Online::levers_unsaid).
    bool levers_unsaid = false;
    // For a test (`--test-levers-unsaid-asks N`): her levers taken from an
    // update only once asked N times (Online::levers_unsaid_asks); and
    // (`--test-given-unsaid`) her given state taken as none.
    unsigned levers_unsaid_asks = 0;
    bool given_unsaid = false;
    // For a test (`--test-levers-read-late MS`): at joining, nothing read
    // until MS after her levers were first asked (Online::levers_read_late).
    int levers_read_late_ms = 0;
    // For a test (`--test-law-words-together N`): told a law flying its
    // aircraft, N updates heard in one pass (Online::law_words_together).
    std::size_t law_words_together = 0;
    // For a test (`--test-copilot-wait S`): how long of the flight past its
    // tick the shot waits for its copilot's route to be flown, 300 s unless
    // said - a test whose copilot's clock is cut off waits no five minutes
    // for what cannot come.
    int copilot_wait_s = 300;
    // For a test (`--test-pilot`): on a server, every input sent is
    // frontend::test_pilot's, controls that keep changing; and
    // (`--unpaced`) its ticks flown, and its inputs stamped, at this
    // machine's pace, not steered to the server's (sim::Pacing) - what the
    // paced test shows failing.
    bool test_pilot = false;
    // **And its gear where the test says** (`--test-pilot-gear up|down`), not
    // where her levers put it as she joined: for a test that means it
    // otherwise than she was started.
    std::optional<double> test_pilot_gear;
    bool unpaced = false;
    // For a test: A pressed in the frame the take-over is asked, while the
    // server has yet to answer it.
    bool press_a_with_take_over = false;
    // For tests: --take-over-after asks for its own aircraft instead; and
    // first sends this many WATCH requests, past the server's rate for them.
    bool take_over_own = false;
    int watches_before_take_over = 0;
    // For a test: --take-over-after waits too until the aircraft ridden in
    // has her gear lever down and then up - she is retracting her gear -
    // as her levers are told (`--take-over-as-her-gear-goes-up`).
    bool take_over_as_gear_goes_up = false;
    // For a test: --take-over-after waits too until the aircraft ridden in
    // has flown under half a metre a second over the ground for three
    // seconds of the session's clock - an F-35B hovering
    // (`--take-over-when-hovering`) - and the shot waits for ten seconds of
    // flight after the take-over.
    bool take_over_when_hovering = false;
    // For a test: --take-over-after waits too until the aircraft ridden in
    // has slowed under this many metres a second, as the updates say it, and
    // the shot for 25 s of flight after the take-over
    // (`--take-over-when-under MPS`); below nought, it does not.
    double take_over_when_under_mps = -1.0;
    // On a server, hand its own aircraft to the AI this many seconds of
    // flight in, and take it back this many in, as A does; below nought, never.
    double hand_over_after_s = -1.0;
    // Test flag (`--test-nan-at T`): the prediction given a NaN elevator at
    // tick T (client::Flight::give_nan_at).
    std::int64_t nan_at = -1;
    // And the server's words as heard, for half a second from tick T
    // (`--test-nan-words-at T`), or for S seconds (`--test-nan-words-for S`).
    std::int64_t nan_words_at = -1;
    std::int64_t nan_words_for = glideslope::sim::steps_per_second / 2;
    // Test flag (`--test-say-air POINTS FILE`): on a server, as it quits at
    // --quit-at, the air its flight flies of the server's stations, said at
    // POINTS to FILE to the last bit (frontend::air_at_points) - to compare
    // with what the server says of its own.
    std::string say_air_points;
    std::string say_air;
    // Test flag (`--test-imagery-url URL`): the open imagery fetched from this
    // template instead of EOX's - one that answers nothing, for a test that
    // every imagery fetch fails.
    std::string test_imagery_url;
    // Test flag (`--test-imagery-wedge`): with it, the imagery's finer
    // fetches held until the root tile's has failed, which builds Cesium
    // Native's wedge every run (gfx::TerrainOptions::test_imagery_coarsest_first).
    bool test_imagery_wedge = false;
    // Test flag (`--test-terrain-cell`): the open terrain over --at's
    // whole-degree cell alone (gfx::TerrainOptions::test_only_cell), for the
    // wedge's hold, which is for one root's imagery.
    bool test_terrain_cell = false;
    // Test flag (`--test-imagery-out-of-order`): with --test-imagery-wedge,
    // the imagery's first fetches asked for out of order, a coarse one first,
    // which once hung the hold (gfx::TerrainOptions::test_imagery_out_of_order).
    bool test_imagery_out_of_order = false;
    // Test flag (`--test-imagery-late`): the imagery's deepest fetches held
    // until the shot's wait would have ended without them
    // (gfx::TerrainOptions::test_imagery_late).
    bool test_imagery_late = false;
    double learnt_landing_after_s = -1.0;
    // **For a test: keys pressed**, each S seconds after joining, as a
    // player's finger would - the key's event, and the key held for one
    // pass of the frame loop (`--press-after S KEY`, KEY a letter).
    std::vector<std::pair<double, SDL_Scancode>> presses;
    // **Its copilot** (`--copilot TASK`), asked with the player's own key on
    // this machine when C is pressed; only its route goes to the server.
    std::string copilot_task;
    std::string copilot_provider = "openai";
    std::string copilot_model;
    std::string copilot_playback; // for tests: a recording, asked of nobody
    double copilot_after_s = -1.0; // for tests: as C does, S seconds after joining
    // **The model that plans its aircraft when A hands it to the AI**
    // (`--hand-over-model`): none by default; with one, the copilot is made
    // with it and asked as the aircraft is handed over.
    glideslope::frontend::HandOverModel hand_over_model;
    bool copilot_provider_given = false;
    double take_back_after_s = -1.0;
    // Test flag (`--take-back-once FILE`): take it back once FILE exists, which
    // the server writes at an event, and hold the shot until 25 s of flight
    // after; empty, never.
    std::string take_back_once;
    // On a server, stall this many seconds of flight in - send nothing and
    // answer nothing, as a stopped process - until the server lets it go.
    double stall_after_s = -1.0;
    // On a server, hold the shot until it has gone back to its old session
    // after a refusal it believed, and been flown in it by an input sent since.
    bool shot_once_back = false;
    // For a test: hold the shot, up to five minutes of the flight past its
    // tick, until the learnt landing has its own aircraft at rest.
    bool shot_once_landed = false;
    // For a test: hold the shot, up to a minute of the flight past its tick,
    // until its prediction has been put right by at least this many metres
    // and a second has been flown since (`--shot-once-corrected M`): a
    // correction the server built (its `--test-move-taken-back`), measured
    // on the frames that take it up. Nought: not held.
    double shot_once_corrected_m = 0.0;
    // For a test: the window's frame while it waits its turn on final,
    // written once the server has said why (`--shot-waiting FILE`).
    std::string shot_waiting;
    // **How long the handshake is tried for**, seconds, before "cannot
    // reach" (`--connect-wait`): five by default, which a starved CI runner
    // under a server flying ahead of real time has outlasted. Unset: five
    // seconds, or 300 with `--after-ready` - a server that has written its
    // ready file is there, and answers once it has built the aeroplane asked
    // for, which under ASan on a loaded CI runner most likely took longer
    // than five seconds (nightly run 46900189473, "cannot
    // reach"; docs/status/2026-12-03-the-window-client-after-ready-waits-
    // for-its-handshake.md).
    std::optional<double> connect_wait_s;
    // **A lesson chosen by flag** (`--lesson ID`): on a server, the lessons
    // screen shown with it chosen once joined, and asked for, as F2 and
    // Return would.
    std::string lesson;
    // For a test: each state of the lessons screen shot the first time it is
    // drawn, to PREFIX-STATE.bmp, with what it says to PREFIX-STATE.txt
    // (`--shot-lesson PREFIX`).
    std::string shot_lesson;
    // For a test: quit once the lessons screen has shown the lesson over -
    // handed over, refused or ended; with a scripted player, debriefed on
    // her own flying, refused or ended (`--quit-once-lesson-over`).
    bool quit_once_lesson_over = false;
    // For a test: after a lesson's hand-over, her inputs are a scripted
    // player's, worked out from her own prediction (frontend::
    // LessonTestPilot) - `well`, `badly` or `steady` - and a steady one
    // hands her to the AI after this many seconds of her flight
    // (`--test-lesson-pilot HAND`, `--test-lesson-pilot-for S`).
    std::string test_lesson_pilot;
    double test_lesson_pilot_for_s = 20.0;
    // For a test: once the lesson is handed over, ask for this one, which
    // the server refuses, and then the first again, taken back from the
    // instructor as it demonstrates, and again, handed to the AI as it
    // demonstrates; quit once that has ended it
    // (`--test-lesson-states BAD`) - every state the screen has, in a run.
    std::string test_lesson_states;
    // On a server, hold the shot until it has joined again - let go, or its
    // server restarted under it - and been flown by an input sent since.
    bool shot_once_joined_again = false;
    // On a server, ride along in the next aircraft at each of these many
    // seconds of flight in, as W does.
    std::vector<double> next_aircraft_after_s;
    // On a server, choose the next hand-over model at each of these many
    // seconds of flight in, as M does.
    std::vector<double> next_model_after_s;
    bool on_ground = false;
    // The attitude the flight starts at in the air: pitch, bank and heading,
    // degrees (for tests).
    std::optional<std::array<double, 3>> attitude;
};

void usage(std::FILE* out) {
    std::fputs(
        "usage: glideslope [--headless] [--no-sound] [--gpu-driver vulkan|direct3d12|metal]\n"
        "                  [--size WxH] [--screen flight|terrain|sky|origin|depth]\n"
        "                  [--at LAT,LON,HEIGHT | --at-ecef X,Y,Z]\n"
        "                  [--toward LAT,LON,HEIGHT | --route LAT,LON,HEIGHT\n"
        "                   [--route-step METRES | --route-speed M/S]]\n"
        "                  [--terrain-cache-mib MIB] [--imagery on|off]\n"
        "                  [--buildings on|off]\n"
        "                  [--terrain open|ion|google] [--mismatch FILE]\n"
        "                  [--checklist PHASE] [--show-help]\n"
        "                  [--weather STATION [--microburst LAT,LON]...]\n"
        "                  [--metar REPORT [--station LAT,LON]\n"
        "                   [--metar-then REPORT [--metar-then-at S]]]\n"
        "                  [--aircraft ID] [--on-ground] [--autopilot] [--plan PLAN]\n"
        "                  [--attitude PITCH,BANK,HEADING]\n"
        "                  [--view cockpit|ahead|behind|left|right|above|orbit]\n"
        "                  [--draw-aircraft on|off]\n"
        "                  [--shot FILE] [--shot-at TICK | --shot-frame N |\n"
        "                               --shot-frames-after-terrain N] [--trace]\n"
        "                  [--memory-every N]\n"
        "                  [--online | --server HOST PORT --server-key HEX [--player-key HEX]]\n"
        "       glideslope --version | --help\n"
        "\n"
        "  --no-sound    a window's flight is heard, unless this; a headless one never\n"
        "  --screen      what to show: the flight (the default), the terrain alone,\n"
        "                or a test scene\n"
        "  --at          where: a latitude and longitude in degrees and a height\n"
        "                in metres above the WGS84 ellipsoid - the flight starts\n"
        "                there, a scene is built there; --at-ecef in Earth-centred\n"
        "                metres, for scenes\n"
        "  --toward      where the terrain screen looks, as --at is given\n"
        "  --route       fly the terrain screen's eye from --at to here, along the\n"
        "                great circle, --route-step metres a frame (500), looking\n"
        "                at the ground 30 km on, each place once terrain is drawn\n"
        "                there and the buildings in range are had; say what was\n"
        "                drawn and held, and quit at its end\n"
        "  --route-speed fly it at this many metres a second of the clock,\n"
        "                without waiting, and say how much of the way had\n"
        "                terrain drawn where the eye looked\n"
        "  --terrain-cache-mib MIB  the open terrain's tiles are let go past\n"
        "                this many MiB (256)\n"
        "  --imagery     drape the open imagery on the terrain (the default), or\n"
        "                tint it by height instead\n"
        "  --buildings   stand the world's buildings on the open terrain (the\n"
        "                default), or leave them off\n"
        "  --test-say-air POINTS FILE  on a server, quitting at --quit-at, write\n"
        "                to FILE the server's air flown at each of POINTS' lines,\n"
        "                TIME LAT LON HEIGHT, to the last bit (for tests)\n"
        "  --test-imagery-url URL  fetch the open imagery from URL, a template\n"
        "                as EOX's is, instead (for tests: one nothing answers)\n"
        "  --test-imagery-wedge  hold the imagery's finer fetches until the\n"
        "                coarsest has failed (for tests: the wedge built)\n"
        "  --test-terrain-cell  draw the open terrain over --at's whole-degree\n"
        "                cell alone (for tests of one root's imagery)\n"
        "  --test-imagery-out-of-order  with --test-imagery-wedge, ask for the\n"
        "                imagery's first fetches out of order (for tests)\n"
        "  --test-imagery-late  hold the imagery's deepest fetches until the\n"
        "                shot would have been taken without them (for tests)\n"
        "  --terrain     where the terrain drawn comes from: the open data, by\n"
        "                default, or Cesium ion or Google's Photorealistic 3D Tiles\n"
        "                with your own token or key. The ground the aircraft meets\n"
        "                is the open DEM whichever is drawn\n"
        "  --show-help   start with every control's key and button on screen, as\n"
        "                F1 shows and hides them in flight\n"
        "  --checklist   show this phase of flight's checklist, which ticks itself\n"
        "                as the aeroplane flies: before-start, taxi, take-off,\n"
        "                climb, cruise, descent, approach, landing, after-landing\n"
        "  --mismatch    measure how far the drawn terrain is from the ground the\n"
        "                aircraft meets, at the places FILE names - one a line, a\n"
        "                name then a latitude and longitude - and print it; nothing\n"
        "                is drawn and nothing is flown\n"
        "  --weather     fly in the weather reported now at an airfield, by its\n"
        "                ICAO code - its METAR, and Open-Meteo's winds aloft - or,\n"
        "                'around', at the airfields within 200 km of her wherever\n"
        "                she goes, the nearer's\n"
        "  --microburst  a microburst in that weather at a latitude and longitude,\n"
        "                for the flight's first fifteen minutes\n"
        "  --metar       show the terrain screen in the weather a METAR reports:\n"
        "                its cloud, visibility, and rain or snow\n"
        "  --metar-then  a second METAR, blended into the first's sky over five\n"
        "                minutes from --metar-then-at's seconds (0 by default), as\n"
        "                a flight's next report is\n"
        "  --station     where that METAR is observed: on the ground at a latitude\n"
        "                and longitude; by default, beneath --at\n"
        "  --aircraft    the aircraft flown, by its id in the data's catalogue\n"
        "                (glideslope_cli aircraft lists them); the Cessna 172P,\n"
        "                c172p, by default\n"
        "  --loading     what she is loaded as, by its name in her figures file -\n"
        "                the F-35B's vertical_landing is light enough to hover;\n"
        "                on a server, asked for with --aircraft\n"
        "  --on-ground   start standing at --at's latitude and longitude, on the\n"
        "                ground, the engines idling and the brakes on until B is\n"
        "                pressed, rather than flying - or, a seaplane, afloat on\n"
        "                water there\n"
        "  --attitude    start the flight in the air at this pitch, bank and\n"
        "                heading, in degrees, rather than level (for tests)\n"
        "  --view        where it is seen from: the cockpit, by default, or outside\n"
        "                it from ahead, behind, left, right or above, or an orbit\n"
        "                around it; V steps through them\n"
        "  --ride-along  on a server, ride along in the first AI aircraft: its\n"
        "                cockpit, its instruments and its controls; W steps through\n"
        "                every aircraft in the sky and back to your own; T takes\n"
        "                over the one ridden in, if the AI flies it\n"
        "  --ride-along-person  the same, in the first other aircraft a person\n"
        "                flies\n"
        "  --shot-ridden PREFIX  riding along, the shot's frame drawn again with no\n"
        "                HUD: PREFIX-moving.bmp, PREFIX-still.bmp with the surfaces\n"
        "                of the aircraft ridden in still, PREFIX-without.bmp without it\n"
        "  --take-over-after S  riding along, take it over S seconds after\n"
        "                joining; given again, once more at each, once\n"
        "                the take-over before it is answered\n"
        "  --take-over-as-her-gear-goes-up  for a test: --take-over-after waits\n"
        "                too for the aircraft ridden in to put her gear lever\n"
        "                up, having had it down\n"
        "  --take-over-when-hovering  for a test: --take-over-after waits too\n"
        "                for the aircraft ridden in to hover three seconds, and\n"
        "                the shot for ten seconds of flight after the take-over\n"
        "  --take-over-when-under MPS  for a test: --take-over-after waits too\n"
        "                for the aircraft ridden in to slow under MPS metres a\n"
        "                second, and the shot for 25 s of flight after the take-over\n"
        "  --late-update-after-take-over  for a test: hear the last update from\n"
        "                before a take-over again just after it, as a network\n"
        "                reordering them would\n"
        "  --test-take-overs-sent-late  for a test: send a take-over asked 0.3 s\n"
        "                late, as one lost and sent again\n"
        "  --test-stovl-at-once  for a test: select STOVL mode with the first\n"
        "                input, and say the pitch trim her law flies her on\n"
        "  --test-spend-requests-first  for a test: spend the server's second\n"
        "                of requests just before asking for her levers\n"
        "  --test-levers-unsaid  for a test: take no update's word on her levers\n"
        "                after a take-over or joining again, as if every\n"
        "                answer to asking them were lost\n"
        "  --test-levers-unsaid-asks N  for a test: take an update's word on her\n"
        "                levers only once they are asked N times\n"
        "  --test-law-words-together N  for a test: told the law flying its\n"
        "                aircraft, hear the next N updates in one pass, 2 to 20,\n"
        "                as a machine with a slow frame does\n"
        "  --test-levers-read-late MS  for a test: at joining, read nothing until\n"
        "                MS milliseconds after her levers were first asked, as a\n"
        "                machine busy as it joins reads them late\n"
        "  --test-copilot-wait S  for a test: the shot waits S seconds of the\n"
        "                flight past its tick for its copilot's route, 1 to 300,\n"
        "                not 300\n"
        "  --test-given-unsaid  for a test: take her given state at a take-over\n"
        "                or joining again as none\n"
        "  --test-pilot  for a test: on a server, send a pilot's controls that\n"
        "                keep changing, as glideslope_cli's, not the stick; its\n"
        "                gear as her levers put it when she joined\n"
        "  --test-pilot-gear up|down  for a test: and its gear there instead\n"
        "  --unpaced     for a test: fly at this machine's pace, not steered to\n"
        "                the server's\n"
        "  --press-a-with-take-over  for a test: press A in the frame\n"
        "                --take-over-after asks, before the server has answered\n"
        "  --take-over-own  for a test: --take-over-after asks for its own aircraft\n"
        "  --watches-before-take-over N  for a test: N rides along asked first\n"
        "  --copilot TASK  on a server, C asks a language model - with your own\n"
        "                key, on this machine - to fly TASK, and then again each\n"
        "                minute; only its route goes to the server, which checks\n"
        "                it and flies it with its AI. --copilot-provider openai|\n"
        "                anthropic, --copilot-model M\n"
        "  --hand-over-model P  on a server, what plans your aircraft when A\n"
        "                hands it to the AI: anthropic or openai (each with :MODEL\n"
        "                if wanted), asked with your own key on this machine for a\n"
        "                route from where it is, or none (the default), and the AI\n"
        "                holds its course. It is the copilot C asks, too\n"
        "  --hand-over-after S, --take-back-after S  on a server, hand your own\n"
        "                aircraft to the AI S seconds after joining, and take it\n"
        "                back, as A does (for tests)\n"
        "  --test-nan-at T  on a server, give the prediction of your own\n"
        "                aircraft a NaN elevator at tick T, never sent: it is let\n"
        "                go of and taken back from the server's word (for tests)\n"
        "  --test-nan-words-at T  on a server, hear the server's words on your\n"
        "                own aircraft with a NaN for half a second from tick T\n"
        "  --test-nan-words-for S  and for S seconds, not half of one\n"
        "  --learnt-landing-after S  on a server, ask for your own aircraft to be\n"
        "                handed to the learnt landing S seconds after joining, as L\n"
        "                does (for tests)\n"
        "  --press-after S KEY  on a server, press the letter KEY S seconds after\n"
        "                joining - its key's event, and the key held for one pass\n"
        "                of the frame loop; may be given again (for tests).\n"
        "                A press made late keeps the presses after it as far\n"
        "                behind it as they were asked to be\n"
        "  --stall-after S  on a server, S seconds after joining, send and answer\n"
        "                nothing, as a stopped process, until the server has let\n"
        "                this client go; it then joins again by itself (for tests)\n"
        "  --lesson ID   on a server, show the lessons screen with lesson ID chosen\n"
        "                once joined, and ask for it, as F2 and Return do\n"
        "  --shot-lesson PREFIX  on a server, write each state of the lessons\n"
        "                screen the first time it is drawn to PREFIX-STATE.bmp,\n"
        "                and what it says to PREFIX-STATE.txt (for tests)\n"
        "  --quit-once-lesson-over  on a server, quit once the lessons screen\n"
        "                shows the lesson handed over, refused or ended - with\n"
        "                --test-lesson-pilot, her own flying debriefed (for tests)\n"
        "  --test-lesson-pilot HAND  on a server, after a lesson's hand-over fly\n"
        "                her with a scripted player's inputs: well, badly (a turn\n"
        "                to the left, banked 30 or 60 degrees) or steady (for tests)\n"
        "  --test-lesson-pilot-for S  a steady scripted player hands her to the\n"
        "                AI after S seconds of her flight (default 20; for tests)\n"
        "  --test-lesson-states BAD  with --lesson, once it is handed over, ask\n"
        "                for lesson BAD, which the server refuses, and then the\n"
        "                first again, taken back as it is demonstrated, and again,\n"
        "                handed to the AI as it is; quit once that has ended it\n"
        "                (for tests)\n"
        "  --connect-wait S  on a server, try the handshake for S seconds before\n"
        "                saying it cannot reach it (default 5; with\n"
        "                --after-ready, 300)\n"
        "  --shot-waiting FILE  on a server, write the frame the window shows while\n"
        "                it waits for an aircraft, once the server has said why\n"
        "                (for tests)\n"
        "  --shot-once-landed  on a server, hold the shot, up to five minutes of\n"
        "                the flight past its tick, until the learnt landing has this\n"
        "                client's aircraft at rest (for tests)\n"
        "  --shot-once-corrected M  on a server, hold the shot, up to a minute of\n"
        "                the flight past its tick, until a correction of at least\n"
        "                M metres has been taken up and a second flown since\n"
        "                (for tests)\n"
        "  --shot-once-back  on a server, hold the shot, up to a minute of the\n"
        "                flight past its tick, until this client has gone back to\n"
        "                its old session after a refusal it believed, and the\n"
        "                server has flown it by an input sent since (for tests)\n"
        "  --shot-once-joined-again  on a server, hold the shot, up to a minute of\n"
        "                the flight past its tick, until this client has joined\n"
        "                again and the server has flown its new aircraft by an\n"
        "                input sent since (for tests)\n"
        "  --next-aircraft-after S  on a server, ride along in the next aircraft\n"
        "                S seconds after joining, as W does; may be given again.\n"
        "                As W, held while a take-over is unanswered\n"
        "  --next-model-after S  on a server, choose the next model to plan a\n"
        "                hand-over S seconds after joining, as M does; may be\n"
        "                given again (for tests)\n"
        "  --quit-at T   end a --shot flight at tick T, before its shot, drawing\n"
        "                nothing more and waiting for nothing (for tests)\n"
        "  --quit-once FILE  hold --quit-at's quit, flying on, until FILE\n"
        "                exists, up to two minutes (for tests)\n"
        "  --restation M  with --weather around, look for the stations around her\n"
        "                again each time she has flown M metres, 1,000 or more, not\n"
        "                50 km (for tests)\n"
        "  --weather-refresh S  fetch --weather again every S seconds of the flight\n"
        "                (at least 1; 900 unless given) (for tests)\n"
        "  --after-ready FILE  on a server, connect only once FILE exists - the\n"
        "                server's --ready-file - waiting up to five minutes (for\n"
        "                tests)\n"
        "  --done FILE   write FILE as the program ends, however it ends - for a\n"
        "                test's other clients to wait on (for tests)\n"
        "  --slow-start S  on a server, stand still S seconds after joining, as a\n"
        "                slow machine building its flight does (for tests)\n"
        "  --stopped-sending S MS  at S seconds in, on a server, stop MS\n"
        "                milliseconds between reckoning a frame's ticks and sending\n"
        "                its input\n"
        "  --slow-frames MS  hold every pass of the frame loop MS milliseconds\n"
        "                longer, as a slow machine's frames are (for tests)\n"
        "  --ticks-behind N  with --slow-frames, a held pass stops N ticks short of\n"
        "                the newest word it heard, flying the rest on the next (for\n"
        "                tests)\n"
        "  --hold-stick A,E,R  hold the aileron, elevator and rudder there for the\n"
        "                whole flight, each -1 to 1 - right, back and right\n"
        "                positive - as a joystick held there would (for tests)\n"
        "  --draw-aircraft  draw the aeroplane in the outside views (the default),\n"
        "                or leave it out: a test shoots both to find the outline it\n"
        "                draws\n"
        "  --autopilot   the AI flies the aircraft from the start, holding what it\n"
        "                is doing; A hands it between the pilot and the AI\n"
        "  --plan        the AI flies a flight plan - a file, or one in data/plans\n"
        "                by its name - from the plan's start\n"
        "  --shot        write the frame at tick --shot-at (default 2) and exit;\n"
        "                each frame is then two ticks, whatever the clock says, or\n"
        "                as many as keep the flight to 300 frames\n"
        "  --shot-frame  write frame N instead, each frame two ticks however many\n"
        "                frames that is (for tests; not with --shot-at, nor on a\n"
        "                server)\n"
        "  --shot-frames-after-terrain  write the frame N after the view's terrain\n"
        "                has all loaded instead, each frame two ticks (for tests)\n"
        "  --memory-every  print the memory the process holds every N frames (for\n"
        "                tests)\n"
        "  --trace       print the flight's state after every tick\n",
        out);
}

std::optional<long> parse_integer(std::string_view text) {
    long value = 0;
    const auto [end, error] =
        std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc() || end != text.data() + text.size()) {
        return std::nullopt;
    }
    return value;
}

std::optional<std::array<int, 2>> parse_size(std::string_view text) {
    const auto x = text.find('x');
    if (x == std::string_view::npos) {
        return std::nullopt;
    }
    const auto w = parse_integer(text.substr(0, x));
    const auto h = parse_integer(text.substr(x + 1));
    if (!w || !h || *w <= 0 || *h <= 0 || *w > 16384 || *h > 16384) {
        return std::nullopt;
    }
    return std::array<int, 2>{static_cast<int>(*w), static_cast<int>(*h)};
}

// Three comma-separated numbers.
// **The terrain screen's camera**: from `at` looking at `toward`; or, flying
// a `route`, `flown_m` along it from `at`, looking at the ground 30 km on
// along the way - ahead and down, as from an aeroplane's seat.
glideslope::gfx::Camera route_camera(const glideslope::world::Geodetic& at,
                                     const std::optional<glideslope::world::Geodetic>& toward,
                                     const std::optional<glideslope::world::Geodetic>& route,
                                     double flown_m) {
    glideslope::world::Geodetic eye = at;
    glideslope::world::Geodetic look = toward.value_or(at);
    if (route) {
        const glideslope::world::GreatCircle way{at, *route};
        eye = way.at(flown_m);
        look = way.at(flown_m + 30000.0);
        look.height_m = 0.0;
    }
    glideslope::gfx::Camera camera = glideslope::gfx::look_at(
        glideslope::world::to_ecef(eye), glideslope::world::to_ecef(look));
    camera.near_m = 1.0;
    return camera;
}

// **What a --route's eye saw.** The eye moves on to its next place only once a
// tile is drawn where it looks - where the middle of its view meets the
// ground, 30 km ahead - so at every place along the route terrain was drawn
// ahead of it; the frames it waited, and the longest wait, say how far the
// streaming was behind it. A wait past
// `longest_wait` is given up, said, and fails the run: nothing is coming.
struct RouteTally {
    static constexpr std::chrono::seconds longest_wait{600};

    long places = 0;
    long frames = 0;
    long waited = 0;
    double longest_wait_s = 0.0;
    double longest_wait_at_m = 0.0;
    std::optional<std::chrono::steady_clock::time_point> waiting_since;
    std::map<std::size_t, long> at_level;
    std::size_t most_bytes = 0;
    std::size_t let_go = 0;
    long long most_memory = -1;
    // **Flown without waiting** (add_flown): the metres flown with no tile
    // drawn where the eye looks, the longest stretch of them and where it
    // ended, and the frames; and how long the first terrain took, before
    // which the eye does not move, as a flight begins on ground drawn.
    double unseen_m = 0.0;
    double unseen_now_m = 0.0;
    double longest_unseen_m = 0.0;
    double longest_unseen_at_m = 0.0;
    long unseen_frames = 0;
    double first_terrain_s = 0.0;

    // **The world's buildings along the way**, if any are stood: the most held
    // at once, and the last counts, which say how many were had and let go.
    std::size_t most_buildings_held = 0;
    std::size_t most_buildings_bytes = 0;
    std::optional<glideslope::gfx::BuildingTiles::Counts> buildings;

    void add_buildings(const glideslope::gfx::BuildingTiles::Counts& counts) {
        most_buildings_held = std::max(most_buildings_held, counts.held);
        most_buildings_bytes = std::max(most_buildings_bytes, counts.held_bytes);
        buildings = counts;
    }

    void say_buildings() const {
        if (!buildings) {
            return;
        }
        std::printf("glideslope: buildings along the route: %zu tiles of %zu bytes had, "
                    "%zu of %zu bytes let go; %zu tiles held at once at most, and %zu "
                    "bytes; %zu failed (%zu of them downloading)\n",
                    buildings->held + buildings->let_go,
                    buildings->held_bytes + buildings->let_go_bytes, buildings->let_go,
                    buildings->let_go_bytes, most_buildings_held, most_buildings_bytes,
                    buildings->failed, buildings->failed_downloading);
        std::fflush(stdout);
    }

    // This frame's tiles, `flown_m` along: true if the eye may move on - once
    // terrain is drawn where it looks, and every tile of buildings in range
    // has been had, or has failed.
    bool add(double flown_m, const glideslope::gfx::TerrainTiles::Counts& counts) {
        ++frames;
        most_bytes = std::max(most_bytes, counts.bytes);
        let_go = counts.let_go;
        const auto now = std::chrono::steady_clock::now();
        if (!counts.at_centre || (buildings && buildings->pending > 0)) {
            ++waited;
            if (!waiting_since) {
                waiting_since = now;
            }
            return false;
        }
        if (waiting_since) {
            const double s = std::chrono::duration<double>(now - *waiting_since).count();
            if (s > longest_wait_s) {
                longest_wait_s = s;
                longest_wait_at_m = flown_m;
            }
            waiting_since.reset();
        }
        ++places;
        ++at_level[*counts.at_centre];
        return true;
    }

    // This frame's tiles, `flown_m` along after `moved_m` this frame, flown
    // without waiting.
    void add_flown(double flown_m, double moved_m,
                   const glideslope::gfx::TerrainTiles::Counts& counts) {
        ++frames;
        most_bytes = std::max(most_bytes, counts.bytes);
        let_go = counts.let_go;
        if (!counts.at_centre) {
            ++unseen_frames;
            unseen_m += moved_m;
            unseen_now_m += moved_m;
            if (unseen_now_m > longest_unseen_m) {
                longest_unseen_m = unseen_now_m;
                longest_unseen_at_m = flown_m;
            }
            return;
        }
        unseen_now_m = 0.0;
        ++places;
        ++at_level[*counts.at_centre];
    }

    static bool given_up_before_flying(std::chrono::steady_clock::time_point began) {
        return std::chrono::steady_clock::now() - began >= longest_wait;
    }

    bool given_up() const {
        return waiting_since &&
               std::chrono::steady_clock::now() - *waiting_since >= longest_wait;
    }

    std::string levels_said() const {
        std::string levels;
        for (const auto& [level, n] : at_level) {
            levels += (levels.empty() ? "" : ", ") + std::to_string(n) + " at level " +
                      std::to_string(level);
        }
        return levels.empty() ? "nothing" : levels;
    }

    void say(const glideslope::world::GreatCircle& way, std::int64_t step_m,
             long long bound) const {
        const std::string levels = levels_said();
        const double length = way.length_m();
        std::printf("glideslope: the route from %.4f,%.4f to %.4f,%.4f, %.1f km, flown "
                    "through %ld places %lld m apart (%ld asked), terrain drawn where the eye "
                    "looks at each; %ld frames drawn, %ld of them waiting for it or for "
                    "buildings, the longest "
                    "wait %.1f s, %.1f km on; there %s; the tiles held %zu bytes at "
                    "most (let go past %lld), %zu tiles let go; the process held %lld "
                    "bytes at most\n",
                    way.from.latitude_deg, way.from.longitude_deg, way.to.latitude_deg,
                    way.to.longitude_deg, length / 1000.0, places,
                    static_cast<long long>(step_m),
                    static_cast<long>(std::ceil(length / static_cast<double>(step_m))) + 1,
                    frames, waited, longest_wait_s, longest_wait_at_m / 1000.0,
                    levels.c_str(), most_bytes, bound, let_go, most_memory);
        std::fflush(stdout);
    }

    void say_flown(const glideslope::world::GreatCircle& way, double speed_mps,
                   long long bound) const {
        const std::string levels = levels_said();
        std::printf("glideslope: the route from %.4f,%.4f to %.4f,%.4f, %.1f km, flown "
                    "at %.1f m/s without waiting, from its first terrain %.1f s on: "
                    "terrain drawn where the eye looks on %ld of %ld frames; %.1f km of "
                    "the way without it, the longest stretch %.1f km, ending %.1f km on; "
                    "there %s; the tiles held %zu bytes at most (let go past %lld), %zu "
                    "tiles let go; the process held %lld bytes at most\n",
                    way.from.latitude_deg, way.from.longitude_deg, way.to.latitude_deg,
                    way.to.longitude_deg, way.length_m() / 1000.0, speed_mps,
                    first_terrain_s, frames - unseen_frames, frames, unseen_m / 1000.0,
                    longest_unseen_m / 1000.0, longest_unseen_at_m / 1000.0,
                    levels.c_str(), most_bytes, bound, let_go, most_memory);
        std::fflush(stdout);
    }
};

std::optional<std::array<double, 3>> parse_triple(std::string_view text) {
    std::array<double, 3> values{};
    const std::string copy(text);
    const char* at = copy.c_str();
    for (std::size_t i = 0; i < 3; ++i) {
        char* end = nullptr;
        values[i] = std::strtod(at, &end);
        if (end == at || *end != (i < 2 ? ',' : '\0')) {
            return std::nullopt;
        }
        at = end + 1;
    }
    return values;
}

} // namespace

// What a run told to stop says, and the status it ends with: 128 and the
// signal's number (platform/stop.hpp).
static int stopped() {
    std::fputs("glideslope: stopped, as it was told to\n", stderr);
    return glideslope::platform::stop_status();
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
    // Before anything that can log: Cesium Native's log belongs on standard
    // error, not in the middle of a --trace line. See gfx/terrain_tiles.hpp.
    glideslope::gfx::log_to_standard_error();
    const std::vector<std::string_view> args(argv + 1, argv + argc);
    Options o;
    bool shot_at_given = false;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string_view a = args[i];
        const bool has_value = i + 1 < args.size();
        bool ok = true;
        if (a == "--version") {
            const std::string_view v = glideslope::sim::version();
            std::printf("glideslope %.*s\n", static_cast<int>(v.size()), v.data());
            return 0;
        } else if (a == "--help") {
            usage(stdout);
            return 0;
        } else if (a == "--headless") {
            o.headless = true;
        } else if (a == "--no-sound") {
            o.sound = false;
        } else if (a == "--online") {
            o.online = true;
        } else if (a == "--server" && i + 2 < args.size()) {
            o.server = std::string(args[i + 1]) + ":" + std::string(args[i + 2]);
            i += 2;
        } else if (a == "--server-key" && has_value) {
            o.server_key = std::string(args[++i]);
        } else if (a == "--player-key" && has_value) {
            o.player_key = std::string(args[++i]);
        } else if (a == "--stdout" && has_value) {
            // **A test's**: what this program says goes to a file, so that
            // a test running it beside others (whose standard output feeds
            // the next one's input) can read it.
            if (!glideslope::platform::stdout_to_file(std::string(args[++i]))) {
                std::fprintf(stderr, "glideslope: cannot open the file --stdout names\n");
                return 2;
            }
        } else if (a == "--trace") {
            o.trace = true;
        } else if (a == "--gpu-driver" && has_value) {
            o.driver = std::string(args[++i]);
        } else if (a == "--shot" && has_value) {
            o.shot = std::string(args[++i]);
        } else if (a == "--shot-at" && has_value) {
            const auto tick = parse_integer(args[++i]);
            ok = tick && *tick >= 0 && o.shot_frame == 0 && o.shot_frames_after_terrain == 0;
            o.shot_at = tick.value_or(0);
            shot_at_given = true;
        } else if (a == "--shot-frame" && has_value) {
            const auto frame = parse_integer(args[++i]);
            ok = frame && *frame >= 1 && !shot_at_given && o.shot_frames_after_terrain == 0;
            o.shot_frame = frame.value_or(0);
            // Two ticks a frame, so the frame counted is shot at this tick.
            o.shot_at = 2 * o.shot_frame;
        } else if (a == "--shot-frames-after-terrain" && has_value) {
            const auto frames = parse_integer(args[++i]);
            ok = frames && *frames >= 1 && !shot_at_given && o.shot_frame == 0;
            o.shot_frames_after_terrain = frames.value_or(0);
            // Not yet: the tick is set once the view's terrain has loaded.
            o.shot_at = std::numeric_limits<std::int64_t>::max() / 4;
        } else if (a == "--memory-every" && has_value) {
            const auto every = parse_integer(args[++i]);
            ok = every && *every >= 1;
            o.memory_every = every.value_or(0);
        } else if (a == "--size" && has_value) {
            const auto size = parse_size(args[++i]);
            ok = size.has_value();
            if (size) {
                o.width = (*size)[0];
                o.height = (*size)[1];
            }
        } else if (a == "--screen" && has_value) {
            o.screen = std::string(args[++i]);
            ok = o.screen == "flight" || o.screen == "terrain" || o.screen == "sky" ||
                 o.screen == "origin" || o.screen == "depth";
        } else if (a == "--at" && has_value) {
            const auto g = parse_triple(args[++i]);
            ok = g && (*g)[0] >= -90.0 && (*g)[0] <= 90.0 && (*g)[1] >= -180.0 &&
                 (*g)[1] <= 180.0;
            if (ok) {
                o.at = glideslope::world::Geodetic{(*g)[0], (*g)[1], (*g)[2]};
            }
        } else if (a == "--weather" && has_value) {
            o.weather_station = std::string(args[++i]);
            ok = o.weather_station == glideslope::client::weather_around ||
                 (o.weather_station.size() == 4 &&
                 std::all_of(
                     o.weather_station.begin(), o.weather_station.end(), [](char c) {
                         return std::isalnum(static_cast<unsigned char>(c)) != 0;
                     }));
        } else if (a == "--metar" && has_value) {
            o.metar = std::string(args[++i]);
            try {
                glideslope::world::parse_metar(o.metar);
            } catch (const glideslope::world::MetarError&) {
                ok = false;
            }
        } else if (a == "--metar-then" && has_value) {
            o.metar_then = std::string(args[++i]);
            try {
                glideslope::world::parse_metar(o.metar_then);
            } catch (const glideslope::world::MetarError&) {
                ok = false;
            }
        } else if (a == "--metar-then-at" && has_value) {
            const std::string text(args[++i]);
            char* end = nullptr;
            o.metar_then_at_s = std::strtod(text.c_str(), &end);
            ok = *end == '\0' && o.metar_then_at_s >= 0.0;
        } else if (a == "--station" && has_value) {
            const std::string text(args[++i]);
            char* end = nullptr;
            const double lat = std::strtod(text.c_str(), &end);
            ok = *end == ',';
            if (ok) {
                const char* rest = end + 1;
                const double lon = std::strtod(rest, &end);
                ok = end != rest && *end == '\0' && lat >= -90.0 && lat <= 90.0 &&
                     lon >= -180.0 && lon <= 180.0;
                o.station = std::array<double, 2>{lat, lon};
            }
        } else if (a == "--aircraft" && has_value) {
            o.aircraft = std::string(args[++i]);
            o.aircraft_given = true;
        } else if (a == "--loading" && has_value) {
            o.loading = std::string(args[++i]);
        } else if (a == "--mismatch" && has_value) {
            o.mismatch = std::string(args[++i]);
        } else if (a == "--terrain" && has_value) {
            o.terrain_provider = std::string(args[++i]);
        } else if (a == "--view" && has_value) {
            o.view = std::string(args[++i]);
        } else if (a == "--show-help") {
            o.show_help = true;
        } else if (a == "--checklist" && has_value) {
            o.checklist = std::string(args[++i]);
        } else if (a == "--hold-stick" && has_value) {
            const std::string text(args[++i]);
            std::array<double, 3> held{};
            const char* at = text.c_str();
            for (std::size_t k = 0; k < 3 && ok; ++k) {
                char* end = nullptr;
                held[k] = std::strtod(at, &end);
                ok = end != at && held[k] >= -1.0 && held[k] <= 1.0 &&
                     (k < 2 ? *end == ',' : *end == '\0');
                at = end + 1;
            }
            o.hold_stick = held;
        } else if (a == "--draw-aircraft" && has_value) {
            const std::string_view value = args[++i];
            ok = value == "on" || value == "off";
            o.draw_aircraft = value == "on";
        } else if (a == "--quit-once" && has_value) {
            o.quit_once = std::string(args[++i]);
        } else if (a == "--quit-at" && has_value) {
            const auto tick = parse_integer(args[++i]);
            ok = tick && *tick >= 1;
            o.quit_at = tick.value_or(-1);
        } else if (a == "--restation" && has_value) {
            const std::string text(args[++i]);
            char* end = nullptr;
            o.restation_m = std::strtod(text.c_str(), &end);
            ok = end != text.c_str() && *end == '\0' && *o.restation_m >= 1000.0;
        } else if (a == "--weather-refresh" && has_value) {
            const std::string text(args[++i]);
            char* end = nullptr;
            o.weather_refresh_s = std::strtod(text.c_str(), &end);
            o.weather_refresh_given = true;
            ok = end != text.c_str() && *end == '\0' && o.weather_refresh_s >= 1.0;
        } else if (a == "--done" && has_value) {
            o.done = std::string(args[++i]);
        } else if (a == "--after-ready" && has_value) {
            o.after_ready = std::string(args[++i]);
        } else if (a == "--slow-start" && has_value) {
            o.slow_start_s = std::strtod(std::string(args[++i]).c_str(), nullptr);
        } else if (a == "--stopped-sending" && i + 2 < args.size()) {
            o.stopped_sending_at_s = std::strtod(std::string(args[i + 1]).c_str(), nullptr);
            o.stopped_sending_ms = std::strtod(std::string(args[i + 2]).c_str(), nullptr);
            ok = o.stopped_sending_at_s >= 0.0 && o.stopped_sending_ms > 0.0 &&
                 o.stopped_sending_ms <= 60000.0;
            i += 2;
        } else if (a == "--slow-frames" && has_value) {
            // A number of milliseconds above nought, or refused: a word
            // read as nought held nothing, and the test it was for passed
            // without testing.
            const std::string text(args[++i]);
            char* end = nullptr;
            o.slow_frames_ms = std::strtod(text.c_str(), &end);
            ok = end != text.c_str() && *end == '\0' && o.slow_frames_ms > 0.0 &&
                 o.slow_frames_ms <= 60000.0;
            if (!ok) {
                std::fprintf(stderr,
                             "glideslope: --slow-frames wants milliseconds, above nought "
                             "and at most 60000, not '%s'\n",
                             text.c_str());
            }
        } else if (a == "--ticks-behind" && has_value) {
            // A whole number of ticks, 1 to 120 - or refused, as a word read
            // as nought built nothing.
            const std::string text(args[++i]);
            char* end = nullptr;
            const long n = std::strtol(text.c_str(), &end, 10);
            ok = end != text.c_str() && *end == '\0' && n >= 1 && n <= 120;
            o.ticks_behind = ok ? static_cast<int>(n) : 0;
            if (!ok) {
                std::fprintf(stderr,
                             "glideslope: --ticks-behind wants a whole number of ticks, 1 to "
                             "120, not '%s'\n",
                             text.c_str());
            }
        } else if (a == "--ride-along") {
            o.ride_along = true;
        } else if (a == "--ride-along-person") {
            o.ride_along = true;
            o.ride_along_person = true;
        } else if (a == "--shot-ridden" && has_value) {
            o.shot_ridden = std::string(args[++i]);
        } else if (a == "--late-update-after-take-over") {
            o.late_update_after_take_over = true;
        } else if (a == "--test-take-overs-sent-late") {
            o.take_overs_sent_late = true;
        } else if (a == "--test-stovl-at-once") {
            o.stovl_at_once = true;
        } else if (a == "--test-spend-requests-first") {
            o.spend_requests_first = true;
        } else if (a == "--test-levers-unsaid") {
            o.levers_unsaid = true;
        } else if (a == "--test-levers-unsaid-asks" && has_value) {
            const auto asks = parse_integer(args[++i]);
            ok = asks && *asks > 0 && *asks < 1000;
            o.levers_unsaid_asks = ok ? static_cast<unsigned>(*asks) : 0U;
        } else if (a == "--test-levers-read-late" && has_value) {
            // 1 to 1000 ms, or refused: a hold read as nought built nothing.
            const auto ms = parse_integer(args[++i]);
            ok = ms && *ms > 0 && *ms <= 1000;
            o.levers_read_late_ms = ok ? static_cast<int>(*ms) : 0;
        } else if (a == "--test-law-words-together" && has_value) {
            // 2 to 20, or refused: one word is what is heard anyway.
            const auto words = parse_integer(args[++i]);
            ok = words && *words >= 2 && *words <= 20;
            o.law_words_together = ok ? static_cast<std::size_t>(*words) : 0U;
        } else if (a == "--test-copilot-wait" && has_value) {
            // 1 to 300 s, or refused: a word read as nought waited for
            // nothing, and a copilot's test would pass on its first frame.
            const std::string text(args[++i]);
            const auto secs = parse_integer(text);
            ok = secs && *secs >= 1 && *secs <= 300;
            o.copilot_wait_s = ok ? static_cast<int>(*secs) : 300;
            if (!ok) {
                std::fprintf(stderr,
                             "glideslope: --test-copilot-wait wants whole seconds, 1 to 300, "
                             "not '%s'\n",
                             text.c_str());
            }
        } else if (a == "--test-given-unsaid") {
            o.given_unsaid = true;
        } else if (a == "--test-pilot") {
            o.test_pilot = true;
        } else if (a == "--test-pilot-gear" && has_value) {
            const std::string gear(args[++i]);
            ok = gear == "up" || gear == "down";
            o.test_pilot_gear = gear == "down" ? 1.0 : 0.0;
        } else if (a == "--unpaced") {
            o.unpaced = true;
        } else if (a == "--press-a-with-take-over") {
            o.press_a_with_take_over = true;
        } else if (a == "--take-over-own") {
            o.take_over_own = true;
        } else if (a == "--take-over-as-her-gear-goes-up") {
            o.take_over_as_gear_goes_up = true;
        } else if (a == "--take-over-when-hovering") {
            o.take_over_when_hovering = true;
        } else if (a == "--take-over-when-under" && has_value) {
            o.take_over_when_under_mps = std::strtod(std::string(args[++i]).c_str(), nullptr);
        } else if (a == "--watches-before-take-over" && has_value) {
            o.watches_before_take_over =
                std::clamp(std::atoi(std::string(args[++i]).c_str()), 0, 100);
        } else if (a == "--take-over-after" && has_value) {
            o.take_over_after_s.push_back(
                std::strtod(std::string(args[++i]).c_str(), nullptr));
        } else if (a == "--copilot" && has_value) {
            o.copilot_task = std::string(args[++i]);
        } else if (a == "--copilot-provider" && has_value) {
            o.copilot_provider = std::string(args[++i]);
            o.copilot_provider_given = true;
        } else if (a == "--copilot-model" && has_value) {
            o.copilot_model = std::string(args[++i]);
            o.copilot_provider_given = true;
        } else if (a == "--hand-over-model" && has_value) {
            try {
                o.hand_over_model = glideslope::frontend::read_hand_over_model(args[++i]);
            } catch (const std::invalid_argument& e) {
                std::fprintf(stderr, "glideslope: %s\n", e.what());
                ok = false;
            }
        } else if (a == "--copilot-playback" && has_value) {
            o.copilot_playback = std::string(args[++i]);
        } else if (a == "--copilot-after" && has_value) {
            o.copilot_after_s = std::strtod(std::string(args[++i]).c_str(), nullptr);
        } else if (a == "--learnt-landing-after" && has_value) {
            o.learnt_landing_after_s = std::strtod(std::string(args[++i]).c_str(), nullptr);
        } else if (a == "--press-after" && i + 2 < args.size()) {
            const double at_s = std::strtod(std::string(args[++i]).c_str(), nullptr);
            const std::string key(args[++i]);
            if (key.size() != 1 || key[0] < 'A' || key[0] > 'Z') {
                std::fprintf(stderr, "glideslope: --press-after S KEY: KEY is a letter, A to Z\n");
                return 2;
            }
            // Kept in the order they are made, whatever order they are
            // given in: a press made late delays those after it.
            const std::pair<double, SDL_Scancode> press{
                at_s, static_cast<SDL_Scancode>(SDL_SCANCODE_A + (key[0] - 'A'))};
            o.presses.insert(std::upper_bound(o.presses.begin(), o.presses.end(), press,
                                              [](const auto& a_press, const auto& b_press) {
                                                  return a_press.first < b_press.first;
                                              }),
                             press);
        } else if (a == "--test-nan-at" && has_value) {
            const std::string text(args[++i]);
            char* end = nullptr;
            o.nan_at = std::strtoll(text.c_str(), &end, 10);
            ok = end != text.c_str() && *end == '\0' && o.nan_at >= 0;
        } else if (a == "--test-nan-words-at" && has_value) {
            const std::string text(args[++i]);
            char* end = nullptr;
            o.nan_words_at = std::strtoll(text.c_str(), &end, 10);
            ok = end != text.c_str() && *end == '\0' && o.nan_words_at >= 0;
        } else if (a == "--test-nan-words-for" && has_value) {
            const std::string text(args[++i]);
            char* end = nullptr;
            const double s_for = std::strtod(text.c_str(), &end);
            ok = end != text.c_str() && *end == '\0' && s_for > 0.0 && s_for <= 3600.0;
            if (ok) {
                o.nan_words_for = static_cast<std::int64_t>(std::llround(
                    s_for * static_cast<double>(glideslope::sim::steps_per_second)));
            }
        } else if (a == "--hand-over-after" && has_value) {
            o.hand_over_after_s = std::strtod(std::string(args[++i]).c_str(), nullptr);
        } else if (a == "--stall-after" && has_value) {
            o.stall_after_s = std::strtod(std::string(args[++i]).c_str(), nullptr);
        } else if (a == "--shot-once-joined-again") {
            o.shot_once_joined_again = true;
        } else if (a == "--shot-once-back") {
            o.shot_once_back = true;
        } else if (a == "--connect-wait" && has_value) {
            o.connect_wait_s = std::strtod(std::string(args[++i]).c_str(), nullptr);
            if (!(*o.connect_wait_s > 0.0)) {
                std::fputs("glideslope: --connect-wait wants seconds, more than 0\n", stderr);
                return 2;
            }
        } else if (a == "--shot-waiting" && has_value) {
            o.shot_waiting = std::string(args[++i]);
        } else if (a == "--lesson" && has_value) {
            o.lesson = std::string(args[++i]);
        } else if (a == "--shot-lesson" && has_value) {
            o.shot_lesson = std::string(args[++i]);
        } else if (a == "--quit-once-lesson-over") {
            o.quit_once_lesson_over = true;
        } else if (a == "--test-lesson-pilot" && has_value) {
            o.test_lesson_pilot = std::string(args[++i]);
            if (!glideslope::frontend::lesson_test_hand(o.test_lesson_pilot)) {
                std::fprintf(stderr,
                             "glideslope: --test-lesson-pilot wants well, badly or steady, "
                             "not '%s'\n",
                             o.test_lesson_pilot.c_str());
                return 2;
            }
        } else if (a == "--test-lesson-pilot-for" && has_value) {
            o.test_lesson_pilot_for_s = std::strtod(std::string(args[++i]).c_str(), nullptr);
            if (!(o.test_lesson_pilot_for_s > 0.0)) {
                std::fputs("glideslope: --test-lesson-pilot-for wants seconds above 0\n",
                           stderr);
                return 2;
            }
        } else if (a == "--test-lesson-states" && has_value) {
            o.test_lesson_states = std::string(args[++i]);
        } else if (a == "--shot-once-landed") {
            o.shot_once_landed = true;
        } else if (a == "--shot-once-corrected" && has_value) {
            o.shot_once_corrected_m = std::strtod(std::string(args[++i]).c_str(), nullptr);
            if (!(o.shot_once_corrected_m > 0.0)) {
                std::fputs("glideslope: --shot-once-corrected wants metres, more than 0\n",
                           stderr);
                return 2;
            }
        } else if (a == "--take-back-after" && has_value) {
            o.take_back_after_s = std::strtod(std::string(args[++i]).c_str(), nullptr);
        } else if (a == "--take-back-once" && has_value) {
            o.take_back_once = std::string(args[++i]);
        } else if (a == "--next-model-after" && has_value) {
            o.next_model_after_s.push_back(
                std::strtod(std::string(args[++i]).c_str(), nullptr));
        } else if (a == "--next-aircraft-after" && has_value) {
            o.next_aircraft_after_s.push_back(
                std::strtod(std::string(args[++i]).c_str(), nullptr));
        } else if (a == "--on-ground") {
            o.on_ground = true;
        } else if (a == "--attitude" && has_value) {
            const auto g = parse_triple(args[++i]);
            ok = g && std::abs((*g)[0]) < 90.0 && std::abs((*g)[1]) <= 180.0 &&
                 (*g)[2] >= 0.0 && (*g)[2] < 360.0;
            if (ok) {
                o.attitude = *g;
            }
        } else if (a == "--autopilot") {
            o.autopilot = true;
        } else if (a == "--plan" && has_value) {
            o.plan = std::string(args[++i]);
        } else if (a == "--test-terrain-cell") {
            o.test_terrain_cell = true;
        } else if (a == "--test-imagery-wedge") {
            o.test_imagery_wedge = true;
        } else if (a == "--test-imagery-out-of-order") {
            o.test_imagery_out_of_order = true;
        } else if (a == "--test-imagery-late") {
            o.test_imagery_late = true;
        } else if (a == "--test-say-air" && i + 2 < args.size()) {
            o.say_air_points = std::string(args[++i]);
            o.say_air = std::string(args[++i]);
        } else if (a == "--test-imagery-url" && has_value) {
            o.test_imagery_url = std::string(args[++i]);
            ok = !o.test_imagery_url.empty();
        } else if (a == "--imagery" && has_value) {
            const std::string_view value = args[++i];
            ok = value == "on" || value == "off";
            o.imagery = value == "on";
        } else if (a == "--buildings" && has_value) {
            const std::string_view value = args[++i];
            ok = value == "on" || value == "off";
            o.buildings = value == "on";
        } else if (a == "--microburst" && has_value) {
            const std::string text(args[++i]);
            char* end = nullptr;
            glideslope::world::Microburst burst;
            burst.latitude_deg = std::strtod(text.c_str(), &end);
            ok = *end == ',';
            if (ok) {
                const char* rest = end + 1;
                burst.longitude_deg = std::strtod(rest, &end);
                ok = end != rest && *end == '\0' && burst.latitude_deg >= -90.0 &&
                     burst.latitude_deg <= 90.0 && burst.longitude_deg >= -180.0 &&
                     burst.longitude_deg <= 180.0;
            }
            o.microbursts.push_back(burst);
        } else if (a == "--toward" && has_value) {
            const auto g = parse_triple(args[++i]);
            ok = g && (*g)[0] >= -90.0 && (*g)[0] <= 90.0 && (*g)[1] >= -180.0 &&
                 (*g)[1] <= 180.0;
            if (ok) {
                o.toward = glideslope::world::Geodetic{(*g)[0], (*g)[1], (*g)[2]};
            }
        } else if (a == "--route" && has_value) {
            const auto g = parse_triple(args[++i]);
            ok = g && (*g)[0] >= -90.0 && (*g)[0] <= 90.0 && (*g)[1] >= -180.0 &&
                 (*g)[1] <= 180.0;
            if (ok) {
                o.route = glideslope::world::Geodetic{(*g)[0], (*g)[1], (*g)[2]};
            }
        } else if (a == "--route-speed" && has_value) {
            const std::string text(args[++i]);
            char* end = nullptr;
            const double speed = std::strtod(text.c_str(), &end);
            ok = end != text.c_str() && *end == '\0' && speed > 0.0 && speed <= 100000.0;
            o.route_speed_mps = speed;
        } else if (a == "--terrain-cache-mib" && has_value) {
            const auto mib = parse_integer(args[++i]);
            ok = mib && *mib >= 1 && *mib <= 65536;
            o.terrain_cached_bytes = mib.value_or(0) * 1024LL * 1024LL;
        } else if (a == "--route-step" && has_value) {
            const auto step = parse_integer(args[++i]);
            ok = step && *step >= 1;
            o.route_step_m = step.value_or(0);
            o.route_step_given = true;
        } else if (a == "--at-ecef" && has_value) {
            const auto e = parse_triple(args[++i]);
            ok = e.has_value();
            if (ok) {
                o.at_ecef = glideslope::world::Ecef{(*e)[0], (*e)[1], (*e)[2]};
            }
        } else {
            ok = false;
        }
        if (!ok) {
            usage(stderr);
            return 2;
        }
    }
    // **One copilot**, planned by one model: the hand-over's, when one is
    // chosen, which C asks too.
    if (!o.hand_over_model.provider.empty() && o.copilot_provider_given) {
        std::fputs("glideslope: --hand-over-model chooses the copilot's model: not with "
                   "--copilot-provider or --copilot-model\n",
                   stderr);
        return 2;
    }
    // The copilot's own model, which C asks when no hand-over model is
    // chosen - with M, in flight, as well as at start.
    const std::string own_copilot_provider = o.copilot_provider;
    const std::string own_copilot_model = o.copilot_model;
    if (!o.hand_over_model.provider.empty()) {
        o.copilot_provider = o.hand_over_model.provider;
        o.copilot_model = o.hand_over_model.model;
    }
    // A lessons screen shot ends the run by its own event, the lesson over;
    // a --route, at its end.
    if (o.headless && o.shot.empty() && !o.route &&
        !(!o.shot_lesson.empty() && (o.quit_once_lesson_over || !o.test_lesson_states.empty()))) {
        std::fputs("glideslope: --headless needs --shot, or it has nothing to show\n",
                   stderr);
        return 2;
    }
    // **Written as the program ends** (`--done`), after everything else in
    // it has gone - the goodbye said - whichever way it returns.
    struct DoneWhenGone {
        std::string path;
        ~DoneWhenGone() {
            if (!path.empty()) {
                std::ofstream(path) << "gone\n";
            }
        }
    } const done_when_gone{o.done};
    if (o.shot_frame > 0 && (o.shot.empty() || o.online || !o.server.empty())) {
        std::fputs("glideslope: --shot-frame is a frame of a --shot flown alone\n", stderr);
        return 2;
    }
    if (o.shot_frames_after_terrain > 0 && (o.shot.empty() || o.online || !o.server.empty())) {
        std::fputs("glideslope: --shot-frames-after-terrain is a frame of a --shot flown "
                   "alone\n",
                   stderr);
        return 2;
    }
    if (o.shot_once_corrected_m > 0.0 &&
        (o.shot.empty() || (o.server.empty() && !o.online))) {
        std::fputs("glideslope: --shot-once-corrected holds a --shot flown on a server\n",
                   stderr);
        return 2;
    }
    if (o.shot_once_landed && (o.shot.empty() || (o.server.empty() && !o.online))) {
        std::fputs("glideslope: --shot-once-landed holds a --shot flown on a server\n", stderr);
        return 2;
    }
    if (o.shot_once_back && (o.shot.empty() || (o.server.empty() && !o.online))) {
        std::fputs("glideslope: --shot-once-back holds a --shot flown on a server\n", stderr);
        return 2;
    }
    if (o.shot_once_joined_again && (o.shot.empty() || (o.server.empty() && !o.online))) {
        std::fputs("glideslope: --shot-once-joined-again holds a --shot flown on a server\n",
                   stderr);
        return 2;
    }
    if (!o.microbursts.empty() && o.weather_station.empty()) {
        std::fputs("glideslope: a --microburst is put into --weather\n", stderr);
        return 2;
    }
    if (o.restation_m && o.weather_station != glideslope::client::weather_around) {
        std::fputs("glideslope: --restation is how far she flies before the stations around "
                   "her are looked for again, with --weather around\n",
                   stderr);
        return 2;
    }
    if (!o.microbursts.empty() && o.weather_station == glideslope::client::weather_around) {
        std::fputs("glideslope: a --microburst is put into one station's --weather, not "
                   "the stations around\n",
                   stderr);
        return 2;
    }
    if (!o.quit_once.empty() && o.quit_at <= 0) {
        std::fputs("glideslope: --quit-once holds a --quit-at\n", stderr);
        return 2;
    }
    // A shot counted from the terrain's load has no tick yet to be before.
    if (o.quit_at > 0 &&
        (o.shot.empty() || o.quit_at >= o.shot_at || o.shot_frames_after_terrain > 0)) {
        std::fputs("glideslope: --quit-at is a tick before a --shot's\n", stderr);
        return 2;
    }
    if (o.weather_refresh_given && o.weather_station.empty()) {
        std::fputs("glideslope: --weather-refresh is how often --weather is fetched again\n",
                   stderr);
        return 2;
    }
    if (!o.weather_station.empty() && (o.online || !o.server.empty())) {
        std::fputs("glideslope: on a server the server's weather is flown, not --weather\n",
                   stderr);
        return 2;
    }
    if (o.screen != "flight" && !o.weather_station.empty()) {
        std::fputs("glideslope: only the flight has --weather\n", stderr);
        return 2;
    }
    if (!o.metar_then.empty() && o.metar.empty()) {
        std::fputs("glideslope: --metar-then blends into --metar's sky; give both\n",
                   stderr);
        return 2;
    }
    if (o.screen != "terrain" && !o.metar.empty()) {
        std::fputs("glideslope: only the terrain screen has --metar; the flight has "
                   "--weather\n",
                   stderr);
        return 2;
    }
    if (o.screen != "flight" && (o.autopilot || !o.plan.empty())) {
        std::fputs("glideslope: only the flight has --autopilot and --plan\n", stderr);
        return 2;
    }
    if (o.screen != "flight" && (o.aircraft != "c172p" || o.on_ground ||
                                 o.view != "cockpit")) {
        std::fputs("glideslope: only the flight has --aircraft, --on-ground and "
                   "--view\n",
                   stderr);
        return 2;
    }
    if (!glideslope::gfx::provider_named(o.terrain_provider)) {
        std::fprintf(stderr,
                     "glideslope: there is no terrain %s; there is %s\n",
                     o.terrain_provider.c_str(),
                     glideslope::gfx::provider_names().c_str());
        return 2;
    }
    if (!glideslope::gfx::view_named(o.view)) {
        std::fprintf(stderr, "glideslope: there is no view %s; there is %s\n",
                     o.view.c_str(), glideslope::gfx::view_names().c_str());
        return 2;
    }
    glideslope::sim::Phase checklist_phase{};
    if (!o.checklist.empty() && !glideslope::sim::phase_of(o.checklist, checklist_phase)) {
        std::string phases;
        for (const glideslope::sim::Phase phase : glideslope::sim::all_phases()) {
            phases += (phases.empty() ? "" : ", ") + glideslope::sim::phase_name(phase);
        }
        std::fprintf(stderr,
                     "glideslope: there is no phase of flight %s; there is %s\n",
                     o.checklist.c_str(), phases.c_str());
        return 2;
    }
    if (o.attitude && (o.screen != "flight" || o.on_ground || !o.plan.empty())) {
        std::fputs("glideslope: --attitude is a flight's begun in the air, without a plan\n",
                   stderr);
        return 2;
    }
    if (o.on_ground && (o.autopilot || !o.plan.empty())) {
        std::fputs("glideslope: the AI cannot take off; --on-ground is flown by the pilot\n",
                   stderr);
        return 2;
    }
    if (o.screen == "flight") {
        const auto catalogue =
            glideslope::sim::read_catalogue(glideslope::platform::data_directory());
        const bool known = std::any_of(catalogue.begin(), catalogue.end(),
                                       [&](const auto& e) { return e.id == o.aircraft; });
        if (!known) {
            std::string ids;
            for (const auto& e : catalogue) {
                ids += (ids.empty() ? "" : ", ") + e.id;
            }
            std::fprintf(stderr, "glideslope: the data holds no aircraft %s; it holds %s\n",
                         o.aircraft.c_str(), ids.c_str());
            return 2;
        }
        if (!o.loading.empty() &&
            !glideslope::sim::named_loading(
                glideslope::platform::data_directory(),
                glideslope::sim::find_aircraft(glideslope::platform::data_directory(), o.aircraft)
                    .model,
                o.loading)) {
            std::fprintf(stderr, "glideslope: the %s's figures name no loading %s\n",
                         o.aircraft.c_str(), o.loading.c_str());
            return 2;
        }
    }
    if (o.screen != "flight" && !o.loading.empty()) {
        std::fputs("glideslope: only the flight has --loading\n", stderr);
        return 2;
    }
    // A loading is her loading: asked of the aeroplane given, never of the
    // default one unsaid, and never dropped from a server's ask.
    if (!o.loading.empty() && !o.aircraft_given) {
        std::fputs("glideslope: --loading is asked with --aircraft\n", stderr);
        return 2;
    }
    if (o.station && o.metar.empty()) {
        std::fputs("glideslope: --station says where a --metar is observed\n", stderr);
        return 2;
    }
    if ((o.screen == "terrain") != (o.at && (o.toward.has_value() != o.route.has_value()))) {
        std::fputs("glideslope: the terrain screen, and only it, looks from --at "
                   "--toward, or flies from --at along a --route\n",
                   stderr);
        return 2;
    }
    if (o.route_speed_mps && (!o.route || o.route_step_given)) {
        std::fputs("glideslope: --route-speed flies a --route, in place of --route-step\n",
                   stderr);
        return 2;
    }
    if (o.screen == "flight" && o.at_ecef) {
        std::fputs(
            "glideslope: the flight starts --at a latitude, longitude and height\n",
            stderr);
        return 2;
    }

    // Headless is no window. Elsewhere that is SDL's offscreen video driver, which
    // needs no display; SDL's Metal backend will only start on a video driver
    // that can make a Metal view, which on macOS is Cocoa's, so there headless
    // keeps the native driver and simply opens no window.
#ifndef __APPLE__
    if (o.headless) {
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    }
#endif
    // **Told to stop, it stops** - whatever it is waiting on
    // (platform/stop.hpp). SDL's own handlers would turn the signal into a
    // quit event, read only between frames, so SDL installs none.
    glideslope::platform::catch_stop_signals();
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_JOYSTICK)) {
        std::fprintf(stderr, "glideslope: SDL did not start: %s\n", SDL_GetError());
        return 1;
    }

    int status = 0;
    SDL_Window* window = nullptr;
    try {
        std::unique_ptr<glideslope::client::Flight> flight;
        glideslope::client::FlightStart start;
        glideslope::client::Scene scene;
        // **Heard, where there is a device to be heard on**; where there is
        // none, the flight goes on silent and says so.
        std::unique_ptr<glideslope::client::Sound> sound;
        if (o.sound && !o.headless) {
            try {
                sound = std::make_unique<glideslope::client::Sound>(
                    glideslope::platform::data_directory());
                std::fprintf(stderr, "glideslope: heard on SDL's %s audio driver\n",
                             sound->driver().c_str());
            } catch (const glideslope::audio::DeviceError& e) {
                std::fprintf(stderr, "glideslope: not heard: %s\n", e.what());
            }
        }
        const auto started = std::chrono::steady_clock::now();
        const auto seconds_since_start = [&] {
            return std::chrono::duration<double>(std::chrono::steady_clock::now() - started)
                .count();
        };
        // **The window, first**: opened before joining, so that a player the
        // server makes wait her turn on final sees why while she waits.
        if (!o.headless) {
            window =
                SDL_CreateWindow("glideslope", o.width, o.height, SDL_WINDOW_RESIZABLE);
            if (window == nullptr) {
                throw std::runtime_error(std::string("no window: ") + SDL_GetError());
            }
        }
        glideslope::gfx::Renderer renderer(o.driver, window, o.width, o.height);
        std::printf("glideslope: GPU driver %s\n", renderer.driver().c_str());
        // **Joining a server, if this client was told to.** The session is
        // the network's, not this program's: `glideslope_cli` uses the same
        // one. What the client does with it is still only to stay in it -
        // once joined, the flight on screen is the aircraft the server gave it,
        // predicted here (client/online.hpp), and every other one is drawn.
        std::optional<glideslope::net::ClientSession> session;
        std::optional<glideslope::client::Online> online;
        std::optional<glideslope::client::Joined> joined;
        // **When the copy of its initiation the server heard first was
        // sent**, on this client's clock (net::ClientSession::initiated_at;
        // counted from the first copy, with it lost, the window flew some 30
        // steps too many, docs/status/
        // 2026-12-16-the-steps-owed-at-a-join-count-from-the-copy-heard.md):
        // the server began counting the
        // steps it holds her on (`steps_into_input`) when it heard it, and
        // an input sent that much after it arrives that much after. Counted
        // from when the session was made - its answer heard, a round trip
        // and the server's pass later - the steps owed at a join under her
        // law were short by that, 26 steps through a relay of 100 ms each
        // way (docs/status/
        // 2026-12-15-the-window-counts-the-steps-owed-at-a-join-from-its-initiation.md).
        double initiated_s = 0.0;
        // How many times the server had said what her own is loaded as when
        // her flight last took it (Online::own_loading); nothing for a flight
        // just made, which was made at it.
        std::optional<std::uint32_t> own_loading_told;
        if (o.online || !o.server.empty()) {
            std::string where = o.server;
            std::string key = o.server_key;
            if (o.online) {
                const auto named = glideslope::platform::default_server();
                if (!named) {
                    std::fprintf(stderr,
                                 "glideslope: --online needs a server.txt naming a "
                                 "host, a port and a key\n");
                    return 2;
                }
                where = named->host + ":" + std::to_string(named->port);
                key = named->key_hex;
                std::printf("server.txt: %s port %u\n", named->host.c_str(),
                            static_cast<unsigned>(named->port));
            }
            if (key.empty()) {
                std::fprintf(stderr, "glideslope: --server needs --server-key\n");
                return 2;
            }
            // **A test's server, waited on as an event** (`--after-ready`):
            // a server answers the handshake only once its terrain is built
            // and its aircraft fly, and the handshake gives up five seconds
            // after it begins. Started beside a debug server on a loaded CI
            // runner, the client gave up first, and the server admitted it
            // a moment later - "cannot reach" written before "listening"
            // (run 36860567602; PROJECT_STATUS.md, 2026-10-02). And once it
            // exists, the handshake is tried as long as the file was waited
            // for: the server builds the aeroplane asked for before it
            // answers, and a debug server beside three other tests, most
            // likely in the build of her F-35B, did not answer within five
            // seconds (nightly run 46900189473).
            if (!o.after_ready.empty()) {
                const auto asked = std::chrono::steady_clock::now();
                while (!std::filesystem::exists(o.after_ready)) {
                    if (glideslope::platform::stop_requested()) {
                        return 1;
                    }
                    if (std::chrono::steady_clock::now() - asked > std::chrono::minutes(5)) {
                        std::fprintf(stderr, "glideslope: %s never appeared\n",
                                     o.after_ready.c_str());
                        return 1;
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(20));
                }
            }
            std::optional<glideslope::net::Refusal> refused_by;
            if (auto made = glideslope::net::ClientSession::connect(
                    where, key, glideslope::sim::control_layout,
                    o.connect_wait_s.value_or(o.after_ready.empty() ? 5.0 : 300.0), 0.25,
                    o.aircraft_given ? o.aircraft : std::string(),
                    o.aircraft_given ? o.loading : std::string(), o.player_key, &refused_by)) {
                session.emplace(std::move(*made));
            }
            if (!session) {
                // **Refused, by name**: `WRONG_LAYOUT` - a build of another
                // day's controls - says what to do, where "cannot reach" would
                // send a person looking for a network fault.
                if (refused_by) {
                    std::fprintf(stderr, "glideslope: %s refused this client, %s\n",
                                 where.c_str(), glideslope::net::refusal_name(*refused_by));
                } else {
                    std::fprintf(stderr, "glideslope: cannot reach %s\n", where.c_str());
                }
                return 1;
            }
            std::printf("session with %s\n", session->theirs().text().c_str());
            std::fflush(stdout);
            // **Given an aircraft, or not.** A server answers the handshake
            // only once its terrain is built and its aircraft are flying, and
            // from then on says where they are every twenty-fifth of a
            // simulated second. So a session with no word of an aircraft for
            // ten seconds is with a server that has nothing to fly, and this
            // flies alone and says so.
            initiated_s =
                std::chrono::duration<double>(session->initiated_at() - started).count();
            const std::size_t copy_heard = session->copy_heard();
            const double heard_after_first_s =
                std::chrono::duration<double>(session->initiated_at() -
                                              session->first_initiated_at())
                    .count();
            online.emplace(std::move(*session), [&] { return seconds_since_start(); });
            // **And which copy the server heard first** (since protocol 37):
            // the first lost, the server counts from a resent one.
            std::printf("glideslope: its session made %.0f ms after the copy of its initiation "
                        "the server heard first was sent, copy %zu, %.0f ms after the first\n",
                        (seconds_since_start() - initiated_s) * 1000.0, copy_heard,
                        heard_after_first_s * 1000.0);
            std::fflush(stdout);
            if (o.take_overs_sent_late) {
                online->send_take_overs_late();
            }
            if (o.late_update_after_take_over) {
                online->hear_late_update_after_take_over();
            }
            if (o.spend_requests_first) {
                online->spend_requests_first();
            }
            if (o.levers_unsaid) {
                online->levers_unsaid();
            }
            if (o.levers_unsaid_asks > 0) {
                online->levers_unsaid_asks(o.levers_unsaid_asks);
            }
            if (o.given_unsaid) {
                online->given_unsaid();
            }
            if (o.law_words_together > 0) {
                online->law_words_together(o.law_words_together);
            }
            if (o.levers_read_late_ms > 0) {
                online->levers_read_late(static_cast<double>(o.levers_read_late_ms) / 1000.0);
            }
            if (o.test_pilot) {
                online->fly_test_pilot(o.test_pilot_gear);
            }
            // **While she waits**: the window shows why, as the server says
            // it, over the sky - redrawn ten times a second, and its events
            // taken so that it answers.
            double drew_waiting_s = -1.0;
            bool shot_waiting = false;
            bool closed_while_waiting = false;
            const auto show_waiting = [&](const std::string& reason) {
                const double now_s = seconds_since_start();
                if (drew_waiting_s >= 0.0 && now_s - drew_waiting_s < 0.1) {
                    return true;
                }
                drew_waiting_s = now_s;
                // **Closed while she waits**: the window's close, or the
                // terminal's interrupt, quits as it does in flight.
                SDL_Event event;
                while (SDL_PollEvent(&event)) {
                    if (event.type == SDL_EVENT_QUIT) {
                        closed_while_waiting = true;
                    }
                }
                if (closed_while_waiting || glideslope::platform::stop_requested()) {
                    closed_while_waiting = true;
                    return false;
                }
                std::vector<std::string> lines{"WAITING FOR THE AIRCRAFT AHEAD"};
                for (const std::string& line : glideslope::gfx::hud_notice_lines(reason)) {
                    lines.push_back(line);
                }
                const glideslope::gfx::Mesh text =
                    glideslope::gfx::credits_mesh(lines, o.width, o.height);
                renderer.render(glideslope::gfx::Camera{}, {}, &text);
                if (!o.shot_waiting.empty() && !shot_waiting && !reason.empty()) {
                    shot_waiting = true;
                    glideslope::gfx::save_bmp(renderer.capture(), o.shot_waiting);
                    std::string said;
                    for (const std::string& line : lines) {
                        said += (said.empty() ? "" : " / ") + line;
                    }
                    std::printf("glideslope: the window, waiting, shows %s\n", said.c_str());
                    std::fflush(stdout);
                }
                return true;
            };
            joined = online->join(10.0, [&] { return seconds_since_start(); }, show_waiting);
            if (closed_while_waiting) {
                std::printf("glideslope: closed while waiting for an aircraft; quitting\n");
                std::fflush(stdout);
                return 0;
            }
            if (joined) {
                std::printf("glideslope: the server gave this client aircraft %u, the %s\n",
                            static_cast<unsigned>(joined->number),
                            joined->aircraft_id.c_str());
                std::printf("glideslope: given at %.3f s on the session's clock\n",
                            static_cast<double>(joined->given_steps) /
                                static_cast<double>(glideslope::sim::steps_per_second));
                // What the server's AIRCRAFT said she is loaded as: its word,
                // which on a server wins over `--loading`.
                if (!joined->loading.empty()) {
                    std::printf("glideslope: the server says she is loaded %s\n",
                                joined->loading.c_str());
                }
                std::fflush(stdout);
                // **Kept in the session while it builds its flight**, which
                // on a slow machine takes longer than a server waits for a
                // client that says nothing: a Windows debug build was let go
                // in its three seconds, and heard one update in all. Online
                // keeps it, from a thread of its own, whenever this one is
                // away - here, and in any pass of the frame loop.
                if (o.slow_start_s > 0.0) {
                    std::this_thread::sleep_for(
                        std::chrono::duration<double>(o.slow_start_s));
                }
            } else {
                std::printf("glideslope: the server gave this client no aircraft; "
                            "flying alone\n");
                // **A lesson is the server's to teach**: with no aircraft
                // there is none, and a run waiting on one would wait for
                // ever.
                if (o.quit_once_lesson_over || !o.test_lesson_states.empty()) {
                    std::fprintf(stderr, "glideslope: no aircraft to be taught a lesson in\n");
                    return 1;
                }
            }
            std::fflush(stdout);
        }

        if (o.screen == "flight") {
            if (o.at) {
                start.latitude_deg = o.at->latitude_deg;
                start.longitude_deg = o.at->longitude_deg;
                start.height_m = o.at->height_m;
            }
            start.aircraft = o.aircraft;
            start.loading = o.loading;
            start.on_ground = o.on_ground;
            if (o.attitude) {
                start.pitch_deg = (*o.attitude)[0];
                start.roll_deg = (*o.attitude)[1];
                start.heading_deg = (*o.attitude)[2];
            }
            // Flown alone, as a server would start her; joined, she is put
            // where the server has her.
            start.trim = !joined && !o.on_ground && !o.attitude;
            start.weather_station = o.weather_station;
            start.microbursts = o.microbursts;
            start.weather_refresh_s = o.weather_refresh_s;
            if (o.restation_m) {
                start.restation_m = *o.restation_m;
            }
            start.autopilot = o.autopilot;
            if (!o.plan.empty()) {
                // A file, or a plan in the data by its name.
                std::filesystem::path path(o.plan);
                if (!std::filesystem::exists(path)) {
                    path = glideslope::platform::data_directory() / "plans" / o.plan;
                    if (!std::filesystem::exists(path)) {
                        path += ".plan";
                    }
                }
                std::ifstream plan_file(path, std::ios::binary);
                if (!plan_file) {
                    throw std::runtime_error("no flight plan " + o.plan);
                }
                start.plan = glideslope::sim::parse_plan_file(
                    std::string(std::istreambuf_iterator<char>(plan_file), {}));
                // Held to the aircraft flown - `--aircraft`, not the plan's
                // own, which the flight never reads - and to its speeds, as
                // a model's plan is.
                glideslope::sim::refuse_what_it_cannot_fly(
                    glideslope::platform::data_directory(), *start.plan, o.aircraft);
                // **At the plan's loading**, where `--loading` names none.
                if (start.loading.empty()) {
                    start.loading = start.plan->loading;
                }
                std::printf("glideslope: flying the plan %s, %zu waypoints\n",
                            path.string().c_str(), start.plan->waypoints.size());
            }
            // **On a server, the server's word wins**: what aeroplane and
            // where, over `--aircraft`, `--at` and `--on-ground`; and nothing
            // of the AI's, whose flying there is Phase 7's.
            if (joined) {
                const glideslope::world::Geodetic g = glideslope::world::to_geodetic(
                    {joined->motion.location_ecef_m[0], joined->motion.location_ecef_m[1],
                     joined->motion.location_ecef_m[2]});
                start.aircraft = joined->aircraft_id;
                start.loading = joined->loading;
                start.latitude_deg = g.latitude_deg;
                start.longitude_deg = g.longitude_deg;
                start.height_m = g.height_m;
                start.on_ground = false;
                start.autopilot = false;
                start.plan.reset();
                // Its flaps where the server's are, not run in from up -
                // where they are (since protocol 19), not where her lever
                // is: the S.23's motor winds them for a minute between.
                if (joined->levers) {
                    start.flaps = joined->levers->flaps_at;
                }
            }
            flight = std::make_unique<glideslope::client::Flight>(
                glideslope::platform::data_directory(),
                glideslope::platform::cache_directory(), start);
            if (o.nan_at >= 0) {
                flight->give_nan_at(o.nan_at);
            }
            if (o.nan_words_at >= 0) {
                flight->give_nan_words_at(o.nan_words_at, o.nan_words_for);
            }
            if (joined) {
                // **Under her law, on the levers the server holds her on
                // before her law is put on her**, as glideslope_cli begins:
                // her prediction's controller is made from them before its
                // first step (sim::Prediction::held_by_server), and made
                // after her law was put on her, it was made afresh, and the
                // law told thrown away - her pitch 1.9 to 2.0 degrees off
                // the server's under load (docs/status/
                // 2026-12-14-the-f35b-window-join-measured.md).
                if (joined->law && joined->levers) {
                    flight->held_by_server(glideslope::frontend::held_as_told(*joined->levers),
                                           joined->levers->held_trim);
                }
                // Her engines and flight controls as given, a person
                // flying her (`GIVEN_STATE`): their step's, which the
                // newest word's motion is a little after.
                flight->adopt(joined->motion, joined->law, joined->given);
                // **Where her first words are placed, measured** against
                // the word begun on (Flight::PlacedAtJoin), as
                // glideslope_cli says it.
                flight->place_join_from(static_cast<std::int64_t>(joined->server_steps));
                if (joined->given_unsaid) {
                    std::printf("glideslope: the server could not say aircraft %u's engines "
                                "and flight controls; begun on this client's own\n",
                                static_cast<unsigned>(joined->number));
                    std::fflush(stdout);
                }
                if (joined->law) {
                    std::printf("glideslope: joined aircraft %u with her STOVL law told: stage %u, "
                                "bank held %.3f degrees\n",
                                static_cast<unsigned>(joined->number),
                                static_cast<unsigned>(joined->law->stage),
                                joined->law->bank_held_deg);
                    std::fflush(stdout);
                }
                // **And on the levers the server holds her on**, which a
                // law made on her first input is seeded from on both sides.
                if (joined->levers && !joined->law) {
                    flight->held_by_server(glideslope::frontend::held_as_told(*joined->levers),
                                           joined->levers->held_trim);
                }
            }
            if (!o.checklist.empty()) {
                flight->show_checklist(checklist_phase);
                if (!flight->showing_checklist()) {
                    std::fprintf(stderr,
                                 "glideslope: the %s ships no checklists\n",
                                 flight->aircraft().id.c_str());
                    return 2;
                }
                std::printf("glideslope: showing the %s checklist\n",
                            o.checklist.c_str());
            }
            std::printf("glideslope: flying the %s (%s)%s\n", flight->aircraft().name.c_str(),
                        flight->aircraft().id.c_str(),
                        !start.on_ground           ? ""
                        : flight->afloat_at_start() ? ", afloat"
                                                    : ", standing on the ground");
            if (!start.weather_station.empty()) {
                std::printf("glideslope: flying in the weather at %s: METAR from "
                            "aviationweather.gov; %s (https://open-meteo.com/), CC BY "
                            "4.0\n",
                            start.weather_station.c_str(),
                            glideslope::world::open_meteo_credit);
            }
        } else if (o.screen == "terrain") {
            scene.camera = route_camera(*o.at, o.toward, o.route, 0.0);
        } else {
            const glideslope::world::Ecef at =
                o.at_ecef ? *o.at_ecef
                          : (o.at ? glideslope::world::to_ecef(*o.at)
                                  : glideslope::world::Ecef{});
            scene = glideslope::client::make_scene(o.screen, at);
        }


        // **How far the terrain drawn is from the terrain flown.** The ground
        // an aircraft meets is always the open DEM; a visual provider may put
        // its surface somewhere else, and this says where, at each place
        // named. Nothing is drawn and nothing is flown.
        if (!o.mismatch.empty()) {
            std::ifstream places_file(o.mismatch, std::ios::binary);
            if (!places_file) {
                std::fprintf(stderr, "glideslope: cannot read %s\n",
                             o.mismatch.c_str());
                return 2;
            }
            std::vector<std::string> names;
            std::vector<glideslope::world::Geodetic> places;
            std::string line;
            while (std::getline(places_file, line)) {
                if (line.empty() || line[0] == '#') {
                    continue;
                }
                std::istringstream words(line);
                std::string kind;
                std::string name;
                double latitude = 0.0;
                double longitude = 0.0;
                if (!(words >> kind >> name >> latitude >> longitude)) {
                    continue;
                }
                if (kind != "airfield") {
                    continue; // the item asks for airfields
                }
                names.push_back(name);
                places.push_back({latitude, longitude, 0.0});
            }
            if (places.empty()) {
                std::fputs("glideslope: that names no airfield\n", stderr);
                return 2;
            }
            // **One tileset for them all**: over the whole Earth, it loads
            // only the cells the places are in.
            std::vector<std::optional<double>> drawn(places.size(), std::nullopt);
            if (!glideslope::platform::stop_requested()) {
                auto measured = glideslope::client::open_terrain_to_measure(
                    renderer, glideslope::platform::data_directory(),
                    glideslope::platform::cache_directory(),
                    *glideslope::gfx::provider_named(o.terrain_provider));
                drawn = measured->heights_at(places);
                drawn.resize(places.size());
            }
            if (glideslope::platform::stop_requested()) {
                return stopped();
            }
            double worst = 0.0;
            std::size_t answered = 0;
            for (std::size_t i = 0; i < places.size(); ++i) {
                const glideslope::world::GroundHeight flown =
                    glideslope::client::flown_ground_at(
                        glideslope::platform::data_directory(),
                        glideslope::platform::cache_directory(),
                        places[i].latitude_deg, places[i].longitude_deg);
                const double flown_m =
                    flown.above_sea_level_m + flown.geoid_m; // above the ellipsoid
                if (!drawn[i]) {
                    // No *drawn* surface here - the flown height is printed
                    // beside it to say what was being compared against.
                    std::printf("mismatch %s %.8f %.8f none-drawn flown %.3f\n",
                                names[i].c_str(), places[i].latitude_deg,
                                places[i].longitude_deg, flown_m);
                    continue;
                }
                const double off = *drawn[i] - flown_m;
                // **A height has to be a height.** The land runs from the
                // Dead Sea's shore to Everest, so a surface put tens of
                // kilometres below the ellipsoid is not terrain that
                // disagrees with the DEM - it is an answer that means
                // nothing, and folding it into a bound would make the bound
                // mean nothing too. It is printed and set aside.
                if (*drawn[i] < -500.0 || *drawn[i] > 9000.0) {
                    std::printf("mismatch %s %.8f %.8f drawn %.3f flown %.3f "
                                "off %+.3f not-a-height\n",
                                names[i].c_str(), places[i].latitude_deg,
                                places[i].longitude_deg, *drawn[i], flown_m, off);
                    continue;
                }
                ++answered;
                worst = std::max(worst, std::abs(off));
                std::printf("mismatch %s %.8f %.8f drawn %.3f flown %.3f off %+.3f\n",
                            names[i].c_str(), places[i].latitude_deg,
                            places[i].longitude_deg, *drawn[i], flown_m, off);
                // **And against the DEM as it is**, runways and all: what
                // the open provider draws from, so that a fault in drawing it
                // is not hidden by the runways' flattening.
                const glideslope::world::GroundHeight raw = glideslope::client::ground_at(
                    glideslope::platform::data_directory(),
                    glideslope::platform::cache_directory(), places[i].latitude_deg,
                    places[i].longitude_deg);
                const double raw_m = raw.above_sea_level_m + raw.geoid_m;
                std::printf("mismatch-dem %s %.8f %.8f drawn %.3f dem %.3f off %+.3f\n",
                            names[i].c_str(), places[i].latitude_deg,
                            places[i].longitude_deg, *drawn[i], raw_m, *drawn[i] - raw_m);
            }
            std::printf("glideslope: %s terrain answered with a height for %zu "
                        "of %zu airfields, worst %.3f m from the ground flown\n",
                        o.terrain_provider.c_str(), answered, places.size(), worst);
            return answered == places.size() ? 0 : 1;
        }
        std::vector<glideslope::gfx::Draw> draws = scene.draws;
        for (glideslope::gfx::Draw& draw : draws) {
            draw.mesh = renderer.add_mesh(scene.meshes.at(draw.mesh));
        }

        // The terrain, over the whole Earth: under the flight, and on the
        // terrain screen. After the renderer, so it is destroyed first: it
        // frees its meshes as it goes.
        std::unique_ptr<glideslope::gfx::TerrainTiles> terrain;
        // **The world's buildings**, on the open terrain alone: Google's
        // tiles have their own, and Cesium ion's terrain is not the DEM they
        // stand on.
        std::unique_ptr<glideslope::gfx::BuildingTiles> buildings;
        if (flight || o.screen == "terrain") {
            terrain = glideslope::client::open_terrain(
                renderer, glideslope::platform::data_directory(),
                glideslope::platform::cache_directory(), o.imagery,
                *glideslope::gfx::provider_named(o.terrain_provider),
                o.test_imagery_url, o.test_imagery_wedge, o.test_imagery_out_of_order,
                o.test_imagery_late,
                o.test_terrain_cell && o.at
                    ? std::optional<std::pair<int, int>>(std::pair{
                          static_cast<int>(std::ceil(o.at->latitude_deg)) - 1,
                          static_cast<int>(std::floor(o.at->longitude_deg))})
                    : std::nullopt,
                o.terrain_cached_bytes,
                o.buildings && o.terrain_provider == "open" ? &buildings : nullptr);
        }

        // The weather to be seen: the flight's report's, made again when a new
        // one comes; or the terrain screen's --metar, observed on the ground at
        // --station or beneath the eye. After the renderer, so it is destroyed
        // first.
        // **A sky for each report the air is made of**, by its seed - its
        // station's and observation time's - each drawn at the report's share
        // (world::ReportShare): as a new report blends in, and between
        // stations, the sky blends as the air does. Made when a report gains
        // a share, let go when it has none.
        std::map<std::uint64_t, std::unique_ptr<glideslope::gfx::Sky>> skies;
        // The skies drawn this frame, and the time they were drawn at, for
        // what the shot says of them.
        std::vector<glideslope::gfx::SkyShare> skies_drawn;
        double sky_drawn_s = 0.0;
        // The terrain screen's --metar, and its --metar-then blended in, as a
        // flight's weather; and the station it is observed at.
        std::optional<glideslope::world::ReportedWeather> screen_weather;
        glideslope::gfx::Station screen_station;
        std::optional<glideslope::world::WeatherReport> screen_then;
        if (!o.metar.empty()) {
            const double lat = o.station ? (*o.station)[0] : o.at->latitude_deg;
            const double lon = o.station ? (*o.station)[1] : o.at->longitude_deg;
            const glideslope::world::GroundHeight ground =
                glideslope::client::ground_at(glideslope::platform::data_directory(),
                                              glideslope::platform::cache_directory(),
                                              lat, lon);
            screen_station = {lat, lon, ground.above_sea_level_m, ground.geoid_m};
            const auto reported = [&](const std::string& text) {
                glideslope::world::WeatherReport r;
                r.surface.metar = glideslope::world::parse_metar(text);
                r.surface.latitude_deg = lat;
                r.surface.longitude_deg = lon;
                r.surface.elevation_m = ground.above_sea_level_m;
                r.air_seed = glideslope::world::air_seed_of(r.surface.metar);
                return r;
            };
            screen_weather.emplace(reported(o.metar), nullptr,
                                   glideslope::client::weather_blend_seconds);
            if (!o.metar_then.empty()) {
                screen_then = reported(o.metar_then);
            }
            std::printf("glideslope: the METAR observed %.3f m above sea level, the "
                        "geoid %.3f m above the ellipsoid\n",
                        ground.above_sea_level_m, ground.geoid_m);
        }

        const bool shooting = !o.shot.empty();
        // The view, and the aeroplane's own mesh. The mesh is made once and
        // lit by the shader, from the sun each draw carries, so banking turns
        // its light with no mesh made again (gfx/aircraft.hpp). In the
        // cockpit there is nothing to draw: the models have no interior,
        // nothing is culled by its facing, and the skin would be drawn over
        // the windscreen.
        glideslope::gfx::View view =
            glideslope::gfx::view_named(o.view).value_or(glideslope::gfx::View::cockpit);
        // **An aeroplane is drawn in its parts** (gfx/parts.hpp): its body,
        // painted in its livery, and each control surface, turned about its
        // hinge by its deflection. The meshes are made together, and a mesh's
        // id here is its part's: [0] the body, [1 + i] surface i.
        const auto add_parts = [&](const glideslope::client::Visual& visual) {
            std::vector<glideslope::gfx::MeshId> ids;
            ids.push_back(renderer.add_mesh(glideslope::gfx::mesh_from_model(visual.parts.body)));
            for (const glideslope::gfx::Model& part : visual.parts.surfaces) {
                ids.push_back(renderer.add_mesh(glideslope::gfx::mesh_from_model(part)));
            }
            return ids;
        };
        const auto remove_parts = [&](std::vector<glideslope::gfx::MeshId>& ids) {
            for (const glideslope::gfx::MeshId id : ids) {
                renderer.remove_mesh(id);
            }
            ids.clear();
        };
        // The draws of an aeroplane at `placement`, its surfaces at `angles`
        // (radians, in its surfaces' order; none given is each at nothing),
        // each lit by the sun over it, which the shader turns into each
        // part's own frame.
        const auto draw_parts = [](const glideslope::client::Visual& visual,
                                   const std::vector<glideslope::gfx::MeshId>& ids,
                                   const glideslope::gfx::Placement& placement,
                                   const std::vector<double>& angles,
                                   std::vector<glideslope::gfx::Draw>& into) {
            const glideslope::world::Ecef sun = glideslope::client::sun_over(placement);
            glideslope::gfx::Draw body;
            body.mesh = ids.at(0);
            body.placement = placement;
            body.sun = sun;
            into.push_back(body);
            for (std::size_t i = 0; i < visual.hinges.size(); ++i) {
                glideslope::gfx::Draw part;
                part.mesh = ids.at(1 + i);
                part.placement = glideslope::gfx::hinged(
                    placement, visual.hinges[i], i < angles.size() ? angles[i] : 0.0);
                part.sun = sun;
                into.push_back(part);
            }
        };
        std::vector<glideslope::gfx::MeshId> aircraft_mesh;
        bool has_aircraft_mesh = false;
        // How many times its meshes have been made, which the shot says: once
        // for a flight, however it turns.
        long aircraft_meshes_made = 0;
        // On a server: the other aircraft's models, by what they are, and a
        // mesh for each.
        // Each with where its reference point and its pilot's eye are, and
        // only for an aeroplane the catalogue knows.
        struct OtherModel {
            std::string id; // the catalogue's, which it was read for
            bool known = false;
            std::optional<glideslope::client::Visual> visual;
            glideslope::client::ModelGeometry geometry;
        };
        std::map<std::string, OtherModel> models;
        const auto model_of = [&](const std::string& id) -> const OtherModel& {
            auto found = models.find(id);
            if (found == models.end()) {
                OtherModel m;
                m.id = id;
                if (const auto entry = glideslope::sim::known_aircraft(
                        glideslope::platform::data_directory(), id)) {
                    m.known = true;
                    m.visual = glideslope::client::visual_of(glideslope::platform::data_directory(), id);
                    m.geometry = glideslope::client::geometry_of(glideslope::platform::data_directory(),
                                                                 *entry);
                }
                found = models.emplace(id, std::move(m)).first;
            }
            return found->second;
        };
        // **Its own aircraft's model for riding along in, loaded before the
        // first frame**, not at the frame that first needs it: riding along
        // in its own seat at a hand-over read the Cessna's model there, 42 ms
        // of a 50 ms frame in a debug build, and windows-release's 102 ms
        // frame at the switch failed the 20 fps floor. Loaded in the first
        // frames instead, it lengthened one while the clocks' difference was
        // being learned (PROJECT_STATUS.md, 2026-09-30).
        // Only on a server, where it may be ridden in; alone nothing is.
        if (flight && online) {
            (void)model_of(flight->aircraft().id);
        }
        bool rode_along = false;
        std::size_t take_overs_asked = 0;
        bool seen_her_gear_down = false;
        // `--take-over-when-hovering`: since when, on the session's clock,
        // the aircraft ridden in has hovered; and the tick of the take-over.
        double her_hovering_from_s = -1.0;
        std::int64_t taken_over_at_tick = -1;
        std::int64_t taken_back_at_tick = -1;
        bool asked_to_hand_over = false;
        bool asked_for_learnt = false;
        // **The lessons screen**, made once joined, for her aeroplane's
        // class (frontend::LessonsScreen); each state it has been shot in
        // (`--shot-lesson`); and how far `--test-lesson-states` has got.
        std::optional<glideslope::frontend::LessonsScreen> lessons;
        std::set<glideslope::frontend::LessonsScreen::State> lesson_shot;
        int lesson_states_step = 0;
        bool lesson_over_quit = false;
        // The scripted player flying her lesson after its hand-over
        // (`--test-lesson-pilot`), made when she is first told a stage of
        // her own, and the time on her flight's clock it began at.
        std::optional<glideslope::frontend::LessonTestPilot> lesson_pilot;
        double lesson_pilot_from_s = 0.0;
        double lesson_pilot_last_s = 0.0;
        bool lesson_pilot_gave_up = false;
        std::int64_t lesson_ticks_passed = 0;
        // Whether the learnt landing had its own aircraft at the last look:
        // said when it changes.
        bool learnt_had_it = false;
        // **What the server refused, on the HUD**: the notice, and the tick
        // it is shown until - ten seconds of flight.
        std::string notice;
        std::int64_t notice_until = 0;
        // Said with what the HUD reads, once it is drawn: the learnt landing
        // given or refused.
        bool say_the_hud = false;
        // --press-after: the presses made, and the key held for the next
        // pass's keyboard, if any.
        std::size_t presses_made = 0;
        std::optional<SDL_Scancode> test_key_held;
        // How late a press has been made, on the session's clock: the
        // presses after it wait as much longer, so that a client that built
        // its flight after the first was due keeps the gaps it was asked for
        // between them, and does not make them all on its first passes.
        double presses_late_s = 0.0;
        // The keyboard's passes, and the one the last press was held in: a
        // press waits for a pass with its key up after the last, so that two
        // of one key are two presses.
        std::int64_t key_passes = 0;
        std::int64_t pressed_in_pass = -2;
        const auto press_due = [&](double pressed_s) {
            // --press-after: each key at its time, its event and the key
            // held for the next pass's keyboard, as a finger would.
            while (presses_made < o.presses.size() && !test_key_held &&
                   key_passes > pressed_in_pass + 1 &&
                   pressed_s >= o.presses[presses_made].first + presses_late_s) {
                const SDL_Scancode key = o.presses[presses_made].second;
                presses_late_s = pressed_s - o.presses[presses_made].first;
                ++presses_made;
                SDL_Event press{};
                press.type = SDL_EVENT_KEY_DOWN;
                press.key.scancode = key;
                press.key.down = true;
                press.key.repeat = false;
                SDL_PushEvent(&press);
                test_key_held = key;
                std::printf("glideslope: pressed %s, %.1f s in\n", SDL_GetScancodeName(key),
                            pressed_s);
                if (online && joined) {
                    std::printf("glideslope: counted from %.3f s on the session's clock\n",
                                static_cast<double>(joined->given_steps) /
                                    static_cast<double>(glideslope::sim::steps_per_second));
                }
                std::fflush(stdout);
                break; // one a pass, so that each is a press of its own
            }
        };
        // **Landed by the learnt landing**: its own at rest under it - under
        // 0.1 m/s for two seconds on the session's clock, as the
        // command-line client's --until-landed has it - and since when.
        bool learnt_landed = false;
        double at_rest_from_s = -1.0;
        bool asked_to_take_back = false;
        // The tick a correction of `--shot-once-corrected` metres was first
        // seen at; below nought, not yet.
        std::int64_t corrected_large_at = -1;
        bool asked_to_stall = false;
        int let_go_said = 0;
        int went_back_said = 0;
        std::size_t rode_next = 0;
        std::size_t models_next = 0;
        bool said_the_view = false;
        // **What is shown of its own on a server**, blended across a switch
        // (frontend/shown.hpp), and when it was last worked out.
        glideslope::frontend::OwnShown own_shown;
        double own_framed_s = -1.0;
        // **Its own aircraft handed over, or taken back**: asked of the
        // server, which decides; what it says comes back in the updates.
        // **Ask the copilot** (C, or `--copilot-after`): the model is asked
        // here, with the player's key, and what it answers goes to the server
        // as a route, which the server's AI flies. Without a task, or a key,
        // it says so.
        //
        // **Made as soon as there is an aircraft to be the copilot of**, not
        // at the first C: its ground - a geoid, a DEM and the world's
        // runways, which may be downloaded - is made on a thread of its own
        // from then (frontend/players_copilot.hpp), and nothing it does is
        // on this thread after.
        std::unique_ptr<glideslope::frontend::PlayersCopilot> copilot;
        std::string copilot_refused;
        std::string hand_over_words;
        // **Where its copilot's route was going when sent**, and how far off:
        // a shot waits until the aircraft is nearer it - flown by the server,
        // not refused there, which the server does not say back.
        std::optional<glideslope::sim::Waypoint> route_to;
        double route_sent_m = 0.0;
        double route_now_m = 0.0;
        bool copilot_made = false;
        bool asked_the_copilot = false;
        bool copilot_route_sent = false;
        const auto make_the_copilot = [&]() {
            const bool for_hand_over = !o.hand_over_model.provider.empty();
            if (copilot_made || (o.copilot_task.empty() && !for_hand_over) || !joined) {
                return;
            }
            copilot_made = true;
            // **The hand-over's words**: the copilot's task without one of
            // the player's, and said with the hand-over's question with one.
            // From the installed data beside the program, as the catalogue
            // is. Not had, that is said for what it is - not as a key refused.
            if (for_hand_over) {
                try {
                    hand_over_words =
                        glideslope::frontend::hand_over_task(glideslope::platform::data_directory());
                } catch (const std::exception& e) {
                    copilot_refused = std::string("its words cannot be read: ") + e.what();
                    std::printf("glideslope: the hand-over's words cannot be read: %s\n", e.what());
                    if (o.copilot_task.empty()) {
                        return;
                    }
                }
            }
            try {
                glideslope::frontend::PlayersCopilotOptions c;
                c.aircraft = joined->aircraft_id;
                c.task = o.copilot_task.empty() ? hand_over_words : o.copilot_task;
                c.provider = o.copilot_provider;
                c.model = o.copilot_model;
                c.playback = o.copilot_playback;
                c.routine_s = 60.0;
                copilot = std::make_unique<glideslope::frontend::PlayersCopilot>(
                    glideslope::platform::data_directory(), c);
                std::printf("glideslope: copilot %s ready: %s\n", copilot->provider().c_str(),
                            o.copilot_task.empty() ? "it plans a hand-over (A)"
                            : for_hand_over        ? "C asks it, and it plans a hand-over (A)"
                                                   : "C asks it");
            } catch (const std::exception& e) {
                copilot_refused = o.copilot_provider + " was refused: " + e.what();
                std::printf("glideslope: no copilot: %s\n", e.what());
            }
        };
        // **The next model to plan a hand-over** (M): none, Claude, ChatGPT,
        // and round again - chosen in flight, not only at start. The copilot
        // is made again with it when next asked; one chosen by
        // --copilot-provider stays that.
        const auto next_model = [&]() {
            if (o.copilot_provider_given) {
                std::printf("glideslope: the copilot's model is --copilot-provider's; M "
                            "does not change it\n");
                return;
            }
            static constexpr std::array<const char*, 3> choices{"", "anthropic", "openai"};
            std::size_t now = 0;
            while (now < choices.size() && o.hand_over_model.provider != choices[now]) {
                ++now;
            }
            o.hand_over_model = {choices[(now + 1) % choices.size()], ""};
            o.copilot_provider = o.hand_over_model.provider.empty()
                                     ? own_copilot_provider
                                     : o.hand_over_model.provider;
            o.copilot_model =
                o.hand_over_model.provider.empty() ? own_copilot_model : std::string();
            copilot.reset();
            copilot_made = false;
            copilot_refused.clear();
            hand_over_words.clear();
            std::printf("glideslope: a hand-over is planned by %s (M chooses)\n",
                        o.hand_over_model.provider.empty()
                            ? "no model: the AI holds its course"
                            : o.hand_over_model.provider.c_str());
        };
        const auto ask_the_copilot = [&]() {
            make_the_copilot();
            if (!copilot || o.copilot_task.empty()) {
                std::printf("glideslope: no copilot%s\n",
                            o.copilot_task.empty() ? ": start with --copilot TASK" : "");
                return;
            }
            copilot->ask();
        };
        // **A pressed while a take-over is unanswered waits for the answer**:
        // until then the server may have made another aircraft this
        // client's own, and a hand-over sent for the one it has would go to
        // the one it is leaving. Taken, A is for the aircraft taken; refused
        // (`TAKE_OVER_REFUSED`), for the one it kept.
        bool a_held = false;
        std::int64_t take_over_asked_at = 0;
        const auto ask_for_learnt = [&]() {
            online->hand_to_learnt();
            std::printf("glideslope: asked for aircraft %u to be handed to the learnt landing\n",
                        static_cast<unsigned>(online->mine()));
            std::fflush(stdout);
        };
        const auto hand_over = [&](bool to_ai) {
            online->hand_over(to_ai);
            std::printf("glideslope: asked for aircraft %u to be handed to %s\n",
                        static_cast<unsigned>(online->mine()), to_ai ? "the AI" : "its pilot");
            // **Planned by the model chosen for it**, asked from where the
            // aircraft is; refused - no key - it is held, as with none.
            // Taken back, its copilot stands by at once.
            if (!to_ai && copilot) {
                copilot->taken_back();
            }
            if (to_ai && !o.hand_over_model.provider.empty()) {
                make_the_copilot();
                if (copilot && (!o.copilot_task.empty() || !hand_over_words.empty())) {
                    copilot->handed_over(o.copilot_task.empty() ? std::string() : hand_over_words);
                    asked_the_copilot = true; // and the shot waits for its route
                    std::printf("glideslope: handed over, planned by %s\n",
                                copilot->provider().c_str());
                } else {
                    std::printf("glideslope: handed over, planned by no model (%s): the AI "
                                "holds its course\n",
                                copilot_refused.c_str());
                }
            }
        };
        const auto press_a = [&] {
            if (const auto asked = online->taking_over()) {
                a_held = true;
                std::printf("glideslope: A held until the server answers the take-over of "
                            "aircraft %u\n",
                            static_cast<unsigned>(*asked));
                return;
            }
            hand_over(!online->own_ai_flying());
        };
        struct OtherMesh {
            std::vector<glideslope::gfx::MeshId> ids;
            bool made = false;
            std::string aircraft_id;
        };
        std::map<std::uint8_t, OtherMesh> other_meshes;
        std::vector<glideslope::client::Other> others_now;
        // **Ride along** (W): the next aircraft in the sky, by number, and
        // after the last, back in your own - which, while the AI flies it, is
        // ridden along in as it is drawn from the updates, since the flight
        // here is not flown then and would sit where it was handed over.
        const auto ride_next_now = [&] {
            const std::uint8_t own = online->own_ai_flying() ? online->mine()
                                                             : glideslope::net::no_aircraft;
            const std::uint8_t from =
                online->watching() == own ? glideslope::net::no_aircraft : online->watching();
            std::uint8_t next = glideslope::net::no_aircraft;
            for (const glideslope::client::Other& other : others_now) {
                if (other.number != own &&
                    (from == glideslope::net::no_aircraft || other.number > from) &&
                    (next == glideslope::net::no_aircraft || other.number < next)) {
                    next = other.number;
                }
            }
            if (next == glideslope::net::no_aircraft) {
                online->watch(own);
                std::printf("glideslope: back in your own aircraft\n");
                said_the_view = true;
            } else {
                online->watch(next);
                std::printf("glideslope: riding along in aircraft %u\n",
                            static_cast<unsigned>(next));
            }
        };
        // **W pressed while a take-over is unanswered waits for the answer**,
        // as A does: taken, the aircraft left is the AI's under another
        // number and the one taken is this client's own, so the next aircraft
        // is chosen from the sky the answer gives, once the update that gave
        // it is taken in - not from the one before it, whose numbers the
        // server no longer has.
        bool w_held = false;
        const auto ride_next = [&] {
            if (const auto asked = online->taking_over()) {
                w_held = true;
                std::printf("glideslope: W held until the server answers the take-over of "
                            "aircraft %u\n",
                            static_cast<unsigned>(*asked));
                return;
            }
            ride_next_now();
        };
        const double began_ft = flight ? flight->state().altitude_ft : 0.0;
        glideslope::sim::Controls controls;
        if (o.on_ground) {
            // Standing: idling, its wheels down and braked.
            controls.throttle = 0.0;
            controls.gear = 1.0;
            controls.left_brake = controls.right_brake = 1.0;
        } else {
            // The throttle the aircraft's catalogue entry holds its start with;
            // the flight begins in the air, its wheels up.
            controls.throttle = flight ? flight->aircraft().start_throttle : 0.65;
            controls.gear = 0.0;
            // And where her trim has them, where she was trimmed.
            if (flight && flight->held_at_start()) {
                controls = *flight->held_at_start();
            }
        }
        // **On a server, the controls are where the server's aircraft has
        // them** - its stick and pedals, pitch trim, throttle, flaps, gear
        // and speedbrake lever, what it held her on until her first input -
        // and move from there: begun at this client's own, the first input
        // sent ran the landing flap of an aircraft started on final back in,
        // and it could never be at the learnt landing's gate; and until
        // 2026-10-21 it put the pitch trim, aileron and rudder her trim had
        // found at nought (frontend::keep_held).
        if (joined && joined->levers) {
            glideslope::frontend::keep_held(*joined->levers, controls);
            std::printf("glideslope: the server's levers kept: throttle %.2f, flaps %.2f, "
                        "pitch trim %.3f\n",
                        controls.throttle, controls.flaps, controls.pitch_trim);
            std::fflush(stdout);
        } else if (joined) {
            std::printf("glideslope: the server did not say its levers; this client's own\n");
            std::fflush(stdout);
        }
        // **And her STOVL selector where her law says the server holds it**
        // (frontend::selector_told), as at a take-over and as glideslope_cli
        // joins: given her under her law, with the selector at this client's
        // own, off, its first input - flown by its prediction while the
        // server flew her selected - began converting her back.
        // **And, where the server says them, her brakes and selector as it
        // holds them** (`GIVEN_STATE`, since protocol 36; frontend::
        // held_on_law), as the steps owed are flown below and as
        // glideslope_cli flies its first steps: worked out from `LAW_STATE`,
        // her selector is off where a law too heavy to hover asks none and
        // the server holds it on, and this client's own brakes were off
        // where the client before held them on (docs/status/
        // 2026-12-15-the-window-joining-an-f35b-flies-her-held-brakes-and-
        // selector.md). Left there as the brakes' hold key leaves them,
        // until the person's own move.
        if (joined && joined->law && joined->given) {
            const glideslope::sim::Controls held =
                glideslope::frontend::held_on_law(*joined->given);
            controls.left_brake = held.left_brake;
            controls.right_brake = held.right_brake;
            controls.stovl = held.stovl;
        } else if (joined && joined->law) {
            controls.stovl = glideslope::frontend::selector_told(joined->law);
        }
        if (o.stovl_at_once) {
            controls.stovl = 1.0;
        }
        const std::filesystem::path bindings_path =
            glideslope::platform::data_directory() / "input" / "bindings.txt";
        std::ifstream bindings_file(bindings_path, std::ios::binary);
        if (!bindings_file) {
            throw std::runtime_error("cannot read " + bindings_path.string());
        }
        const std::vector<glideslope::platform::Binding> bindings =
            glideslope::platform::parse_bindings(
                std::string(std::istreambuf_iterator<char>(bindings_file), {}));
        glideslope::platform::ControlMapper mapper(bindings);
        // **The controls' help**, from the bindings read, so it says what
        // they do; F1 shows and hides it.
        const std::vector<std::string> help = glideslope::platform::controls_help(bindings);
        bool showing_help = o.show_help;
        glideslope::platform::Joysticks joysticks;
        glideslope::platform::KeyboardControls keys;
        // **Joined under her law, flown to now on what the server holds her
        // on**, as glideslope_cli joins: the server has flown her on her held
        // levers since its law's step, the steps into them it said
        // (`steps_into_input`), while this client built her flight - by
        // this client's clock since its initiation was first sent, from
        // which the server counts them, as many more as that is past them
        // (frontend::steps_owed_on_law). Begun at the
        // law's step and flown no further, her law ran 700 to 1,000 steps
        // behind the server's under load, and her pitch 1.2 to 1.5 degrees
        // off (docs/status/2026-12-14-the-f35b-window-join-measured.md).
        // Here, the last thing before the loop's clock starts.
        if (online && joined && joined->law && joined->given && flight &&
            flight->predicting()) {
            const glideslope::sim::Controls held =
                glideslope::frontend::held_on_law(*joined->given);
            // **Counted again once they are flown, and the steps the
            // flying took flown too, until none are owed**: counted once, the
            // 400 to 1,200 ms that flying 700 to 1,200 steps takes under load
            // were not flown, and the clocks' difference, first known, was
            // that much from the law's - 61 and 149 steps. Each round is
            // flown faster than real time, so each is shorter; the total is
            // at most sim::most_owed_at_a_join, so that a clock gone wrong,
            // or a machine that flies slower than real time, does not hold
            // the window up flying her on.
            const double flying_from_s = seconds_since_start();
            std::size_t flown = 0;
            for (;;) {
                const auto since_initiated = static_cast<long long>(
                    (seconds_since_start() - initiated_s) *
                    static_cast<double>(glideslope::sim::steps_per_second));
                // Less what the server says it let slip while it held her
                // (since protocol 41): this clock counts those as flown.
                const std::optional<long long> owed = glideslope::frontend::steps_owed_on_law(
                    since_initiated, 0, joined->law->motion.steps_into_input,
                    joined->law->motion.slipped_into_input,
                    static_cast<long long>(glideslope::sim::most_owed_at_a_join));
                const auto due = static_cast<std::size_t>(owed.value_or(0));
                if (due <= flown) {
                    break;
                }
                flight->fly_held_on_law(due - flown, held);
                flown = due;
            }
            const double flying_took_s = seconds_since_start() - flying_from_s;
            // **What it flew, said** as the server says what it holds her on:
            // a test holds the two lever by lever.
            const glideslope::sim::Controls& f = held;
            std::printf(
                "glideslope: stovl: flown %zu steps on her law before its first input, on the "
                "levers the server holds her on: %s %s; in %.0f ms\n",
                flown,
                glideslope::frontend::levers_said(
                    f.aileron, f.elevator, f.rudder, f.pitch_trim, f.roll_trim, f.yaw_trim,
                    f.throttle, f.flaps, f.mixture, f.propeller,
                    joined->given->levers.gear ? std::optional<double>(f.gear) : std::nullopt,
                    joined->given->levers.speedbrake ? std::optional<double>(f.speedbrake)
                                                     : std::nullopt)
                    .c_str(),
                glideslope::frontend::brakes_and_selector_said(f.left_brake, f.right_brake,
                                                               f.stovl)
                    .c_str(),
                flying_took_s * 1000.0);
            std::printf("glideslope: stovl: joined under her law, the server said %u steps let "
                        "slip while it held her\n",
                        static_cast<unsigned>(joined->law->motion.slipped_into_input));
            std::fflush(stdout);
        } else if (online && joined && joined->law && flight && flight->predicting()) {
            // **Not told what the server holds her on** (`GIVEN_STATE`
            // unsaid): nothing to fly the steps owed on, so none are flown,
            // and said - her prediction begins on her law's step and is put
            // right by the server's words.
            std::printf("glideslope: stovl: flown no steps on her law before its first input: "
                        "the server did not say what it holds her on\n");
            std::fflush(stdout);
        }
        glideslope::sim::FixedStep clock;
        auto last = std::chrono::steady_clock::now();
        // When the frame's ticks were last reckoned, for its input's stamp.
        auto reckoned_at = last;
        std::int64_t ticks = 0;
        std::int64_t ticks_heard = 0;
        long frames = 0;
        // A --route's eye: how far along it has flown, and what it saw.
        double route_flown_m = 0.0;
        RouteTally route_tally;
        bool route_moves_on = false;
        // Flown without waiting: when the eye began to move, and the frame
        // before this one.
        const auto route_began = std::chrono::steady_clock::now();
        std::optional<std::chrono::steady_clock::time_point> route_flying_since;
        auto route_last_frame = route_began;
        bool said_terrain_loaded = false;
        // When --slow-frames last held a pass of the loop.
        auto held_at = std::chrono::steady_clock::now();
        // Ticks a held pass left to the next (--ticks-behind).
        std::int64_t ticks_owed = 0;
        // And how many passes did, said for a test to hold the words held
        // to (frontend::OwnWords).
        std::size_t passes_behind = 0;
        bool running = true;
        // **Where the time of a pass went**, milliseconds by part, for the
        // longest pass around a switch: the step bounds' 20 fps floor has
        // failed on windows-release in the frame a switch is drawn in, and
        // this says which part of it was long, from the machine it was long
        // on (PROJECT_STATUS.md, 2026-09-30).
        struct PassTimes {
            double total = 0.0, ticks = 0.0, hear = 0.0, scene = 0.0, terrain = 0.0,
                   draws = 0.0, hud = 0.0, render = 0.0;
        };
        PassTimes pass_times;
        std::array<PassTimes, 4> passes_before{};
        PassTimes longest_pass_at_switch;
        double pass_mark = 0.0;
        const auto pass_part = [&](double& part) {
            const double now_s = seconds_since_start();
            part = (now_s - pass_mark) * 1000.0;
            pass_mark = now_s;
        };
        double pass_began = 0.0;
        const auto pass_done = [&] {
            pass_times.total = (seconds_since_start() - pass_began) * 1000.0;
            const int since = own_shown.frames_since_switch();
            if (since == 0) {
                for (const PassTimes& p : passes_before) {
                    if (p.total > longest_pass_at_switch.total) {
                        longest_pass_at_switch = p;
                    }
                }
            }
            if (since <= 4 && pass_times.total > longest_pass_at_switch.total) {
                longest_pass_at_switch = pass_times;
            }
            std::rotate(passes_before.begin(), passes_before.begin() + 1, passes_before.end());
            passes_before.back() = pass_times;
        };
        // **How long this thread was away from its session while it was
        // kept for it** (client::Online): building the flight, said here;
        // flying, said at the shot; and the longest of all, said at the end.
        double longest_away_s = 0.0;
        bool said_away_at_shot = false;
        // When --quit-once began holding the quit.
        std::optional<std::chrono::steady_clock::time_point> quit_held_since;
        // Whether it has said, once, that imagery could not be fetched.
        bool said_imagery_failed = false;
        if (online && joined) {
            longest_away_s = online->longest_kept_since_asked_s();
            std::printf("glideslope: built its flight; away from its session %.1f s at the "
                        "longest meanwhile, and kept in it\n",
                        longest_away_s);
        }
        // **Each pass's time, and how much of it this client's**: its
        // thread's CPU time and the sleeps it asked for; the rest is the
        // machine's (frontend::MachineStalls, Online::frame_took).
        double pass_at_s = seconds_since_start();
        double pass_cpu_s = glideslope::platform::thread_cpu_s();
        double asked_s = 0.0;
        while (running) {
            pass_times = PassTimes{};
            pass_began = seconds_since_start();
            {
                const double cpu = glideslope::platform::thread_cpu_s();
                const double between = pass_began - pass_at_s;
                const double own =
                    (cpu >= 0.0 && pass_cpu_s >= 0.0 ? cpu - pass_cpu_s : between) + asked_s;
                if (online && joined && flight) {
                    online->frame_took(pass_began, between, own);
                }
                pass_at_s = pass_began;
                pass_cpu_s = cpu;
                asked_s = 0.0;
            }
            pass_mark = pass_began;
            if (glideslope::platform::stop_requested()) {
                break;
            }
            if (online && !(joined && flight)) {
                // In a session without an aircraft: kept, and nothing more.
                online->idle(seconds_since_start());
            }
            // **Let go by the server, it joins again by itself**
            // (net::ClientSession), and says so; **dropped by its operator,
            // or refused, it stops**, and says why.
            if (online) {
                const glideslope::client::Standing s = online->standing();
                if (s.let_go > let_go_said) {
                    let_go_said = s.let_go;
                    std::printf("glideslope: let go by the server: refused BAD_HANDSHAKE after "
                                "%.1f s of nothing; joining again\n",
                                s.quiet_when_let_go_s);
                }
                if (s.went_back > went_back_said) {
                    went_back_said = s.went_back;
                    std::printf("glideslope: the old session answered; staying in it\n");
                }
                using Standing = glideslope::net::ClientSession::Standing;
                // **Refused, by name**: `SERVER_FULL` is full; `WRONG_LAYOUT`
                // is a server started again on another build.
                const std::string refused =
                    std::string("refused by the server when joining again, ") +
                    (s.refused_by ? glideslope::net::refusal_name(*s.refused_by) : "UNKNOWN");
                const char* why = s.standing == Standing::dropped
                                      ? "the server ended this session (dropped, or taken "
                                        "over by a newer session for this key); not joining "
                                        "again"
                                  : s.standing == Standing::refused
                                      ? refused.c_str()
                                  : s.standing == Standing::gave_up
                                      ? "let go, and could not join again in a minute"
                                      : nullptr;
                if (why != nullptr) {
                    std::printf("glideslope: %s\n", why);
                    std::fflush(stdout);
                    status = 1;
                    break;
                }
                // **On other ground than the server's, it leaves**
                // (REQUIREMENTS.md 6.3): refused, not fetched - the ground is
                // the data this build carries.
                if (const std::string other = online->other_ground(); !other.empty()) {
                    std::printf("glideslope: refused the server's collision ground: %s\n",
                                other.c_str());
                    std::fflush(stdout);
                    status = 1;
                    break;
                }
            }
            SDL_Event event;
            while (SDL_PollEvent(&event)) {
                using glideslope::platform::Command;
                const auto key = [](Command command) {
                    return static_cast<SDL_Scancode>(
                        glideslope::platform::command_key(command).scancode);
                };
                if (event.type == SDL_EVENT_QUIT) {
                    running = false;
                } else if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
                           event.key.scancode == key(Command::help)) {
                    showing_help = !showing_help;
                } else if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
                           event.key.scancode == key(Command::swap_pilot) && flight) {
                    // On a server the server owns the aircraft: A asks it.
                    // Without one - no server, or one that has given this
                    // client no aircraft yet - the flight's own pilot swaps.
                    if (online && joined) {
                        press_a();
                    } else {
                        flight->swap_pilot();
                    }
                } else if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
                           event.key.scancode == key(Command::learnt_landing) && online && joined) {
                    // **L asks for the learnt landing**: the server hands
                    // her over only where her model has one and she is at
                    // its gate on final, and says why not in its log.
                    ask_for_learnt();
                } else if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
                           event.key.scancode == key(Command::next_model) && online && joined) {
                    next_model();
                } else if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
                           event.key.scancode == key(Command::copilot) && online && joined) {
                    ask_the_copilot();
                } else if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
                           event.key.scancode == key(Command::take_over) && online && joined &&
                           online->watching() != glideslope::net::no_aircraft) {
                    // **Take the controls** of the aircraft ridden in, if the
                    // AI is flying it: a player's is never taken, and the
                    // server would refuse without a word.
                    const auto ridden_now = std::find_if(
                        others_now.begin(), others_now.end(),
                        [&](const glideslope::client::Other& other) {
                            return other.number == online->watching();
                        });
                    if (online->watching() == online->mine() && online->own_ai_flying()) {
                        // Its own, which the AI flies: taking it back.
                        hand_over(false);
                    } else if (ridden_now != others_now.end() && ridden_now->ai_flying &&
                               online->take_over(online->watching())) {
                        take_over_asked_at = ticks;
                        std::printf("glideslope: asked to take over aircraft %u\n",
                                    static_cast<unsigned>(online->watching()));
                    } else {
                        std::printf("glideslope: aircraft %u is not the AI's to take over\n",
                                    static_cast<unsigned>(online->watching()));
                    }
                } else if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
                           event.key.scancode == key(Command::ride_next) && online && joined) {
                    ride_next();
                } else if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
                           event.key.scancode == key(Command::lessons) && lessons) {
                    lessons->toggle();
                } else if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
                           event.key.scancode == key(Command::next_lesson) && lessons) {
                    lessons->next();
                } else if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
                           event.key.scancode == key(Command::fly_lesson) && lessons) {
                    if (const auto id = lessons->ask()) {
                        online->ask_lesson(*id);
                        std::printf("glideslope: asked the server for the lesson %s\n",
                                    id->c_str());
                        std::fflush(stdout);
                    }
                } else if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
                           event.key.scancode == key(Command::view) && flight) {
                    // Round the views, and round again. Nothing about the
                    // flight moves: the camera is worked out afresh each
                    // frame from the aircraft's state.
                    const auto& all = glideslope::gfx::every_view();
                    const auto at = std::find(all.begin(), all.end(), view);
                    view = at == all.end() || at + 1 == all.end() ? all.front()
                                                                  : *(at + 1);
                    std::printf("glideslope: the view is %s\n",
                                std::string(glideslope::gfx::name_of(view)).c_str());
                }
            }
            // Each followed by a tenth of a second at full speed, so that
            // the short frames between show what the long ones did, as a
            // slow machine's mixed frames do.
            bool held_this_pass = false;
            if (o.slow_frames_ms > 0.0 &&
                std::chrono::steady_clock::now() - held_at >= std::chrono::milliseconds(100)) {
                held_this_pass = true;
                std::this_thread::sleep_for(
                    std::chrono::duration<double, std::milli>(o.slow_frames_ms));
                asked_s += o.slow_frames_ms / 1000.0;
                held_at = std::chrono::steady_clock::now();
            }
            std::int64_t due = 0;
            const bool shot_alone = shooting && !joined;
            if (shot_alone) {
                // Two ticks a frame, or as many as keep the flight to 300.
                // (On a server a flight keeps real time, shot or not: the
                // server's aircraft does.)
                // A frame counted is two ticks, however many frames.
                due = std::min<std::int64_t>(
                    o.shot_frame > 0 || o.shot_frames_after_terrain > 0
                        ? 2
                        : std::max<std::int64_t>(2, o.shot_at / 300),
                    o.shot_at - ticks);
            } else {
                const auto now = std::chrono::steady_clock::now();
                // **Every tick due is flown on a server, up to four
                // seconds' a pass** (sim::steps_to_fly), where once whatever
                // was past 24 ticks - a fifth of a second - was dropped: a
                // dropped tick there is the prediction falling behind the
                // server's clock unflagged, and CI's sanitized software
                // Vulkan draws a frame in 250 ms and more (PROJECT_STATUS.md,
                // 2026-09-30).
                // **At the server's pace** on a server (sim::Pacing): one
                // behind real time flies each input for fewer ticks, and so,
                // then, does this.
                // **A gap without a word at the pace the loop learnt**
                // (sim::Pacing::flown_in), not the one it steers by.
                const double gap_s = std::chrono::duration<double>(now - last).count();
                const double flown_s =
                    online && flight && !o.unpaced ? flight->flown_in(gap_s) : gap_s;
                due = glideslope::sim::steps_to_fly(
                    clock.advance(std::chrono::duration_cast<std::chrono::nanoseconds>(
                        std::chrono::duration<double>(flown_s))),
                    online.has_value());
                last = now;
                // **A held pass a few ticks behind, for a test**
                // (--ticks-behind): the words it reads about its last
                // ticks' time are about steps not yet flown, and are held
                // until they are (frontend::OwnWords). Owed, not lost.
                due += ticks_owed;
                ticks_owed = 0;
                if (o.ticks_behind > 0 && held_this_pass && online && joined && flight) {
                    // Behind the newest word placed by N, not the clock: the
                    // prediction leads the server's words by the clocks'
                    // difference, which a loaded machine's slow server makes
                    // longer - 12 behind the clock held 1 word in 20 passes
                    // there (docs/status, 2026-10-24).
                    const auto placed = online->own_words().last_placed();
                    const auto flown = static_cast<std::int64_t>(flight->steps_flown());
                    const std::int64_t lead =
                        placed ? std::max<std::int64_t>(
                                     0, flown - static_cast<std::int64_t>(*placed))
                               : 0;
                    ticks_owed = std::min<std::int64_t>(due, lead + o.ticks_behind);
                    due -= ticks_owed;
                    passes_behind += ticks_owed > 0 ? 1 : 0;
                }
                reckoned_at = now;
            }
            // **Not in a shot flown alone**, which is the same however the
            // real keyboard is, but for a test's own presses.
            if (!shot_alone || !o.presses.empty()) {
                // The keyboard - with a test's key held (--press-after), as a
                // player's finger holds it.
                int key_count = 0;
                const bool* key_state = SDL_GetKeyboardState(&key_count);
                std::unique_ptr<bool[]> with_test_key;
                if (test_key_held) {
                    const int at = static_cast<int>(*test_key_held);
                    const int count = std::max(key_count, at + 1);
                    with_test_key = std::make_unique<bool[]>(static_cast<std::size_t>(count));
                    for (int k = 0; k < key_count; ++k) {
                        with_test_key[static_cast<std::size_t>(k)] = key_state[k];
                    }
                    with_test_key[static_cast<std::size_t>(at)] = true;
                    key_state = with_test_key.get();
                    key_count = count;
                    test_key_held.reset();
                    pressed_in_pass = key_passes;
                }
                keys.apply(controls, glideslope::sim::key_seconds(due), key_state, key_count);
                // **While the AI flies her, the pilot's gear lever is where
                // hers is**, here or as the server says it: left where it
                // was, a gear the AI had put down to land came up as she was
                // taken back, and G pressed meanwhile moved it unseen.
                if (flight && !(online && joined)) {
                    if (flight->ai_flying()) {
                        controls.gear = flight->controls_shown().gear.value_or(controls.gear);
                    }
                } else if (online && online->own_ai_flying() &&
                           online->watching() == online->mine()) {
                    if (const auto hers = online->watched_controls(seconds_since_start());
                        hers && hers->gear) {
                        controls.gear = *hers->gear;
                    }
                }
                ++key_passes;
            }
            mapper.apply(joysticks.read(), controls);
            // **A stick held where a test says** (`--hold-stick`), as a
            // joystick held there would be, over whatever the keys did.
            if (o.hold_stick) {
                controls.aileron = (*o.hold_stick)[0];
                controls.elevator = (*o.hold_stick)[1];
                controls.rudder = (*o.hold_stick)[2];
            }
            // **A scripted player's gear lever is down from the start**: the
            // server flies her own levers from the hand-over's step, before
            // the first input worked out below arrives, and a lever left up
            // retracts a retractable gear on the runway she is put back on.
            if (!o.test_lesson_pilot.empty()) {
                controls.gear = 1.0;
            }
            // **A scripted player flying her lesson herself**
            // (`--test-lesson-pilot`): from her own prediction, once she
            // is told a stage of her own, her inputs and nothing else.
            if (!o.test_lesson_pilot.empty() && lessons && online && joined && flight &&
                flight->predicting() && !online->own_ai_flying() &&
                (lessons->state() == glideslope::frontend::LessonsScreen::State::handed_over ||
                 lessons->state() == glideslope::frontend::LessonsScreen::State::flying)) {
                const glideslope::sim::AircraftState her = flight->state();
                if (!lesson_pilot) {
                    lesson_pilot.emplace(*glideslope::frontend::lesson_test_hand(o.test_lesson_pilot));
                    lesson_pilot_from_s = her.sim_time_s;
                    lesson_pilot_last_s = her.sim_time_s;
                    std::printf("glideslope: the scripted player (%s) flies her lesson from "
                                "%.1f s\n",
                                o.test_lesson_pilot.c_str(), her.sim_time_s);
                    std::fflush(stdout);
                }
                controls = lesson_pilot->fly(her, controls,
                                             std::max(0.0, her.sim_time_s - lesson_pilot_last_s));
                lesson_pilot_last_s = her.sim_time_s;
                // A steady hand stops after its while; any hand after three
                // minutes, so that a lesson it cannot finish is debriefed
                // rather than waited on for ever. Counted on her flight's
                // own clock: simulated time.
                const double flown_s = her.sim_time_s - lesson_pilot_from_s;
                const bool steady = o.test_lesson_pilot == "steady";
                if (!lesson_pilot_gave_up &&
                    flown_s >= (steady ? o.test_lesson_pilot_for_s : 180.0)) {
                    lesson_pilot_gave_up = true;
                    std::printf("glideslope: the scripted player stops after %.1f s of her "
                                "flight, %.0f degrees turned\n",
                                flown_s, lesson_pilot->turned_deg());
                    std::fflush(stdout);
                    hand_over(true);
                }
            }
            // Whether its own was predicted up to this pass - flown here on
            // every tick, so that the prediction's clocks' difference holds -
            // before what this pass hears changes it.
            const bool predicted_before =
                online && joined && flight && flight->predicting() && !online->own_ai_flying();
            // **Handed to the AI on a server, it is not predicted**: the
            // server flies it, and it is drawn from the updates.
            const auto tick = [&](const glideslope::sim::Controls& flown) {
                if (flight && !(online && joined && online->own_ai_flying())) {
                    flight->step(flown);
                    if (o.trace) {
                        std::printf("%s\n", flight->trace().c_str());
                    }
                } else if (flight) {
                    flight->let_pass(flown);
                }
                ++ticks;
            };
            if (joined && flight) {
                // **On a server, a pass in the order glideslope::client::
                // fly_a_pass gives and says why**: the stick sent, what has
                // arrived taken in, the ticks flown on the input sent
                // before, the new one flown from the next, and what was
                // taken in heard.
                struct Link {
                    glideslope::client::Online& online;
                    glideslope::client::Flight& flight;
                    const std::function<void()> ticks_began;
                    const std::function<void()> ticks_ended;
                    const std::function<std::uint64_t()> owed_since_reckoned;
                    glideslope::sim::Controls fly(double local_s,
                                                  const glideslope::sim::Controls& stick,
                                                  std::int64_t due) {
                        // **Stamped as it leaves** (frontend::stamp_sent):
                        // the ticks owed, and any the clock has moved on
                        // since they were reckoned.
                        return online.fly(local_s, stick, flight,
                                          static_cast<std::uint64_t>(std::max<std::int64_t>(
                                              due, 0)) +
                                              owed_since_reckoned());
                    }
                    void listen(double local_s) {
                        online.listen(local_s);
                        ticks_began();
                    }
                    void ticks_flown() { ticks_ended(); }
                    void flown() { online.flown(flight); }
                    void hear() { online.hear(flight); }
                };
                Link link{*online, *flight, [&] { pass_mark = seconds_since_start(); },
                          [&] { pass_part(pass_times.ticks); },
                          [&]() -> std::uint64_t {
                              // **A test's stall between reckoning the
                              // ticks and sending** (`--stopped-sending`).
                              if (o.stopped_sending_at_s >= 0.0 &&
                                  seconds_since_start() >= o.stopped_sending_at_s) {
                                  o.stopped_sending_at_s = -1.0;
                                  std::this_thread::sleep_for(std::chrono::duration<double,
                                                                                    std::milli>(
                                      o.stopped_sending_ms));
                              }
                              const double since_s =
                                  std::chrono::duration<double>(
                                      std::chrono::steady_clock::now() - reckoned_at)
                                      .count();
                              // And the ticks a held pass left owed
                              // (--ticks-behind): reckoned, not yet flown.
                              return static_cast<std::uint64_t>(
                                         (o.unpaced ? since_s : flight->flown_in(since_s)) *
                                         static_cast<double>(
                                             glideslope::sim::steps_per_second)) +
                                     static_cast<std::uint64_t>(
                                         std::max<std::int64_t>(ticks_owed, 0));
                          }};
                glideslope::client::fly_a_pass(link, seconds_since_start(), controls, due, tick);
            } else {
                pass_mark = seconds_since_start();
                for (std::int64_t i = 0; i < due; ++i) {
                    tick(controls);
                }
                pass_part(pass_times.ticks);
            }

            pass_part(pass_times.hear);
            // **Quitting**, at a tick, straight after the steps that reach it:
            // no frame drawn and no tile waited for, so what is under way -
            // a weather refresh - is under way still. Said, flushed, for a
            // test reading through a pipe to time the way out from here
            // (glideslope_exit_timer, tests/cmake/client_quits_mid_refresh.cmake).
            // --quit-once: the quit held, by the wall clock's two minutes at
            // most, until the test's event has happened.
            bool quit_held = false;
            if (o.quit_at > 0 && ticks >= o.quit_at && !o.quit_once.empty()) {
                if (!quit_held_since) {
                    quit_held_since = std::chrono::steady_clock::now();
                }
                std::error_code exists_error;
                quit_held = !std::filesystem::exists(o.quit_once, exists_error) &&
                            std::chrono::steady_clock::now() - *quit_held_since <
                                std::chrono::minutes(2);
            }
            if (o.quit_at > 0 && ticks >= o.quit_at && !quit_held) {
                if (o.stovl_at_once && flight) {
                    const std::optional<double> trim = flight->stovl_law_pitch_trim();
                    std::printf("glideslope: her STOVL law flies her on a pitch trim of %.17g\n",
                                trim.value_or(-1.0));
                }
                if (flight && !o.weather_station.empty()) {
                    std::printf("glideslope: a weather refresh is %s\n",
                                flight->refreshing_weather() ? "under way"
                                                             : "not under way");
                }
                if (flight && !flight->air_flown().empty()) {
                    std::printf("glideslope: %s\n", flight->air_flown().c_str());
                }
                // **The server's air as flown here, to the last bit**
                // (`--test-say-air`), with the moment it is said.
                if (!o.say_air.empty()) {
                    std::ofstream said(o.say_air);
                    try {
                        const auto& stations = flight ? flight->server_stations() : nullptr;
                        said << "said at " << (online ? online->session_now_s() : -1.0)
                             << " s\n";
                        if (!stations) {
                            said << "no air flown\n";
                        } else {
                            said << glideslope::frontend::air_at_points(
                                *stations, glideslope::frontend::air_points(o.say_air_points));
                        }
                    } catch (const std::exception& e) {
                        std::fprintf(stderr, "glideslope: --test-say-air: %s\n", e.what());
                        return 1;
                    }
                    said.flush();
                    if (!said) {
                        std::fprintf(stderr, "glideslope: cannot write --test-say-air %s\n",
                                     o.say_air.c_str());
                        return 1;
                    }
                }
                std::printf("glideslope: quitting at tick %lld\n",
                            static_cast<long long>(ticks));
                std::fflush(stdout);
                break;
            }
            // The frame shot waits for every terrain tile its view needs, so
            // the same command draws the same terrain everywhere.
            bool shot_now = shooting && ticks >= o.shot_at && !quit_held;
            if (shot_now && online && joined && !said_away_at_shot) {
                said_away_at_shot = true;
                const double away_s = online->longest_kept_since_asked_s();
                longest_away_s = std::max(longest_away_s, away_s);
                std::printf("glideslope: at the shot, away from its session %.1f s at the "
                            "longest since flying began, and kept in it\n",
                            away_s);
            }
            // **Taken over**: the flight is the aircraft taken over now, from
            // the motion the server gave it - the same aeroplane made to be
            // where that one is, or another built as it.
            // **--take-over-after given again waits for the answer to the
            // one before**, and for something ridden along in: the time is
            // only the earliest it may be asked.
            if (!online) {
                press_due(static_cast<double>(ticks) /
                          static_cast<double>(glideslope::sim::steps_per_second));
            }
            if (online && joined && flight) {
                // **Her gear going up, as her levers are told**, riding along
                // (`--take-over-as-her-gear-goes-up`): down seen, then up. Down
                // counts only once the take-over may be asked, so that the ask
                // follows her lever going up, and not the end of a retraction
                // the time came in: her answer then has the whole retraction
                // to arrive in, however slow the machine.
                bool her_gear_going_up = !o.take_over_as_gear_goes_up;
                if (o.take_over_as_gear_goes_up &&
                    online->watching() != glideslope::net::no_aircraft) {
                    if (const auto her = online->watched_controls(seconds_since_start());
                        her && her->gear) {
                        if (*her->gear >= 0.5) {
                            seen_her_gear_down =
                                seen_her_gear_down ||
                                (take_overs_asked < o.take_over_after_s.size() &&
                                 static_cast<double>(ticks) >=
                                     o.take_over_after_s[take_overs_asked] *
                                         glideslope::sim::steps_per_second);
                        } else if (seen_her_gear_down) {
                            her_gear_going_up = true;
                        }
                    }
                }
                // **Her hovering**, riding along (`--take-over-when-hovering`):
                // under half a metre a second over the ground, as the last
                // frame drew her, for three seconds of the session's clock -
                // an event, as glideslope_cli's `--when-hovering`.
                bool her_hovering = !o.take_over_when_hovering;
                if (o.take_over_when_hovering) {
                    const auto her = std::find_if(
                        others_now.begin(), others_now.end(),
                        [&](const glideslope::client::Other& other) {
                            return other.number == online->watching();
                        });
                    const auto heard_s = online->newest_heard_s();
                    if (her == others_now.end() || !heard_s || her->wrecked ||
                        std::hypot(her->north_mps, her->east_mps, her->down_mps) >= 0.5) {
                        her_hovering_from_s = -1.0;
                    } else if (her_hovering_from_s < 0.0) {
                        her_hovering_from_s = *heard_s;
                    }
                    her_hovering = her_hovering_from_s >= 0.0 && heard_s &&
                                   *heard_s - her_hovering_from_s >= 3.0;
                }
                // **Her slowed** (`--take-over-when-under`), as the last
                // frame drew her.
                bool her_slowed = o.take_over_when_under_mps < 0.0;
                if (!her_slowed) {
                    const auto her = std::find_if(
                        others_now.begin(), others_now.end(),
                        [&](const glideslope::client::Other& other) {
                            return other.number == online->watching();
                        });
                    her_slowed = her != others_now.end() && !her->wrecked &&
                                 std::hypot(her->north_mps, her->east_mps, her->down_mps) <
                                     o.take_over_when_under_mps;
                }
                if (take_overs_asked < o.take_over_after_s.size() && her_gear_going_up &&
                    her_hovering && her_slowed &&
                    static_cast<double>(ticks) >=
                        o.take_over_after_s[take_overs_asked] *
                            glideslope::sim::steps_per_second &&
                    online->watching() != glideslope::net::no_aircraft &&
                    !online->taking_over()) {
                    ++take_overs_asked;
                    for (int w = 0; w < o.watches_before_take_over; ++w) {
                        online->watch(online->watching());
                    }
                    const std::uint8_t asked =
                        o.take_over_own ? online->mine() : online->watching();
                    if (online->take_over(asked)) {
                        take_over_asked_at = ticks;
                        std::printf("glideslope: asked to take over aircraft %u\n",
                                    static_cast<unsigned>(asked));
                    } else {
                        std::printf("glideslope: aircraft %u not asked for: it is this "
                                    "client's own, or there is no session\n",
                                    static_cast<unsigned>(asked));
                    }
                    if (o.press_a_with_take_over) {
                        press_a();
                    }
                }
                const double joined_s =
                    static_cast<double>(ticks) /
                    static_cast<double>(glideslope::sim::steps_per_second);
                // **A test's key presses, on the session's clock** where on
                // a server (`--press-after`): from the step the server gave
                // her to the newest it has said - not this client's ticks,
                // which begin only once its flight is built. A Windows debug
                // client built hers some 4 s after the server gave her,
                // pressed L 30 s after that, and found her 89 m from the
                // gate's near edge (CI run 42930877921); held up 5 s on
                // purpose (`--slow-start 5`), 66 m. Its other test timings
                // (`--copilot-after` and the rest) stay on its ticks: on the
                // session's clock a slow client caught up on them at once,
                // and sent what it was told to space out on one pass after
                // another. Alone, its ticks too.
                double pressed_s = joined_s;
                if (online && joined) {
                    if (const auto heard_s = online->newest_heard_s()) {
                        pressed_s = std::max(
                            0.0, *heard_s - static_cast<double>(joined->given_steps) /
                                                static_cast<double>(
                                                    glideslope::sim::steps_per_second));
                    }
                }
                make_the_copilot();
                if (o.copilot_after_s >= 0.0 && !asked_the_copilot &&
                    joined_s >= o.copilot_after_s) {
                    asked_the_copilot = true;
                    ask_the_copilot();
                }
                // Its copilot looked at between frames: never waits for the
                // model, and sends its route when one is due.
                if (copilot && online->own_heard()) {
                    try {
                        const auto& [heard_s, own] = *online->own_heard();
                        const glideslope::world::Geodetic at =
                            glideslope::world::to_geodetic({own.x_m, own.y_m, own.z_m});
                        if (auto route = copilot->look(
                                heard_s, own,
                                glideslope::frontend::wet_runways(
                                    flight ? flight->weather_report() : nullptr),
                                flight ? std::optional<double>(flight->weight_lbs())
                                       : std::nullopt)) {
                            // Measured from its first waypoint - or, a
                            // landing alone, from the runway's threshold.
                            route_to = glideslope::sim::Waypoint{};
                            if (!route->waypoints.empty()) {
                                const glideslope::net::RouteWaypoint& first =
                                    route->waypoints.front();
                                route_to->name = first.name;
                                route_to->latitude_deg = first.latitude_deg;
                                route_to->longitude_deg = first.longitude_deg;
                            } else if (route->landing) {
                                route_to->name = route->landing->name;
                                route_to->latitude_deg = route->landing->latitude_deg;
                                route_to->longitude_deg = route->landing->longitude_deg;
                            }
                            route_sent_m = glideslope::sim::distance_m(
                                at.latitude_deg, at.longitude_deg, route_to->latitude_deg,
                                route_to->longitude_deg);
                            online->send_route(std::move(*route));
                            copilot_route_sent = true;
                        }
                        if (route_to) {
                            route_now_m = glideslope::sim::distance_m(
                                at.latitude_deg, at.longitude_deg, route_to->latitude_deg,
                                route_to->longitude_deg);
                        }
                    } catch (const std::exception& e) {
                        std::printf("glideslope: copilot: %s\n", e.what());
                    }
                    for (const std::string& line : copilot->said()) {
                        std::printf("glideslope: %s\n", line.c_str());
                    }
                }
                if (o.learnt_landing_after_s >= 0.0 && !asked_for_learnt &&
                    joined_s >= o.learnt_landing_after_s) {
                    asked_for_learnt = true;
                    ask_for_learnt();
                }
                if (const bool learnt = online->own_learnt_landing(); learnt != learnt_had_it) {
                    learnt_had_it = learnt;
                    std::printf("glideslope: %s\n",
                                learnt ? "the server says the learnt landing has this aircraft"
                                       : "the learnt landing no longer has this aircraft");
                    std::fflush(stdout);
                    say_the_hud = learnt;
                    if (learnt) {
                        notice.clear();
                    }
                }
                if (learnt_had_it && !learnt_landed && online->own_heard()) {
                    const auto& [heard_s, own] = *online->own_heard();
                    if (std::hypot(own.vx_mps, own.vy_mps, own.vz_mps) < 0.1F) {
                        if (at_rest_from_s < 0.0) {
                            at_rest_from_s = heard_s;
                        }
                        if (heard_s - at_rest_from_s >= 2.0) {
                            learnt_landed = true;
                            std::printf("glideslope: aircraft %u is at rest, landed by the "
                                        "learnt landing\n",
                                        static_cast<unsigned>(online->mine()));
                            std::fflush(stdout);
                            say_the_hud = true;
                        }
                    } else {
                        at_rest_from_s = -1.0;
                    }
                }
                // **Refused, the player is told why**, on the HUD for ten
                // seconds of flight and here.
                for (const std::string& why : online->refused_learnt_landings()) {
                    std::printf("glideslope: the server refused the learnt landing: %s\n",
                                why.c_str());
                    std::fflush(stdout);
                    notice = "refused: " + why;
                    notice_until = ticks + 10 * glideslope::sim::steps_per_second;
                    say_the_hud = true;
                }
                // **The lessons screen**, made for her aeroplane's class once
                // joined, and shown with a lesson chosen by `--lesson`, and
                // asked for.
                if (!lessons) {
                    const auto all = glideslope::sim::read_lessons(
                        glideslope::platform::data_directory());
                    const glideslope::sim::CatalogueEntry hers = glideslope::sim::find_aircraft(
                        glideslope::platform::data_directory(), joined->aircraft_id);
                    lessons.emplace(all, hers.aircraft_class, hers.id);
                    std::printf("glideslope: %zu lessons for the %s\n", lessons->count(),
                                hers.id.c_str());
                    if (!o.lesson.empty() && !o.shot_lesson.empty()) {
                        // Closed first, for its shot; chosen once it is.
                    } else if (!o.lesson.empty()) {
                        if (!lessons->choose(o.lesson)) {
                            std::printf("glideslope: no lesson %s for the %s\n",
                                        o.lesson.c_str(), hers.id.c_str());
                        }
                    }
                    std::fflush(stdout);
                }
                if (!o.lesson.empty() && !o.shot_lesson.empty() && lesson_states_step == 0 &&
                    lesson_shot.count(glideslope::frontend::LessonsScreen::State::closed) > 0) {
                    lesson_states_step = 1;
                    if (!lessons->choose(o.lesson)) {
                        std::printf("glideslope: no lesson %s for the %s\n", o.lesson.c_str(),
                                    joined->aircraft_id.c_str());
                        std::fflush(stdout);
                    }
                }
                // Asked once the list showing it has been drawn - shot,
                // where it is shot - as Return asks.
                if (!o.lesson.empty() && lessons->state() ==
                        glideslope::frontend::LessonsScreen::State::choosing &&
                    (o.shot_lesson.empty() ||
                     lesson_shot.count(glideslope::frontend::LessonsScreen::State::choosing) > 0) &&
                    (lesson_states_step <= 1 || lesson_states_step == 3 || lesson_states_step == 5)) {
                    if (const auto id = lessons->ask()) {
                        online->ask_lesson(*id);
                        std::printf("glideslope: asked the server for the lesson %s\n",
                                    id->c_str());
                        std::fflush(stdout);
                        lesson_states_step = lesson_states_step == 3 ? 4 : lesson_states_step == 5 ? 6 : 2;
                    }
                }
                // The hand-over shown for its while before her own first
                // stage (LessonsScreen::pass), on the client's ticks.
                lessons->pass(static_cast<double>(ticks - lesson_ticks_passed) /
                              static_cast<double>(glideslope::sim::steps_per_second));
                lesson_ticks_passed = ticks;
                // **Loaded again, the same aeroplane**, as the server says
                // with her `AIRCRAFT` - a lesson loads her at the weight its
                // figures were measured at as it begins, and again where it
                // puts her back for her own turn: her prediction put at that
                // loading where she is, her tanks filled to it, so that from
                // the hand-over on she is flown as heavy as the server flies
                // her. Before her `LESSON`s are read, which the server sends
                // after it. (A loading's name empty is her model's own, which
                // a load cannot put back over another's.) **Only a loading
                // of another name is put on her**: the same name again - a
                // put-back, or her `AIRCRAFT` said again as she is given back
                // to a person - puts the same pointmasses on her, and her
                // tanks come below, as the server has them; refused, she
                // keeps the tanks she had. **Her tanks as
                // the server says them** (since version 24), each time it
                // says her again - loaded, or given back to a person: the
                // fuel burned while this client did not predict her (an
                // instructor flying a lesson begun in the air, the AI
                // flying her) put on her too, so that her prediction weighs
                // her as the server does; and the first time it is heard
                // for her flight, where they are not hers already - joined
                // late, taken over, joined again.
                if (const auto told = online->own_loading();
                    told && told->aircraft_id == flight->aircraft().id) {
                    const bool first = !own_loading_told;
                    const bool said_again = first || told->told != *own_loading_told;
                    own_loading_told = told->told;
                    if (said_again && !told->loading.empty() && told->loading != start.loading) {
                        start.loading = told->loading;
                        joined->loading = told->loading;
                        if (const auto loaded = flight->load(glideslope::platform::data_directory(),
                                                             told->loading)) {
                            std::printf("glideslope: the server loads her at the %s loading: she "
                                        "is predicted at %.0f lb, %.0f lb of fuel burned from "
                                        "tanks it does not name\n",
                                        told->loading.c_str(), loaded->weight_lbs,
                                        loaded->burned_lbs);
                        } else {
                            std::printf("glideslope: the server loads her at the %s loading, "
                                        "which her figures here do not name: she is predicted "
                                        "as she was\n",
                                        told->loading.c_str());
                        }
                        std::fflush(stdout);
                    }
                    if (said_again) {
                        if (const auto tanked = flight->put_tanks(told->tank_lbs)) {
                            if (tanked->changed || !first) {
                                std::printf("glideslope: the server says her tanks: she is "
                                            "predicted at %.0f lb\n",
                                            tanked->weight_lbs);
                            }
                        } else {
                            std::printf("glideslope: the server says %zu tanks of hers, one "
                                        "not a tank of hers or holding more than it can: "
                                        "she is predicted as she was\n",
                                        told->tank_lbs.size());
                        }
                        std::fflush(stdout);
                    }
                }
                for (const glideslope::net::LessonTold& told : online->lessons()) {
                    lessons->told(told);
                    std::printf("glideslope: the server says of the lesson %s: %s",
                                told.lesson.c_str(),
                                glideslope::frontend::LessonsScreen::name_of(
                                    glideslope::frontend::LessonsScreen::state_of(told.part)));
                    if (told.part == glideslope::net::LessonPart::demonstrating ||
                        told.part == glideslope::net::LessonPart::flying) {
                        std::printf(", stage %u of %u", static_cast<unsigned>(told.stage) + 1U,
                                    static_cast<unsigned>(told.stages));
                    }
                    if (told.part == glideslope::net::LessonPart::handed_over ||
                        told.part == glideslope::net::LessonPart::debriefed) {
                        std::printf(", %u of %u stages flown", static_cast<unsigned>(told.stage),
                                    static_cast<unsigned>(told.stages));
                    }
                    for (const std::string& line : told.lines) {
                        std::printf("; %s", line.c_str());
                    }
                    std::printf("\n");
                    // **Handed over, at what loading her prediction flies
                    // her** - the server's, as it last said (`AIRCRAFT`),
                    // for a test to hold against the server's.
                    if (told.part == glideslope::net::LessonPart::handed_over) {
                        std::printf("glideslope: handed the lesson %s, she is predicted %s%s, "
                                    "%.0f lb\n",
                                    told.lesson.c_str(),
                                    start.loading.empty() ? "as her model is" : "at the ",
                                    start.loading.empty()
                                        ? ""
                                        : (start.loading + " loading").c_str(),
                                    flight->weight_lbs());
                    }
                    std::fflush(stdout);
                }
                // **Every state, in a run** (`--test-lesson-states`): once
                // handed over and shot, a lesson the server refuses; once
                // that is shot, the first again, taken back from the
                // instructor once its demonstration is shot.
                if (!o.test_lesson_states.empty()) {
                    using State = glideslope::frontend::LessonsScreen::State;
                    // Handed over, she flies it herself (the scripted
                    // player, `--test-lesson-pilot`) to her own debrief.
                    if (lesson_states_step == 2 && lesson_shot.count(State::handed_over) > 0 &&
                        lesson_shot.count(State::flying) > 0 &&
                        lesson_shot.count(State::debriefed) > 0) {
                        lesson_states_step = 3;
                        online->ask_lesson(o.test_lesson_states);
                        std::printf("glideslope: asked the server for the lesson %s\n",
                                    o.test_lesson_states.c_str());
                        std::fflush(stdout);
                    } else if (lesson_states_step == 3 && lesson_shot.count(State::refused) > 0 &&
                               lessons->state() == State::refused) {
                        (void)lessons->choose(o.lesson);
                    } else if (lesson_states_step == 4 &&
                               lessons->state() == State::demonstrating) {
                        lesson_states_step = 5;
                        hand_over(false);
                        std::printf("glideslope: took her back from the instructor\n");
                        std::fflush(stdout);
                    } else if (lesson_states_step == 5 && lesson_shot.count(State::ended) > 0 &&
                               lessons->state() == State::ended) {
                        // **And once more, handed to the AI** as the
                        // instructor demonstrates: the AI, not the lesson,
                        // flies her from then on.
                        (void)lessons->choose(o.lesson);
                    } else if (lesson_states_step == 6 &&
                               lessons->state() == State::demonstrating) {
                        lesson_states_step = 7;
                        hand_over(true);
                        std::printf("glideslope: handed her to the AI from the instructor\n");
                        std::fflush(stdout);
                    }
                }
                // **An instruction for other traffic**, as a tower gives
                // one: on the HUD for thirty seconds of flight, and here.
                for (const std::string& what : online->instructions()) {
                    std::printf("glideslope: the server asks: %s\n", what.c_str());
                    std::fflush(stdout);
                    notice = what;
                    notice_until = ticks + 30 * glideslope::sim::steps_per_second;
                    say_the_hud = true;
                }
                press_due(pressed_s);
                if (o.hand_over_after_s >= 0.0 && !asked_to_hand_over &&
                    joined_s >= o.hand_over_after_s) {
                    asked_to_hand_over = true;
                    hand_over(true);
                }
                if (o.stall_after_s >= 0.0 && !asked_to_stall &&
                    joined_s >= o.stall_after_s) {
                    asked_to_stall = true;
                    online->stall();
                    std::printf("glideslope: stalling, sending and answering nothing, until "
                                "the server lets this client go\n");
                }
                if (o.take_back_after_s >= 0.0 && !asked_to_take_back &&
                    joined_s >= o.take_back_after_s) {
                    asked_to_take_back = true;
                    hand_over(false);
                }
                if (!o.take_back_once.empty() && !asked_to_take_back &&
                    online->own_ai_flying()) {
                    std::error_code exists_error;
                    if (std::filesystem::exists(o.take_back_once, exists_error)) {
                        asked_to_take_back = true;
                        hand_over(false);
                    }
                }
                if (models_next < o.next_model_after_s.size() &&
                    joined_s >= o.next_model_after_s[models_next]) {
                    ++models_next;
                    next_model();
                }
                if (rode_next < o.next_aircraft_after_s.size() &&
                    joined_s >= o.next_aircraft_after_s[rode_next]) {
                    ++rode_next;
                    ride_next();
                }
                if (const auto taken = online->taken_over()) {
                    // **Her flaps where the server says they are** at the
                    // word that gave her (since protocol 19), asked at the
                    // take-over (Online::taken_over): an AI's S.23 may
                    // have her motor winding them, and the flaps of the
                    // aircraft left behind are not hers.
                    const std::optional<double> flaps_at =
                        taken->levers ? std::optional<double>(taken->levers->flaps_at)
                                      : std::nullopt;
                    // Another aeroplane, or the same one loaded otherwise
                    // (`AIRCRAFT`'s loading): her flight made again.
                    if (taken->aircraft_id != flight->aircraft().id ||
                        taken->loading != start.loading) {
                        start.loading = taken->loading;
                        if (flaps_at) {
                            start.flaps = *flaps_at;
                        }
                        const glideslope::world::Geodetic g = glideslope::world::to_geodetic(
                            {taken->motion.location_ecef_m[0], taken->motion.location_ecef_m[1],
                             taken->motion.location_ecef_m[2]});
                        start.aircraft = taken->aircraft_id;
                        start.latitude_deg = g.latitude_deg;
                        start.longitude_deg = g.longitude_deg;
                        start.height_m = g.height_m;
                        auto hers = std::make_unique<glideslope::client::Flight>(
                            glideslope::platform::data_directory(),
                            glideslope::platform::cache_directory(), start);
                        if (!taken->again) {
                            hers->gone_by_from(*flight);
                        }
                        flight = std::move(hers);
                        own_loading_told.reset();
                        if (o.nan_at >= 0) {
                            flight->give_nan_at(o.nan_at);
                        }
                        if (o.nan_words_at >= 0) {
                            flight->give_nan_words_at(o.nan_words_at, o.nan_words_for);
                        }
                        remove_parts(aircraft_mesh);
                        has_aircraft_mesh = false;
                        // What the flight it replaces had: the input it is on,
                        // and the checklist on screen, where this one has it.
                        flight->set_input_sequence(online->sequence());
                        if (!o.checklist.empty()) {
                            flight->show_checklist(checklist_phase);
                            if (!flight->showing_checklist()) {
                                std::printf("glideslope: the %s ships no checklists\n",
                                            flight->aircraft().id.c_str());
                            }
                        }
                    }
                    // **Flown on to now** from the word that gave it, where
                    // the prediction knows how: taken over from a flight
                    // predicted up to now (another aeroplane is a flight
                    // built afresh, with nothing predicted, and only put
                    // there).
                    flight->forget_held();
                    // Where her flaps were before she was put where told:
                    // the aircraft left behind's, which a client that kept
                    // them would begin her at.
                    const std::optional<double> flaps_had = flight->flaps_at();
                    // **What the server holds her on until this client's
                    // next input** (glideslope_server, `Fleet::take_over`):
                    // her levers as told, on the input sent last for the
                    // rest, each as the wire rounds it. Her prediction flies
                    // it from her word on, and on every step flown on an
                    // input sent before the take-over - the aircraft left's
                    // stick, which flown there put her right at the first
                    // word after by a latency's worth of steps' difference.
                    std::optional<glideslope::sim::Prediction::HeldUntil> held;
                    if (!taken->again && taken->levers) {
                        glideslope::sim::Controls hers = online->last_sent();
                        glideslope::frontend::keep_held(*taken->levers, hers);
                        // **And her own STOVL selector**, which the server
                        // holds her on and her levers do not say: on the
                        // aircraft left's, off, a law flown on to now began
                        // to convert her back, and was made again.
                        hers.stovl = glideslope::frontend::selector_told(taken->law);
                        held = glideslope::sim::Prediction::HeldUntil{
                            online->sequence(), glideslope::sim::Controls::from_list(
                                                    glideslope::net::as_sent(hers.as_list()))};
                    }
                    // **Her engines and flight controls as the server had
                    // them** at the motion's step (`GIVEN_STATE`): put on
                    // her in place of the aircraft left's, however she is
                    // begun (Flight::adopt).
                    // **Her flaps are in them**, at their step: where her
                    // levers say them, not put on over them.
                    if (taken->given_unsaid) {
                        std::printf("glideslope: the server could not say aircraft %u's "
                                    "engines and flight controls; begun on this client's own\n",
                                    static_cast<unsigned>(taken->number));
                        std::fflush(stdout);
                    }
                    const std::optional<double> flaps_put =
                        taken->given ? std::nullopt : flaps_at;
                    std::size_t flown_on = 0;
                    if (taken->law) {
                        if (flaps_put) {
                            flight->begin_flaps_at(*flaps_put);
                        }
                        // **Taken over, flown on to now** through the steps
                        // gone by since the law was told, on what the server
                        // holds her on. Joined again, the steps gone by were
                        // another session's.
                        if (taken->again) {
                            flight->adopt(taken->motion, taken->law, taken->given);
                        } else {
                            flown_on = flight->adopt_to_now(taken->motion, taken->law,
                                                            taken->given, held);
                            std::printf("glideslope: taken over, her prediction begun on the "
                                        "server's LAW_STATE at %.3f s: stage %u, %zu steps flown "
                                        "on to now\n",
                                        taken->law->simulation_time_s,
                                        static_cast<unsigned>(taken->law->stage), flown_on);
                            std::fflush(stdout);
                        }
                    } else if (predicted_before && !taken->again) {
                        // **Flown on to now from their step**, with their
                        // motion: the take-over's word, self-contained.
                        flown_on = flight->adopt(
                            taken->given ? glideslope::client::motion_of(taken->given->motion)
                                         : taken->motion,
                            taken->given ? glideslope::frontend::server_steps_of(
                                               taken->given->simulation_time_s)
                                         : taken->server_steps,
                            flaps_put, held, taken->given);
                    } else {
                        if (flaps_put) {
                            flight->begin_flaps_at(*flaps_put);
                        }
                        flight->adopt(taken->motion, std::nullopt, taken->given);
                        if (held) {
                            flight->held_until_after(*held);
                        }
                    }
                    if (flaps_at && flight->flaps_at()) {
                        std::printf("glideslope: %s, her flaps told %.4f where they "
                                    "are and %.4f the lever; her prediction's %.4f, flown on "
                                    "to now, %zu steps; they had been %.4f\n",
                                    taken->again ? "joined again" : "taken over", *flaps_at,
                                    taken->levers->flaps, *flight->flaps_at(), flown_on,
                                    flaps_had.value_or(0.0));
                        std::fflush(stdout);
                    }
                    // Joined again, it is a new aircraft, which the old
                    // one's place says nothing of: nothing is blended.
                    if (!taken->again) {
                        own_shown.taken_over(taken->number);
                    }
                    // **Taken over or joined again, the stick is put where
                    // her levers are**, as at joining (frontend::keep_held):
                    // her stick and pedals, trims, throttle, flaps, mixture
                    // and propeller, gear and speedbrake - the person's input
                    // moves on from them, and `--test-pilot` flies her gear
                    // there. Kept at its own, the first input sent lowered
                    // the gear of an aircraft taken over as she retracted
                    // it, raised it on one given on final joining again, and
                    // put her flaps and throttle where the aircraft left had
                    // them. Nothing is sent until now (Online::fly).
                    if (taken->levers) {
                        const char* const how = taken->again ? "joined again" : "taken over";
                        std::printf("glideslope: %s, the stick was: %s\n", how,
                                    glideslope::frontend::levers_said(controls).c_str());
                        glideslope::frontend::keep_held(*taken->levers, controls);
                        std::printf("glideslope: %s, her levers told: %s\n", how,
                                    glideslope::frontend::levers_said(*taken->levers).c_str());
                        // **And her STOVL selector where the server holds
                        // it** (frontend::selector_told): the law told
                        // says it, off while none flies her. Her
                        // levers do not say it, and kept at its own, a
                        // stick from an F-35B hovering converted a
                        // wing-borne one taken over. Her brakes are left
                        // the person's: held, not latched, they are where
                        // the person's feet and keys have them.
                        const double was = controls.stovl;
                        controls.stovl = glideslope::frontend::selector_told(taken->law);
                        std::printf("glideslope: taken over, the stick's STOVL selector was "
                                    "%.0f, hers as her law is told %.0f\n",
                                    was, controls.stovl);
                        std::fflush(stdout);
                        taken_over_at_tick = ticks;
                    }
                    // **Given when she was first given**: a take-over or a
                    // joining again keeps the step the presses count from.
                    const std::uint64_t given_steps = joined ? joined->given_steps : 0;
                    joined = *taken;
                    joined->given_steps = given_steps;
                    std::printf(taken->again
                                    ? "glideslope: joined again: the server gave this client "
                                      "aircraft %u, the %s\n"
                                    : "glideslope: took over aircraft %u, the %s\n",
                                static_cast<unsigned>(taken->number),
                                taken->aircraft_id.c_str());
                    // **And on what clock**: the new session's, from the
                    // update that gave it, beside the old one's newest - a
                    // server started again counts from nought.
                    if (taken->again && online->old_session_s()) {
                        std::printf("glideslope: joined again at %.1f s on the server's clock, "
                                    "the old session's newest word at %.1f s\n",
                                    static_cast<double>(taken->server_steps) /
                                        static_cast<double>(glideslope::sim::steps_per_second),
                                    *online->old_session_s());
                    }
                }
                for (const std::uint8_t refused : online->refused_take_overs()) {
                    std::printf("glideslope: the server refused to take over aircraft %u\n",
                                static_cast<unsigned>(refused));
                }
                // **No answer in five seconds** - more than any round trip
                // this project expects - and the take-over is
                // given up: held for ever, A would do nothing again.
                if (const auto asked = online->taking_over();
                    asked && ticks - take_over_asked_at > 5 * glideslope::sim::steps_per_second) {
                    online->give_up_take_over();
                    // **And its inputs sent again**: none is sent while a
                    // take-over is asked (Online::fly), so an answer never
                    // coming - a refusal the server could not queue - would
                    // otherwise stall it for good. Five seconds counted in
                    // this client's own steps, which keep to its wall clock:
                    // a held-up server does not slow them. Longer than the
                    // 3 s a test server once gave a join before dropping it
                    // on a loaded runner (tests/cmake/server_behind.cmake;
                    // the join's real wait, cut off there, is not known),
                    // and under the 10 s after which the server drops a
                    // client it has not heard from (default_timeout_s).
                    std::printf("glideslope: no answer to the take-over of aircraft %u in 5 s: "
                                "given up, its inputs sent again\n",
                                static_cast<unsigned>(*asked));
                }
                // **A held for the answer**, which has come: for whichever
                // aircraft is its own now.
                if (a_held && !online->taking_over()) {
                    a_held = false;
                    std::printf("glideslope: A, held, is for aircraft %u\n",
                                static_cast<unsigned>(online->mine()));
                    hand_over(!online->own_ai_flying());
                }
            }
            // **Who flies its own, as the server said**: at a switch a frame
            // is drawn, shot or not, and says what its HUD read. Handed over,
            // it rides along in its own aircraft - its seat, and its controls
            // as the AI moves them - unless riding along in another already.
            bool switched_now = false;
            if (online && joined && online->switched()) {
                switched_now = true;
                if (online->own_ai_flying() &&
                    online->watching() == glideslope::net::no_aircraft) {
                    online->watch(online->mine());
                } else if (!online->own_ai_flying() && online->watching() == online->mine()) {
                    // Taken back: its own flight is flown here again, and
                    // riding along in nothing is riding in it.
                    online->watch(glideslope::net::no_aircraft);
                }
            }
            // **On a server, everybody else as they are now**, and the one
            // being ridden along in, if any: its own among them while the AI
            // flies it.
            if (online && joined) {
                others_now = online->others(seconds_since_start());
                // **W held for the answer**, which has come - taken,
                // refused or given up - and the sky it gives is in hand.
                if (w_held && !online->taking_over()) {
                    w_held = false;
                    std::printf("glideslope: W, held, is pressed now, aircraft %u this "
                                "client's own\n",
                                static_cast<unsigned>(online->mine()));
                    ride_next_now();
                }
                if (o.ride_along && !rode_along) {
                    for (const glideslope::client::Other& other : others_now) {
                        if (o.ride_along_person
                                ? !other.ai_flying && other.number != online->mine()
                                : other.ai_flying) {
                            online->watch(other.number);
                            rode_along = true;
                            std::printf("glideslope: riding along in aircraft %u\n",
                                        static_cast<unsigned>(other.number));
                            break;
                        }
                    }
                }
                // **Riding along, the shot waits for what it is of**: an
                // aircraft ridden in, and its controls, which come some
                // updates after the server is told - later than the shot's
                // tick on a slow machine, which then drew a HUD without them.
                // A minute of the flight past the shot's tick is as long as any
                // machine needs; past it the shot is drawn as things are, and
                // says what it heard, so a test fails saying why.
                const bool waited_long = ticks >= o.shot_at + 60 * glideslope::sim::steps_per_second;
                if (shot_now && o.ride_along && !waited_long &&
                    (!rode_along || (online->watching() != glideslope::net::no_aircraft &&
                                     !online->watched_controls(seconds_since_start())))) {
                    shot_now = false;
                }
                // **Taken back, the shot waits for the server to have said
                // so** and to have flown it by an input sent since: events,
                // not the clock, which a slow machine outruns. The same
                // minute past the tick bounds it.
                const bool back_unheard =
                    asked_to_take_back &&
                    (online->own_ai_flying() || !online->flown_since_taken_over());
                if (shot_now && back_unheard && !waited_long) {
                    shot_now = false;
                }
                // **A take-over asked, the shot waits for it to be answered**
                // and her levers said (Online::taken_over), the same minute
                // bounding it.
                if (shot_now && !waited_long &&
                    (online->taking_over() || online->asking_levers())) {
                    shot_now = false;
                }
                // **Taken back at its event, 25 s of it flown** before the shot
                // (`--take-back-once`): words enough to compare. Fifteen
                // minutes past the shot's tick it is drawn as things are.
                if (!o.take_back_once.empty() && taken_back_at_tick < 0 &&
                    online->taken_back() && !online->own_ai_flying()) {
                    taken_back_at_tick = ticks;
                }
                if (shot_now && !o.take_back_once.empty() &&
                    (taken_back_at_tick < 0 ||
                     ticks < taken_back_at_tick + 25 * glideslope::sim::steps_per_second) &&
                    ticks < o.shot_at + 900 * glideslope::sim::steps_per_second) {
                    shot_now = false;
                }
                // **And taken over once slowed**, the same 25 s.
                if (shot_now && o.take_over_when_under_mps >= 0.0 &&
                    (taken_over_at_tick < 0 ||
                     ticks < taken_over_at_tick + 25 * glideslope::sim::steps_per_second) &&
                    ticks < o.shot_at + 900 * glideslope::sim::steps_per_second) {
                    shot_now = false;
                }
                // **Asked to, the shot waits for ten seconds of flight after
                // a take-over asked when she hovers**
                // (`--take-over-when-hovering`): the hover is waited for, so
                // fifteen minutes of the flight past its tick bound it -
                // more than twice the slowest machine's wait for it.
                if (shot_now && o.take_over_when_hovering &&
                    (taken_over_at_tick < 0 ||
                     ticks <
                         taken_over_at_tick + 10 * glideslope::sim::steps_per_second) &&
                    ticks < o.shot_at + 900 * glideslope::sim::steps_per_second) {
                    shot_now = false;
                }
                // **Asked to, the shot waits for a large correction to have
                // been taken up** (`--shot-once-corrected`): the server's
                // move heard, and a second flown since - four times the
                // correction's blend - so that the frames taking it up are
                // measured. The same minute.
                if (o.shot_once_corrected_m > 0.0 && corrected_large_at < 0 &&
                    online->worst_correction_m() >= o.shot_once_corrected_m) {
                    corrected_large_at = ticks;
                }
                const bool correction_unheard =
                    o.shot_once_corrected_m > 0.0 &&
                    (corrected_large_at < 0 ||
                     ticks < corrected_large_at + glideslope::sim::steps_per_second);
                if (shot_now && correction_unheard && !waited_long) {
                    shot_now = false;
                }
                if (shot_now && o.shot_once_corrected_m > 0.0) {
                    std::printf("glideslope: the shot drawn %.1f s past its tick; %s\n",
                                static_cast<double>(ticks - o.shot_at) /
                                    static_cast<double>(glideslope::sim::steps_per_second),
                                correction_unheard
                                    ? "no correction that large yet taken up"
                                    : "a correction that large heard, and a second flown since");
                }
                // **Stalled, the shot waits for it to have joined again** and
                // for the server to have flown its new aircraft by an input
                // sent since: the same events, the same minute.
                const bool await_again = asked_to_stall || o.shot_once_joined_again;
                const bool again_unheard =
                    await_again &&
                    (!online->had_by_joining_again() || !online->flown_since_taken_over());
                if (shot_now && again_unheard && !waited_long) {
                    shot_now = false;
                }
                // **Refused by a forger, the shot waits for it to have gone
                // back** to its old session and been flown there by an input
                // sent since: the same events, the same minute.
                const bool back_in_old_unheard =
                    o.shot_once_back &&
                    (!online->gone_back() || !online->flown_since_going_back());
                if (shot_now && back_in_old_unheard && !waited_long) {
                    shot_now = false;
                }
                // **Asked to, the shot waits for the learnt landing to have
                // her at rest**: events, the landing taking two minutes and
                // more; five minutes of the flight past its tick bound it.
                if (shot_now && o.shot_once_landed && !learnt_landed &&
                    ticks < o.shot_at + 300 * glideslope::sim::steps_per_second) {
                    shot_now = false;
                }
                if (shot_now && o.shot_once_landed) {
                    std::printf("glideslope: the shot drawn %.1f s past its tick; %s\n",
                                static_cast<double>(ticks - o.shot_at) /
                                    static_cast<double>(glideslope::sim::steps_per_second),
                                learnt_landed ? "landed by the learnt landing, at rest"
                                              : "not landed by the learnt landing");
                }
                // **Handed over and not taken back, the shot waits for the
                // server to have said the AI has it**: the same minute.
                const bool handed_unheard = asked_to_hand_over && !asked_to_take_back &&
                                            !online->own_ai_flying();
                if (shot_now && handed_unheard && !waited_long) {
                    shot_now = false;
                }
                if (shot_now && o.shot_once_back) {
                    std::printf("glideslope: the shot drawn %.1f s past its tick; %s (input "
                                "%u sent, %u applied, %u when it went back)\n",
                                static_cast<double>(ticks - o.shot_at) /
                                    static_cast<double>(glideslope::sim::steps_per_second),
                                back_in_old_unheard
                                    ? "not yet gone back to its old session and flown"
                                    : "gone back to its old session, and flown by an input "
                                      "sent since",
                                online->sequence(), online->applied(), online->back_at());
                }
                // **Its copilot asked, the shot waits for its route to be
                // sent and the server to have given the AI the aircraft**:
                // events again - the copilot's ground made and the model's
                // answer taken, which on a slow machine is well past any
                // tick. Five minutes of the flight past it bound it, or what
                // `--test-copilot-wait` says.
                // Flown, not refused: 200 m nearer its first waypoint than
                // when it was sent.
                const bool route_flown = route_to && route_now_m <= route_sent_m - 200.0;
                const bool copilot_unheard =
                    asked_the_copilot &&
                    (!copilot_route_sent || !online->own_ai_flying() || !route_flown);
                const bool waited_for_copilot =
                    ticks >= o.shot_at + static_cast<std::int64_t>(o.copilot_wait_s) *
                                             glideslope::sim::steps_per_second;
                if (shot_now && copilot_unheard && !waited_for_copilot) {
                    shot_now = false;
                }
                if (shot_now && asked_the_copilot) {
                    std::printf("glideslope: the shot drawn %.1f s past its tick; %s\n",
                                static_cast<double>(ticks - o.shot_at) /
                                    static_cast<double>(glideslope::sim::steps_per_second),
                                copilot_unheard
                                    ? "its copilot's route not yet sent and flown by the AI"
                                    : "its copilot's route sent, and the server says the AI "
                                      "has it");
                    if (route_to) {
                        std::printf("glideslope: its copilot's route: to %s, %.0f m off when "
                                    "sent, %.0f m at the shot\n",
                                    route_to->name.c_str(), route_sent_m, route_now_m);
                    }
                    // **Not answered, why said**: where its question stands.
                    if (copilot && copilot_unheard) {
                        std::printf("glideslope: its copilot at the shot: %s\n",
                                    copilot->standing().c_str());
                    }
                }
                if (shot_now && await_again) {
                    std::printf("glideslope: the shot drawn %.1f s past its tick; %s\n",
                                static_cast<double>(ticks - o.shot_at) /
                                    static_cast<double>(glideslope::sim::steps_per_second),
                                again_unheard ? "not yet joined again and flown"
                                              : "joined again, and flown by an input sent "
                                                "since");
                }
                if (shot_now && asked_to_take_back) {
                    std::printf("glideslope: the shot drawn %.1f s past its tick; the server "
                                "says %s has it%s\n",
                                static_cast<double>(ticks - o.shot_at) /
                                    static_cast<double>(glideslope::sim::steps_per_second),
                                online->own_ai_flying() ? "the AI" : "the pilot",
                                online->flown_since_taken_over()
                                    ? ", flown by an input sent since"
                                    : ", not yet flown by an input sent since");
                }
                if (shot_now && o.ride_along) {
                    std::printf("glideslope: the shot drawn %.1f s past its tick; %zu updates "
                                "carried the watched aircraft's controls\n",
                                static_cast<double>(ticks - o.shot_at) /
                                    static_cast<double>(glideslope::sim::steps_per_second),
                                online->watched_heard());
                }
            }
            // **Heard by the time flown** (client/sound.hpp): the ticks
            // flown since the last pass's mix, the aircraft as she is now and
            // everybody else on a server where they are.
            if (sound && flight) {
                sound->play(*flight, others_now,
                            online && joined ? online->mine() : glideslope::net::no_aircraft,
                            static_cast<double>(ticks - ticks_heard) /
                                static_cast<double>(glideslope::sim::steps_per_second));
            }
            ticks_heard = ticks;
            // **On a server, a shot draws only its own frame.** The flight
            // keeps real time there, so the frames before it are as many as
            // the machine can draw - thousands - where a shot flown by ticks
            // has three hundred at most. Drawing them all headless once ran
            // the software Vulkan driver out of memory, before the renderer
            // waited on its frames in flight (gfx/renderer.hpp); now they
            // would only take the machine's time from the session. Nobody
            // sees them; the flight and the session go on all the same.
            // **Its own, shown blended across a switch**: from the flight here
            // while predicted, from the updates while the AI flies it, and
            // moved by what is left of the blend - the model where it is
            // drawn and the camera in it alike. Worked out at every frame
            // drawn, and sixty times a second when none is, as a shot on a
            // server draws few: what is measured is what a screen would show.
            std::optional<glideslope::world::Ecef> own_moved; // shown less its source
            bool own_predicted = false;
            if (online && joined && flight) {
                const bool drawing =
                    !(shooting && !shot_now && !switched_now && !said_the_view && !say_the_hud);
                const double local_s = seconds_since_start();
                if (drawing || local_s - own_framed_s >= 1.0 / 60.0) {
                    own_framed_s = local_s;
                    glideslope::client::Other* own_other = nullptr;
                    for (glideslope::client::Other& other : others_now) {
                        if (other.number == online->mine()) {
                            own_other = &other;
                        } else {
                            own_shown.seen(other.number, local_s, other.centre, other.path_mps);
                        }
                    }
                    std::optional<glideslope::frontend::OwnShown::Source> source;
                    // Asked every frame, so that one heard while the AI flew
                    // it is not taken up after a take-back.
                    const bool corrected = online->corrected();
                    if (online->own_ai_flying()) {
                        if (own_other != nullptr) {
                            source = glideslope::frontend::OwnShown::Source{
                                own_other->centre, own_other->path_mps, false, false};
                        }
                    } else if (flight->predicting()) {
                        source = glideslope::frontend::OwnShown::Source{
                            flight->centre(), flight->velocity_ecef_mps(), true, corrected};
                    }
                    if (source) {
                        const glideslope::world::Ecef shown = own_shown.frame(local_s, *source);
                        own_moved = glideslope::world::Ecef{shown.x - source->at.x,
                                                            shown.y - source->at.y,
                                                            shown.z - source->at.z};
                        own_predicted = source->predicted;
                        if (own_other != nullptr && !own_predicted) {
                            own_other->centre = shown;
                        }
                    }
                }
            }
            if (shooting && joined && !shot_now && !switched_now && !said_the_view && !say_the_hud) {
                pass_done();
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                asked_s += 0.001;
                continue;
            }
            // The orbit goes round once a minute of the flight's own time, so
            // the same command puts it in the same place every run.
            constexpr double orbit_rad_per_s = 6.283185307179586 / 60.0;
            const glideslope::client::Other* ridden = nullptr;
            // Where the aircraft ridden in is among the draws, its body
            // first, and its parts placed with its surfaces still: what
            // `--shot-ridden` draws again.
            std::pair<std::size_t, std::size_t> ridden_parts{0, 0};
            std::vector<glideslope::gfx::Placement> ridden_still;
            if (online && joined && online->watching() != glideslope::net::no_aircraft) {
                for (const glideslope::client::Other& other : others_now) {
                    if (other.number == online->watching() && !other.aircraft_id.empty() &&
                        model_of(other.aircraft_id).known) {
                        ridden = &other;
                    }
                }
            }
            glideslope::gfx::Placement ridden_placement;
            if (o.route) {
                scene.camera = route_camera(*o.at, o.toward, o.route, route_flown_m);
            }
            glideslope::gfx::Camera camera =
                flight ? flight->camera(view, flight->time_s() * orbit_rad_per_s)
                       : scene.camera;
            if (ridden) {
                // **Its seat**: the view from its pilot's eye, or around it,
                // exactly as its own client would have it.
                const OtherModel& m = model_of(ridden->aircraft_id);
                const glideslope::gfx::ModelAlignment alignment =
                    m.visual ? m.visual->alignment : glideslope::gfx::ModelAlignment{};
                ridden_placement = glideslope::client::placement_of(
                    ridden->centre, ridden->heading_deg, ridden->pitch_deg, ridden->roll_deg,
                    alignment, m.geometry);
                const std::array<double, 3> eye{m.geometry.eye_from_reference[0] - alignment.offset[0],
                                                m.geometry.eye_from_reference[1] - alignment.offset[1],
                                                m.geometry.eye_from_reference[2] - alignment.offset[2]};
                camera = glideslope::gfx::camera_for(
                    view, ridden_placement,
                    m.visual ? glideslope::gfx::model_radius(m.visual->model) : 10.0, eye,
                    flight->time_s() * orbit_rad_per_s);
            }
            if (own_moved && own_predicted && !ridden) {
                camera.position.x += own_moved->x;
                camera.position.y += own_moved->y;
                camera.position.z += own_moved->z;
            }
            pass_part(pass_times.scene);
            if (terrain) {
                // **Kept in the session while the shot waits for its
                // terrain**, which on a cold cache is longer than a server
                // waits for a client that says nothing: let go for silence,
                // it would join again, and a test counting sessions would
                // count one too many. Online keeps it while this is away.
                draws = terrain->update(camera, o.width, o.height, shot_now);
                if (buildings && !glideslope::platform::stop_requested()) {
                    // A shot waits for them as for the terrain: the same view
                    // draws the same buildings every time.
                    const std::vector<glideslope::gfx::Draw> standing = buildings->update(
                        camera,
                        glideslope::client::sun_over(
                            {camera.position, camera.world_from_camera}),
                        shot_now, [] { return glideslope::platform::stop_requested(); });
                    draws.insert(draws.end(), standing.begin(), standing.end());
                }
                if (glideslope::platform::stop_requested()) {
                    break; // told to stop while it waited: no frame, and no shot
                }
                if (o.route && o.route_speed_mps) {
                    const auto now = std::chrono::steady_clock::now();
                    double moved_m = 0.0;
                    if (route_flying_since) {
                        moved_m = *o.route_speed_mps *
                                  std::chrono::duration<double>(now - route_last_frame).count();
                        route_flown_m += moved_m;
                    } else if (terrain->counts().at_centre) {
                        route_flying_since = now;
                        route_tally.first_terrain_s =
                            std::chrono::duration<double>(now - route_began).count();
                    }
                    route_last_frame = now;
                    if (route_flying_since) {
                        // The tiles drawn are the eye's before this frame's move.
                        route_tally.add_flown(route_flown_m - moved_m, moved_m,
                                              terrain->counts());
                    }
                }
                if (o.route) {
                    if (buildings) {
                        route_tally.add_buildings(buildings->counts());
                    }
                    if (!o.route_speed_mps) {
                        route_moves_on = route_tally.add(route_flown_m, terrain->counts());
                    }
                    if (route_tally.frames % 25 == 1) {
                        if (const auto held = glideslope::platform::memory_held_bytes()) {
                            route_tally.most_memory = std::max(
                                route_tally.most_memory, static_cast<long long>(*held));
                        }
                    }
                }
                if (!said_imagery_failed && terrain->counts().imagery_failed > 0) {
                    said_imagery_failed = true;
                    std::fputs("glideslope: imagery could not be fetched; the terrain "
                               "without it is drawn on the DEM's colours\n",
                               stderr);
                }
            }
            pass_part(pass_times.terrain);
            std::vector<glideslope::gfx::Draw> drawn = draws;
            glideslope::gfx::Haze haze;
            glideslope::gfx::Background background;
            {
                const double sky_time_s =
                    flight ? flight->weather_time_s()
                           : static_cast<double>(ticks) /
                                 static_cast<double>(glideslope::sim::steps_per_second);
                if (screen_then && sky_time_s >= o.metar_then_at_s) {
                    screen_weather->update(std::move(*screen_then), o.metar_then_at_s);
                    screen_then.reset();
                }
                std::vector<glideslope::world::ReportShare> shares;
                if (flight) {
                    shares = flight->sky_shares();
                } else if (screen_weather) {
                    shares = screen_weather->shares(sky_time_s);
                }
                // Each report's share, one sky to each seed.
                std::map<std::uint64_t, std::pair<const glideslope::world::WeatherReport*, double>>
                    by_seed;
                for (const glideslope::world::ReportShare& r : shares) {
                    auto& [report, share] = by_seed[r.report->air_seed];
                    report = r.report;
                    share += r.share;
                }
                for (auto it = skies.begin(); it != skies.end();) {
                    const auto found = by_seed.find(it->first);
                    it = found == by_seed.end() || found->second.second <= 0.0 ? skies.erase(it)
                                                                             : std::next(it);
                }
                skies_drawn.clear();
                for (const auto& [seed, held] : by_seed) {
                    const auto& [report, share] = held;
                    if (share <= 0.0) {
                        continue;
                    }
                    std::unique_ptr<glideslope::gfx::Sky>& sky = skies[seed];
                    if (!sky) {
                        sky = std::make_unique<glideslope::gfx::Sky>(
                            renderer, report->surface.metar,
                            flight ? flight->station_of(*report) : screen_station, seed,
                            report->aloft ? &*report->aloft : nullptr);
                    }
                    skies_drawn.push_back({sky.get(), share});
                }
                // The faintest first, so the report taking over blends over it.
                std::sort(skies_drawn.begin(), skies_drawn.end(),
                          [](const glideslope::gfx::SkyShare& a,
                             const glideslope::gfx::SkyShare& b) { return a.share < b.share; });
                for (const glideslope::gfx::SkyShare& s : skies_drawn) {
                    s.sky->draw(camera, sky_time_s, drawn, s.share);
                }
                if (!skies_drawn.empty()) {
                    sky_drawn_s = sky_time_s;
                    haze = glideslope::gfx::mixed_haze(skies_drawn, camera, sky_time_s);
                    background =
                        glideslope::gfx::mixed_background(skies_drawn, camera, sky_time_s);
                }
            }
            // The aeroplane itself, in every view but the cockpit - but not
            // where the AI flies it on a server and it is drawn from the
            // updates, as another.
            const bool own_drawn_as_other =
                online && joined &&
                std::any_of(others_now.begin(), others_now.end(),
                            [&](const glideslope::client::Other& other) {
                                return other.number == online->mine();
                            });
            if (flight && flight->model() != nullptr && o.draw_aircraft && !own_drawn_as_other &&
                (view != glideslope::gfx::View::cockpit || ridden != nullptr)) {
                if (!has_aircraft_mesh) {
                    remove_parts(aircraft_mesh);
                    aircraft_mesh = add_parts(*flight->visual());
                    has_aircraft_mesh = true;
                    ++aircraft_meshes_made;
                }
                glideslope::gfx::Placement placement = flight->model_placement();
                if (own_moved && own_predicted) {
                    placement.origin.x += own_moved->x;
                    placement.origin.y += own_moved->y;
                    placement.origin.z += own_moved->z;
                }
                // Its surfaces where its flight model has them.
                draw_parts(*flight->visual(), aircraft_mesh, placement,
                           flight->surface_angles_rad(), drawn);
            }
            // **Everybody else, on a server**: each with its own model, lit
            // as it is drawn, and drawn where the updates put it
            // 100 ms ago (client/online.hpp).
            if (online && joined && o.draw_aircraft) {
                // An aircraft no longer in the sky takes its mesh with it.
                for (auto it = other_meshes.begin(); it != other_meshes.end();) {
                    const bool still = std::any_of(
                        others_now.begin(), others_now.end(),
                        [&](const glideslope::client::Other& o2) { return o2.number == it->first; });
                    if (!still && it->second.made) {
                        remove_parts(it->second.ids);
                    }
                    it = still ? std::next(it) : other_meshes.erase(it);
                }
                for (const glideslope::client::Other& other : others_now) {
                    if (other.aircraft_id.empty()) {
                        continue; // not yet introduced
                    }
                    const OtherModel& model = model_of(other.aircraft_id);
                    if (!model.visual) {
                        continue; // not in the catalogue, or it ships no visual model
                    }
                    // Its own seat is not drawn over its rider's view.
                    if (ridden != nullptr && other.number == ridden->number &&
                        view == glideslope::gfx::View::cockpit) {
                        continue;
                    }
                    const glideslope::gfx::Placement placement = glideslope::client::placement_of(
                        other.centre, other.heading_deg, other.pitch_deg, other.roll_deg,
                        model.visual->alignment, model.geometry);
                    OtherMesh& mesh = other_meshes[other.number];
                    if (!mesh.made || mesh.aircraft_id != model.id) {
                        remove_parts(mesh.ids);
                        mesh.ids = add_parts(*model.visual);
                        mesh.made = true;
                        // What it was made from, which the shot says.
                        mesh.aircraft_id = model.id;
                    }
                    // **Its surfaces where the updates put them**, moved
                    // between them as its attitude is (client/online.hpp).
                    const std::vector<double> angles =
                        glideslope::client::carried_angles(*model.visual, other.surfaces_rad);
                    if (ridden != nullptr && other.number == ridden->number) {
                        ridden_parts = {drawn.size(), drawn.size() + 1 + angles.size()};
                        ridden_still.clear();
                        for (std::size_t i = 0; i < model.visual->hinges.size(); ++i) {
                            ridden_still.push_back(glideslope::gfx::hinged(
                                placement, model.visual->hinges[i], 0.0));
                        }
                        if (shot_now) {
                            std::printf("glideslope: aircraft %u drawn with its surfaces at",
                                        static_cast<unsigned>(other.number));
                            for (std::size_t i = 0; i < angles.size(); ++i) {
                                std::printf("%s %s %+.2f deg", i == 0 ? "" : ",",
                                            model.visual->surfaces[i].name.c_str(),
                                            angles[i] * 57.29577951308232);
                            }
                            std::printf("\n");
                        }
                    }
                    const std::size_t first_part = drawn.size();
                    draw_parts(*model.visual, mesh.ids, placement, angles, drawn);
                    // **Lit as it is drawn**, as its own aeroplane is: how
                    // many of its parts the shader lights, which a test holds
                    // to all of them.
                    if (shot_now && ridden != nullptr && other.number == ridden->number) {
                        const auto lit = std::count_if(
                            drawn.begin() + static_cast<std::ptrdiff_t>(first_part), drawn.end(),
                            [](const glideslope::gfx::Draw& d) { return d.sun.has_value(); });
                        std::printf("glideslope: aircraft %u drawn in %zu parts, %zu of them lit "
                                    "by the shader\n",
                                    static_cast<unsigned>(other.number),
                                    1 + model.visual->hinges.size(),
                                    static_cast<std::size_t>(lit));
                    }
                }
            }
            // Whichever provider is drawing, its attribution is on screen.
            // The open data's notices are its own; a streamed provider's come
            // from Cesium Native as its tiles load, which is how ion's and
            // Google's terms are met.
            std::vector<std::string> credits;
            // Where the help's columns end: above the credits drawn.
            int help_ends_at = o.height;
            if (terrain) {
                // The imagery's credit wherever any of it is drawn: not when
                // every tile drawn is on the DEM's colours, its imagery not to
                // be had - neither ours nor the one Cesium Native collects.
                const auto drawn_tiles = terrain->counts();
                const bool none_of_the_imagery =
                    drawn_tiles.drawn > 0 &&
                    drawn_tiles.imagery_failed == drawn_tiles.drawn;
                const std::string imagery_credit =
                    glideslope::gfx::open_imagery().credit;
                if (terrain->provider() == glideslope::gfx::Provider::open) {
                    credits.emplace_back(glideslope::world::copernicus_dem_notice);
                    if (o.imagery && !none_of_the_imagery) {
                        credits.push_back(imagery_credit);
                    }
                }
                if (buildings && buildings->counts().drawn > 0) {
                    credits.emplace_back(glideslope::world::buildings_credit);
                }
                for (std::string& credit : terrain->credits()) {
                    if (none_of_the_imagery && credit == imagery_credit) {
                        continue;
                    }
                    if (std::find(credits.begin(), credits.end(), credit) ==
                        credits.end()) {
                        credits.push_back(std::move(credit));
                    }
                }
            }
            pass_part(pass_times.draws);
            if (flight) {
                glideslope::gfx::HudReadings readings = flight->hud();
                if (showing_help) {
                    readings.help = help;
                }
                if (online && joined) {
                    // Who flies it is the server's to say - and what with,
                    // where it is the learnt landing.
                    readings.ai_flying = online->own_ai_flying();
                    if (online->own_learnt_landing()) {
                        readings.autopilot = "LEARNT LANDING";
                    }
                }
                if (ticks < notice_until) {
                    readings.notice = notice;
                }
                if (ridden) {
                    // **What the aircraft ridden in is doing**, as the updates
                    // say: its ground speed - airspeed is not sent - its
                    // height above the sea, where it points, who is flying it
                    // and where its controls are.
                    const glideslope::world::Geodetic g = glideslope::world::to_geodetic(ridden->centre);
                    glideslope::gfx::HudReadings r;
                    r.ground_speed = true;
                    r.airspeed_kts = std::hypot(ridden->north_mps, ridden->east_mps) / 0.514444;
                    r.altitude_ft = (g.height_m - flight->geoid_m(g.latitude_deg, g.longitude_deg)) *
                                    3.280839895013123;
                    r.heading_deg = ridden->heading_deg;
                    r.vertical_speed_fpm = -ridden->down_mps * 196.85039370078738;
                    r.pitch_deg = ridden->pitch_deg;
                    r.roll_deg = ridden->roll_deg;
                    r.ai_flying = ridden->ai_flying;
                    // Its own, which the learnt landing flies, says so as
                    // the flight's own HUD would.
                    if (ridden->number == online->mine() && online->own_learnt_landing()) {
                        r.autopilot = "LEARNT LANDING";
                    }
                    r.notice = readings.notice;
                    if (const auto c = online->watched_controls(seconds_since_start())) {
                        glideslope::gfx::ControlsShown shown;
                        shown.aileron = c->aileron;
                        shown.elevator = c->elevator;
                        shown.rudder = c->rudder;
                        shown.throttle = c->throttle;
                        shown.flaps = c->flaps;
                        shown.gear = c->gear;
                        shown.speedbrake = c->speedbrake;
                        r.controls = shown;
                    }
                    readings = r;
                    if (shot_now || said_the_view) {
                        std::printf("glideslope: riding along in aircraft %u, the %s; the camera "
                                    "%.1f m from its centre\n",
                                    static_cast<unsigned>(ridden->number),
                                    ridden->aircraft_id.c_str(),
                                    std::hypot(camera.position.x - ridden->centre.x,
                                               camera.position.y - ridden->centre.y,
                                               camera.position.z - ridden->centre.z));
                        for (const std::string& line : glideslope::gfx::hud_lines(readings)) {
                            std::printf("glideslope: the HUD reads %s\n", line.c_str());
                        }
                    }
                }
                if (said_the_view && !ridden) {
                    std::printf("glideslope: the view is the flight's own, not drawn from "
                                "the updates\n");
                }
                if (switched_now) {
                    std::printf("glideslope: the server says %s has aircraft %u\n",
                                online->own_ai_flying() ? "the AI" : "the pilot",
                                static_cast<unsigned>(online->mine()));
                    for (const std::string& line : glideslope::gfx::hud_lines(readings)) {
                        std::printf("glideslope: the HUD reads %s\n", line.c_str());
                    }
                }
                // The learnt landing given or refused: what the HUD says of it.
                if (say_the_hud) {
                    say_the_hud = false;
                    std::printf("glideslope: the HUD, of the learnt landing:\n");
                    for (const std::string& line : glideslope::gfx::hud_lines(readings)) {
                        std::printf("glideslope: the HUD reads %s\n", line.c_str());
                    }
                }
                if (!ridden && shot_now && online && joined) {
                    std::printf("glideslope: flying aircraft %u, the %s; the server says %s "
                                "has it%s\n",
                                static_cast<unsigned>(joined->number),
                                flight->aircraft().id.c_str(),
                                online->own_ai_flying() ? "the AI" : "the pilot",
                                !online->flown_since_taken_over() ? ""
                                : online->had_by_joining_again()
                                    ? ", and has flown it by inputs sent since it joined again"
                                : online->taken_back()
                                    ? ", and has flown it by inputs sent since it was taken back"
                                    : ", and has flown it by inputs sent since it was taken over");
                    for (const std::string& line : glideslope::gfx::hud_lines(readings)) {
                        std::printf("glideslope: the HUD reads %s\n", line.c_str());
                    }
                    std::printf("glideslope: her prediction was begun on the levers told at "
                                "joining: %s\n",
                                flight->begun_on_held() ? "yes" : "no");
                }
                if (lessons) {
                    readings.lesson = lessons->lines();
                }
                readings.credits.insert(readings.credits.begin(), credits.begin(),
                                        credits.end());
                help_ends_at = glideslope::gfx::help_bottom(readings.credits, o.width, o.height);
                {
                    // **The horizon line on the horizon drawn**: the sky - up
                    // from the ellipsoid under the eye - in the axes of the
                    // camera the frame is drawn from, in every view.
                    const glideslope::world::Geodetic eye =
                        glideslope::world::to_geodetic(camera.position);
                    constexpr double radians = 3.14159265358979323846 / 180.0;
                    const glideslope::world::Ecef up_there{
                        std::cos(eye.latitude_deg * radians) * std::cos(eye.longitude_deg * radians),
                        std::cos(eye.latitude_deg * radians) * std::sin(eye.longitude_deg * radians),
                        std::sin(eye.latitude_deg * radians)};
                    const glideslope::world::Ecef in_camera =
                        glideslope::gfx::transpose(camera.world_from_camera) * up_there;
                    readings.sky_in_camera = std::array<double, 3>{in_camera.x, in_camera.y,
                                                                   in_camera.z};
                    readings.vertical_fov_rad = camera.vertical_fov_rad;
                }
                const glideslope::gfx::HorizonLine drawn_horizon =
                    glideslope::gfx::hud_horizon(readings, o.width, o.height);
                if (shot_now) {
                    std::printf("glideslope: the HUD's horizon runs from %.3f,%.3f to "
                                "%.3f,%.3f\n",
                                drawn_horizon.x0, drawn_horizon.y0, drawn_horizon.x1,
                                drawn_horizon.y1);
                }
                const glideslope::gfx::Mesh hud =
                    glideslope::gfx::hud_mesh(readings, o.width, o.height);
                pass_part(pass_times.hud);
                // **The aircraft ridden in, three ways, for a test**: as
                // drawn, with its surfaces still, and not drawn - each the
                // same frame, with no HUD, so that they differ by its
                // surfaces alone and by it alone.
                if (shot_now && !o.shot_ridden.empty()) {
                    if (ridden_parts.second == 0) {
                        throw std::runtime_error("--shot-ridden: no aircraft ridden in was drawn");
                    }
                    std::vector<glideslope::gfx::Draw> still = drawn;
                    for (std::size_t i = 0; i < ridden_still.size(); ++i) {
                        still.at(ridden_parts.first + 1 + i).placement = ridden_still[i];
                    }
                    std::vector<glideslope::gfx::Draw> without = drawn;
                    without.erase(
                        without.begin() + static_cast<std::ptrdiff_t>(ridden_parts.first),
                        without.begin() + static_cast<std::ptrdiff_t>(ridden_parts.second));
                    for (const auto& [name, draws_of] :
                         {std::pair<const char*, const std::vector<glideslope::gfx::Draw>*>{
                              "moving", &drawn},
                          {"still", &still},
                          {"without", &without}}) {
                        renderer.render(camera, *draws_of, nullptr, haze, background);
                        const std::string path = o.shot_ridden + "-" + name + ".bmp";
                        glideslope::gfx::save_bmp(renderer.capture(), path);
                        std::printf("glideslope: wrote the aircraft ridden in, %s, to %s\n",
                                    name, path.c_str());
                    }
                }
                renderer.render(camera, drawn, &hud, haze, background);
            } else if (!credits.empty()) {
                const glideslope::gfx::Mesh overlay =
                    glideslope::gfx::credits_mesh(credits, o.width, o.height);
                renderer.render(camera, drawn, &overlay, haze, background);
            } else {
                renderer.render(camera, drawn, nullptr, haze, background);
            }
            ++frames;
            // **Each state of the lessons screen, shot the first time it is
            // drawn** (`--shot-lesson`), with what it says, for a test to
            // read back off the frame.
            if (lessons && flight && !o.shot_lesson.empty() &&
                lesson_shot.insert(lessons->state()).second) {
                const std::string state =
                    glideslope::frontend::LessonsScreen::name_of(lessons->state());
                const std::string path = o.shot_lesson + "-" + state;
                glideslope::gfx::save_bmp(renderer.capture(), path + ".bmp");
                std::ofstream said(path + ".txt", std::ios::binary);
                for (const std::string& line :
                     glideslope::gfx::lesson_lines(lessons->lines(), o.width)) {
                    said << line << "\n";
                    std::printf("lesson screen %s: %s\n", state.c_str(), line.c_str());
                }
                std::printf("glideslope: the lessons screen, %s, shot to %s.bmp\n",
                            state.c_str(), path.c_str());
                std::fflush(stdout);
            }
            // **The lesson over, and shown**: quit (`--quit-once-lesson-over`,
            // `--test-lesson-states`).
            if (lessons && (o.quit_once_lesson_over || !o.test_lesson_states.empty()) &&
                !lesson_over_quit) {
                using State = glideslope::frontend::LessonsScreen::State;
                const State now = lessons->state();
                const bool over = !o.test_lesson_states.empty()
                                      ? now == State::ended && lesson_states_step == 7
                                      : (o.test_lesson_pilot.empty() ? now == State::handed_over
                                                                     : now == State::debriefed) ||
                                            now == State::refused || now == State::ended;
                if (over) {
                    lesson_over_quit = true;
                    std::printf("glideslope: the lessons screen shows the lesson over, %s; "
                                "quitting\n",
                                glideslope::frontend::LessonsScreen::name_of(now));
                    std::fflush(stdout);
                    running = false;
                }
            }
            pass_part(pass_times.render);
            pass_done();
            said_the_view = false;
            // **When the view's terrain has all arrived**, said once, for a
            // test of the memory held to begin after it: until then the
            // tiles streaming in are the memory growing. A shot counted from
            // it (--shot-frames-after-terrain) is due from here; with no
            // terrain to load it never would be.
            if (o.shot_frames_after_terrain > 0 && !terrain) {
                std::fputs("glideslope: --shot-frames-after-terrain needs a screen that "
                           "draws terrain\n",
                           stderr);
                return 2;
            }
            if ((o.memory_every > 0 || o.shot_frames_after_terrain > 0) && terrain &&
                !said_terrain_loaded && terrain->counts().load_progress >= 100.0f &&
                // **And its buildings**, which arrive as tiles do and hold
                // memory as they do: a view is loaded when none is pending.
                (!buildings || buildings->counts().pending == 0)) {
                said_terrain_loaded = true;
                std::printf("glideslope: frame %ld, the view's terrain all loaded\n", frames);
                if (o.shot_frames_after_terrain > 0) {
                    o.shot_at = 2 * (frames + o.shot_frames_after_terrain);
                }
            }
            if (o.memory_every > 0 && (frames == 1 || frames % o.memory_every == 0)) {
                const auto held = glideslope::platform::memory_held_bytes();
                // The terrain's progress with it, so a run whose view never
                // loads says how far it got.
                std::printf("glideslope: frame %ld, memory held %lld, the view's terrain "
                            "%.1f%% loaded",
                            frames, held ? static_cast<long long>(*held) : -1LL,
                            terrain ? static_cast<double>(terrain->counts().load_progress)
                                    : 0.0);
                if (o.route) {
                    std::printf(", %.0f m along the route, its buildings %zu bytes",
                                route_flown_m,
                                buildings ? buildings->counts().held_bytes : std::size_t{0});
                }
                std::printf("\n");
                // Out now: a client that runs out of memory takes what is
                // buffered with it, and these say how it got there.
                std::fflush(stdout);
            }
            if (o.route) {
                const glideslope::world::GreatCircle way{*o.at, *o.route};
                if (o.route_speed_mps) {
                    if (route_flown_m >= way.length_m()) {
                        route_tally.say_flown(way, *o.route_speed_mps, o.terrain_cached_bytes);
                        route_tally.say_buildings();
                        running = false;
                    } else if (!route_flying_since && route_tally.given_up_before_flying(
                                                          route_began)) {
                        std::fprintf(stderr, "glideslope: the route is given up: no terrain "
                                             "drawn where the eye looks for %lld s at its "
                                             "start\n",
                                     static_cast<long long>(RouteTally::longest_wait.count()));
                        return 1;
                    }
                } else if (route_tally.given_up()) {
                    std::fprintf(stderr,
                                 "glideslope: the route is given up %.1f km on: %s for "
                                 "%lld s\n",
                                 route_flown_m / 1000.0,
                                 terrain->counts().at_centre
                                     ? "buildings in range still to come"
                                     : "nothing drawn where the eye looks",
                                 static_cast<long long>(RouteTally::longest_wait.count()));
                    route_tally.say(way, o.route_step_m, o.terrain_cached_bytes);
                    route_tally.say_buildings();
                    return 1;
                }
                if (route_moves_on) {
                    if (route_flown_m >= way.length_m()) {
                        route_tally.say(way, o.route_step_m, o.terrain_cached_bytes);
                        route_tally.say_buildings();
                        running = false;
                    } else {
                        route_flown_m =
                            std::min(way.length_m(),
                                     route_flown_m + static_cast<double>(o.route_step_m));
                    }
                }
            }

            if (shot_now && online && joined && flight) {
                // **What it drew of the server's sky, and how its own was
                // flown**: for a test to read, and for anybody to believe.
                const glideslope::world::Ecef me = flight->model_placement().origin;
                // **As the model its mesh was made from**, not as the id it
                // was told: what is on screen.
                for (const glideslope::client::Other& other : others_now) {
                    const double away = std::hypot(other.centre.x - me.x, other.centre.y - me.y,
                                                   other.centre.z - me.z);
                    const auto mesh = other_meshes.find(other.number);
                    const std::string as =
                        mesh != other_meshes.end() && mesh->second.made
                            ? mesh->second.aircraft_id
                            : (other.aircraft_id.empty() ? std::string("(not yet said)")
                                                         : "(no model of the " +
                                                               other.aircraft_id + ")");
                    std::printf("glideslope: drew aircraft %u, the %s, %.0f m away%s\n",
                                static_cast<unsigned>(other.number), as.c_str(), away,
                                other.wrecked ? ", a wreck" : "");
                }
                std::printf("glideslope: predicted: %zu corrections, the worst %.3f m, "
                            "%zu too large to hide\n",
                            online->corrections(), online->worst_correction_m(),
                            online->snapped());
                for (const std::string& said : online->stalls_said()) {
                    std::printf("glideslope: %s\n", said.c_str());
                }
                std::printf("glideslope: the worst while its clocks' difference was learnt "
                            "%.3f m, and once it was known %.3f m\n",
                            online->worst_learning_m(), online->worst_known_m());
                // **Its prediction error**, as glideslope_cli measures and
                // says it, so that the two clients are held to one bound.
                {
                    if (const auto& placed = flight->placed_at_join();
                        placed && placed->clocks_off) {
                        std::printf("glideslope: its clocks' difference, first known, %lld steps "
                                    "from the word it began on, at %.3f s\n",
                                    static_cast<long long>(*placed->clocks_off),
                                    static_cast<double>(placed->began_steps) /
                                        static_cast<double>(glideslope::sim::steps_per_second));
                    }
                    if (const auto& pitch = flight->pitch_on_law()) {
                        std::printf("glideslope: stovl: its clocks' difference, first known, %lld "
                                    "steps from the law's\n",
                                    static_cast<long long>(pitch->clocks_off));
                        std::printf("glideslope: stovl: predicted pitch within %.3f degrees of "
                                    "the server's over %zu updates compared since begun on its "
                                    "LAW_STATE\n",
                                    pitch->worst_deg, pitch->compared);
                    }
                    std::vector<double> errors = flight->prediction_errors_m();
                    std::sort(errors.begin(), errors.end());
                    // **With its 95th percentile and how many were a metre
                    // or more**, as glideslope_cli's paced test holds them
                    // (server_paced_prediction.cmake).
                    // The 95th as glideslope_cli takes it: ceil(0.95 n) - 1.
                    const std::size_t at_95 =
                        errors.empty()
                            ? 0
                            : std::min(errors.size() - 1,
                                       static_cast<std::size_t>(std::ceil(
                                           0.95 * static_cast<double>(errors.size()))) -
                                           1);
                    const auto over_a_metre = static_cast<std::size_t>(std::count_if(
                        errors.begin(), errors.end(), [](double e) { return e >= 1.0; }));
                    std::printf("glideslope: prediction error: %zu updates compared, the "
                                "median %.3f m, the worst %.3f m, the 95th percentile %.3f m, "
                                "%zu a metre or more\n",
                                errors.size(), errors.empty() ? 0.0 : errors[errors.size() / 2],
                                errors.empty() ? 0.0 : errors.back(),
                                errors.empty() ? 0.0 : errors[at_95],
                                over_a_metre);
                    // **The pace it flew at** (sim::Pacing), as glideslope_cli
                    // says it: one at a server behind real time flies at its
                    // pace, and `--unpaced` at this machine's.
                    std::printf("glideslope: paced: flown at %.3f of this machine's clock "
                                "at the end%s\n",
                                o.unpaced ? 1.0 : flight->pace(),
                                o.unpaced ? ", unpaced" : "");
                }
                std::printf("glideslope: let go of: %zu predictions gone to a number not "
                            "finite, %zu updates compared since the last\n",
                            flight->let_go(), flight->compared_since_let_go());
                std::printf("glideslope: heard %zu words on its own aircraft over %.2f s of "
                            "the server's time, in %zu frames\n",
                            online->own_words_heard(), online->own_words_span_s(),
                            online->frames_that_heard_own());
                std::printf("glideslope: %zu words on its own aircraft said it was a wreck\n",
                            online->own_wrecked_words());
                // **Every word it read compared**, at its own step, or
                // named, and only the newest compared put it right
                // (frontend/own_words.hpp), said as glideslope_cli says it.
                std::printf("glideslope: %s\n",
                            glideslope::frontend::said(online->own_words(),
                                                       online->most_own_words_in_a_frame())
                                .c_str());
                std::printf("glideslope: %zu passes flown ticks behind\n", passes_behind);
                // **How far what it showed of its own stepped**, measured as
                // glideslope_cli measures it (frontend/shown.hpp).
                std::printf("glideslope: own aircraft: %zu switches; the largest step at a "
                            "switch %.3f m, and otherwise %.3f m\n",
                            own_shown.switches(), own_shown.worst_step_at_switch_m(),
                            own_shown.worst_step_otherwise_m());
                if (!own_shown.worst_step_what().empty()) {
                    std::printf("glideslope: the largest step at a switch: %s\n",
                                own_shown.worst_step_what().c_str());
                }
                if (!own_shown.worst_step_otherwise_what().empty()) {
                    std::printf("glideslope: the largest step otherwise: %s\n",
                                own_shown.worst_step_otherwise_what().c_str());
                }
                // **How long its frames were there**: the bounds on those
                // steps are claimed at 20 fps and above, and a test asserts
                // it before it believes one.
                std::printf("glideslope: own aircraft's frames: the longest within four "
                            "of a switch %.0f ms, and the largest step otherwise in one "
                            "%.0f ms long\n",
                            own_shown.longest_frame_at_switch_ms(),
                            own_shown.worst_step_otherwise_frame_ms());
                std::printf("glideslope: own aircraft's longest frame %.0f ms\n",
                            own_shown.longest_frame_ms());
                const PassTimes& l = longest_pass_at_switch;
                std::printf("glideslope: the longest pass around a switch %.1f ms: ticks %.1f, "
                            "hearing %.1f, scene %.1f, terrain %.1f, sky and draws %.1f, HUD "
                            "%.1f, render %.1f\n",
                            l.total, l.ticks, l.hear, l.scene, l.terrain, l.draws, l.hud,
                            l.render);
            }
            if (shot_now) {
                if (buildings) {
                    // **What of the buildings was drawn, and what could not
                    // be had**, for a shot of a city to be checked against.
                    const auto b = buildings->counts();
                    std::printf("glideslope: buildings: %zu tiles drawn, %zu buildings, "
                                "%zu tiles with none, %zu pending, %zu failed (%zu of them "
                                "downloading), %zu ears forced\n",
                                b.drawn, b.buildings, b.empty, b.pending, b.failed,
                                b.failed_downloading, b.forced);
                    if (b.failed > 0) {
                        std::printf("glideslope: buildings: the last to fail: %s\n",
                                    buildings->last_failure().c_str());
                    }
                }
                if (terrain) {
                    const auto counts = terrain->counts();
                    std::printf("glideslope: terrain of %zu tiles, %zu loaded, the "
                                "deepest at level %zu\n",
                                counts.drawn, counts.loaded, counts.deepest);
                    // **Where its wait for them went**, for a slow shot's
                    // time to be placed (fetch, build, decode or upload).
                    std::printf("%s, after %ld frames drawn\n",
                                terrain->wait_said().c_str(), frames);
                    // **Imagery that could not be fetched does not cost the
                    // frame**: those tiles are drawn on the DEM's colours, and
                    // this says so. A host resetting its connections took a
                    // shot with it on CI (run 40618052854).
                    if (counts.imagery_failed > 0) {
                        std::fprintf(
                            stderr,
                            "glideslope: %zu terrain tiles were drawn on the "
                            "DEM's colours: their imagery could not be fetched\n",
                            counts.imagery_failed);
                    }
                    if (counts.without_imagery > 0) {
                        throw std::runtime_error(
                            std::to_string(counts.without_imagery) +
                            " terrain tiles were drawn without "
                            "their imagery");
                    }
                    if (counts.failed > 0 || counts.skipped > 0) {
                        throw std::runtime_error(std::to_string(counts.failed) +
                                                 " terrain tiles failed and " +
                                                 std::to_string(counts.skipped) +
                                                 " primitives could not be drawn");
                    }
                }
                // Where this frame was seen from, so that a test can project
                // the aeroplane's model from the same camera and see whether
                // it was drawn where the camera puts it.
                const auto& axes = camera.world_from_camera.m;
                std::printf("glideslope: camera %.6f %.6f %.6f", camera.position.x,
                            camera.position.y, camera.position.z);
                for (const double v : axes) {
                    std::printf(" %.9f", v);
                }
                std::printf(" %.9f %d %d\n", camera.vertical_fov_rad, o.width,
                            o.height);
                if (flight && flight->model() != nullptr) {
                    const glideslope::gfx::Placement p = flight->model_placement();
                    std::printf("glideslope: aeroplane %.6f %.6f %.6f", p.origin.x,
                                p.origin.y, p.origin.z);
                    for (const double v : p.world_from_local.m) {
                        std::printf(" %.9f", v);
                    }
                    std::printf("\n");
                }
                // **What the help says, column by column**, so a test can
                // read it back off the frame.
                if (flight && showing_help) {
                    std::size_t drawn_lines = 0;
                    for (const glideslope::gfx::HelpColumn& column :
                         glideslope::gfx::help_columns(help, o.width, help_ends_at)) {
                        std::printf("help column %d %d %zu\n", column.layout.left,
                                    column.layout.top, column.lines.size());
                        for (const std::string& line : column.lines) {
                            std::printf("help: %s\n", line.c_str());
                        }
                        drawn_lines += column.lines.size();
                    }
                    std::printf("glideslope: the help drew %zu lines of %zu\n", drawn_lines,
                                help.size());
                }
                // What the checklist block says, so a test can hold what is
                // on the frame to what the flight believes it drew.
                if (flight && flight->showing_checklist()) {
                    glideslope::gfx::HudReadings r = flight->hud();
                    for (const std::string& line :
                         glideslope::gfx::checklist_lines(r.checklist, o.width)) {
                        std::printf("checklist: %s\n", line.c_str());
                    }
                }
                // **Its light, and how often its mesh was made**: the sun
                // along the body's axes at the shot, which says how lit each
                // face of it is drawn, and the times its meshes were made.
                if (flight && has_aircraft_mesh) {
                    const glideslope::world::Ecef sun = flight->sun_in_body();
                    std::printf("glideslope: at the shot, banked %.3f degrees, the sun in the "
                                "body frame %.6f %.6f %.6f; times the aeroplane's meshes were "
                                "made: %ld\n",
                                flight->state().roll_deg, sun.x, sun.y, sun.z,
                                aircraft_meshes_made);
                }
                // **Where the cloud's sides stand**: the cloud's density at
                // the middle of each side's foot within 20 km, where it is
                // drawn - a half at the cloud's edge.
                // **The skies drawn**, each report's by its share.
                if (!skies_drawn.empty()) {
                    std::printf("glideslope: at the shot, the sky of %zu reports at %.3f s:",
                                skies_drawn.size(), sky_drawn_s);
                    for (const glideslope::gfx::SkyShare& s : skies_drawn) {
                        std::printf(" %.6f", s.share);
                    }
                    std::printf("\n");
                    std::fflush(stdout);
                }
                // **What falls, drawn** by the sky with the largest share:
                // how far it is seen (gfx::falling_reach_m) and how far it
                // was drawn.
                if (!skies_drawn.empty()) {
                    const glideslope::gfx::FallingDrawn& f =
                        skies_drawn.back().sky->falling_drawn();
                    if (f.reach_m > 0.0) {
                        std::printf("glideslope: at the shot, %zu of what falls drawn, %zu of "
                                    "them beyond 20 m, the farthest at %.3f m, seen to %.3f m "
                                    "at a focal length of %.1f pixels\n",
                                    f.count, f.beyond_box, f.farthest_m, f.reach_m, f.focal_px);
                        std::fflush(stdout);
                    }
                }
                // Of the sky with the largest share.
                if (!skies_drawn.empty()) {
                    std::vector<double> at =
                        skies_drawn.back().sky->side_densities(sky_drawn_s, 20000.0);
                    if (!at.empty()) {
                        std::sort(at.begin(), at.end());
                        const auto rank = [&](double share) {
                            return at[static_cast<std::size_t>(
                                share * static_cast<double>(at.size() - 1))];
                        };
                        std::printf("glideslope: at the shot, %zu of the cloud's sides within "
                                    "20 km, the cloud's density at their middles %.3f to %.3f "
                                    "(5th to 95th percentile), median %.3f\n",
                                    at.size(), rank(0.05), rank(0.95), rank(0.5));
                        std::fflush(stdout);
                    }
                }
                glideslope::gfx::save_bmp(renderer.capture(), o.shot);
                // Where she is, flown alone, for a test of how she was started.
                if (flight && !joined) {
                    const glideslope::sim::AircraftState at = flight->state();
                    std::printf("glideslope: alone, %+.0f ft from her start, pitch %.1f, bank %.1f, %s, gear lever %.0f\n",
                                at.altitude_ft - began_ft,
                                at.pitch_deg, at.roll_deg, flight->ai_flying() ? "AI" : "pilot",
                                flight->controls_shown().gear.value_or(1.0));
                }
                std::printf("glideslope: wrote tick %lld, frame %ld, to %s\n",
                            static_cast<long long>(ticks), frames, o.shot.c_str());
                if (window != nullptr) {
                    std::printf("glideslope: presented %ld of %ld frames to the "
                                "window\n",
                                renderer.presented(), frames);
                }
                running = false;
            }
        }
        // **How long the session was kept while this thread was away** -
        // building a flight, or in a long pass - for a test to read.
        if (online) {
            std::printf("glideslope: the session was kept for the frame loop %zu times; "
                        "away %.1f s at the longest\n",
                        online->times_kept(),
                        std::max(longest_away_s, online->longest_kept_since_asked_s()));
        }
        // **Leaving a session says goodbye**, so that the server lets this
        // client go now, not after its timeout of silence. Every other way
        // out of here says it too, as the session goes (net::ClientSession);
        // this one says so, for a test to read.
        if (online && online->standing().standing ==
                          glideslope::net::ClientSession::Standing::joined) {
            online->leave();
            std::printf("glideslope: said goodbye to the server\n");
            std::fflush(stdout);
        }
    } catch (const std::exception& e) {
        std::fprintf(stderr, "glideslope: %s\n", e.what());
        status = 1;
    }
    if (window != nullptr) {
        SDL_DestroyWindow(window);
    }
    SDL_Quit();
    if (glideslope::platform::stop_requested()) {
        return stopped();
    }
    return status;
}

int main(int argc, char** argv) {
    // The process ends with its C runtime whole until every other thread has
    // stopped - Windows' own threads too (platform/end_process.hpp).
    // And no tile fetcher outlives it (frontend::no_fetcher_left).
    glideslope::platform::end_process(
        glideslope::frontend::no_fetcher_left(run_program(argc, argv), "glideslope"));
}
