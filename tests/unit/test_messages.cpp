#include "harness.hpp"

#include "net/inputs.hpp"
#include "net/inside.hpp"
#include "net/messages.hpp"
#include "net/protocol.hpp"
#include "net/reliable.hpp"
#include "net/sealing.hpp"
#include "net/state.hpp"
#include "platform/socket.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <functional>
#include <limits>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

using glideslope::net::AircraftDefinition;
using glideslope::net::AloftLevel;
using glideslope::net::Controller;
using glideslope::net::ControllerSwap;
using glideslope::net::CopilotRoute;
using glideslope::net::RouteWaypoint;
using glideslope::net::Lobby;
using glideslope::net::Message;
using glideslope::net::Microburst;
using glideslope::net::NearGroundWind;
using glideslope::net::Session;
using glideslope::net::TerrainDataset;
using glideslope::net::Weather;
using glideslope::net::WeatherAloft;
using glideslope::test::check;

namespace {

// One filled-in example of each kind, so that every field is on the wire in
// every test below. Nothing here is a default: a field left at its default
// would pass a round trip that never wrote it.
Lobby a_lobby() {
    Lobby m;
    m.players_allowed = 4;
    m.slots = {{0, Controller::person, "Gavin"},
               {1, Controller::ai, "Mike Bravo"},
               {2, Controller::nobody, ""},
               {3, Controller::person, "a name with spaces"}};
    return m;
}

Session a_session() {
    Session m;
    m.id = 0x0123456789ABCDEFull;
    m.name = "Sydney, evening";
    m.began_unix_ms = 1790000000000ull;
    m.simulation_time_s = 1234.5;
    return m;
}

Weather a_weather() {
    Weather m;
    m.metar = "YSSY 220000Z 09012KT 9999 FEW030 SCT200 22/14 Q1017";
    m.latitude_deg = -33.9461;
    m.longitude_deg = 151.1772;
    m.elevation_m = 6.0;
    m.turbulence_severity = 3;
    m.air_seed = 0xFEEDFACECAFEBEEFull;
    m.microbursts = {{-33.9, 151.2, 1500.0, 12.0, 60.0, 900.0}};
    m.changed_at_s = 600.0;
    m.blend_s = 300.0;
    m.aloft_follows = true;
    return m;
}

WeatherAloft a_weather_aloft() {
    WeatherAloft m;
    m.time = "2026-09-22T00:00";
    m.levels = {{1000.0, 110.0, 3.5, -2.0, 21.5}, {925.0, 780.0, 6.0, -1.0, 16.0}};
    m.near_ground = {{10.0, 3.0, -1.5}, {80.0, 5.0, -2.5}};
    return m;
}

AircraftDefinition an_aircraft() {
    AircraftDefinition m;
    m.aircraft = 6;
    m.id = "f35b";
    m.model = "f35b";
    m.loading = "vertical_landing";
    m.tank_lbs = {4000.0, 2250.5, 0.0};
    return m;
}

TerrainDataset a_dataset() {
    TerrainDataset m;
    m.name = "Copernicus GLO-30";
    m.version = "2023_1";
    m.sha256.assign(glideslope::net::sha256_bytes, 0);
    for (std::size_t i = 0; i < m.sha256.size(); ++i) {
        m.sha256[i] = static_cast<std::uint8_t>(i * 7 + 1);
    }
    return m;
}

ControllerSwap a_swap() {
    ControllerSwap m;
    m.aircraft = 5;
    m.to = Controller::ai;
    m.at_simulation_time_s = 987.25;
    return m;
}

// A glide to an orbit over a field, by way of a waypoint: every field there
// is, the orbit's among them.
CopilotRoute a_route() {
    CopilotRoute m;
    m.aircraft = 3;
    m.glide_kts = 68.0;
    RouteWaypoint to;
    to.name = "KURNELL";
    to.latitude_deg = -34.0125;
    to.longitude_deg = 151.2095;
    to.altitude_ft = 1500.0;
    to.airspeed_kts = 90.0;
    RouteWaypoint round = to;
    round.name = "YSSY";
    round.latitude_deg = -33.9461;
    round.longitude_deg = 151.1772;
    round.altitude_ft = 21.0;
    round.airspeed_kts = 68.0;
    round.orbit = RouteWaypoint::Orbit{1500.0, 2, true};
    m.waypoints = {to, round};
    m.landing = glideslope::net::RouteLanding{"YSSY_16R", -33.929401, 151.171997, 8.0, 167.9,
                                              3962.0};
    return m;
}

bool same_route(const CopilotRoute& a, const CopilotRoute& b) {
    if (a.aircraft != b.aircraft || a.glide_kts != b.glide_kts ||
        a.waypoints.size() != b.waypoints.size() || a.landing.has_value() != b.landing.has_value() ||
        a.vertical_landing.has_value() != b.vertical_landing.has_value()) {
        return false;
    }
    if (a.vertical_landing &&
        (a.vertical_landing->name != b.vertical_landing->name ||
         a.vertical_landing->latitude_deg != b.vertical_landing->latitude_deg ||
         a.vertical_landing->longitude_deg != b.vertical_landing->longitude_deg ||
         a.vertical_landing->hover_s != b.vertical_landing->hover_s)) {
        return false;
    }
    if (a.landing && (a.landing->name != b.landing->name ||
                      a.landing->latitude_deg != b.landing->latitude_deg ||
                      a.landing->longitude_deg != b.landing->longitude_deg ||
                      a.landing->elevation_ft != b.landing->elevation_ft ||
                      a.landing->heading_deg != b.landing->heading_deg ||
                      a.landing->length_m != b.landing->length_m)) {
        return false;
    }
    for (std::size_t i = 0; i < a.waypoints.size(); ++i) {
        const RouteWaypoint& x = a.waypoints[i];
        const RouteWaypoint& y = b.waypoints[i];
        if (x.name != y.name || x.latitude_deg != y.latitude_deg ||
            x.longitude_deg != y.longitude_deg || x.altitude_ft != y.altitude_ft ||
            x.airspeed_kts != y.airspeed_kts || x.orbit.has_value() != y.orbit.has_value() ||
            x.fly_over != y.fly_over) {
            return false;
        }
        if (x.orbit && (x.orbit->radius_m != y.orbit->radius_m ||
                        x.orbit->turns != y.orbit->turns || x.orbit->right != y.orbit->right)) {
            return false;
        }
    }
    return true;
}

// Each kind, as bytes, with a reader that says whether a body is that kind
// and a check that what came back is what went out.
struct Kind {
    Message kind;
    std::string name;
    std::vector<std::uint8_t> bytes;
    // Reads `body` as this kind; true if it read and matched the example.
    std::function<bool(std::span<const std::uint8_t>)> reads_back;
    // Reads `body` as this kind at all, whatever it holds.
    std::function<bool(std::span<const std::uint8_t>)> reads;
};

// **A STOVL law's state** (`LAW_STATE`), every field set to something that
// is not its default; hovering with the hover law, or jet-borne without.
glideslope::net::LawState a_law_state(bool hovering) {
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
    m.autopilot = false;
    m.last_asked_hover = true;
    m.height_asked_ft = 150.5;
    m.heading_deg = 71.25;
    m.bank_held_deg = 20.0;
    m.hover_base_ft = 1.5;
    m.speed_asked_kt = 42.5;
    m.pitch_from_deg = 6.5;
    m.speed_from_kt = 200.25;
    m.back_pitch_from_deg = 4.5;
    m.throttle_integral = 0.75;
    m.angle_integral_deg = 81.0;
    m.elevator_integral = -0.125;
    m.fan_integral = 0.0625;
    m.post_integral = -0.03125;
    m.pitch_integral_deg = 2.5;
    m.lever_at_selection = 0.25;
    m.selector_at_take_back = 1.0;
    m.controls = {0.1, -0.2, 0.3, 0.8, 0.5, 1.0, 0.05, -0.01, 0.02};
    m.lift = {1.0, 90.0, 92.5, 0.1, -0.2, 0.3, 0.0};
    m.positions = {1.0, 89.5, 92.0};
    if (hovering) {
        glideslope::net::LawState::Hovering h;
        h.standing_ft = 0.5;
        h.heading_deg = 72.0;
        h.latitude_deg = -33.95;
        h.longitude_deg = 151.18;
        h.throttle_integral = 0.7;
        h.fan_integral = 0.01;
        h.post_integral = -0.02;
        h.translating = true;
        m.hover = h;
    }
    return m;
}

// **Her engines and flight controls as given** (`GIVEN_STATE`), every field
// set to something that is not its default: a piston engine and a turbine,
// each saying what it has; few enough values to go in one part.
glideslope::net::GivenState a_given_state(std::size_t controls = 5) {
    glideslope::net::GivenState m;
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
    glideslope::net::GivenState::Engine piston;
    piston.rpm = 2314.125;
    piston.manifold_pa = 60604.5;
    glideslope::net::GivenState::Engine turbine;
    turbine.rpm = 1500.5;
    turbine.n1 = 85.25;
    turbine.n2 = 95.75;
    turbine.phase = 2;
    m.engines = {piston, turbine};
    for (std::size_t i = 0; i < controls; ++i) {
        m.controls.push_back(0.125 * static_cast<double>(i) - 0.3);
    }
    m.tank_lbs = {99.5, 98.25};
    // Her levers, as the wire rounds them so that they read back equal.
    const auto as_sent = [](double v) {
        return glideslope::net::unquantise(glideslope::net::quantise(v));
    };
    m.levers.aircraft = m.aircraft;
    m.levers.throttle = as_sent(0.75);
    m.levers.gear = as_sent(1.0);
    m.levers.speedbrake = as_sent(0.5);
    // Her brakes and selector held (since protocol 36).
    m.left_brake = as_sent(0.25);
    m.right_brake = as_sent(0.3);
    m.selector = as_sent(1.0);
    m.levers.held_trim = as_sent(-0.25);
    m.levers.flaps_at = as_sent(0.5);
    return m;
}

std::vector<Kind> every_kind() {
    std::vector<Kind> out;

    const Lobby lobby = a_lobby();
    out.push_back({Message::lobby, "lobby", glideslope::net::write(lobby),
                   [lobby](std::span<const std::uint8_t> b) {
                       Lobby got;
                       if (!glideslope::net::read(b, got)) return false;
                       if (got.players_allowed != lobby.players_allowed) return false;
                       if (got.slots.size() != lobby.slots.size()) return false;
                       for (std::size_t i = 0; i < got.slots.size(); ++i) {
                           if (got.slots[i].index != lobby.slots[i].index) return false;
                           if (got.slots[i].controller != lobby.slots[i].controller) return false;
                           if (got.slots[i].name != lobby.slots[i].name) return false;
                       }
                       return true;
                   },
                   [](std::span<const std::uint8_t> b) {
                       Lobby got;
                       return glideslope::net::read(b, got);
                   }});

    const Session session = a_session();
    out.push_back({Message::session, "session", glideslope::net::write(session),
                   [session](std::span<const std::uint8_t> b) {
                       Session got;
                       return glideslope::net::read(b, got) && got.id == session.id &&
                              got.name == session.name &&
                              got.began_unix_ms == session.began_unix_ms &&
                              got.simulation_time_s == session.simulation_time_s;
                   },
                   [](std::span<const std::uint8_t> b) {
                       Session got;
                       return glideslope::net::read(b, got);
                   }});

    const Weather weather = a_weather();
    out.push_back({Message::weather, "weather", glideslope::net::write(weather),
                   [weather](std::span<const std::uint8_t> b) {
                       Weather got;
                       if (!glideslope::net::read(b, got)) return false;
                       if (got.metar != weather.metar) return false;
                       if (got.latitude_deg != weather.latitude_deg) return false;
                       if (got.longitude_deg != weather.longitude_deg) return false;
                       if (got.elevation_m != weather.elevation_m) return false;
                       if (got.turbulence_severity != weather.turbulence_severity) return false;
                       if (got.air_seed != weather.air_seed) return false;
                       if (got.changed_at_s != weather.changed_at_s) return false;
                       if (got.blend_s != weather.blend_s) return false;
                       if (got.aloft_follows != weather.aloft_follows) return false;
                       if (got.microbursts.size() != weather.microbursts.size()) return false;
                       for (std::size_t i = 0; i < got.microbursts.size(); ++i) {
                           if (got.microbursts[i].latitude_deg != weather.microbursts[i].latitude_deg) return false;
                           if (got.microbursts[i].longitude_deg != weather.microbursts[i].longitude_deg) return false;
                           if (got.microbursts[i].radius_m != weather.microbursts[i].radius_m) return false;
                           if (got.microbursts[i].downdraught_mps != weather.microbursts[i].downdraught_mps) return false;
                           if (got.microbursts[i].start_s != weather.microbursts[i].start_s) return false;
                           if (got.microbursts[i].duration_s != weather.microbursts[i].duration_s) return false;
                       }
                       return true;
                   },
                   [](std::span<const std::uint8_t> b) {
                       Weather got;
                       return glideslope::net::read(b, got);
                   }});

    const WeatherAloft aloft = a_weather_aloft();
    out.push_back({Message::weather_aloft, "weather_aloft",
                   glideslope::net::write(aloft),
                   [aloft](std::span<const std::uint8_t> b) {
                       WeatherAloft got;
                       if (!glideslope::net::read(b, got)) return false;
                       if (got.time != aloft.time) return false;
                       if (got.levels.size() != aloft.levels.size()) return false;
                       for (std::size_t i = 0; i < got.levels.size(); ++i) {
                           if (got.levels[i].pressure_hpa != aloft.levels[i].pressure_hpa) return false;
                           if (got.levels[i].height_m != aloft.levels[i].height_m) return false;
                           if (got.levels[i].wind_north_mps != aloft.levels[i].wind_north_mps) return false;
                           if (got.levels[i].wind_east_mps != aloft.levels[i].wind_east_mps) return false;
                           if (got.levels[i].temperature_c != aloft.levels[i].temperature_c) return false;
                       }
                       if (got.near_ground.size() != aloft.near_ground.size()) return false;
                       for (std::size_t i = 0; i < got.near_ground.size(); ++i) {
                           if (got.near_ground[i].height_m != aloft.near_ground[i].height_m) return false;
                           if (got.near_ground[i].wind_north_mps != aloft.near_ground[i].wind_north_mps) return false;
                           if (got.near_ground[i].wind_east_mps != aloft.near_ground[i].wind_east_mps) return false;
                       }
                       return true;
                   },
                   [](std::span<const std::uint8_t> b) {
                       WeatherAloft got;
                       return glideslope::net::read(b, got);
                   }});

    const AircraftDefinition aircraft = an_aircraft();
    out.push_back({Message::aircraft, "aircraft", glideslope::net::write(aircraft),
                   [aircraft](std::span<const std::uint8_t> b) {
                       AircraftDefinition got;
                       return glideslope::net::read(b, got) && got.aircraft == aircraft.aircraft &&
                              got.id == aircraft.id && got.model == aircraft.model &&
                              got.loading == aircraft.loading &&
                              got.tank_lbs == aircraft.tank_lbs;
                   },
                   [](std::span<const std::uint8_t> b) {
                       AircraftDefinition got;
                       return glideslope::net::read(b, got);
                   }});

    const TerrainDataset dataset = a_dataset();
    out.push_back({Message::terrain_dataset, "terrain_dataset",
                   glideslope::net::write(dataset),
                   [dataset](std::span<const std::uint8_t> b) {
                       TerrainDataset got;
                       return glideslope::net::read(b, got) && got.name == dataset.name &&
                              got.version == dataset.version && got.sha256 == dataset.sha256;
                   },
                   [](std::span<const std::uint8_t> b) {
                       TerrainDataset got;
                       return glideslope::net::read(b, got);
                   }});

    const ControllerSwap swap = a_swap();
    out.push_back({Message::controller_swap, "controller_swap",
                   glideslope::net::write(swap),
                   [swap](std::span<const std::uint8_t> b) {
                       ControllerSwap got;
                       return glideslope::net::read(b, got) && got.aircraft == swap.aircraft &&
                              got.to == swap.to &&
                              got.at_simulation_time_s == swap.at_simulation_time_s;
                   },
                   [](std::span<const std::uint8_t> b) {
                       ControllerSwap got;
                       return glideslope::net::read(b, got);
                   }});

    glideslope::net::Watch watch;
    watch.aircraft = 6;
    watch.asking = 51234; // its asking's number (since 38), past 32,767
    out.push_back({Message::watch, "watch", glideslope::net::write(watch),
                   [watch](std::span<const std::uint8_t> b) {
                       glideslope::net::Watch got;
                       return glideslope::net::read(b, got) && got.aircraft == watch.aircraft &&
                              got.asking == watch.asking;
                   },
                   [](std::span<const std::uint8_t> b) {
                       glideslope::net::Watch got;
                       return glideslope::net::read(b, got);
                   }});

    const CopilotRoute route = a_route();
    out.push_back({Message::copilot_route, "copilot_route", glideslope::net::write(route),
                   [route](std::span<const std::uint8_t> b) {
                       CopilotRoute got;
                       return glideslope::net::read(b, got) && same_route(got, route);
                   },
                   [](std::span<const std::uint8_t> b) {
                       CopilotRoute got;
                       return glideslope::net::read(b, got);
                   }});

    glideslope::net::TakeOverRefused refused;
    refused.aircraft = 3;
    out.push_back({Message::take_over_refused, "take_over_refused",
                   glideslope::net::write(refused),
                   [refused](std::span<const std::uint8_t> b) {
                       glideslope::net::TakeOverRefused got;
                       return glideslope::net::read(b, got) && got.aircraft == refused.aircraft;
                   },
                   [](std::span<const std::uint8_t> b) {
                       glideslope::net::TakeOverRefused got;
                       return glideslope::net::read(b, got);
                   }});

    glideslope::net::LearntLandingRefused learnt;
    learnt.aircraft = 5;
    learnt.why = "not at the learnt landing's gate: YSSY 16R: 2.9 miles out";
    out.push_back({Message::learnt_landing_refused, "learnt_landing_refused",
                   glideslope::net::write(learnt),
                   [learnt](std::span<const std::uint8_t> b) {
                       glideslope::net::LearntLandingRefused got;
                       return glideslope::net::read(b, got) && got.aircraft == learnt.aircraft &&
                              got.why == learnt.why;
                   },
                   [](std::span<const std::uint8_t> b) {
                       glideslope::net::LearntLandingRefused got;
                       return glideslope::net::read(b, got);
                   }});

    glideslope::net::TrafficInstruction instruction;
    instruction.aircraft = 2;
    instruction.what = "leave the circuit straight out on runway heading; rejoin once AI 3 has landed";
    out.push_back({Message::traffic_instruction, "traffic_instruction",
                   glideslope::net::write(instruction),
                   [instruction](std::span<const std::uint8_t> b) {
                       glideslope::net::TrafficInstruction got;
                       return glideslope::net::read(b, got) &&
                              got.aircraft == instruction.aircraft && got.what == instruction.what;
                   },
                   [](std::span<const std::uint8_t> b) {
                       glideslope::net::TrafficInstruction got;
                       return glideslope::net::read(b, got);
                   }});

    glideslope::net::RunwayConditions rc;
    rc.weather_changed_at_s = 600.25;
    rc.wet_until_s = 2550.5;
    rc.now = {{55.97, 37.41, 240.0, 3000.0, 1}, {55.96, 37.40, 60.0, 3000.0, 2}};
    rc.before = {{-33.95, 151.18, 155.5, 3962.0, 3}};
    out.push_back({Message::runway_conditions, "runway_conditions", glideslope::net::write(rc),
                   [rc](std::span<const std::uint8_t> b) {
                       glideslope::net::RunwayConditions got;
                       if (!glideslope::net::read(b, got)) return false;
                       const auto same = [](const auto& x, const auto& y) {
                           if (x.size() != y.size()) return false;
                           for (std::size_t i = 0; i < x.size(); ++i) {
                               if (x[i].latitude_deg != y[i].latitude_deg ||
                                   x[i].longitude_deg != y[i].longitude_deg ||
                                   x[i].heading_deg != y[i].heading_deg ||
                                   x[i].length_m != y[i].length_m || x[i].code != y[i].code) {
                                   return false;
                               }
                           }
                           return true;
                       };
                       return got.weather_changed_at_s == rc.weather_changed_at_s &&
                              got.wet_until_s == rc.wet_until_s && same(got.now, rc.now) &&
                              same(got.before, rc.before);
                   },
                   [](std::span<const std::uint8_t> b) {
                       glideslope::net::RunwayConditions got;
                       return glideslope::net::read(b, got);
                   }});

    const glideslope::net::LawState law = a_law_state(true);
    out.push_back({Message::law_state, "law_state", *glideslope::net::write_law_state(law),
                   [law](std::span<const std::uint8_t> b) {
                       glideslope::net::LawState got;
                       return glideslope::net::read(b, got) && got == law;
                   },
                   [](std::span<const std::uint8_t> b) {
                       glideslope::net::LawState got;
                       return glideslope::net::read(b, got);
                   }});

    const glideslope::net::GivenState given = a_given_state();
    out.push_back({Message::given_state, "given_state",
                   glideslope::net::write_given_state(given)->front(),
                   [given](std::span<const std::uint8_t> b) {
                       glideslope::net::GivenPart got;
                       return glideslope::net::read(b, got) && got.part == 0 &&
                              got.parts == 1 && got.state == given;
                   },
                   [](std::span<const std::uint8_t> b) {
                       glideslope::net::GivenPart got;
                       return glideslope::net::read(b, got);
                   }});

    glideslope::net::AskLesson ask;
    ask.aircraft = 3;
    ask.lesson = "light-aircraft-turns";
    out.push_back({Message::ask_lesson, "ask_lesson", glideslope::net::write(ask),
                   [ask](std::span<const std::uint8_t> b) {
                       glideslope::net::AskLesson got;
                       return glideslope::net::read(b, got) && got.aircraft == ask.aircraft &&
                              got.lesson == ask.lesson;
                   },
                   [](std::span<const std::uint8_t> b) {
                       glideslope::net::AskLesson got;
                       return glideslope::net::read(b, got);
                   }});

    glideslope::net::LessonTold told;
    told.aircraft = 2;
    told.lesson = "airliner-approach-and-landing";
    told.part = glideslope::net::LessonPart::handed_over;
    told.stage = 2;
    told.stages = 3;
    told.lines = {"too fast on the approach", "flare later"};
    out.push_back({Message::lesson, "lesson", glideslope::net::write(told),
                   [told](std::span<const std::uint8_t> b) {
                       glideslope::net::LessonTold got;
                       return glideslope::net::read(b, got) && got.aircraft == told.aircraft &&
                              got.lesson == told.lesson && got.part == told.part &&
                              got.stage == told.stage && got.stages == told.stages &&
                              got.lines == told.lines;
                   },
                   [](std::span<const std::uint8_t> b) {
                       glideslope::net::LessonTold got;
                       return glideslope::net::read(b, got);
                   }});
    return out;
}

} // namespace

// **Every message writes and reads back exactly what went in.** Each example
// has every field set to something that is not its default, so a field the
// writer forgot cannot pass.
GLIDESLOPE_TEST(every_message_writes_and_reads_back_what_went_into_it) {
    // **Every kind there is**, not every kind remembered: the walks below go
    // through `every_kind`, and a kind added to the code and not to it would
    // be walked by none of them.
    std::size_t known = 0;
    for (int kind = 0; kind < 256; ++kind) {
        if (glideslope::net::known_message(static_cast<std::uint8_t>(kind))) {
            ++known;
        }
    }
    check(every_kind().size() == known,
          std::to_string(every_kind().size()) + " kinds are walked, and the code knows " +
              std::to_string(known));
    std::size_t walked = 0;
    for (const Kind& k : every_kind()) {
        check(!k.bytes.empty(), k.name + " writes something");
        check(k.bytes[0] == static_cast<std::uint8_t>(k.kind),
              k.name + " begins with its own kind byte");
        const auto said = glideslope::net::kind_of(k.bytes);
        check(said.has_value() && *said == k.kind,
              k.name + "'s body says which kind it is");
        check(k.reads_back(k.bytes), k.name + " reads back what went in");
        std::printf("  %-16s %zu bytes\n", k.name.c_str(), k.bytes.size());
        ++walked;
    }
    // **The space this walked, stated**: the six kinds the item names, the
    // forecast, which aircraft a client watches, a copilot's route, a
    // take-over refused, a learnt landing refused, the runways' conditions
    // a STOVL law's state, an instruction to a person, a lesson asked
    // for and told, and her engines and flight controls as given.
    check(walked == 17, "seventeen kinds were walked, not " + std::to_string(walked));
}

// **A body of one kind is never read as another.** All 256 pairs are
// tried, because a reader that accepted another kind's bytes would hand a
// caller a message it never sent.
GLIDESLOPE_TEST(no_message_reads_as_a_kind_it_is_not) {
    const std::vector<Kind> kinds = every_kind();
    std::size_t pairs = 0;
    std::size_t refused = 0;
    for (const Kind& wrote : kinds) {
        for (const Kind& reads_as : kinds) {
            const bool got = reads_as.reads(wrote.bytes);
            if (wrote.kind == reads_as.kind) {
                check(got, wrote.name + " reads as itself");
            } else {
                check(!got, wrote.name + " must not read as " + reads_as.name);
                ++refused;
            }
            ++pairs;
        }
    }
    check(pairs == 289, "all two hundred and eighty-nine pairs were tried, not " + std::to_string(pairs));
    check(refused == 272, "two hundred and seventy-two of them are refused, not " + std::to_string(refused));
}

// **Every truncation of every message is refused.** A datagram can arrive
// short; a reader that walked off the end of one would be a hole.
GLIDESLOPE_TEST(every_truncation_of_every_message_is_refused) {
    std::size_t walked = 0;
    for (const Kind& k : every_kind()) {
        for (std::size_t n = 0; n < k.bytes.size(); ++n) {
            const std::span<const std::uint8_t> cut(k.bytes.data(), n);
            check(!k.reads(cut), k.name + " cut to " + std::to_string(n) +
                                     " bytes must be refused");
            ++walked;
        }
    }
    check(walked > 400, "every prefix of every message was tried: " +
                            std::to_string(walked));
    std::printf("  refused %zu truncations\n", walked);
}

// **Every message with one byte longer than it should be is refused**, so
// that a reader cannot be fed a message with something hidden after it.
GLIDESLOPE_TEST(every_message_with_anything_trailing_is_refused) {
    std::size_t walked = 0;
    for (const Kind& k : every_kind()) {
        std::vector<std::uint8_t> longer = k.bytes;
        longer.push_back(0);
        check(!k.reads(longer), k.name + " with a byte after it must be refused");
        ++walked;
    }
    check(walked == 17, "every kind was tried");
}

// **Every single-byte change to every message either reads or is refused,
// and never anything else.** This is the whole space: each byte, each of the
// 255 other values it could hold. Nothing here may crash, and nothing may
// read as a kind it is not.
GLIDESLOPE_TEST(every_single_byte_change_to_every_message_is_read_or_refused) {
    const std::vector<Kind> kinds = every_kind();
    std::size_t walked = 0;
    std::size_t accepted = 0;
    std::size_t refused = 0;
    for (const Kind& k : kinds) {
        for (std::size_t at = 0; at < k.bytes.size(); ++at) {
            for (int v = 0; v < 256; ++v) {
                const auto value = static_cast<std::uint8_t>(v);
                if (value == k.bytes[at]) {
                    continue;
                }
                std::vector<std::uint8_t> changed = k.bytes;
                changed[at] = value;
                if (k.reads(changed)) {
                    ++accepted;
                } else {
                    ++refused;
                }
                ++walked;
            }
        }
    }
    std::size_t space = 0;
    for (const Kind& k : kinds) {
        space += k.bytes.size() * 255;
    }
    check(walked == space, "every single-byte change was walked: " +
                               std::to_string(walked) + " of " + std::to_string(space));
    check(refused > 0, "some of them are refused");
    check(accepted > 0, "and some of them still read");
    std::printf("  %zu single-byte changes: %zu read, %zu refused\n", walked, accepted,
                refused);
}

// **The kinds and the controllers this version knows are exactly these.** A
// ninth kind or a fourth controller would be one `docs/TRANSPORT.md` does not
// describe.
GLIDESLOPE_TEST(the_message_kinds_and_controllers_are_the_ones_the_document_names) {
    std::size_t kinds = 0;
    for (int v = 0; v < 256; ++v) {
        if (glideslope::net::known_message(static_cast<std::uint8_t>(v))) {
            ++kinds;
        }
    }
    check(kinds == 17, "seventeen kinds are known, not " + std::to_string(kinds));

    std::size_t controllers = 0;
    for (int v = 0; v < 256; ++v) {
        if (glideslope::net::known_controller(static_cast<std::uint8_t>(v))) {
            ++controllers;
        }
    }
    check(controllers == 3, "three controllers are known, not " +
                                std::to_string(controllers));
    // And a swap knows one more: the learnt landing (since version 8).
    std::size_t swap_controllers = 0;
    for (int v = 0; v < 256; ++v) {
        if (glideslope::net::known_swap_controller(static_cast<std::uint8_t>(v))) {
            ++swap_controllers;
        }
    }
    check(swap_controllers == 4 &&
              glideslope::net::known_swap_controller(
                  static_cast<std::uint8_t>(Controller::learnt_landing)) &&
              !glideslope::net::known_controller(
                  static_cast<std::uint8_t>(Controller::learnt_landing)),
          "a swap knows four controllers, the learnt landing the fourth, not " +
              std::to_string(swap_controllers));

    // A body whose first byte is not a kind is not a message at all.
    std::size_t not_a_kind = 0;
    for (int v = 0; v < 256; ++v) {
        const std::vector<std::uint8_t> body{static_cast<std::uint8_t>(v)};
        if (!glideslope::net::kind_of(body).has_value()) {
            ++not_a_kind;
        }
    }
    check(not_a_kind == 239, "two hundred and thirty-nine first bytes are no kind, not " +
                                 std::to_string(not_a_kind));
    check(!glideslope::net::kind_of({}).has_value(), "and an empty body is none");
}

// **The six messages the item names go through the reliable layer, and each
// arrives exactly once and in order, under every pattern of loss.** This is
// the item's own verification. The layer was already held to it with opaque
// bodies; this holds it with the six real ones, so that what is proved is
// that these six go through, not that something does.
//
// The channel loses what it is told to: `lose` is a bit per datagram in the
// order they are put on the wire, counting both directions. Fifteen bits
// is 32,768 patterns, and datagrams past the fifteenth all arrive, so every
// exchange finishes and the test can say what came out.
GLIDESLOPE_TEST(every_reliable_message_arrives_exactly_once_and_in_order_under_loss) {
    const std::vector<Kind> kinds = every_kind();
    check(kinds.size() == 17, "the six the item names, the forecast, a watch, a route, two "
                              "refusals, the runways' conditions, a STOVL law's state, an "
                              "instruction, a lesson asked for and told, and a given state");

    constexpr int mask_width = 15;
    constexpr std::uint32_t patterns = 1u << mask_width;
    std::uint32_t walked = 0;
    std::uint32_t with_loss = 0;
    std::uint64_t worst_datagrams = 0;

    for (std::uint32_t lose = 0; lose < patterns; ++lose) {
        glideslope::net::Reliable sender;
        glideslope::net::Reliable receiver;
        for (const Kind& k : kinds) {
            check(sender.send(k.bytes), "a message is queued");
        }

        std::vector<std::vector<std::uint8_t>> arrived;
        int on_the_wire = 0;
        std::uint64_t put_on_the_wire = 0;
        std::uint64_t lost = 0;
        const auto carry = [&](glideslope::net::Reliable& from,
                               glideslope::net::Reliable& to, double now_s,
                               bool collect) {
            for (const std::vector<std::uint8_t>& datagram : from.to_send(now_s)) {
                const bool drop = on_the_wire < mask_width &&
                                  (lose & (1u << on_the_wire)) != 0;
                ++on_the_wire;
                ++put_on_the_wire;
                if (drop) {
                    ++lost;
                    continue;
                }
                for (std::vector<std::uint8_t>& got :
                     to.received(std::span<const std::uint8_t>(datagram.data(),
                                                               datagram.size()))) {
                    if (collect) {
                        arrived.push_back(std::move(got));
                    }
                }
            }
        };

        bool finished = false;
        double now_s = 0.0;
        for (int round = 0; round < 400; ++round) {
            carry(sender, receiver, now_s, true);
            carry(receiver, sender, now_s, false);
            if (sender.in_flight() == 0 && arrived.size() == kinds.size()) {
                finished = true;
                break;
            }
            now_s += glideslope::net::retry_after_s;
        }

        if (!finished || arrived.size() != kinds.size()) {
            glideslope::test::fail(
                "with loss pattern " + std::to_string(lose) + ", " +
                std::to_string(arrived.size()) + " of fourteen messages arrived" +
                (finished ? "" : " and it never finished"));
        }
        // In order, once each, and each one still itself: the bytes are not
        // merely equal, they are read back as the message they were written
        // from, which is what a receiver will actually do with them.
        for (std::size_t i = 0; i < kinds.size(); ++i) {
            if (arrived[i] != kinds[i].bytes || !kinds[i].reads_back(arrived[i])) {
                glideslope::test::fail(
                    "with loss pattern " + std::to_string(lose) + ", message " +
                    std::to_string(i) + " should be " + kinds[i].name +
                    " and did not read back as it");
            }
        }
        if (lost > 0) {
            ++with_loss;
        }
        worst_datagrams = std::max(worst_datagrams, put_on_the_wire);
        ++walked;
    }

    check(walked == patterns, "every pattern of loss was walked: " +
                                  std::to_string(walked) + " of " +
                                  std::to_string(patterns));
    check(patterns == 32768, "there are 32,768 patterns over fifteen datagrams");
    // Fourteen messages with nothing lost are over in fifteen datagrams -
    // fourteen out and one acknowledgement back - so every bit of a pattern
    // touches one, and only the empty pattern loses nothing: 32,767 do.
    check(with_loss == 32767, "32,767 of the patterns lost something, not " +
                                 std::to_string(with_loss));
    std::printf("  14 messages through 32,768 loss patterns; worst took %llu datagrams\n",
                static_cast<unsigned long long>(worst_datagrams));
}

// **The document and the code say the same thing about the messages.**
// `docs/TRANSPORT.md` is written so that a third party could build a client
// from it alone, which is worth nothing if it drifts from what this end
// actually sends. Every kind, every controller and every limit is read back
// out of the document and held against the code.
GLIDESLOPE_TEST(the_transport_document_and_the_code_agree_about_the_messages) {
    const std::filesystem::path doc =
        std::filesystem::path(GLIDESLOPE_TEST_PROJECT_DIR) / "docs" / "TRANSPORT.md";
    std::ifstream in(doc);
    check(in.good(), "docs/TRANSPORT.md is there");
    const std::string text((std::istreambuf_iterator<char>(in)),
                           std::istreambuf_iterator<char>());
    const auto says = [&](const std::string& what) {
        return text.find(what) != std::string::npos;
    };

    // Every kind, by value and by name.
    const std::vector<std::pair<Message, std::string>> kinds{
        {Message::lobby, "LOBBY"},
        {Message::session, "SESSION"},
        {Message::weather, "WEATHER"},
        {Message::aircraft, "AIRCRAFT"},
        {Message::terrain_dataset, "TERRAIN_DATASET"},
        {Message::controller_swap, "CONTROLLER_SWAP"},
        {Message::weather_aloft, "WEATHER_ALOFT"},
        {Message::watch, "WATCH"},
        {Message::copilot_route, "COPILOT_ROUTE"},
        {Message::take_over_refused, "TAKE_OVER_REFUSED"},
        {Message::learnt_landing_refused, "LEARNT_LANDING_REFUSED"},
        {Message::runway_conditions, "RUNWAY_CONDITIONS"},
        {Message::law_state, "LAW_STATE"},
        {Message::traffic_instruction, "TRAFFIC_INSTRUCTION"},
        {Message::ask_lesson, "ASK_LESSON"},
        {Message::lesson, "LESSON"},
        {Message::given_state, "GIVEN_STATE"}};
    std::size_t walked = 0;
    for (const auto& [kind, name] : kinds) {
        char buf[8];
        std::snprintf(buf, sizeof(buf), "`%02X`", static_cast<unsigned>(kind));
        check(says(std::string("| ") + buf + " | `" + name + "` |"),
              "the document gives " + name + " as " + buf);
        check(glideslope::net::known_message(static_cast<std::uint8_t>(kind)),
              name + " is a kind the code knows");
        ++walked;
    }
    check(walked == 17, "every kind was walked");

    // Every controller, by value and by name.
    const std::vector<std::pair<Controller, std::string>> controllers{
        {Controller::nobody, "NOBODY"},
        {Controller::person, "PERSON"},
        {Controller::ai, "AI"},
        {Controller::learnt_landing, "LEARNT_LANDING"}};
    std::size_t said = 0;
    for (const auto& [controller, name] : controllers) {
        char buf[8];
        std::snprintf(buf, sizeof(buf), "`%02X`", static_cast<unsigned>(controller));
        check(says(std::string("| ") + buf + " | `" + name + "` |"),
              "the document gives " + name + " as " + buf);
        check(glideslope::net::known_swap_controller(static_cast<std::uint8_t>(controller)),
              name + " is a controller the code knows");
        ++said;
    }
    check(said == 4, "every controller was walked");

    // Every limit the code enforces is a number the document states.
    const std::vector<std::pair<std::size_t, std::string>> limits{
        {glideslope::net::most_slots, "at most 4"},
        {glideslope::net::most_levels, "at most 24"},
        {glideslope::net::most_near_ground, "at most 4"},
        {glideslope::net::most_microbursts, "at most 16"},
        {glideslope::net::most_metar_bytes, "at most 256 bytes"},
        {glideslope::net::most_name_bytes, "at most 64 bytes"},
        {glideslope::net::most_time_bytes, "at most 32 bytes"},
        {glideslope::net::sha256_bytes, "exactly 32 bytes"},
        {glideslope::net::most_route_waypoints, "at most 12"},
        {glideslope::net::most_waypoint_name_bytes, "at most 32 bytes"},
        {glideslope::net::most_reason_bytes, "cuts a longer one at 160 bytes"},
        {glideslope::net::most_tanks, "at most 32 tanks"},
        {glideslope::net::most_given_engines, "at most 8 engines"},
        {glideslope::net::most_given_controls, "at most 1024 values"},
        {glideslope::net::most_given_parts, "at most 16 parts"},
        {glideslope::net::most_given_part_bytes, "each at most 1024 bytes"}};
    std::size_t held = 0;
    for (const auto& [value, phrase] : limits) {
        check(phrase.find(std::to_string(value)) != std::string::npos,
              "the phrase names the limit the code has: " + phrase);
        check(says(phrase), "the document says \"" + phrase + "\"");
        ++held;
    }
    check(held == 16, "every limit was walked");
    std::printf("  the document holds 17 kinds, 4 controllers and 16 limits\n");
}

// **A body as the session puts it on the wire** (net/session.cpp): through
// the reliable layer, behind the inside byte saying so, sealed, and behind
// the envelope - the whole datagram, every byte the socket is asked to send.
static std::vector<std::uint8_t> sealed_reliable_datagram(std::span<const std::uint8_t> body) {
    glideslope::net::Reliable reliable;
    check(reliable.send(body), "the reliable layer takes the body");
    const std::vector<std::vector<std::uint8_t>> datagrams = reliable.to_send(0.0);
    check(datagrams.size() == 1, "one body is one reliable datagram");
    if (datagrams.empty()) {
        return {};
    }
    std::vector<std::uint8_t> plain{
        static_cast<std::uint8_t>(glideslope::net::Inside::reliable)};
    plain.insert(plain.end(), datagrams.front().begin(), datagrams.front().end());
    glideslope::net::Sealer sealer(glideslope::net::TrafficKey{});
    glideslope::net::Writer w = glideslope::net::begin(glideslope::net::Type::sealed);
    w.bytes(sealer.seal(plain));
    return w.take();
}

// **Every message, filled to its limits, fits in one datagram, sealed.**
// Each is put through what the session does to it, and the datagram that
// makes is held to what the socket sends. Nothing here fragments:
// `UdpSocket::send` refuses a datagram over 1232 bytes, and
// the reliable layer would retransmit a message that cannot be sent for
// ever, so a limit that allows a body too large is a message that can never
// arrive.
//
// **This is written because it happened.** The weather was one message
// carrying the METAR and the forecast above it, with limits of a 1024-byte
// report, 64 pressure levels, 8 near-ground winds and 32 microbursts. At
// those limits its body was 5,419 bytes against the 1,218 left after the
// envelope and the reliable header - 4,201 over - and even at the figures
// this project really fetches, nineteen levels and four winds, a report with
// one microburst came to 1,235. The weather is now two messages, and these
// are the limits that make both fit.
GLIDESLOPE_TEST(every_message_filled_to_its_limits_fits_in_one_datagram) {
    const std::string longest_name(glideslope::net::most_name_bytes, 'n');
    std::size_t walked = 0;
    std::size_t largest = 0;
    std::size_t largest_sealed = 0;
    std::string worst;

    const auto hold = [&](const std::string& name,
                          const std::vector<std::uint8_t>& bytes) {
        std::printf("  %-16s %5zu bytes of %zu\n", name.c_str(), bytes.size(),
                    glideslope::net::most_message_bytes);
        check(bytes.size() <= glideslope::net::most_message_bytes,
              name + " at its limits is " + std::to_string(bytes.size()) +
                  " bytes, which is more than the " +
                  std::to_string(glideslope::net::most_message_bytes) +
                  " a datagram leaves for a body");
        const std::size_t sealed = sealed_reliable_datagram(bytes).size();
        check(sealed <= glideslope::platform::largest_datagram,
              name + " at its limits, sealed, is a datagram of " + std::to_string(sealed) +
                  " bytes, more than the " +
                  std::to_string(glideslope::platform::largest_datagram) +
                  " the socket sends");
        if (bytes.size() > largest) {
            largest = bytes.size();
            worst = name;
            largest_sealed = sealed;
        }
        ++walked;
    };

    Lobby lobby;
    lobby.players_allowed = 4;
    for (std::size_t i = 0; i < glideslope::net::most_slots; ++i) {
        lobby.slots.push_back({static_cast<std::uint8_t>(i), Controller::person,
                               longest_name});
    }
    hold("lobby", glideslope::net::write(lobby));

    Session session;
    session.name = longest_name;
    hold("session", glideslope::net::write(session));

    Weather weather;
    weather.metar = std::string(glideslope::net::most_metar_bytes, 'M');
    weather.turbulence_severity = 7;
    weather.microbursts.assign(glideslope::net::most_microbursts, Microburst{});
    weather.aloft_follows = true;
    hold("weather", glideslope::net::write(weather));

    WeatherAloft aloft;
    aloft.time = std::string(glideslope::net::most_time_bytes, 'T');
    aloft.levels.assign(glideslope::net::most_levels, AloftLevel{});
    aloft.near_ground.assign(glideslope::net::most_near_ground, NearGroundWind{});
    hold("weather_aloft", glideslope::net::write(aloft));

    AircraftDefinition aircraft;
    aircraft.id = longest_name;
    aircraft.model = longest_name;
    aircraft.loading = longest_name;
    aircraft.tank_lbs.assign(glideslope::net::most_tanks, 1.0);
    hold("aircraft", glideslope::net::write(aircraft));

    TerrainDataset dataset;
    dataset.name = longest_name;
    dataset.version = longest_name;
    dataset.sha256.assign(glideslope::net::sha256_bytes, 0xAB);
    hold("terrain_dataset", glideslope::net::write(dataset));

    ControllerSwap swap;
    swap.to = Controller::ai;
    hold("controller_swap", glideslope::net::write(swap));

    CopilotRoute route;
    route.glide_kts = 68.0;
    RouteWaypoint longest;
    longest.name = std::string(glideslope::net::most_waypoint_name_bytes, 'W');
    longest.orbit = RouteWaypoint::Orbit{};
    route.waypoints.assign(glideslope::net::most_route_waypoints, longest);
    route.landing = glideslope::net::RouteLanding{
        std::string(glideslope::net::most_waypoint_name_bytes, 'L'), 0.0, 0.0, 0.0, 0.0, 0.0};
    hold("copilot_route", glideslope::net::write(route));

    glideslope::net::LearntLandingRefused learnt;
    learnt.why = std::string(glideslope::net::most_reason_bytes, 'R');
    hold("learnt_landing_refused", glideslope::net::write(learnt));

    glideslope::net::TrafficInstruction instruction;
    instruction.what = std::string(glideslope::net::most_reason_bytes, 'I');
    hold("traffic_instruction", glideslope::net::write(instruction));

    // Every runway at its limit, for the weather now and the one before.
    glideslope::net::RunwayConditions rc;
    rc.wet_until_s = 1.0;
    rc.now.assign(glideslope::net::most_runway_conditions, {-89.0, -179.0, 359.0, 19999.0, 1});
    rc.before = rc.now;
    hold("runway_conditions", glideslope::net::write(rc));

    // A STOVL law's state hovering, its hover law and every flag there.
    hold("law_state", *glideslope::net::write_law_state(a_law_state(true)));

    glideslope::net::AskLesson ask;
    ask.lesson = std::string(glideslope::net::most_lesson_id_bytes, 'a');
    hold("ask_lesson", glideslope::net::write(ask));

    // A debrief of every line it may carry, each as long as it may be.
    glideslope::net::LessonTold told;
    told.lesson = std::string(glideslope::net::most_lesson_id_bytes, 'a');
    told.part = glideslope::net::LessonPart::handed_over;
    told.stages = 255;
    told.lines.assign(glideslope::net::most_debrief_lines,
                      std::string(glideslope::net::most_reason_bytes, 'D'));
    hold("lesson", glideslope::net::write(told));

    // Her engines and flight controls at every limit: each part of them.
    glideslope::net::GivenState given = a_given_state(glideslope::net::most_given_controls);
    // A copy: assigned from one of its own elements, the vector reads it
    // after it has let it go (MSVC's debug build stopped there).
    const glideslope::net::GivenState::Engine turbine = given.engines[1];
    given.engines.assign(glideslope::net::most_given_engines, turbine);
    given.engines.back().manifold_pa = 1.0;
    given.tank_lbs.assign(glideslope::net::most_tanks, 1.0);
    const auto parts = glideslope::net::write_given_state(given);
    check(parts.has_value(), "a given state at every limit is written");
    for (const std::vector<std::uint8_t>& part : *parts) {
        hold("given_state", part);
        --walked;
    }
    ++walked;

    // **The space this walked, stated**: every kind there is but `WATCH` and
    // `TAKE_OVER_REFUSED`, a byte each with nothing to fill, and each one
    // filled rather than sampled.
    check(walked == 15, "every kind was filled to its limits, not " +
                           std::to_string(walked));
    // And the forecast this project really fetches fits, which is the case
    // that matters: nineteen pressure levels and four near-ground winds.
    WeatherAloft real;
    real.time = "2026-09-22T00:00";
    real.levels.assign(19, AloftLevel{});
    real.near_ground.assign(4, NearGroundWind{});
    const std::size_t really = glideslope::net::write(real).size();
    check(really <= glideslope::net::most_message_bytes,
          "the forecast this project fetches is " + std::to_string(really) +
              " bytes and must fit");
    std::printf("  the forecast actually fetched: %zu bytes; largest is %s at %zu, "
                "a sealed datagram of %zu\n",
                really, worst.c_str(), largest, largest_sealed);
}

// **Every message the server accepts is named in `docs/THREATS.md`**, which
// is that document's own verification. A message kind that exists but is not
// named there is one whose defence nobody has had to think about.
GLIDESLOPE_TEST(every_message_the_server_accepts_is_named_in_the_threats_document) {
    const std::filesystem::path doc =
        std::filesystem::path(GLIDESLOPE_TEST_PROJECT_DIR) / "docs" / "THREATS.md";
    std::ifstream in(doc);
    check(in.good(), "docs/THREATS.md is there");
    const std::string text((std::istreambuf_iterator<char>(in)),
                           std::istreambuf_iterator<char>());
    const auto says = [&](const std::string& what) {
        return text.find(what) != std::string::npos;
    };

    // The four datagram types, which are what actually arrives on the wire.
    std::size_t walked = 0;
    for (const char* name : {"HANDSHAKE_INITIATION", "HANDSHAKE_RESPONSE", "SEALED",
                             "REFUSAL"}) {
        check(says(std::string("`") + name + "`"),
              std::string("THREATS.md names the datagram type ") + name);
        ++walked;
    }
    check(walked == 4, "all four datagram types were looked for");

    // And every reliable message kind the code knows, by name.
    const std::vector<std::pair<Message, std::string>> kinds{
        {Message::lobby, "LOBBY"},
        {Message::session, "SESSION"},
        {Message::weather, "WEATHER"},
        {Message::aircraft, "AIRCRAFT"},
        {Message::terrain_dataset, "TERRAIN_DATASET"},
        {Message::controller_swap, "CONTROLLER_SWAP"},
        {Message::weather_aloft, "WEATHER_ALOFT"},
        {Message::watch, "WATCH"},
        {Message::copilot_route, "COPILOT_ROUTE"},
        {Message::take_over_refused, "TAKE_OVER_REFUSED"},
        {Message::learnt_landing_refused, "LEARNT_LANDING_REFUSED"},
        {Message::runway_conditions, "RUNWAY_CONDITIONS"},
        {Message::law_state, "LAW_STATE"},
        {Message::traffic_instruction, "TRAFFIC_INSTRUCTION"},
        {Message::ask_lesson, "ASK_LESSON"},
        {Message::lesson, "LESSON"},
        {Message::given_state, "GIVEN_STATE"}};
    std::size_t named = 0;
    for (const auto& [kind, name] : kinds) {
        check(glideslope::net::known_message(static_cast<std::uint8_t>(kind)),
              name + " is a kind the code knows");
        check(says("`" + name + "`"), "THREATS.md names the message " + name);
        ++named;
    }
    // Every kind the code knows is in that list, so a new one cannot be added
    // without being named here and there.
    std::size_t known = 0;
    for (int v = 0; v < 256; ++v) {
        if (glideslope::net::known_message(static_cast<std::uint8_t>(v))) {
            ++known;
        }
    }
    check(named == known, "every kind the code knows was looked for: " +
                              std::to_string(named) + " of " + std::to_string(known));
    check(named == 17, "seventeen kinds, not " + std::to_string(named));

    // **It says what it does not defend.** A threats document that only
    // listed defences would be the more dangerous for it.
    check(says("not built"), "it says which defences are not built");
    check(says("COMPLETION_PLAN.md"), "and points at the items that would build them");
    std::printf("  THREATS.md names 4 datagram types and %zu message kinds\n", named);
}

namespace {

std::uint64_t bits_of(double v) {
    std::uint64_t bits = 0;
    static_assert(sizeof(bits) == sizeof(v));
    std::memcpy(&bits, &v, sizeof(bits));
    return bits;
}

void put_bits(std::vector<std::uint8_t>& bytes, std::size_t at, std::uint64_t bits) {
    for (std::size_t i = 0; i < 8; ++i) {
        bytes[at + i] = static_cast<std::uint8_t>((bits >> (8 * i)) & 0xFFu);
    }
}

// Every place `v`'s eight bytes appear in `bytes`. The test below insists on
// exactly one, which is what lets it find each field without writing the
// layout out a second time and getting it wrong.
std::vector<std::size_t> offsets_of(const std::vector<std::uint8_t>& bytes, double v) {
    std::vector<std::uint8_t> pattern(8, 0);
    put_bits(pattern, 0, bits_of(v));
    std::vector<std::size_t> out;
    for (std::size_t at = 0; at + 8 <= bytes.size(); ++at) {
        if (std::equal(pattern.begin(), pattern.end(),
                       bytes.begin() + static_cast<std::ptrdiff_t>(at))) {
            out.push_back(at);
        }
    }
    return out;
}

// **A value for one floating-point field**, distinct from every other and
// with a mantissa full of bits, so that its eight bytes cannot be mistaken
// for a run of eight anywhere else in the message - not in a name, not in a
// seed, and not in the halves of two fields beside each other.
double nth_number(std::size_t k) {
    const std::uint64_t bits = 0x3FF0000000000000ull + 0x0123456789ABCDull * (k + 1);
    double v = 0.0;
    std::memcpy(&v, &bits, sizeof(v));
    return v;
}

// One kind, with every floating-point field it has holding a value of its
// own, so that each can be found in the encoded bytes and overwritten.
struct WithNumbers {
    std::string name;
    std::vector<std::uint8_t> bytes;
    std::vector<double> fields; // in the order they go on the wire
    std::function<bool(std::span<const std::uint8_t>)> reads;
};

// **The fields with a range of their own**, by the value each holds below,
// and the range: a `WEATHER`'s latitude and longitude, when it changed (not
// below nought, with no top) and its blend (0 to a day). A number outside
// is refused; inside, it reads.
struct Ranged {
    double value;
    double lowest;
    double highest;
};
std::vector<Ranged> ranged_fields;

std::vector<WithNumbers> every_kind_that_carries_a_number() {
    std::vector<WithNumbers> out;
    std::size_t k = 0;
    std::vector<double> fields;
    const auto next = [&k, &fields]() {
        const double v = nth_number(k++);
        fields.push_back(v);
        return v;
    };

    Session session = a_session();
    session.simulation_time_s = next();
    out.push_back({"session", glideslope::net::write(session), fields,
                   [](std::span<const std::uint8_t> b) {
                       Session got;
                       return glideslope::net::read(b, got);
                   }});
    fields.clear();

    // One microburst, so that each of its six fields appears once.
    Weather weather = a_weather();
    weather.latitude_deg = next();
    weather.longitude_deg = next();
    ranged_fields = {{weather.latitude_deg, -90.0, 90.0}, {weather.longitude_deg, -180.0, 180.0}};
    weather.elevation_m = next();
    Microburst burst;
    burst.latitude_deg = next();
    burst.longitude_deg = next();
    burst.radius_m = next();
    burst.downdraught_mps = next();
    burst.start_s = next();
    burst.duration_s = next();
    weather.microbursts = {burst};
    weather.changed_at_s = next();
    weather.blend_s = next();
    weather.stations_changed_at_s = next();
    ranged_fields.push_back({weather.changed_at_s, 0.0, std::numeric_limits<double>::max()});
    ranged_fields.push_back(
        {weather.stations_changed_at_s, 0.0, std::numeric_limits<double>::max()});
    ranged_fields.push_back({weather.blend_s, 0.0, glideslope::net::most_blend_s});
    out.push_back({"weather", glideslope::net::write(weather), fields,
                   [](std::span<const std::uint8_t> b) {
                       Weather got;
                       return glideslope::net::read(b, got);
                   }});
    fields.clear();

    // One pressure level and one near-ground wind, for the same reason.
    WeatherAloft aloft = a_weather_aloft();
    AloftLevel level;
    level.pressure_hpa = next();
    level.height_m = next();
    level.wind_north_mps = next();
    level.wind_east_mps = next();
    level.temperature_c = next();
    aloft.levels = {level};
    NearGroundWind wind;
    wind.height_m = next();
    wind.wind_north_mps = next();
    wind.wind_east_mps = next();
    aloft.near_ground = {wind};
    out.push_back({"weather_aloft", glideslope::net::write(aloft), fields,
                   [](std::span<const std::uint8_t> b) {
                       WeatherAloft got;
                       return glideslope::net::read(b, got);
                   }});
    fields.clear();

    ControllerSwap swap = a_swap();
    swap.at_simulation_time_s = next();
    out.push_back({"controller_swap", glideslope::net::write(swap), fields,
                   [](std::span<const std::uint8_t> b) {
                       ControllerSwap got;
                       return glideslope::net::read(b, got);
                   }});
    fields.clear();

    // A glide, and one waypoint that is an orbit, so that each field appears.
    CopilotRoute route = a_route();
    route.glide_kts = next();
    RouteWaypoint w = route.waypoints[1];
    w.latitude_deg = next();
    w.longitude_deg = next();
    w.altitude_ft = next();
    w.airspeed_kts = next();
    w.orbit->radius_m = next();
    route.waypoints = {w};
    route.landing->latitude_deg = next();
    route.landing->longitude_deg = next();
    route.landing->elevation_ft = next();
    route.landing->heading_deg = next();
    route.landing->length_m = next();
    out.push_back({"copilot_route", glideslope::net::write(route), fields,
                   [](std::span<const std::uint8_t> b) {
                       CopilotRoute got;
                       return glideslope::net::read(b, got);
                   }});
    fields.clear();

    // One runway, for the weather now, so that each field appears once.
    glideslope::net::RunwayConditions rc;
    rc.weather_changed_at_s = next();
    rc.wet_until_s = next();
    glideslope::net::RunwayCondition runway;
    runway.latitude_deg = next();
    runway.longitude_deg = next();
    runway.heading_deg = next();
    runway.length_m = next();
    runway.code = 2;
    rc.now = {runway};
    ranged_fields.push_back({rc.weather_changed_at_s, 0.0, std::numeric_limits<double>::max()});
    ranged_fields.push_back({*rc.wet_until_s, 0.0, std::numeric_limits<double>::max()});
    ranged_fields.push_back({runway.latitude_deg, -90.0, 90.0});
    ranged_fields.push_back({runway.longitude_deg, -180.0, 180.0});
    ranged_fields.push_back({runway.heading_deg, 0.0, 360.0});
    ranged_fields.push_back(
        {runway.length_m, std::numeric_limits<double>::denorm_min(), 20000.0});
    out.push_back({"runway_conditions", glideslope::net::write(rc), fields,
                   [](std::span<const std::uint8_t> b) {
                       glideslope::net::RunwayConditions got;
                       return glideslope::net::read(b, got);
                   }});
    fields.clear();

    // One tank, so that its field appears once: no tank holds less than
    // nothing, and this reader knows no capacity to hold it below.
    AircraftDefinition aircraft = an_aircraft();
    aircraft.tank_lbs = {next()};
    ranged_fields.push_back({aircraft.tank_lbs[0], 0.0, std::numeric_limits<double>::max()});
    out.push_back({"aircraft", glideslope::net::write(aircraft), fields,
                   [](std::span<const std::uint8_t> b) {
                       AircraftDefinition got;
                       return glideslope::net::read(b, got);
                   }});
    return out;
}

} // namespace

// **Every floating-point field of every message refuses a NaN and an
// infinity.** Eight bytes on the wire can say "not a number" as easily as
// they can say a latitude, and nothing above this layer would notice: a NaN
// position spreads through the floating origin and the terrain query, and an
// infinite duration never ends. A number that is not one is refused exactly
// as a bad count or a trailing byte is.
//
// **The space, stated.** Seven kinds of message carry forty
// floating-point fields between them, each walked with one of whatever
// repeats:
//
//   - `SESSION`, one - the simulation's clock;
//   - `AIRCRAFT` (since version 24), one per tank, ranged from nought up;
//   - `WEATHER`, five of its own and six per microburst;
//   - `WEATHER_ALOFT`, five per pressure level and three per near-ground
//     wind;
//   - `CONTROLLER_SWAP`, one;
//   - `COPILOT_ROUTE`, the glide's airspeed, four per waypoint and one more
//     per orbit, and five for its landing.
//   - `RUNWAY_CONDITIONS`, when its weather changed, until when it is wet,
//     and four per runway.
//
// **The kinds left out are named**: `LOBBY`, `TERRAIN_DATASET` and `WATCH`
// carry no floating-point field at all - slot indices, names, a hash and a
// number - so there is nothing in them for this to walk; `LAW_STATE` and
// `GIVEN_STATE` are walked in test_state.cpp (below).
//
// Each of the forty is overwritten with six bit patterns that are not a
// number and must be refused, and five that are numbers however extreme and
// must still read - except in the fields with a range of their own (a
// `WEATHER`'s place, when it changed and its blend, an `AIRCRAFT`'s tank),
// where the largest and most negative doubles are outside (the most
// negative alone, for those with no top) and must be refused - and so in the
// six of `RUNWAY_CONDITIONS`, every one ranged: 240 refusals of NaN and
// infinity, 179 readings and 21 refusals out of range, each counted.
GLIDESLOPE_TEST(every_floating_point_field_of_every_message_refuses_a_nan_and_an_infinity) {
    // The bit patterns that are not a number. Both infinities, and NaNs
    // quiet and signalling, signed and with a payload, because a reader that
    // checked only for the one NaN a compiler happens to produce would let
    // the rest through.
    const std::vector<std::pair<std::uint64_t, std::string>> not_a_number{
        {0x7FF0000000000000ull, "+infinity"},
        {0xFFF0000000000000ull, "-infinity"},
        {0x7FF8000000000000ull, "a quiet NaN"},
        {0xFFF8000000000000ull, "a quiet NaN with its sign bit set"},
        {0x7FF0000000000001ull, "a signalling NaN"},
        {0x7FF8DEADBEEFCAFEull, "a NaN carrying a payload"}};
    // And the numbers that are numbers, however extreme. These must still
    // read, so that the refusal is of NaN and infinity and not of a range
    // somebody guessed at.
    const std::vector<std::pair<std::uint64_t, std::string>> a_number{
        {0x0000000000000000ull, "zero"},
        {0x8000000000000000ull, "negative zero"},
        {0x7FEFFFFFFFFFFFFFull, "the largest finite double"},
        {0xFFEFFFFFFFFFFFFFull, "the most negative finite double"},
        {0x0000000000000001ull, "the smallest subnormal"}};

    const std::vector<WithNumbers> kinds = every_kind_that_carries_a_number();
    // **Left out: `LAW_STATE`**, whose 47 numbers are walked by
    // a_law_states_every_number_is_read_exactly_or_refused (test_state.cpp),
    // with the own motion's floats, as the state update's are; and
    // `GIVEN_STATE`, whose every number is walked by
    // a_given_states_every_number_is_read_exactly_or_refused (test_state.cpp).
    check(kinds.size() == 7,
          "seven of the twelve other kinds carry a floating-point field, not " +
              std::to_string(kinds.size()));

    std::size_t walked = 0;
    std::size_t refused = 0;
    std::size_t accepted = 0;
    std::size_t out_of_range = 0;
    check(ranged_fields.size() == 12, "twelve fields have ranges of their own");
    for (const WithNumbers& k : kinds) {
        check(k.reads(k.bytes), k.name + " reads as it stands");
        for (const double field : k.fields) {
            const std::vector<std::size_t> at = offsets_of(k.bytes, field);
            check(at.size() == 1,
                  k.name + "'s field " + std::to_string(walked) + " is at exactly one "
                  "place in its bytes, not " + std::to_string(at.size()));
            for (const auto& [bits, what] : not_a_number) {
                std::vector<std::uint8_t> changed = k.bytes;
                put_bits(changed, at[0], bits);
                check(!k.reads(changed),
                      k.name + " with " + what + " at byte " + std::to_string(at[0]) +
                          " must be refused");
                ++refused;
            }
            const auto range = std::find_if(ranged_fields.begin(), ranged_fields.end(),
                                            [&](const Ranged& r) { return r.value == field; });
            const bool ranged = range != ranged_fields.end();
            for (const auto& [bits, what] : a_number) {
                std::vector<std::uint8_t> changed = k.bytes;
                put_bits(changed, at[0], bits);
                double v = 0.0;
                std::memcpy(&v, &bits, sizeof(v));
                const bool outside = ranged && (v < range->lowest || v > range->highest);
                if (outside) {
                    check(!k.reads(changed), k.name + " with " + what + " at byte " +
                                                 std::to_string(at[0]) +
                                                 " is outside its range and must be refused");
                    ++out_of_range;
                    continue;
                }
                check(k.reads(changed),
                      k.name + " with " + what + " at byte " + std::to_string(at[0]) +
                          " is a number and must still read");
                ++accepted;
            }
            ++walked;
        }
    }
    check(walked == 40, "forty floating-point fields were walked, not " +
                            std::to_string(walked));
    check(refused == 40 * 6, "240 numbers that are not numbers were refused, not " +
                                 std::to_string(refused));
    // Outside: both extremes for a weather's place and blend and a runway's
    // place and heading, the most negative alone for when a weather and its
    // stations changed
    // and until when it is wet, and a tank's contents, and a runway of no
    // length either way too.
    check(accepted == 40 * 5 - 21, "179 extreme numbers still read, not " +
                                       std::to_string(accepted));
    check(out_of_range == 21, "21 outside a ranged field's range were refused, not " +
                                  std::to_string(out_of_range));
    std::printf("  40 floating-point fields: %zu refused, %zu still read, %zu out of range\n",
                refused, accepted, out_of_range);
}

// **Every refusal `docs/TRANSPORT.md` names for a `WEATHER`**, each built
// on purpose: still air - an empty METAR - carrying a place (each of its
// three numbers), a turbulence severity, an air seed, a microburst or a
// forecast to follow; a forecast flag that is neither `00` nor `01`; a
// station past either pole or past 180 degrees either way; a change before
// nought; and a blend below nought or over a day. Fifteen cases, each
// refused; and still air bare, a full weather and one at every edge, read.
GLIDESLOPE_TEST(every_refusal_the_document_names_for_a_weather_is_refused) {
    const auto reads = [](const std::vector<std::uint8_t>& body) {
        Weather got;
        return glideslope::net::read(std::span<const std::uint8_t>(body.data(), body.size()), got);
    };
    Weather still;
    still.changed_at_s = 12.0;
    still.blend_s = 300.0;
    check(reads(glideslope::net::write(still)), "still air bare reads");
    check(reads(glideslope::net::write(a_weather())), "a full weather reads");
    std::vector<std::pair<std::string, std::vector<std::uint8_t>>> refused;
    const auto with = [&](const std::string& what, const auto& change) {
        Weather w = still;
        change(w);
        refused.emplace_back(what, glideslope::net::write(w));
    };
    with("still air with a latitude", [](Weather& w) { w.latitude_deg = 1.0; });
    with("still air with a longitude", [](Weather& w) { w.longitude_deg = 1.0; });
    with("still air with an elevation", [](Weather& w) { w.elevation_m = 1.0; });
    with("still air with turbulence", [](Weather& w) { w.turbulence_severity = 0; });
    with("still air with a seed", [](Weather& w) { w.air_seed = 1; });
    with("still air with a microburst", [](Weather& w) { w.microbursts = {Microburst{}}; });
    with("still air with a forecast to follow", [](Weather& w) { w.aloft_follows = true; });
    std::vector<std::uint8_t> flag = glideslope::net::write(a_weather());
    flag.back() = 2;
    refused.emplace_back("a forecast flag of 02", flag);
    const auto full = [&](const std::string& what, const auto& change) {
        Weather w = a_weather();
        change(w);
        refused.emplace_back(what, glideslope::net::write(w));
    };
    full("a latitude past the north pole", [](Weather& w) { w.latitude_deg = 90.5; });
    full("a latitude past the south pole", [](Weather& w) { w.latitude_deg = -90.5; });
    full("a longitude past 180 east", [](Weather& w) { w.longitude_deg = 180.5; });
    full("a longitude past 180 west", [](Weather& w) { w.longitude_deg = -180.5; });
    full("a change before the session began", [](Weather& w) { w.changed_at_s = -1.0; });
    full("a blend below nought", [](Weather& w) { w.blend_s = -1.0; });
    full("a blend over a day", [](Weather& w) { w.blend_s = 86400.5; });
    full("a slot of 32", [](Weather& w) {
        w.station = static_cast<std::uint8_t>(glideslope::net::most_weather_stations);
    });
    full("stations changed before the session began",
         [](Weather& w) { w.stations_changed_at_s = -1.0; });
    with("still air in a slot of 32", [](Weather& w) {
        w.station = static_cast<std::uint8_t>(glideslope::net::most_weather_stations);
    });
    {
        Weather last = a_weather();
        last.station = static_cast<std::uint8_t>(glideslope::net::most_weather_stations - 1);
        last.stations_changed_at_s = 0.0;
        check(reads(glideslope::net::write(last)), "a weather in slot 31 reads");
        WeatherAloft aloft = a_weather_aloft();
        aloft.station = last.station;
        WeatherAloft got;
        const std::vector<std::uint8_t> said = glideslope::net::write(aloft);
        check(glideslope::net::read(std::span<const std::uint8_t>(said.data(), said.size()),
                                    got) &&
                  got.station == last.station,
              "a forecast for slot 31 reads, for slot 31");
        aloft.station = static_cast<std::uint8_t>(glideslope::net::most_weather_stations);
        const std::vector<std::uint8_t> past = glideslope::net::write(aloft);
        check(!glideslope::net::read(std::span<const std::uint8_t>(past.data(), past.size()),
                                     got),
              "a forecast for a slot of 32 must be refused");
    }
    {
        Weather edge = a_weather();
        edge.latitude_deg = -90.0;
        edge.longitude_deg = 180.0;
        edge.blend_s = 86400.0;
        edge.changed_at_s = 0.0;
        check(reads(glideslope::net::write(edge)), "a weather at the very edges reads");
    }
    std::size_t walked = 0;
    for (const auto& [what, body] : refused) {
        check(!reads(body), what + " must be refused");
        ++walked;
    }
    check(walked == 18, "every refusal named was built: " + std::to_string(walked));
}

// **Every refusal `docs/TRANSPORT.md` names for a `COPILOT_ROUTE`**, each
// built on purpose rather than hoped for from the byte walks above: no
// waypoints, thirteen, a name of 33 bytes, an empty name, a name holding
// anything but letters, digits and underscores - a newline, which would
// smuggle in plan lines, a `#`, which would comment one out, an escape, which
// would reach the operator's terminal, and a space - a flag that is neither
// `00` nor `01` in each of its four places, a waypoint's kind past `02` (since
// `22`, `02` is a waypoint flown over), a glide airspeed that is not
// nought with no glide, a landing's name empty or with a space, and since
// `21` a vertical landing's name empty or with a space, and a vertical
// landing with a landing. And the one they are all changed from reads.
GLIDESLOPE_TEST(every_refusal_the_document_names_for_a_copilot_route_is_refused) {
    const auto reads = [](const std::vector<std::uint8_t>& body) {
        CopilotRoute got;
        return glideslope::net::read(std::span<const std::uint8_t>(body.data(), body.size()), got);
    };
    RouteWaypoint plain;
    plain.name = "NORTH";
    plain.latitude_deg = -33.8;
    plain.longitude_deg = 151.3;
    plain.altitude_ft = 3000.0;
    plain.airspeed_kts = 100.0;
    RouteWaypoint round = plain;
    round.orbit = RouteWaypoint::Orbit{1500.0, 1, true};
    CopilotRoute good;
    good.aircraft = 1;
    good.waypoints = {plain, round};
    check(reads(glideslope::net::write(good)), "the route every case is changed from reads");
    // **A landing alone** (since `23`): no waypoint, and a runway to land on.
    CopilotRoute alone;
    alone.aircraft = 1;
    alone.landing = glideslope::net::RouteLanding{"YSSY", -33.9375, 151.19, 20.0, 254.0, 2530.0};
    check(reads(glideslope::net::write(alone)), "a landing alone, no waypoint before it, reads");

    std::vector<std::pair<std::string, std::vector<std::uint8_t>>> refused;
    const auto with = [&](const std::string& what, const auto& change) {
        CopilotRoute r = good;
        change(r);
        refused.emplace_back(what, glideslope::net::write(r));
    };
    with("no waypoints", [](CopilotRoute& r) { r.waypoints.clear(); });
    with("no waypoints and a vertical landing alone", [](CopilotRoute& r) {
        r.waypoints.clear();
        r.vertical_landing = glideslope::net::RouteVerticalLanding{"PAD", -33.9, 151.2, 30.0};
    });
    with("13 waypoints", [&](CopilotRoute& r) {
        r.waypoints.assign(glideslope::net::most_route_waypoints + 1, plain);
    });
    with("a 33-byte name", [](CopilotRoute& r) {
        r.waypoints[0].name = std::string(glideslope::net::most_waypoint_name_bytes + 1, 'N');
    });
    with("an empty name", [](CopilotRoute& r) { r.waypoints[0].name.clear(); });
    with("a name with a newline", [](CopilotRoute& r) {
        r.waypoints[0].name = "A\nwaypoint B -34 151 3000 100";
    });
    with("a name with a hash", [](CopilotRoute& r) { r.waypoints[0].name = "A#B"; });
    with("a name with an escape", [](CopilotRoute& r) { r.waypoints[0].name = "A\x1b[2J"; });
    with("a name with a space", [](CopilotRoute& r) { r.waypoints[0].name = "A B"; });
    with("a landing named with a space", [](CopilotRoute& r) {
        r.landing = glideslope::net::RouteLanding{"YSSY 16R", -33.9, 151.2, 8.0, 168.0, 3962.0};
    });
    with("a landing with an empty name", [](CopilotRoute& r) {
        r.landing = glideslope::net::RouteLanding{"", -33.9, 151.2, 8.0, 168.0, 3962.0};
    });
    // **A vertical landing** (since `21`): named as a waypoint is, and never
    // with a landing - a route ends one way.
    with("a vertical landing named with a space", [](CopilotRoute& r) {
        r.vertical_landing = glideslope::net::RouteVerticalLanding{"A PAD", -33.9, 151.2, 30.0};
    });
    with("a vertical landing with an empty name", [](CopilotRoute& r) {
        r.vertical_landing = glideslope::net::RouteVerticalLanding{"", -33.9, 151.2, 30.0};
    });
    with("a vertical landing and a landing", [](CopilotRoute& r) {
        r.landing = glideslope::net::RouteLanding{"YSSY_16R", -33.9, 151.2, 8.0, 168.0, 3962.0};
        r.vertical_landing = glideslope::net::RouteVerticalLanding{"PAD", -33.9, 151.2, 30.0};
    });
    // The flags, by their place: the glide's is byte 2; the first waypoint's
    // kind follows its name and four f64s (refused at 3, below); the last
    // byte but two is
    // the second's direction, the last but one the landing's flag, and the
    // last the vertical landing's.
    const std::vector<std::uint8_t> bytes = glideslope::net::write(good);
    const std::size_t glide_flag = 2;
    const std::size_t first_orbit_flag = 12 + 2 + plain.name.size() + 4 * 8;
    for (const auto& [what, at] :
         std::vector<std::pair<std::string, std::size_t>>{{"a glide flag of 2", glide_flag},
                                                          {"a direction of 2", bytes.size() - 3},
                                                          {"a landing flag of 2", bytes.size() - 2},
                                                          {"a vertical landing flag of 2",
                                                           bytes.size() - 1}}) {
        std::vector<std::uint8_t> b = bytes;
        check(b[at] <= 1, what + ": the byte changed is a flag");
        b[at] = 2;
        refused.emplace_back(what, b);
    }
    {
        std::vector<std::uint8_t> b = bytes;
        check(b[first_orbit_flag] == 0, "the first waypoint's kind is flown by");
        b[first_orbit_flag] = 3;
        refused.emplace_back("a waypoint kind of 3", b);
    }
    {
        std::vector<std::uint8_t> b = bytes;
        check(b[glide_flag] == 0, "the good route glides not");
        b[glide_flag + 1 + 6] = 0xF0; // the airspeed's exponent: 1.0
        b[glide_flag + 1 + 7] = 0x3F;
        refused.emplace_back("a glide airspeed with no glide", b);
    }
    std::size_t walked = 0;
    for (const auto& [what, body] : refused) {
        check(!reads(body), "a route with " + what + " is refused");
        ++walked;
    }
    check(walked == 20 && refused.size() == 20, "all 20 refusals were tried, not " +
                                                    std::to_string(walked));
}

// **The aeroplane asked for, in the initiation's payload, reads back as
// itself, and every malformed one as none**: empty, a length of 0 or past 32,
// a length that is not the bytes', a byte outside the id's, a path. And the
// loading after it (since protocol 14), by the same rules: none, or a length
// of 1 to 32 and that many bytes, nothing after. Every rule of
// `read_asked_aircraft` is here, and the cases are counted.
GLIDESLOPE_TEST(the_aeroplane_asked_for_reads_back_and_a_malformed_ask_reads_as_none) {
    using glideslope::net::read_asked_aircraft;
    using glideslope::net::write_asked_aircraft;
    const auto read = [](const std::vector<std::uint8_t>& v) {
        return read_asked_aircraft(std::span<const std::uint8_t>(v.data(), v.size()));
    };
    std::size_t cases = 0;
    for (const std::string& id : std::vector<std::string>{"pa28", "737-300", "mosquito-fb6", "a_b",
                                 std::string(32, 'z')}) {
        const auto got = read(write_asked_aircraft(id));
        check(got && got->id == id && got->loading.empty(), "asked for " + id + ", read as it");
        ++cases;
        for (const std::string& loading : std::vector<std::string>{
                 "vertical_landing", "full", "a-b_9", "x", std::string(32, 'l')}) {
            const auto with = read(write_asked_aircraft(id, loading));
            check(with && with->id == id && with->loading == loading,
                  "asked for " + id + " at " + loading + ", read as it");
            ++cases;
        }
    }
    for (const std::string& loading :
         std::vector<std::string>{"Full", "../full", "full load", std::string(33, 'l')}) {
        check(write_asked_aircraft("f35b", loading).empty(),
              "a loading '" + loading + "' is not written");
        ++cases;
    }
    check(write_asked_aircraft("", "full").empty(), "a loading of no aeroplane is not written");
    ++cases;
    for (const std::string& id :
         std::vector<std::string>{"", "PA28", "../c172p", "pa 28", std::string(33, 'z')}) {
        check(write_asked_aircraft(id).empty(), "'" + id + "' is not written");
        ++cases;
    }
    // **Every malformed payload, from a table**: each read as none - a
    // loading's own fault makes the whole payload none, never the aeroplane
    // without its loading.
    const std::vector<std::uint8_t> f35b{4, 'f', '3', '5', 'b'};
    const auto after = [&](std::vector<std::uint8_t> tail) {
        std::vector<std::uint8_t> v = f35b;
        v.insert(v.end(), tail.begin(), tail.end());
        return v;
    };
    std::vector<std::uint8_t> long_one{33};
    long_one.insert(long_one.end(), 33, 'z');
    std::vector<std::uint8_t> long_loading{33};
    long_loading.insert(long_loading.end(), 33, 'l');
    const std::vector<std::pair<std::string, std::vector<std::uint8_t>>> malformed = {
        {"an empty payload", {}},
        {"a length of 0", {0}},
        {"fewer bytes than the length", {3, 'p', 'a'}},
        {"a byte trailing", {2, 'p', 'a', '2'}},
        {"a byte outside an id's", {4, 'p', 'a', '/', '8'}},
        {"an id past 32 bytes", long_one},
        {"a loading's length of 0", after({0})},
        {"fewer loading bytes than its length", after({5, 'f', 'u', 'l', 'l'})},
        {"a byte trailing the loading", after({4, 'f', 'u', 'l', 'l', 'x'})},
        {"a loading byte outside an id's", after({4, 'F', 'u', 'l', 'l'})},
        {"a path in the loading", after({4, 'f', '/', 'l', 'l'})},
        {"a loading past 32 bytes", after(long_loading)},
    };
    std::size_t refused = 0;
    for (const auto& [what, bytes] : malformed) {
        check(!read(bytes), what + " is none");
        ++refused;
    }
    check(refused == malformed.size() && refused == 12,
          "every malformed payload of 12 was read, not " + std::to_string(refused));
    check(read(after({4, 'f', 'u', 'l', 'l'})) == glideslope::net::AskedAircraft{"f35b", "full"},
          "the loading read by hand");
    cases += refused + 1;
    check(cases == 53, "53 cases, not " + std::to_string(cases));
}

// **What the document says a reader of `LEARNT_LANDING_REFUSED` refuses**,
// each built: a reason past 160 bytes, and one with a byte outside printable
// ASCII - an escape, a newline, a DEL, a byte past 7E - since it is printed
// on the player's terminal. The longest allowed, an empty one and every
// printable byte read.
// A reason or an instruction, `text` its words: each case the document
// names for a reader of it, built.
template <typename M>
void refused_as_the_document_says(Message kind, std::string M::*text) {
    const auto reads = [kind, text](const std::string& why) {
        M m;
        m.aircraft = 1;
        m.*text = why;
        // Written by hand past the writer, which cuts at the limit.
        std::vector<std::uint8_t> body{
            static_cast<std::uint8_t>(kind), 1,
            static_cast<std::uint8_t>(why.size() & 0xFF),
            static_cast<std::uint8_t>(why.size() >> 8)};
        body.insert(body.end(), why.begin(), why.end());
        M got;
        return glideslope::net::read(std::span<const std::uint8_t>(body.data(), body.size()),
                                     got) &&
               got.*text == why;
    };
    std::size_t cases = 0;
    const auto refused = [&](const std::string& why, const std::string& what) {
        check(!reads(why), what + " is refused");
        ++cases;
    };
    const auto read_back = [&](const std::string& why, const std::string& what) {
        check(reads(why), what + " reads");
        ++cases;
    };
    read_back(std::string(glideslope::net::most_reason_bytes, 'x'), "the longest reason");
    read_back("", "an empty reason");
    std::string printable;
    for (int c = 0x20; c <= 0x7E; ++c) {
        printable.push_back(static_cast<char>(c));
    }
    read_back(printable.substr(0, 95), "every printable byte");
    refused(std::string(glideslope::net::most_reason_bytes + 1, 'x'), "a reason of 161 bytes");
    std::size_t unprintable = 0;
    for (int c = 0; c < 256; ++c) {
        if (c >= 0x20 && c <= 0x7E) {
            continue;
        }
        refused(std::string("gate") + static_cast<char>(c), "byte " + std::to_string(c));
        ++unprintable;
    }
    check(unprintable == 161, "every unprintable byte was tried: " + std::to_string(unprintable));
    check(cases == 4 + 161, "every case was built: " + std::to_string(cases));
    // And the writer cuts rather than sending what the reader refuses.
    M long_one;
    long_one.*text = std::string(400, 'y');
    M got;
    const std::vector<std::uint8_t> written = glideslope::net::write(long_one);
    check(glideslope::net::read(std::span<const std::uint8_t>(written.data(), written.size()),
                                got) &&
              (got.*text).size() == glideslope::net::most_reason_bytes,
          "a reason too long is cut to 160 bytes by the writer");
    // **The writer never writes what the reader refuses**: every byte there
    // is, in a reason, reads back - printable as itself, the rest as '?'.
    std::size_t bytes = 0;
    for (int c = 0; c < 256; ++c) {
        M m;
        m.*text = std::string("gate ") + static_cast<char>(c);
        const std::vector<std::uint8_t> body = glideslope::net::write(m);
        M back;
        const bool read = glideslope::net::read(
            std::span<const std::uint8_t>(body.data(), body.size()), back);
        const char want = c >= 0x20 && c <= 0x7E ? static_cast<char>(c) : '?';
        check(read && (back.*text) == std::string("gate ") + want,
              "byte " + std::to_string(c) + " written reads back as " + std::string(1, want));
        ++bytes;
    }
    check(bytes == 256, "every byte was written: " + std::to_string(bytes));
}

GLIDESLOPE_TEST(every_refusal_the_document_names_for_a_learnt_landing_refusal_is_refused) {
    refused_as_the_document_says(Message::learnt_landing_refused,
                                 &glideslope::net::LearntLandingRefused::why);
}

// **No message's words can carry an escape to a terminal**: every letter of
// every text a message holds, in every example of every kind, changed to
// each of the 161 bytes outside printable ASCII, is refused. The letters are
// found rather than listed - a field's length then its bytes, in an example
// whose every text is four letters or more - so a text added to a message is
// walked too. And a server's own words with one in them are written with a
// '?', and read.
GLIDESLOPE_TEST(no_message_with_a_byte_outside_printable_ascii_in_any_of_its_words_is_read) {
    std::size_t words = 0;
    std::size_t tried = 0;
    std::set<std::string> kinds;
    for (const Kind& k : every_kind()) {
        for (std::size_t at = 1; at + 2 < k.bytes.size(); ++at) {
            const std::size_t n = k.bytes[at] | static_cast<std::size_t>(k.bytes[at + 1]) << 8;
            if (n < 4 || at + 2 + n > k.bytes.size() ||
                !std::all_of(k.bytes.begin() + static_cast<std::ptrdiff_t>(at + 2),
                             k.bytes.begin() + static_cast<std::ptrdiff_t>(at + 2 + n),
                             [](std::uint8_t b) { return b >= 0x20 && b <= 0x7E; })) {
                continue;
            }
            ++words;
            kinds.insert(k.name);
            for (const std::size_t letter : {std::size_t{0}, n / 2, n - 1}) {
                for (int c = 0; c < 256; ++c) {
                    if (c >= 0x20 && c <= 0x7E) {
                        continue;
                    }
                    std::vector<std::uint8_t> body = k.bytes;
                    body[at + 2 + letter] = static_cast<std::uint8_t>(c);
                    check(!k.reads(body), k.name + "'s words at byte " + std::to_string(at) +
                                              " with byte " + std::to_string(c) + " are refused");
                    ++tried;
                }
            }
            at += 1 + n;
        }
    }
    std::string named;
    for (const std::string& k : kinds) {
        named += k + " ";
    }
    std::printf("  %zu texts in %zu kinds (%s), %zu bytes tried\n", words, kinds.size(),
                named.c_str(), tried);
    check(tried == words * 3 * 161, "every byte in three places of each");
    // The eleven kinds that carry words, of the seventeen; a text added is
    // counted here on purpose.
    check(words == 20 && kinds.size() == 11,
          "twenty texts in eleven kinds, not " + std::to_string(words) + " in " +
              std::to_string(kinds.size()));
    glideslope::net::Session session;
    session.name = "Caf\xC3\xA9 \x1b[2J";
    glideslope::net::Session back;
    check(glideslope::net::read(glideslope::net::write(session), back) &&
              back.name == "Caf?? ?[2J",
          "a session named outside ASCII is written with '?' and read: " + back.name);
}

// **And for `TRAFFIC_INSTRUCTION`**, the same: its words are printed on the
// player's terminal and drawn on the HUD as a refusal's reason is.
GLIDESLOPE_TEST(every_refusal_the_document_names_for_a_traffic_instruction_is_refused) {
    refused_as_the_document_says(Message::traffic_instruction,
                                 &glideslope::net::TrafficInstruction::what);
}

// **Every refusal the document names for an `AIRCRAFT`'s tanks**, each
// built on purpose past the writer: a count of 33 tanks, with 33 tanks
// after it; a tank of less than nothing, the first of three or the last;
// a count saying one more tank than follows. And every edge read: no
// tanks, 32 of them, a tank of negative nought, and the largest finite
// number - the reader knows no capacity, which is the client's to judge.
GLIDESLOPE_TEST(every_refusal_the_document_names_for_an_aircrafts_tanks_is_refused) {
    const auto built = [](std::size_t count, const std::vector<double>& tanks) {
        glideslope::net::Writer w;
        w.u8(static_cast<std::uint8_t>(Message::aircraft));
        w.u8(3);
        w.text("b2");
        w.text("b2");
        w.text("");
        w.u8(static_cast<std::uint8_t>(count));
        for (const double lbs : tanks) {
            w.f64(lbs);
        }
        return w.take();
    };
    const auto reads = [](const std::vector<std::uint8_t>& b) {
        AircraftDefinition got;
        return glideslope::net::read(std::span<const std::uint8_t>(b.data(), b.size()), got);
    };
    const std::vector<std::pair<std::vector<std::uint8_t>, std::string>> refused{
        {built(33, std::vector<double>(33, 1.0)), "33 tanks"},
        {built(3, {-1.0, 2.0, 3.0}), "a first tank of -1 lb"},
        {built(3, {1.0, 2.0, -0.001}), "a last tank of -0.001 lb"},
        {built(3, {1.0, 2.0}), "three tanks said and two following"}};
    for (const auto& [bytes, what] : refused) {
        check(!reads(bytes), "an AIRCRAFT with " + what + " is refused");
    }
    const std::vector<std::pair<std::vector<std::uint8_t>, std::string>> read{
        {built(0, {}), "no tanks"},
        {built(32, std::vector<double>(32, 1.0)), "32 tanks"},
        {built(1, {-0.0}), "a tank of negative nought"},
        {built(1, {std::numeric_limits<double>::max()}), "a tank of the largest number"}};
    for (const auto& [bytes, what] : read) {
        check(reads(bytes), "an AIRCRAFT with " + what + " reads");
    }
    check(refused.size() == 4 && read.size() == 4, "four refused and four read");
}

// **The writer cuts an `AIRCRAFT`'s tanks at 32, never wraps the count**:
// 33, and 256 - which a `u8` written bare would say as 0, and the reader
// then refuse for the bytes trailing - each written read back as the first
// 32, in order.
GLIDESLOPE_TEST(an_aircraft_written_with_more_tanks_than_a_reader_takes_reads_back_as_the_first_32) {
    std::size_t walked = 0;
    for (const std::size_t n : {std::size_t{33}, std::size_t{256}}) {
        AircraftDefinition m = an_aircraft();
        m.tank_lbs.clear();
        for (std::size_t i = 0; i < n; ++i) {
            m.tank_lbs.push_back(static_cast<double>(i) + 0.5);
        }
        const std::vector<std::uint8_t> body = glideslope::net::write(m);
        AircraftDefinition got;
        check(glideslope::net::read(std::span<const std::uint8_t>(body.data(), body.size()), got),
              std::to_string(n) + " tanks written read back");
        check(got.tank_lbs.size() == glideslope::net::most_tanks,
              std::to_string(n) + " tanks written read back as 32, not " +
                  std::to_string(got.tank_lbs.size()));
        check(std::equal(got.tank_lbs.begin(), got.tank_lbs.end(), m.tank_lbs.begin()),
              std::to_string(n) + " tanks written read back as the first 32, in order");
        ++walked;
    }
    check(walked == 2, "33 and 256 were both written");
}

// **Every refusal the document names for `ASK_LESSON` and `LESSON`**, each
// built on purpose past the writer, which cuts what it would send wrong: an
// id empty, of 65 bytes, or with a byte outside `a`-`z`, `0`-`9` and `-`;
// a part of 7; no stages, but refused; a stage flown at or past the count,
// demonstrated or flown by her, or one said while settling, refused or
// ended; a count flown past the stages, handed over or debriefed; lines said
// while settling, demonstrating or flying; none, or two, refused or ended;
// seven debrief lines, the demonstration's or hers; a line of 161 bytes; a
// line with a byte outside printable ASCII. And every edge read: an id of
// 64, every part with what it may carry, six lines of 160.
GLIDESLOPE_TEST(every_refusal_the_document_names_for_a_lesson_is_refused) {
    struct Built {
        std::string id = "light-aircraft-turns";
        std::uint8_t part = 2;
        std::uint8_t stage = 0;
        std::uint8_t stages = 3;
        std::vector<std::string> lines;
    };
    const auto bytes_of = [](const Built& b) {
        std::vector<std::uint8_t> body{static_cast<std::uint8_t>(Message::lesson), 1,
                                       static_cast<std::uint8_t>(b.id.size() & 0xFF),
                                       static_cast<std::uint8_t>(b.id.size() >> 8)};
        body.insert(body.end(), b.id.begin(), b.id.end());
        body.push_back(b.part);
        body.push_back(b.stage);
        body.push_back(b.stages);
        body.push_back(static_cast<std::uint8_t>(b.lines.size()));
        for (const std::string& line : b.lines) {
            body.push_back(static_cast<std::uint8_t>(line.size() & 0xFF));
            body.push_back(static_cast<std::uint8_t>(line.size() >> 8));
            body.insert(body.end(), line.begin(), line.end());
        }
        return body;
    };
    const auto reads = [&](const Built& b) {
        const std::vector<std::uint8_t> body = bytes_of(b);
        glideslope::net::LessonTold got;
        return glideslope::net::read(std::span<const std::uint8_t>(body.data(), body.size()),
                                     got);
    };
    const auto asked_reads = [](const std::string& id) {
        std::vector<std::uint8_t> body{static_cast<std::uint8_t>(Message::ask_lesson), 1,
                                       static_cast<std::uint8_t>(id.size() & 0xFF),
                                       static_cast<std::uint8_t>(id.size() >> 8)};
        body.insert(body.end(), id.begin(), id.end());
        glideslope::net::AskLesson got;
        return glideslope::net::read(std::span<const std::uint8_t>(body.data(), body.size()),
                                     got);
    };
    std::size_t refusals = 0;
    std::size_t edges = 0;
    const auto refused = [&](const Built& b, const std::string& what) {
        check(!reads(b), what + " is refused");
        ++refusals;
    };
    const auto read_back = [&](const Built& b, const std::string& what) {
        check(reads(b), what + " reads");
        ++edges;
    };
    // The ids, in both kinds.
    for (const auto& [id, what] : std::vector<std::pair<std::string, std::string>>{
             {"", "an empty id"},
             {std::string(glideslope::net::most_lesson_id_bytes + 1, 'a'), "an id of 65 bytes"},
             {"Light-aircraft-turns", "an id with a capital"},
             {"light_aircraft_turns", "an id with an underscore"},
             {"light aircraft", "an id with a space"}}) {
        Built b;
        b.id = id;
        refused(b, "a LESSON with " + what);
        check(!asked_reads(id), "an ASK_LESSON with " + what + " is refused");
        ++refusals;
    }
    check(asked_reads(std::string(glideslope::net::most_lesson_id_bytes, 'z')),
          "an ASK_LESSON with an id of 64 bytes reads");
    check(asked_reads("abcdefghijklmnopqrstuvwxyz-0123456789"),
          "an ASK_LESSON with every letter, digit and the hyphen reads");
    edges += 2;
    {
        Built b;
        b.id = std::string(glideslope::net::most_lesson_id_bytes, 'z');
        read_back(b, "a LESSON with an id of 64 bytes");
    }
    // The part.
    {
        Built b;
        b.part = 7;
        refused(b, "a part of 7");
    }
    // The stages.
    for (const std::uint8_t part : {std::uint8_t{1}, std::uint8_t{2}, std::uint8_t{3},
                                    std::uint8_t{4}, std::uint8_t{5}, std::uint8_t{6}}) {
        Built b;
        b.part = part;
        b.stages = 0;
        b.lines = part == 4 ? std::vector<std::string>{"why"} : std::vector<std::string>{};
        refused(b, "no stages, part " + std::to_string(part));
    }
    {
        Built b;
        b.part = 0;
        b.stages = 0;
        b.lines = {"this server has no lesson x"};
        read_back(b, "no stages, refused");
    }
    for (const std::uint8_t part : {std::uint8_t{2}, std::uint8_t{5}}) {
        Built b;
        b.part = part;
        b.stage = 3;
        refused(b, "a stage flown at the count, part " + std::to_string(part));
        b.stage = 2;
        read_back(b, "the last stage flown, part " + std::to_string(part));
    }
    for (const std::uint8_t part : {std::uint8_t{0}, std::uint8_t{1}, std::uint8_t{4}}) {
        Built b;
        b.part = part;
        b.stage = 1;
        b.lines = part == 1 ? std::vector<std::string>{} : std::vector<std::string>{"why"};
        refused(b, "a stage said with part " + std::to_string(part));
        b.stage = 0;
        read_back(b, "part " + std::to_string(part) + " as it is said");
    }
    for (const std::uint8_t part : {std::uint8_t{3}, std::uint8_t{6}}) {
        Built b;
        b.part = part;
        b.stage = 4;
        refused(b, "four stages flown of three, part " + std::to_string(part));
        b.stage = 3;
        read_back(b, "all three flown, part " + std::to_string(part));
    }
    // The lines.
    for (const std::uint8_t part : {std::uint8_t{1}, std::uint8_t{2}, std::uint8_t{5}}) {
        Built b;
        b.part = part;
        b.lines = {"a line"};
        refused(b, "a line said with part " + std::to_string(part));
    }
    for (const std::uint8_t part : {std::uint8_t{0}, std::uint8_t{4}}) {
        Built b;
        b.part = part;
        b.stage = 0;
        refused(b, "no reason with part " + std::to_string(part));
        b.lines = {"one", "two"};
        refused(b, "two reasons with part " + std::to_string(part));
    }
    for (const std::uint8_t part : {std::uint8_t{3}, std::uint8_t{6}}) {
        Built b;
        b.part = part;
        b.stage = 3;
        b.lines.assign(glideslope::net::most_debrief_lines + 1, "fault");
        refused(b, "seven debrief lines, part " + std::to_string(part));
        b.lines.assign(glideslope::net::most_debrief_lines,
                       std::string(glideslope::net::most_reason_bytes, 'x'));
        read_back(b, "six debrief lines of 160 bytes, part " + std::to_string(part));
        b.lines = {std::string(glideslope::net::most_reason_bytes + 1, 'x')};
        refused(b, "a debrief line of 161 bytes, part " + std::to_string(part));
        b.lines = {};
        read_back(b, "a debrief of none, flown to the book, part " + std::to_string(part));
    }
    std::size_t unprintable = 0;
    for (int c = 0; c < 256; ++c) {
        if (c >= 0x20 && c <= 0x7E) {
            continue;
        }
        Built b;
        b.part = 3;
        b.lines = {std::string("flare") + static_cast<char>(c)};
        refused(b, "a debrief line with byte " + std::to_string(c));
        ++unprintable;
    }
    check(unprintable == 161, "every unprintable byte was tried: " + std::to_string(unprintable));
    // **The space built, stated**: ten id cases (five in each kind), the
    // part, six counts of none (every part but refused), a stage at the
    // count twice (demonstrated, hers), three stages said where none is,
    // a count flown past twice, three lines where none is, four reasons
    // wrong, seven lines twice, a line too long twice, and every
    // unprintable byte; and the edges: two ASK_LESSON ids, a LESSON id, no
    // stages refused, the last stage twice, three parts as said, all three
    // flown twice, six of 160 twice and none twice.
    check(refusals == 10 + 1 + 6 + 2 + 3 + 2 + 3 + 4 + 2 + 2 + 161,
          "every refusal was built: " + std::to_string(refusals));
    check(edges == 2 + 1 + 1 + 2 + 3 + 2 + 2 + 2,
          "every edge was read: " + std::to_string(edges));
    // And the writer cuts rather than sending what the reader refuses.
    glideslope::net::LessonTold long_one;
    long_one.lesson = "light-aircraft-turns";
    long_one.part = glideslope::net::LessonPart::handed_over;
    long_one.stages = 3;
    long_one.lines.assign(9, std::string(400, 'y') + '\n');
    const std::vector<std::uint8_t> written = glideslope::net::write(long_one);
    glideslope::net::LessonTold got;
    check(glideslope::net::read(std::span<const std::uint8_t>(written.data(), written.size()),
                                got) &&
              got.lines.size() == glideslope::net::most_debrief_lines &&
              got.lines[0].size() == glideslope::net::most_reason_bytes,
          "a debrief too long is cut to six lines of 160 bytes");
    // **A wreck said last is kept**, after six faults and after seven: the
    // faults are cut, not it; and with fewer it is simply the last.
    for (const std::size_t faults : {std::size_t{2}, std::size_t{5}, std::size_t{6},
                                     std::size_t{7}}) {
        std::vector<std::string> said;
        for (std::size_t i = 0; i < faults; ++i) {
            said.push_back("fault " + std::to_string(i + 1));
        }
        glideslope::net::LessonTold wrecked;
        wrecked.lesson = "airliner-circuit";
        wrecked.part = glideslope::net::LessonPart::debriefed;
        wrecked.stage = 2;
        wrecked.stages = 8;
        wrecked.lines = glideslope::net::debrief_ending_with(said, "She was wrecked");
        const std::vector<std::uint8_t> bytes = glideslope::net::write(wrecked);
        glideslope::net::LessonTold back;
        check(glideslope::net::read(std::span<const std::uint8_t>(bytes.data(), bytes.size()),
                                    back) &&
                  back.lines.size() == std::min(faults + 1, glideslope::net::most_debrief_lines) &&
                  back.lines.back() == "She was wrecked" && back.lines.front() == "fault 1",
              "after " + std::to_string(faults) + " faults the wreck is still said, last");
    }
}

// **Every refusal the document names for `RUNWAY_CONDITIONS`**, each built on
// purpose: a code of 0 or 6; a runway past either pole or past 180 degrees;
// a heading below nought or over 360; a length of nought or over 20,000 m;
// its weather's moment or its wet-until below nought; a wet flag of 2; a
// wet-until with the flag `00`; and 17 runways, for now and for before.
// Sixteen cases, each refused; and every edge - codes 1 and 5, headings 0
// and 360, a length of 20,000 m, 16 runways - read.
GLIDESLOPE_TEST(every_refusal_the_document_names_for_runway_conditions_is_refused) {
    using glideslope::net::RunwayCondition;
    using glideslope::net::RunwayConditions;
    const RunwayCondition fine{55.97, 37.41, 240.0, 3000.0, 2};
    const auto reads = [](const std::vector<std::uint8_t>& body) {
        RunwayConditions got;
        return glideslope::net::read(std::span<const std::uint8_t>(body.data(), body.size()),
                                     got);
    };
    const auto with = [&](RunwayCondition c, bool before) {
        RunwayConditions m;
        m.weather_changed_at_s = 10.0;
        m.wet_until_s = 20.0;
        (before ? m.before : m.now) = {fine, c};
        return glideslope::net::write(m);
    };
    std::size_t refused = 0;
    std::size_t read_back = 0;
    const auto refuse = [&](const std::vector<std::uint8_t>& body, const std::string& what) {
        check(!reads(body), what + " is refused");
        ++refused;
    };
    const auto read = [&](const std::vector<std::uint8_t>& body, const std::string& what) {
        check(reads(body), what + " reads");
        ++read_back;
    };
    RunwayCondition c = fine;
    c.code = 0;
    refuse(with(c, false), "code 0");
    c.code = 6;
    refuse(with(c, true), "code 6");
    c = fine;
    c.latitude_deg = 90.5;
    refuse(with(c, false), "a runway past the pole");
    c.latitude_deg = -90.5;
    refuse(with(c, true), "a runway past the south pole");
    c = fine;
    c.longitude_deg = 180.5;
    refuse(with(c, false), "a runway past 180 degrees");
    c = fine;
    c.heading_deg = -0.5;
    refuse(with(c, false), "a heading below nought");
    c.heading_deg = 360.5;
    refuse(with(c, true), "a heading over 360");
    c = fine;
    c.length_m = 0.0;
    refuse(with(c, false), "a length of nought");
    c.length_m = 20000.5;
    refuse(with(c, true), "a length over 20 km");
    RunwayConditions m;
    m.weather_changed_at_s = -1.0;
    refuse(glideslope::net::write(m), "a moment below nought");
    m.weather_changed_at_s = 1.0;
    m.wet_until_s = -1.0;
    refuse(glideslope::net::write(m), "a wet-until below nought");
    m.wet_until_s = 5.0;
    std::vector<std::uint8_t> body = glideslope::net::write(m);
    body[10] = 2; // the wet flag, after the kind, the slot and the moment
    refuse(body, "a wet flag of 2");
    body[10] = 0; // the flag says none, and the time is 5
    refuse(body, "a wet-until with the flag 00");
    RunwayConditions many;
    many.now.assign(glideslope::net::most_runway_conditions + 1, fine);
    refuse(glideslope::net::write(many), "17 runways now");
    many.before = many.now;
    many.now.clear();
    refuse(glideslope::net::write(many), "17 runways before");
    many.before.clear();
    std::vector<std::uint8_t> trailing = glideslope::net::write(many);
    trailing.push_back(0);
    refuse(trailing, "a byte after the last field");
    RunwayConditions slot;
    slot.station = static_cast<std::uint8_t>(glideslope::net::most_weather_stations);
    refuse(glideslope::net::write(slot), "a slot of 32");
    slot.station = static_cast<std::uint8_t>(glideslope::net::most_weather_stations - 1);
    read(glideslope::net::write(slot), "a slot of 31");

    c = fine;
    c.code = 1;
    c.heading_deg = 0.0;
    read(with(c, false), "code 1, heading 0");
    c.code = 5;
    c.heading_deg = 360.0;
    c.length_m = glideslope::net::most_runway_m;
    read(with(c, true), "code 5, heading 360, 20,000 m");
    many.now.assign(glideslope::net::most_runway_conditions, fine);
    many.before = many.now;
    read(glideslope::net::write(many), "16 runways now and before");
    check(refused == 17 && read_back == 4,
          "seventeen refused and four read: " + std::to_string(refused) + " and " +
              std::to_string(read_back));
}

// **A copilot's route's waypoint may be flown over** (since protocol `22`):
// its kind is `02`, it reads back flown over and no orbit, and a route of
// every kind - flown by, an orbit, flown over - reads back as written. Its
// kind is the byte after its name and four numbers, and nothing follows it
// but the next waypoint: no larger than one flown by.
GLIDESLOPE_TEST(a_copilots_route_waypoint_flown_over_reads_back_flown_over) {
    RouteWaypoint by;
    by.name = "BONDI";
    by.latitude_deg = -33.891;
    by.longitude_deg = 151.277;
    by.altitude_ft = 1500.0;
    by.airspeed_kts = 100.0;
    RouteWaypoint over = by;
    over.name = "OPERA_HOUSE";
    over.fly_over = true;
    RouteWaypoint round = by;
    round.name = "MANLY";
    round.orbit = RouteWaypoint::Orbit{1500.0, 0, true};
    CopilotRoute route;
    route.aircraft = 2;
    route.waypoints = {by, over, round};
    const std::vector<std::uint8_t> body = glideslope::net::write(route);
    CopilotRoute got;
    check(glideslope::net::read(std::span<const std::uint8_t>(body.data(), body.size()), got) &&
              same_route(got, route) && got.waypoints.size() == 3 &&
              !got.waypoints[0].fly_over && got.waypoints[1].fly_over &&
              !got.waypoints[1].orbit && !got.waypoints[2].fly_over && got.waypoints[2].orbit,
          "a route flown by, over and round reads back as it was written");
    // 12 bytes before the waypoints; the first, flown by, and its kind; then
    // the second's name and numbers.
    const std::size_t kind = 12 + (2 + by.name.size() + 4 * 8 + 1) + (2 + over.name.size()) +
                             4 * 8;
    check(body[kind] == 2, "the waypoint flown over is written of kind 02, not " +
                               std::to_string(body[kind]));
    CopilotRoute plain = route;
    plain.waypoints[1].fly_over = false;
    check(glideslope::net::write(plain).size() == body.size(),
          "a waypoint flown over is no larger than one flown by");
}

// **A copilot's route may end in a vertical landing** (since protocol `21`):
// its point's name, latitude, longitude and hover read back as they were
// written, with every waypoint before it; and each of its three numbers that
// is not one - a NaN, or either infinity - makes the route unreadable, as
// every other number in a message does. Nine numbers tried, counted.
GLIDESLOPE_TEST(a_copilots_route_ending_in_a_vertical_landing_reads_back_and_its_numbers_must_be_numbers) {
    CopilotRoute route = a_route();
    route.glide_kts.reset();
    route.landing.reset();
    route.vertical_landing =
        glideslope::net::RouteVerticalLanding{"CENTENNIAL_PARK", -33.898, 151.233, 30.0};
    const std::vector<std::uint8_t> body = glideslope::net::write(route);
    CopilotRoute got;
    check(glideslope::net::read(std::span<const std::uint8_t>(body.data(), body.size()), got) &&
              same_route(got, route) && got.vertical_landing &&
              got.vertical_landing->name == "CENTENNIAL_PARK" &&
              got.vertical_landing->latitude_deg == -33.898 &&
              got.vertical_landing->longitude_deg == 151.233 &&
              got.vertical_landing->hover_s == 30.0 && !got.landing,
          "a route ending in a vertical landing reads back as it was written");
    std::size_t tried = 0;
    for (const double bad : {std::numeric_limits<double>::quiet_NaN(),
                             std::numeric_limits<double>::infinity(),
                             -std::numeric_limits<double>::infinity()}) {
        for (int field = 0; field < 3; ++field) {
            CopilotRoute r = route;
            double& v = field == 0   ? r.vertical_landing->latitude_deg
                        : field == 1 ? r.vertical_landing->longitude_deg
                                     : r.vertical_landing->hover_s;
            v = bad;
            const std::vector<std::uint8_t> b = glideslope::net::write(r);
            CopilotRoute none;
            check(!glideslope::net::read(std::span<const std::uint8_t>(b.data(), b.size()), none),
                  "a vertical landing's number " + std::to_string(field) + " as " +
                      std::to_string(bad) + " is refused");
            ++tried;
        }
    }
    check(tried == 9, "all 9 numbers that are not were tried: " + std::to_string(tried));
    // **At its limits**, as docs/TRANSPORT.md gives it: twelve orbits named
    // in 32 bytes, and a landing or a vertical landing named so - the
    // landing the longer, the vertical landing's flag `00` after it.
    CopilotRoute longest;
    longest.glide_kts = 68.0;
    RouteWaypoint orbit;
    orbit.name = std::string(glideslope::net::most_waypoint_name_bytes, 'W');
    orbit.orbit = RouteWaypoint::Orbit{};
    longest.waypoints.assign(glideslope::net::most_route_waypoints, orbit);
    CopilotRoute landing = longest;
    landing.landing = glideslope::net::RouteLanding{
        std::string(glideslope::net::most_waypoint_name_bytes, 'L'), 0.0, 0.0, 0.0, 0.0, 0.0};
    CopilotRoute vertical = longest;
    vertical.vertical_landing = glideslope::net::RouteVerticalLanding{
        std::string(glideslope::net::most_waypoint_name_bytes, 'V'), 0.0, 0.0, 0.0};
    const std::size_t landing_bytes = glideslope::net::write(landing).size();
    const std::size_t vertical_bytes = glideslope::net::write(vertical).size();
    std::printf("  at its limits: %zu bytes with a landing, %zu with a vertical landing\n",
                landing_bytes, vertical_bytes);
    check(landing_bytes == 1012 && vertical_bytes == 996,
          "at its limits a route is 1,012 bytes with a landing and 996 with a vertical landing, "
          "as the document says: " +
              std::to_string(landing_bytes) + " and " + std::to_string(vertical_bytes));
}
