#include "as_started.hpp"
#include "harness.hpp"

#include "sim/aircraft.hpp"
#include "sim/controller.hpp"
#include "sim/lander.hpp"
#include "sim/learnt.hpp"
#include "sim/plan.hpp"
#include "sim/terrain.hpp"
#include "sim/weather.hpp"
#include "sim/catalogue.hpp"
#include "world/digest.hpp"
#include "world/metar.hpp"
#include "world/runway_ground.hpp"
#include "world/weather.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

using glideslope::sim::ApproachSpeeds;
using glideslope::sim::Controls;
using glideslope::sim::LandingReadings;
using glideslope::sim::LearntLander;
using glideslope::sim::LearntPolicy;
using glideslope::sim::Runway;
using glideslope::test::check;

namespace {

constexpr int steps_per_second = 120;
constexpr double degrees = 180.0 / 3.14159265358979323846;
constexpr double metres_per_nm = 1852.0;
constexpr double feet_per_metre = 3.280839895013123;

// **What "on the runway" is at the stop**: within 15 m of the centreline, the
// edge of a 30 m runway - as narrow as the runways a C172P is flown from -
// and between the threshold and the far end.
constexpr double runway_half_width_m = 15.0;

std::filesystem::path data() {
    return std::filesystem::path(GLIDESLOPE_TEST_DATA_DIR).parent_path();
}

// **Each aircraft's learnt landing is its own file**, data/rl/MODEL-landing.txt
// (sim::learnt_landing). The tests of one name the aircraft they fly.
std::filesystem::path policy_file(const std::string& model = "c172p") {
    return data() / "rl" / (model + "-landing.txt");
}

std::filesystem::path parity_file() {
    return std::filesystem::path(GLIDESLOPE_TEST_SOURCE_DIR) / "data" / "rl" /
           "c172p-landing-parity.txt";
}

// The sha256 of the c172p.xml the simulation flies, and of the one the parity
// fixture's flights were flown on (its `model` line, tools/rl/export.py).
std::string flown_model_sha256() {
    std::ifstream in(data() / "jsbsim" / "aircraft" / "c172p" / "c172p.xml", std::ios::binary);
    check(static_cast<bool>(in), "the c172p.xml the simulation flies is there");
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return glideslope::world::sha256_hex(std::span<const std::uint8_t>(
        reinterpret_cast<const std::uint8_t*>(text.data()), text.size()));
}

std::string fixture_model_sha256() {
    std::ifstream in(parity_file());
    for (std::string line; std::getline(in, line);) {
        if (line.rfind("model ", 0) == 0) {
            return line.substr(6);
        }
    }
    return "none";
}

// As a session finds it (sim::learnt_landing): with her demonstrated
// crosswind from her figures, which her gate admits no more than.
std::shared_ptr<const LearntPolicy> the_policy(const std::string& model = "c172p") {
    auto policy = glideslope::sim::learnt_landing(data(), model);
    check(policy != nullptr, model + " has a learnt landing: " + policy_file(model).string());
    return policy;
}

// The runway sim::Lander's tests land on, and the training flew to
// (tools/rl/landing.py's Runway): sea level, pointing 070.
Runway a_runway() {
    Runway r;
    r.name = "the runway";
    r.threshold_lat_deg = -33.9461;
    r.threshold_lon_deg = 151.1772;
    r.elevation_ft = 0.0;
    r.heading_deg = 70.0;
    r.length_m = 3000.0;
    return r;
}

double metres_per_degree_latitude(double latitude_deg) {
    const double lat = latitude_deg / degrees;
    return 111132.92 - 559.82 * std::cos(2.0 * lat) + 1.175 * std::cos(4.0 * lat) -
           0.0023 * std::cos(6.0 * lat);
}

double metres_per_degree_longitude(double latitude_deg) {
    const double lat = latitude_deg / degrees;
    return 111412.84 * std::cos(lat) - 93.5 * std::cos(3.0 * lat) +
           0.118 * std::cos(5.0 * lat);
}

// **The starts the policy is judged from**, tools/rl/landing.py's
// `verification_starts`: a final-approach gate two miles out; on the
// centreline and 50 m either side of it; on the glidepath and 15 m - about
// fifty feet - above and below it; in calm air and a ten-knot crosswind from
// either side. At the reference speed, pointing down the runway, trimmed.
// **The committed checkpoint was chosen on these starts as well as others**
// (landing.py's `held_out_starts`, and the gate's corners): since
// 2026-10-20 each landing from all of them is held 5 per cent inside its
// limits in choosing one (the policy file's header), so the figures here are
// not an independent sample.
struct Start {
    double across_m;
    double high_m;
    double crosswind_kts; // from the left, positive
};

std::vector<Start> starts() {
    std::vector<Start> out;
    for (const double wind : {0.0, 10.0, -10.0}) {
        for (const double across : {-50.0, 0.0, 50.0}) {
            for (const double high : {-15.0, 0.0, 15.0}) {
                out.push_back({across, high, wind});
            }
        }
    }
    return out;
}

std::string named(const Start& s) {
    char text[96];
    std::snprintf(text, sizeof text, "across %+.0f m, high %+.0f m, crosswind %+.0f kt",
                  s.across_m, s.high_m, s.crosswind_kts);
    return text;
}

// **The tanks `model` was trained with**: her training file's `tanks`
// (tools/rl/aircraft/MODEL.txt, which training reads for its fuel).
std::size_t trained_tanks(const std::string& model) {
    const std::filesystem::path file = std::filesystem::path(GLIDESLOPE_TEST_SOURCE_DIR)
                                           .parent_path() /
                                       "tools" / "rl" / "aircraft" / (model + ".txt");
    std::ifstream in(file);
    check(in.good(), "her training file is read: " + file.string());
    for (std::string line; std::getline(in, line);) {
        std::istringstream words(line.substr(0, line.find('#')));
        std::string key;
        std::size_t n = 0;
        if (words >> key && key == "tanks" && words >> n) {
            return n;
        }
    }
    check(false, file.string() + " names her tanks");
    return 0;
}

// The C172P at `start`, trimmed on the glidepath, in its wind - or in
// `air`, where given, started in it (sim::Aircraft::set_weather).
// `fuel_lbs` in each of her two tanks; below nothing, as the model has them - full.
std::unique_ptr<glideslope::sim::Aircraft> at(
    const LearntPolicy& policy, const Start& start, double fuel_lbs = -1.0,
    double aboard_lbs = 0.0, std::shared_ptr<glideslope::sim::Weather> air = nullptr) {
    const Runway runway = a_runway();
    auto aircraft = std::make_unique<glideslope::sim::Aircraft>(data() / "jsbsim", policy.aircraft);
    aircraft->set_terrain(std::make_shared<glideslope::sim::FunctionTerrain>(
        [](double, double) { return 0.0; }, [](double, double) { return false; }));
    if (air) {
        aircraft->set_weather(std::move(air));
    } else if (start.crosswind_kts != 0.0) {
        // From the left, as tests/unit/test_lander.cpp's crosswind: blowing
        // towards the right of the landing direction.
        glideslope::sim::Conditions conditions;
        const double towards = (runway.heading_deg + 90.0) / degrees;
        const double mps = start.crosswind_kts * 0.514444;
        conditions.wind_north_mps = mps * std::cos(towards);
        conditions.wind_east_mps = mps * std::sin(towards);
        aircraft->set_weather(std::make_shared<glideslope::sim::SteadyWeather>(conditions));
    }
    const double out_m = 2.0 * metres_per_nm;
    const double heading = runway.heading_deg / degrees;
    const double north_m = -out_m * std::cos(heading) - start.across_m * std::sin(heading);
    const double east_m = -out_m * std::sin(heading) + start.across_m * std::cos(heading);
    glideslope::sim::InitialConditions ic;
    ic.latitude_deg = runway.threshold_lat_deg +
                      north_m / metres_per_degree_latitude(runway.threshold_lat_deg);
    ic.longitude_deg = runway.threshold_lon_deg +
                       east_m / metres_per_degree_longitude(runway.threshold_lat_deg);
    ic.altitude_ft = runway.elevation_ft +
                     ((out_m + policy.aim_m) * std::tan(policy.glidepath_deg / degrees) +
                      start.high_m) *
                         feet_per_metre;
    ic.terrain_elevation_ft = runway.elevation_ft;
    ic.heading_deg = runway.heading_deg;
    ic.airspeed_kts = policy.vref_kts;
    ic.engine_running = true;
    ic.flaps = policy.flaps;
    ic.flight_path_deg = -policy.glidepath_deg;
    ic.trim = true;
    const std::size_t tanks = aircraft->tank_capacities_lbs().size();
    if (fuel_lbs >= 0.0) {
        glideslope::sim::Loading loading;
        for (std::size_t t = 0; t < tanks; ++t) {
            loading.tank_lbs[static_cast<int>(t)] = fuel_lbs;
        }
        aircraft->load(loading);
    }
    if (aboard_lbs != 0.0) {
        // More on board than her model carries, in the first seat: a weight
        // her fuel cannot reach when her tanks are full at the top of it.
        glideslope::sim::Loading loading;
        loading.pointmass_lbs[0] =
            aircraft->property("inertia/pointmass-weight-lbs[0]") + aboard_lbs;
        aircraft->load(loading);
    }
    aircraft->initialize(ic);
    if (fuel_lbs >= 0.0) {
        // **She weighs what the load says**: the empty aeroplane, what is on
        // board, and the fuel in every tank - so a load that stopped taking
        // effect fails here, not quietly as a full-tank flight.
        double want = aircraft->property("inertia/empty-weight-lbs") +
                      static_cast<double>(tanks) * fuel_lbs;
        for (int i = 0; aircraft->has_property("inertia/pointmass-weight-lbs[" +
                                               std::to_string(i) + "]");
             ++i) {
            want += aircraft->property("inertia/pointmass-weight-lbs[" + std::to_string(i) + "]");
        }
        const double weight = aircraft->property("inertia/weight-lbs");
        // As many tanks as she was trained with (tools/rl/aircraft/MODEL.txt).
        const std::size_t has = trained_tanks(policy.aircraft);
        check(tanks == has && std::abs(weight - want) < 0.01,
              "with " + std::to_string(fuel_lbs) + " lb in each of " + std::to_string(tanks) +
                  " tanks she weighs " + std::to_string(weight) + " lb, not " +
                  std::to_string(want));
    }
    return aircraft;
}

ApproachSpeeds speeds(const std::string& model = "c172p") {
    return glideslope::sim::approach_speeds(data(), model);
}

struct Landing {
    bool touched = false;
    double sink_fpm = 0.0;
    double across_m = 0.0;
    double along_m = 0.0;
    double highest_after_touch_ft = 0.0;
    double worst_roll_after_touch_deg = 0.0;
    double least_pitch_after_touch_deg = 0.0;
    bool stopped = false;
    double stopped_across_m = 0.0;
    double stopped_along_m = 0.0;
    long decisions = 0;
    // Her nose and her throttle in the step her wheels first touched.
    double touch_pitch_deg = 0.0;
    double touch_throttle = 0.0;
};

// What a flight did after the touch, step by step.
struct AfterTouch {
    long touch_tick = -1;
    double touch_agl_ft = 0.0;
    void see(const glideslope::sim::Aircraft& aircraft, long tick, Landing& out) {
        if (touch_tick < 0) {
            touch_tick = tick;
            touch_agl_ft = aircraft.property("position/h-agl-ft");
        }
        // The first five seconds after the touch, as training judged them
        // and sim::Lander's landings are held.
        if (tick - touch_tick > 5L * steps_per_second) {
            return;
        }
        const auto s = aircraft.state();
        out.highest_after_touch_ft = std::max(
            out.highest_after_touch_ft, aircraft.property("position/h-agl-ft") - touch_agl_ft);
        out.worst_roll_after_touch_deg =
            std::max(out.worst_roll_after_touch_deg, std::abs(s.roll_deg));
        out.least_pitch_after_touch_deg = std::min(out.least_pitch_after_touch_deg, s.pitch_deg);
    }
};

void print(const std::string& name, const Landing& l) {
    std::printf("  %s: %.0f ft/min, %+.2f m across, %.0f m along; after the touch rose "
                "%.1f ft, banked %.1f, nose down to %.1f; %s %.0f m along, %+.2f m across; "
                "%ld decisions; touched nose up %.2f, throttle %.3f\n",
                name.c_str(), l.sink_fpm, l.across_m, l.along_m, l.highest_after_touch_ft,
                l.worst_roll_after_touch_deg, l.least_pitch_after_touch_deg,
                l.stopped ? "stopped" : "not stopped by", l.stopped_along_m, l.stopped_across_m,
                l.decisions, l.touch_pitch_deg, l.touch_throttle);
    std::fflush(stdout);
}

// **Flown from `start` by the learnt lander**: to five seconds after the
// wheels first touch or, `to_stop`, on through the rollout to the stop. Five minutes to the touch at most, the
// longest a training flight was let run, and two more to the stop. Its
// approach flown by the approach autopilot, as in a session, or with
// `LearntLander::Approach::policy` by the policy, as in training.
Landing land(const std::shared_ptr<const LearntPolicy>& policy, const Start& start,
             bool to_stop, double fuel_lbs = -1.0,
             LearntLander::Approach approach = LearntLander::Approach::autopilot) {
    auto aircraft = at(*policy, start, fuel_lbs);
    LearntLander lander(*aircraft, a_runway(), policy, speeds(policy->aircraft), approach);
    Landing out;
    AfterTouch after;
    for (long tick = 0; tick < 420L * steps_per_second; ++tick) {
        const glideslope::sim::Controls flown = lander.fly();
        aircraft->set_controls(flown);
        aircraft->step();
        if (lander.touched()) {
            if (after.touch_tick < 0) {
                out.touch_pitch_deg = aircraft->state().pitch_deg;
                out.touch_throttle = flown.throttle;
            }
            after.see(*aircraft, tick, out);
            if (!to_stop && tick - after.touch_tick >= 5L * steps_per_second) {
                break;
            }
        } else if (tick >= 300L * steps_per_second) {
            break;
        }
        if (lander.stage() == LearntLander::Stage::stopped) {
            out.stopped = true;
            out.stopped_along_m = -lander.rollout().along_m();
            out.stopped_across_m = lander.rollout().across_m();
            break;
        }
    }
    out.touched = lander.touched();
    out.sink_fpm = lander.touchdown_sink_fpm();
    out.across_m = lander.touchdown_across_m();
    out.along_m = lander.touchdown_along_m();
    out.decisions = lander.decisions();
    print(named(start), out);
    return out;
}

std::vector<double> numbers(const std::string& line) {
    std::istringstream in(line);
    std::string word;
    in >> word;
    std::vector<double> out;
    double v = 0.0;
    while (in >> v) {
        out.push_back(v);
    }
    return out;
}

// Every way a landing falls short of the item's verification: touched on
// the runway, within 5 m of the centreline,
// sinking under 300 ft/min, down and upright for the five seconds after, as
// sim::Lander's are held.
std::vector<std::string> short_of_the_limits(const Landing& l) {
    std::vector<std::string> wrong;
    if (!l.touched) {
        wrong.push_back("never touched down");
        return wrong;
    }
    if (!(l.sink_fpm < 300.0)) {
        wrong.push_back("sank " + std::to_string(l.sink_fpm) + " ft/min, not under 300");
    }
    if (!(std::abs(l.across_m) <= 5.0)) {
        wrong.push_back(std::to_string(l.across_m) + " m from the centreline, not within 5");
    }
    if (!(l.along_m >= 0.0 && l.along_m <= a_runway().length_m)) {
        wrong.push_back("touched " + std::to_string(l.along_m) + " m along the runway");
    }
    if (!(l.highest_after_touch_ft < 3.0)) {
        wrong.push_back("went " + std::to_string(l.highest_after_touch_ft) +
                        " ft back into the air");
    }
    if (!(l.worst_roll_after_touch_deg < 15.0)) {
        wrong.push_back("banked " + std::to_string(l.worst_roll_after_touch_deg) +
                        " degrees on the ground");
    }
    if (!(l.least_pitch_after_touch_deg > -10.0)) {
        wrong.push_back("put the nose " + std::to_string(l.least_pitch_after_touch_deg) +
                        " degrees down");
    }
    return wrong;
}

// And whether it stopped on the runway.
std::vector<std::string> not_stopped_on_the_runway(const Landing& l) {
    std::vector<std::string> wrong;
    if (!l.stopped) {
        wrong.push_back("did not stop");
    } else if (!(l.stopped_along_m >= 0.0 && l.stopped_along_m <= a_runway().length_m &&
                 std::abs(l.stopped_across_m) <= runway_half_width_m)) {
        wrong.push_back("stopped " + std::to_string(l.stopped_along_m) + " m along and " +
                        std::to_string(l.stopped_across_m) + " m across, off the runway");
    }
    return wrong;
}

void none_wrong(const std::vector<std::string>& failures, std::size_t flown,
                const std::string& what) {
    std::string listed;
    for (const std::string& f : failures) {
        listed += "\n    " + f;
    }
    check(failures.empty(), std::to_string(failures.size()) + " of " + std::to_string(flown) +
                                " " + what + ":" + listed);
}

} // namespace

// **What the policy sees and does in the simulation is what it saw and did
// in training.** tools/rl/export.py flew the committed policy in JSBSim's
// Python bindings and recorded, decision by decision, the JSBSim readings,
// the last action and the remembered drift, the observation the training
// made of them and the action the policy file gave - in the approach, the
// flare and on the ground. Here the simulation's own functions make the
// observation from the same readings and take the action from the same file:
// they must agree to a billionth.
GLIDESLOPE_TEST(the_learnt_landing_sees_and_acts_in_the_simulation_as_it_did_in_training) {
    const LearntPolicy policy = LearntPolicy::read(policy_file());
    std::ifstream in(parity_file());
    check(static_cast<bool>(in), "the parity fixture " + parity_file().string() + " is there");
    Runway runway;
    std::size_t said = 0;
    std::size_t walked = 0;
    std::size_t on_the_ground = 0;
    std::size_t drifting = 0;
    double worst_obs = 0.0;
    double worst_action = 0.0;
    constexpr std::size_t n = LearntPolicy::actions;
    constexpr std::size_t m = LandingReadings::count;
    constexpr std::size_t o = LearntPolicy::observations;
    for (std::string line; std::getline(in, line);) {
        if (line.rfind("runway ", 0) == 0) {
            const std::vector<double> v = numbers(line);
            check(v.size() == 5, "the runway line has five numbers");
            runway.threshold_lat_deg = v[0];
            runway.threshold_lon_deg = v[1];
            runway.elevation_ft = v[2];
            runway.heading_deg = v[3];
            runway.length_m = v[4];
        } else if (line.rfind("cases ", 0) == 0) {
            said = static_cast<std::size_t>(numbers(line).at(0));
        } else if (line.rfind("case ", 0) == 0) {
            const std::vector<double> v = numbers(line);
            check(v.size() == n + 1 + m + o + n,
                  "a case has " + std::to_string(n + 1 + m + o + n) + " numbers, not " +
                      std::to_string(v.size()));
            std::array<double, n> previous{};
            std::copy_n(v.begin(), n, previous.begin());
            const double integral = v[n];
            LandingReadings r;
            std::copy_n(v.begin() + n + 1, m, r.values.begin());
            const std::vector<double> obs =
                glideslope::sim::landing_observation(r, runway, policy, previous, integral);
            check(obs.size() == o, "the observation has " + std::to_string(o) + " numbers");
            for (std::size_t k = 0; k < o; ++k) {
                const double want = v[n + 1 + m + k];
                worst_obs = std::max(worst_obs, std::abs(obs[k] - want));
                check(std::abs(obs[k] - want) <= 1e-9,
                      "case " + std::to_string(walked) + ": observation " + std::to_string(k) +
                          " is " + std::to_string(obs[k]) + " here and " +
                          std::to_string(want) + " in training");
            }
            const auto action = policy.act(obs);
            for (std::size_t k = 0; k < n; ++k) {
                const double want = v[n + 1 + m + o + k];
                worst_action = std::max(worst_action, std::abs(action[k] - want));
                check(std::abs(action[k] - want) <= 1e-9,
                      "case " + std::to_string(walked) + ": action " + std::to_string(k) +
                          " is " + std::to_string(action[k]) + " here and " +
                          std::to_string(want) + " in training");
            }
            on_the_ground += r.values[15] > 0.5 ? 1U : 0U;
            drifting += std::abs(integral) > 1.0 ? 1U : 0U;
            ++walked;
        }
    }
    std::printf("%zu cases, %zu on the ground, %zu remembering drift; worst difference %.3g "
                "in an observation, %.3g in an action\n",
                walked, on_the_ground, drifting, worst_obs, worst_action);
    check(said > 0 && walked == said,
          "every case the fixture says it has was compared: " + std::to_string(walked) +
              " of " + std::to_string(said));
    check(on_the_ground > 0, "some cases are on the ground, where the wheels are part of it");
    check(drifting > 0, "some cases remember a drift, which is part of it");

    // The memory of the drift: a decision's time, a tenth of a second, of
    // the distance across added, and what was there decayed by the ten-second
    // memory - tools/rl/landing.py's `remember`.
    const double once = glideslope::sim::remember_drift(0.0, 10.0, policy);
    const double twice = glideslope::sim::remember_drift(once, 10.0, policy);
    check(std::abs(once - 1.0) < 1e-12 && std::abs(twice - (std::exp(-0.01) + 1.0)) < 1e-12,
          "the drift remembered is 10 m for a tenth of a second, decaying over ten");

    // The controls an action gives, one at a time.
    const auto c = glideslope::sim::landing_controls({0.25, -0.5, 0.75, -1.0}, policy);
    check(c.elevator == 0.25 && c.aileron == -0.5 && c.rudder == 0.75 && c.throttle == 0.0,
          "an action is the elevator, the ailerons, the rudder and the throttle, in order");
    check(glideslope::sim::landing_controls({0, 0, 0, 1.0}, policy).throttle == 1.0,
          "the throttle runs from -1 closed to 1 open");
    check(c.flaps == policy.flaps && c.pitch_trim == 0.0 && c.left_brake == 0.0 &&
              c.right_brake == 0.0,
          "the flaps are the landing flap, and there is no trim and no brake");
}

// **The wind the policy sees is the wind that blows**, as its instruments
// would estimate it - ground velocity less the true airspeed along the
// heading and sideslip - and not JSBSim's own wind, which it never reads.
// Flown in each steady wind from the gate for ten seconds by the policy -
// hands off, the propeller's torque banked her twenty degrees, and a turn is
// not what the estimate is for - in ten knots across from either side, five
// down the runway either way, and calm. The estimate leaves out the flight
// path's slope, three degrees, and the bank's share of the sideslip, which
// on the approach are well under the tolerance of 0.3 m/s.
GLIDESLOPE_TEST(the_wind_the_learnt_landing_estimates_is_the_steady_wind_blowing) {
    const auto flown_by = the_policy();
    const LearntPolicy& policy = *flown_by;
    const Runway runway = a_runway();
    struct Wind {
        double across_kts; // blowing towards the right of the landing direction
        double along_kts;  // blowing down the runway: a tailwind
    };
    const std::vector<Wind> winds{{0.0, 0.0}, {10.0, 0.0}, {-10.0, 0.0}, {0.0, 5.0}, {0.0, -5.0}};
    std::size_t flown = 0;
    for (const Wind& wind : winds) {
        const double h = runway.heading_deg / degrees;
        const double right = h + 90.0 / degrees;
        const double across = wind.across_kts * 0.514444;
        const double along = wind.along_kts * 0.514444;
        glideslope::sim::Conditions conditions;
        conditions.wind_north_mps = across * std::cos(right) + along * std::cos(h);
        conditions.wind_east_mps = across * std::sin(right) + along * std::sin(h);
        auto aircraft = at(policy, Start{0.0, 0.0, 0.0}, -1.0, 0.0,
                           std::make_shared<glideslope::sim::SteadyWeather>(conditions));
        LearntLander lander(*aircraft, runway, flown_by, speeds(),
                            LearntLander::Approach::policy);
        for (int tick = 0; tick < 10 * steps_per_second; ++tick) {
            aircraft->set_controls(lander.fly());
            aircraft->step();
        }
        const std::vector<double> obs = glideslope::sim::landing_observation(
            LandingReadings::of(*aircraft), runway, policy, {}, 0.0);
        const double seen_across = obs.at(22) * 5.0;
        const double seen_along = obs.at(23) * 5.0;
        std::printf("  blowing %+.2f m/s across and %+.2f along; estimated %+.3f and %+.3f\n",
                    across, along, seen_across, seen_along);
        check(std::abs(seen_across - across) < 0.3 && std::abs(seen_along - along) < 0.3,
              "the wind across and along is estimated within 0.3 m/s: " +
                  std::to_string(seen_across) + " for " + std::to_string(across) + ", " +
                  std::to_string(seen_along) + " for " + std::to_string(along));
        ++flown;
    }
    check(flown == 5, "all five winds were flown: " + std::to_string(flown));
}

// **The simulation flies the committed policy to the landing training flew
// it to, from every start** - not just one decision at a time, as the test
// above holds it: tools/rl/export.py flew the same 27 starts in JSBSim's
// Python bindings and recorded where each touched. The two JSBSims are the
// same version on the same model, but not the same ground or atmosphere code
// around it - this simulation's terrain callback and weather, JSBSim's own
// there - so they agree closely, not exactly: within 10 ft/min, 0.5 m across
// and 5 m along. **"In training" means the bindings on the same model, not
// the model the policy was trained on**: the fixture records the sha256 of
// the c172p.xml it was flown on, and this fails by name when the model flown
// here is another - fly it again with `tools/rl/export.py --parity-only`.
// The C172P has changed since the policy was trained (its header names when);
// the limits tests below hold the policy on her as she is.
GLIDESLOPE_TEST(the_learnt_policy_touches_down_in_the_simulation_where_it_did_in_training) {
    const std::string model_here = flown_model_sha256();
    const std::string model_flown = fixture_model_sha256();
    check(model_here == model_flown,
          "the parity fixture was flown on the c172p.xml " + model_flown +
              ", and the simulation flies " + model_here +
              ": fly it again with tools/rl/export.py --parity-only");
    const auto policy = the_policy();
    const std::vector<Start> all = starts();
    std::vector<std::vector<double>> trained;
    std::size_t said = 0;
    {
        std::ifstream in(parity_file());
        for (std::string line; std::getline(in, line);) {
            if (line.rfind("flights ", 0) == 0) {
                said = static_cast<std::size_t>(numbers(line).at(0));
            } else if (line.rfind("flight ", 0) == 0) {
                std::vector<double> v = numbers(line);
                check(v.size() == 8, "a flight has its index and seven figures");
                check(static_cast<std::size_t>(v[0]) == trained.size(),
                      "the flights are in the starts' order");
                trained.emplace_back(v.begin() + 1, v.end());
            }
        }
    }
    check(said == all.size() && trained.size() == all.size(),
          "training flew every start this does: " + std::to_string(trained.size()) + " of " +
              std::to_string(all.size()));
    std::size_t flown = 0;
    double most_sink_apart = 0.0;
    double most_across_apart = 0.0;
    double most_along_apart = 0.0;
    std::vector<std::string> failures;
    for (std::size_t i = 0; i < all.size(); ++i) {
        const Landing l = land(policy, all[i], false, -1.0, LearntLander::Approach::policy);
        const std::vector<double>& t = trained[i];
        ++flown;
        std::vector<std::string> wrong;
        if (!l.touched || t[0] < 0.5) {
            wrong.push_back(l.touched ? "never touched in training" : "never touched down");
        } else {
            most_sink_apart = std::max(most_sink_apart, std::abs(l.sink_fpm - t[1]));
            most_across_apart = std::max(most_across_apart, std::abs(l.across_m - t[2]));
            most_along_apart = std::max(most_along_apart, std::abs(l.along_m - t[3]));
            if (!(std::abs(l.sink_fpm - t[1]) <= 10.0)) {
                wrong.push_back("sank " + std::to_string(l.sink_fpm) + " ft/min, and " +
                                std::to_string(t[1]) + " in training");
            }
            if (!(std::abs(l.across_m - t[2]) <= 0.5)) {
                wrong.push_back("touched " + std::to_string(l.across_m) + " m across, and " +
                                std::to_string(t[2]) + " in training");
            }
            if (!(std::abs(l.along_m - t[3]) <= 5.0)) {
                wrong.push_back("touched " + std::to_string(l.along_m) + " m along, and " +
                                std::to_string(t[3]) + " in training");
            }
        }
        if (!wrong.empty()) {
            std::string text = "from " + named(all[i]) + ":";
            for (const std::string& w : wrong) {
                text += " " + w + ";";
            }
            failures.push_back(text);
        }
    }
    std::printf("%zu starts flown; apart from training by at most %.2f ft/min, %.3f m across, "
                "%.2f m along\n",
                flown, most_sink_apart, most_across_apart, most_along_apart);
    check(flown == all.size() && flown == 27,
          "every one of the 27 starts was flown: " + std::to_string(flown));
    none_wrong(failures, flown, "landings were not where training's were");
}

// **The item's verification**: from each of the 27 starts the committed
// policy - flying the whole approach itself, as that item verified it
// (`LearntLander::Approach::policy`; in a session the approach autopilot
// flies it to 35 ft since 2026-11-04) - lands the C172P within the autopilot's limits - on the runway,
// within 5 m of the centreline, sinking under 300 ft/min, down and upright
// after - in calm air and a ten-knot crosswind from either side, and the
// rollout it hands over to stops her on the runway. Flown in the
// simulation, by the simulation's code, with full tanks: no Python.
GLIDESLOPE_TEST(the_learnt_policy_lands_the_c172p_within_5_m_of_the_centreline_under_300_ft_a_minute_in_calm_air_and_a_ten_knot_crosswind) {
    const auto policy = the_policy();
    check(policy->aircraft == "c172p", "the policy is the C172P's");
    const std::vector<Start> all = starts();
    std::size_t flown = 0;
    std::size_t calm = 0;
    std::size_t from_left = 0;
    std::size_t from_right = 0;
    std::size_t within_5_m = 0;
    double worst_sink = 0.0;
    double worst_across = 0.0;
    std::vector<std::string> failures;
    for (const Start& s : all) {
        const Landing l = land(policy, s, true, -1.0, LearntLander::Approach::policy);
        ++flown;
        calm += s.crosswind_kts == 0.0 ? 1U : 0U;
        from_left += s.crosswind_kts == 10.0 ? 1U : 0U;
        from_right += s.crosswind_kts == -10.0 ? 1U : 0U;
        worst_sink = std::max(worst_sink, l.sink_fpm);
        worst_across = std::max(worst_across, std::abs(l.across_m));
        within_5_m += std::abs(l.across_m) <= 5.0 ? 1U : 0U;
        std::vector<std::string> wrong = short_of_the_limits(l);
        for (const std::string& w : not_stopped_on_the_runway(l)) {
            wrong.push_back(w);
        }
        if (!wrong.empty()) {
            std::string text = "from " + named(s) + ":";
            for (const std::string& w : wrong) {
                text += " " + w + ";";
            }
            failures.push_back(text);
        }
    }
    std::printf("%zu of %zu within the limits and stopped on the runway; worst sink %.0f "
                "ft/min; within 5 m of the centreline at %zu, worst %.2f m\n",
                flown - failures.size(), flown, worst_sink, within_5_m, worst_across);
    check(all.size() == 27 && flown == all.size(),
          "the starts are 3 offsets across, 3 heights and 3 winds, and all 27 were flown: " +
              std::to_string(flown));
    check(calm == 9 && from_left == 9 && from_right == 9,
          "nine starts each in calm air and ten knots from either side");
    none_wrong(failures, flown, "landings fell short of the limits");
}

// **And with any fuel on board**: a session's aircraft arrive with whatever
// they have left, and the policy was trained on 25 to 100 lb a tank. Every
// one of the 27 starts again at 25, 50 and 75 lb a tank - full is the test
// above - within the same limits and stopped on the runway, the policy
// flying the whole approach as above. One test a load,
// so that each fits well inside ctest's time on the slowest build.
namespace {

// **How a three-point aeroplane's learnt landing touches** (her figures'
// `lands="three_point"`: the J-3 Cub), held to what it was measured to do
// on 2026-11-05, not to her three-point attitude. She stands at 12.10
// degrees (atan(43.31 / 201.97), her model's wheels), and the AI's lander
// touches her within 0.43 of it (tests/unit/test_lander.cpp's
// `cub_three_point_margin_deg`); her learnt
// landing does not: over the 135 landings of her five start tests she
// touched with her nose 8.70 to 13.90 degrees up and her throttle 0.281 to
// 0.551 open - a power-on touch, her mains first on some starts and her
// tail wheel first on others. Pinned at what was measured, half a degree
// and 0.05 of throttle wider, so that a policy touching flatter, steeper or
// with more power than this one fails here.
constexpr double three_point_learnt_least_pitch_deg = 8.2;
constexpr double three_point_learnt_most_pitch_deg = 14.4;
constexpr double three_point_learnt_most_throttle = 0.6;

std::vector<std::string> not_touched_as_measured(const Landing& l, const std::string& model) {
    std::vector<std::string> wrong;
    if (!l.touched || !speeds(model).three_point) {
        return wrong;
    }
    if (!(l.touch_pitch_deg >= three_point_learnt_least_pitch_deg &&
          l.touch_pitch_deg <= three_point_learnt_most_pitch_deg)) {
        wrong.push_back("touched with her nose " + std::to_string(l.touch_pitch_deg) +
                        " degrees up, outside the measured 8.2 to 14.4");
    }
    if (!(l.touch_throttle <= three_point_learnt_most_throttle)) {
        wrong.push_back("touched with her throttle " + std::to_string(l.touch_throttle) +
                        " open, more than the measured 0.6");
    }
    return wrong;
}

void lands_every_start_with(double lbs, const std::string& model = "c172p",
                            LearntLander::Approach approach = LearntLander::Approach::policy) {
    const auto policy = the_policy(model);
    const std::vector<Start> all = starts();
    std::size_t flown = 0;
    double worst_sink = 0.0;
    double worst_across = 0.0;
    std::vector<std::string> failures;
    for (const Start& s : all) {
        std::printf("  with %.0f lb a tank:\n", lbs);
        const Landing l = land(policy, s, true, lbs, approach);
        ++flown;
        worst_sink = std::max(worst_sink, l.sink_fpm);
        worst_across = std::max(worst_across, std::abs(l.across_m));
        std::vector<std::string> wrong = short_of_the_limits(l);
        for (const std::string& w : not_touched_as_measured(l, model)) {
            wrong.push_back(w);
        }
        for (const std::string& w : not_stopped_on_the_runway(l)) {
            wrong.push_back(w);
        }
        if (!wrong.empty()) {
            std::string text = "from " + named(s) + ":";
            for (const std::string& w : wrong) {
                text += " " + w + ";";
            }
            failures.push_back(text);
        }
    }
    std::printf("with %.0f lb a tank, %zu of %zu within the limits; worst sink %.0f ft/min, "
                "worst %.2f m across\n",
                lbs, flown - failures.size(), flown, worst_sink, worst_across);
    check(flown == all.size() && flown == 27,
          "every start was flown: " + std::to_string(flown) + " of 27");
    none_wrong(failures, flown, "landings fell short of the limits");
}

} // namespace

GLIDESLOPE_TEST(the_learnt_policy_lands_the_c172p_within_the_limits_from_every_start_with_a_quarter_of_its_fuel) {
    lands_every_start_with(25.0);
}

GLIDESLOPE_TEST(the_learnt_policy_lands_the_c172p_within_the_limits_from_every_start_with_half_its_fuel) {
    lands_every_start_with(50.0);
}

GLIDESLOPE_TEST(the_learnt_policy_lands_the_c172p_within_the_limits_from_every_start_with_three_quarters_of_its_fuel) {
    lands_every_start_with(75.0);
}

// **The Cessna 182S's own learnt landing** (2026-11-04), trained on from the
// C172P's (tools/rl/aircraft/c182.txt; its file's header says how): the
// item's verification for her - from each of the same 27 starts, calm air
// and ten knots across from either side, within the autopilot's limits and
// stopped on the runway - at her own reference speed, with her own fuel.
// With her tanks as she starts (200 lb each), the policy flying the whole
// approach, as trained; and the approach flown by the approach autopilot
// to 35 ft, as in a session (LearntLander's default).
namespace {

// `model`'s policy from each of the 27 starts, at `lbs` a tank (her tanks as
// she starts, at -1), the approach flown as `approach` says.
void lands_her_from_every_start(const std::string& model, double lbs,
                                LearntLander::Approach approach) {
    const auto policy = the_policy(model);
    check(policy->aircraft == model, "the policy is the " + model + "'s");
    const ApproachSpeeds published = speeds(model);
    check(std::abs(policy->vref_kts - published.vref_kts) < 1e-9 &&
              std::abs(policy->flaps - published.flap) < 1e-9,
          "she is flown at her own reference speed and landing flap: " +
              std::to_string(policy->vref_kts) + " kt");
    const std::vector<Start> all = starts();
    std::size_t calm = 0;
    std::size_t from_left = 0;
    std::size_t from_right = 0;
    for (const Start& s : all) {
        calm += s.crosswind_kts == 0.0 ? 1U : 0U;
        from_left += s.crosswind_kts == 10.0 ? 1U : 0U;
        from_right += s.crosswind_kts == -10.0 ? 1U : 0U;
    }
    check(calm == 9 && from_left == 9 && from_right == 9,
          "nine starts each in calm air and ten knots from either side");
    lands_every_start_with(lbs, model, approach);
}

} // namespace

GLIDESLOPE_TEST(the_learnt_policy_lands_the_c182_within_5_m_of_the_centreline_under_300_ft_a_minute_in_calm_air_and_a_ten_knot_crosswind) {
    lands_her_from_every_start("c182", -1.0, LearntLander::Approach::policy);
}

GLIDESLOPE_TEST(the_learnt_landing_lands_the_c182_within_its_limits_from_every_start_with_its_approach_flown_by_the_approach_autopilot) {
    lands_her_from_every_start("c182", -1.0, LearntLander::Approach::autopilot);
}

GLIDESLOPE_TEST(the_learnt_policy_lands_the_c182_within_the_limits_from_every_start_with_a_quarter_of_her_fuel) {
    lands_her_from_every_start("c182", 50.0, LearntLander::Approach::policy);
}

GLIDESLOPE_TEST(the_learnt_policy_lands_the_c182_within_the_limits_from_every_start_with_half_her_fuel) {
    lands_her_from_every_start("c182", 100.0, LearntLander::Approach::policy);
}

GLIDESLOPE_TEST(the_learnt_policy_lands_the_c182_within_the_limits_from_every_start_with_three_quarters_of_her_fuel) {
    lands_her_from_every_start("c182", 150.0, LearntLander::Approach::policy);
}

// **The Piper PA-28-180's own learnt landing** (2026-11-05), trained on from
// the C182's (tools/rl/aircraft/pa28.txt; its file's header says how): the
// same verification - the 27 starts, calm air and ten knots across from
// either side, within the autopilot's limits and stopped on the runway - at
// her own reference speed, with her own fuel. With her tanks as she starts
// (150 lb each, full), the policy flying the whole approach, as trained; and
// the approach flown by the approach autopilot to 35 ft, as in a session.
GLIDESLOPE_TEST(the_learnt_policy_lands_the_pa28_within_5_m_of_the_centreline_under_300_ft_a_minute_in_calm_air_and_a_ten_knot_crosswind) {
    lands_her_from_every_start("pa28", -1.0, LearntLander::Approach::policy);
}

GLIDESLOPE_TEST(the_learnt_landing_lands_the_pa28_within_its_limits_from_every_start_with_its_approach_flown_by_the_approach_autopilot) {
    lands_her_from_every_start("pa28", -1.0, LearntLander::Approach::autopilot);
}

GLIDESLOPE_TEST(the_learnt_policy_lands_the_pa28_within_the_limits_from_every_start_with_a_quarter_of_her_fuel) {
    lands_her_from_every_start("pa28", 37.5, LearntLander::Approach::policy);
}

GLIDESLOPE_TEST(the_learnt_policy_lands_the_pa28_within_the_limits_from_every_start_with_half_her_fuel) {
    lands_her_from_every_start("pa28", 75.0, LearntLander::Approach::policy);
}

GLIDESLOPE_TEST(the_learnt_policy_lands_the_pa28_within_the_limits_from_every_start_with_three_quarters_of_her_fuel) {
    lands_her_from_every_start("pa28", 112.5, LearntLander::Approach::policy);
}

// **The Piper J-3 Cub's own learnt landing** (2026-11-05), trained on from
// the PA-28's (tools/rl/aircraft/j3cub.txt; its file's header says how): the
// same verification - the 27 starts, calm air and ten knots across from
// either side, within the autopilot's limits and stopped on the runway - at
// her own reference speed, with her own fuel. Her one tank holds 72 lb, full
// as she starts; a quarter, half and three quarters of it are 18, 36 and 54.
GLIDESLOPE_TEST(the_learnt_policy_lands_the_j3cub_within_5_m_of_the_centreline_under_300_ft_a_minute_in_calm_air_and_a_ten_knot_crosswind) {
    lands_her_from_every_start("j3cub", -1.0, LearntLander::Approach::policy);
}

GLIDESLOPE_TEST(the_learnt_landing_lands_the_j3cub_within_its_limits_from_every_start_with_its_approach_flown_by_the_approach_autopilot) {
    lands_her_from_every_start("j3cub", -1.0, LearntLander::Approach::autopilot);
}

GLIDESLOPE_TEST(the_learnt_policy_lands_the_j3cub_within_the_limits_from_every_start_with_a_quarter_of_her_fuel) {
    lands_her_from_every_start("j3cub", 18.0, LearntLander::Approach::policy);
}

GLIDESLOPE_TEST(the_learnt_policy_lands_the_j3cub_within_the_limits_from_every_start_with_half_her_fuel) {
    lands_her_from_every_start("j3cub", 36.0, LearntLander::Approach::policy);
}

GLIDESLOPE_TEST(the_learnt_policy_lands_the_j3cub_within_the_limits_from_every_start_with_three_quarters_of_her_fuel) {
    lands_her_from_every_start("j3cub", 54.0, LearntLander::Approach::policy);
}

// **Every learnt landing flies its aircraft's own approach**: the reference
// speed and landing flap its policy was trained at are the ones
// sim::approach_speeds finds in her published figures, unscaled for weight
// (tools/rl/aircraft/MODEL.txt carries them to training). Every policy file
// in the data, counted.
GLIDESLOPE_TEST(every_learnt_landing_is_trained_at_its_aircrafts_published_reference_speed_and_landing_flap) {
    std::size_t files = 0;
    for (const auto& file : std::filesystem::directory_iterator(data() / "rl")) {
        const std::string name = file.path().filename().string();
        const std::string suffix = "-landing.txt";
        if (name.size() <= suffix.size() ||
            name.compare(name.size() - suffix.size(), suffix.size(), suffix) != 0) {
            continue;
        }
        ++files;
        const std::string model = name.substr(0, name.size() - suffix.size());
        const auto policy = the_policy(model);
        const ApproachSpeeds published = speeds(model);
        std::printf("  %s: trained at %.2f kt and %.2f flap; published %.2f kt and %.2f\n",
                    model.c_str(), policy->vref_kts, policy->flaps, published.vref_kts,
                    published.flap);
        check(std::abs(policy->vref_kts - published.vref_kts) < 1e-9,
              model + "'s policy flies her published reference speed");
        check(std::abs(policy->flaps - published.flap) < 1e-9,
              model + "'s policy flies her published landing flap");
    }
    check(files == 4,
          "the C172P's, the C182's, the PA-28's and the J-3 Cub's learnt landings, and no "
          "other: " +
                          std::to_string(files));
}

// **An aeroplane is handed to the learnt landing as it is to the AI pilot**:
// flown by its pilot at the approach gate, handed over, and landed on the
// runway and stopped on it - with no control moved at the switch by more
// than a hand moves it in a step, full travel in a second. The pilot's
// controls are set away from anything the policy flies with, so there is a
// gap to close. In a ten-knot crosswind, 20 m right of the centreline and
// 5 m high: landed within the verification's limits, and stopped.
GLIDESLOPE_TEST(an_aeroplane_handed_to_the_learnt_landing_at_the_gate_lands_within_5_m_of_the_centreline_with_no_step_in_its_controls) {
    const auto policy = the_policy();
    const Start start{20.0, 5.0, 10.0};
    auto aircraft = at(*policy, start);
    Controls pilot = glideslope::test::controls_as_started(*aircraft);
    pilot.elevator = 0.35;
    pilot.aileron = -0.2;
    pilot.rudder = 0.3;
    pilot.throttle = 0.9;
    pilot.flaps = policy->flaps;
    glideslope::sim::Controller controller(*aircraft, pilot);
    controller.set_pilot(pilot);
    for (int tick = 0; tick < steps_per_second / 2; ++tick) {
        aircraft->set_controls(controller.fly());
        aircraft->step();
    }
    Controls before = controller.fly();
    aircraft->set_controls(before);
    aircraft->step();
    controller.to_ai_learnt_approach(a_runway(), speeds(), policy);
    check(controller.learnt() != nullptr, "the learnt landing has her");

    constexpr double hand = 1.0 / steps_per_second;
    double worst_step = 0.0;
    Landing out;
    AfterTouch after;
    bool stopped = false;
    for (long tick = 0; tick < 420L * steps_per_second; ++tick) {
        const Controls now = controller.fly();
        if (tick < steps_per_second / 4) {
            // The first quarter second: every control on its way from the
            // pilot's by at most a hand's step.
            const auto a = before.as_list();
            const auto b = now.as_list();
            for (std::size_t k = 0; k < a.size(); ++k) {
                worst_step = std::max(worst_step, std::abs(b[k] - a[k]));
            }
        }
        before = now;
        aircraft->set_controls(now);
        aircraft->step();
        const LearntLander* l = controller.learnt();
        if (l == nullptr) {
            break;
        }
        if (l->touched()) {
            after.see(*aircraft, tick, out);
            out.touched = true;
            out.sink_fpm = l->touchdown_sink_fpm();
            out.across_m = l->touchdown_across_m();
            out.along_m = l->touchdown_along_m();
        }
        if (l->stage() == LearntLander::Stage::stopped) {
            stopped = true;
            out.stopped = true;
            out.stopped_along_m = -l->rollout().along_m();
            out.stopped_across_m = l->rollout().across_m();
            out.decisions = l->decisions();
        }
    }
    print("handed over at the gate", out);
    std::printf("  the most any control moved in a step of the first quarter second: %.5f\n",
                worst_step);
    check(worst_step <= hand + 1e-12,
          "no control moved more than a hand's step at the switch: " +
              std::to_string(worst_step));
    check(worst_step > hand / 2.0,
          "the controls did have a gap to close, so the switch was tested");
    check(stopped, "the learnt landing stopped her, and then gave her to the autopilot");
    std::vector<std::string> wrong = short_of_the_limits(out);
    for (const std::string& w : not_stopped_on_the_runway(out)) {
        wrong.push_back(w);
    }
    std::vector<std::string> failures;
    if (!wrong.empty()) {
        std::string text = "handed over at the gate:";
        for (const std::string& w : wrong) {
            text += " " + w + ";";
        }
        failures.push_back(text);
    }
    none_wrong(failures, 1, "handed-over landings fell short");
}

// **A policy flies the aircraft it was trained on, and no other**: the
// C172P's landing handed a Cessna 182S is refused, and nothing is handed
// over - the pilot still has her, with the controls where they were.
GLIDESLOPE_TEST(a_learnt_landing_handed_another_aircraft_is_refused_and_the_pilot_keeps_her) {
    const auto policy = the_policy();
    glideslope::sim::Aircraft skylane(data() / "jsbsim", "c182");
    Controls pilot;
    pilot.throttle = 0.6;
    glideslope::sim::Controller controller(skylane, pilot);
    controller.set_pilot(pilot);
    bool refused = false;
    try {
        controller.to_ai_learnt_approach(a_runway(), speeds(), policy);
    } catch (const std::invalid_argument& e) {
        refused = true;
        std::printf("  refused: %s\n", e.what());
    }
    check(refused, "the C172P's landing is refused for a C182S");
    check(controller.flying() == glideslope::sim::Controller::Flying::pilot &&
              controller.learnt() == nullptr,
          "the pilot still has her, and no learnt landing does");
    check(controller.fly() == pilot, "her controls are the pilot's, as they were");
    bool refused_alone = false;
    try {
        LearntLander lander(skylane, a_runway(), policy, speeds());
    } catch (const std::invalid_argument&) {
        refused_alone = true;
    }
    check(refused_alone, "the learnt lander itself refuses her");
}

// **A policy file that does not fit is refused**, not flown: one for another
// number of observations; cut short; with a word, a NaN or an infinity for a
// number (std::stod reads "nan" and "inf" as numbers, and a NaN weight would
// fly NaN controls); with a count that is not a whole number or is out of
// range - a fractional decision interval, a negative or enormous layer - so
// that nothing is truncated or wrapped on its way to an integer.
GLIDESLOPE_TEST(a_policy_file_that_does_not_fit_the_simulation_is_refused) {
    std::ifstream in(policy_file());
    std::stringstream all;
    all << in.rdbuf();
    const std::string good = all.str();
    check(good.find("observations 25") != std::string::npos, "the policy says 25 observations");
    // A directory of its own, removed however the test ends.
    struct Scratch {
        std::filesystem::path dir = std::filesystem::temp_directory_path() /
                                    ("glideslope-learnt-test-" +
                                     std::to_string(std::chrono::steady_clock::now()
                                                        .time_since_epoch()
                                                        .count()));
        Scratch() {
            std::filesystem::create_directories(dir);
        }
        ~Scratch() {
            std::error_code ignored;
            std::filesystem::remove_all(dir, ignored);
        }
    } scratch;
    std::size_t tried = 0;
    const auto refused = [&](const std::string& text, const std::string& what) {
        const auto file = scratch.dir / "policy.txt";
        {
            std::ofstream out(file, std::ios::binary);
            out << text;
        }
        bool threw = false;
        try {
            (void)LearntPolicy::read(file);
        } catch (const std::runtime_error&) {
            threw = true;
        }
        ++tried;
        check(threw, what + " is refused");
    };
    // `good` with the text from `at` to the end of its line put as `now`.
    const auto changed = [&](const std::string& at, const std::string& now) {
        const auto from = good.find(at);
        check(from != std::string::npos, "the policy has '" + at + "'");
        const auto to = good.find('\n', from);
        std::string out = good;
        out.replace(from, to - from, now);
        return out;
    };
    // `good` with the first number after `at` put as `now`.
    const auto first_number = [&](const std::string& at, const std::string& now) {
        const auto from = good.find(at);
        check(from != std::string::npos, "the policy has '" + at + "'");
        const auto start = from + at.size();
        const auto end = good.find_first_of(" \n", start);
        std::string out = good;
        out.replace(start, end - start, now);
        return out;
    };
    refused(changed("observations 25", "observations 21"), "a policy for 21 observations");
    refused(good.substr(0, good.size() / 2), "a policy cut in half");
    refused(first_number("\nbias ", "x"), "a policy with a word for a number");
    refused(first_number("layer 25 64 tanh\n", "nan"), "a policy with a NaN weight");
    refused(first_number("layer 25 64 tanh\n", "inf"), "a policy with an infinite weight");
    refused(first_number("\nbias ", "-inf"), "a policy with an infinite bias");
    refused(first_number("obs_mean ", "nan"), "a policy with a NaN in its normalisation");
    refused(first_number("obs_scale ", "inf"), "a policy with an infinity in its normalisation");
    refused(changed("obs_clip ", "obs_clip nan"), "a policy with a NaN clip");
    refused(changed("vref_kts ", "vref_kts inf"), "a policy with an infinite reference speed");
    refused(changed("decision_steps ", "decision_steps 12.5"), "a fractional decision interval");
    refused(changed("decision_steps ", "decision_steps 0"), "a decision interval of nothing");
    refused(changed("decision_steps ", "decision_steps 1e30"), "an enormous decision interval");
    refused(changed("layer 25 64 tanh", "layer 25 -64 tanh"), "a layer of negative size");
    refused(changed("layer 25 64 tanh", "layer 25 64.5 tanh"), "a layer of fractional size");
    refused(changed("layer 25 64 tanh", "layer 25 99999999 tanh"), "an enormous layer");
    refused(changed("layers ", "layers 3.5"), "a fractional number of layers");
    refused(changed("trained_lbs ", "trained_at 1730.0 1880.0"), "a policy with no weights trained at");
    refused(changed("trained_lbs ", "trained_lbs 1880.0 1730.0"), "trained weights least above most");
    refused(changed("trained_lbs ", "trained_lbs 1730.0"), "one trained weight, not two");
    refused("", "an empty file");
    check(tried == 21, "every one of the 21 wrong files was tried: " + std::to_string(tried));
    const LearntPolicy p = LearntPolicy::read(policy_file());
    check(!p.layers.empty() && p.layers.front().inputs == 25 && p.layers.back().outputs == 4,
          "the committed policy takes 25 observations and gives 4 actions");
    check(p.trained_least_lbs == 1730.0 && p.trained_most_lbs == 1880.0,
          "the committed policy was trained at 1,730 to 1,880 lb");
}

// **The learnt landing is offered only at a weight it was trained at**:
// 1,730 to 1,880 lb, her model with 25 to 100 lb a tank (tools/rl/landing.py's
// TRAINING_FUEL_LBS). Put at its gate with 25 and 100 lb a tank she is
// inside it; with 24, two pounds under, and 101, two over, she is refused,
// the weight said - and handed to the AI with the policy, the approach
// autopilot flies her at the speed for her weight (sim::for_weight), not the
// policy's, and the learnt landing never has her.
namespace {

// Her gate at `least` and `most` lb a tank, inside it, and a pound a tank
// under and over, refused: `trained` is the range the refusal names.
// **`heavier_aboard_lbs`**: for an aircraft trained up to full tanks, which
// fuel cannot make heavier, the heavier side is her tanks full and that much
// more on board; 0 makes it a pound a tank more fuel.
void refused_outside_the_weights_trained_at(const std::string& model, double least,
                                            double most, const std::string& trained,
                                            double heavier_aboard_lbs = 0.0) {
    const auto policy = the_policy(model);
    const Runway runway = a_runway();
    struct Case {
        double fuel_lbs;
        bool inside;
        double aboard_lbs = 0.0;
    };
    const std::vector<Case> cases = {
        {least, true},
        {most, true},
        {least - 1.0, false},
        heavier_aboard_lbs > 0.0 ? Case{most, false, heavier_aboard_lbs} : Case{most + 1.0, false}};
    std::size_t walked = 0;
    for (const Case& c : cases) {
        auto aircraft = at(*policy, Start{0.0, 0.0, 0.0}, c.fuel_lbs, c.aboard_lbs);
        const double lbs = aircraft->property("inertia/weight-lbs");
        const std::string why = glideslope::sim::outside_learnt_gate(*aircraft, runway, *policy);
        std::printf("  %.0f lb a tank, %.0f lb: %s\n", c.fuel_lbs, lbs,
                    why.empty() ? "at the gate" : why.c_str());
        if (c.inside) {
            check(why.empty(), "at " + std::to_string(lbs) + " lb she is at the gate: " + why);
        } else {
            check(why.find("lb; the learnt landing was trained at " + trained) !=
                      std::string::npos,
                  "at " + std::to_string(lbs) + " lb she is refused for her weight: " + why);
            glideslope::sim::Controller controller(*aircraft,
                                                   glideslope::sim::trimmed_controls(*aircraft));
            controller.to_ai_approach(runway, speeds(model), policy);
            const double want = glideslope::sim::for_weight(speeds(model), lbs).vref_kts;
            check(controller.lander() != nullptr &&
                      std::abs(controller.lander()->speeds().vref_kts - want) < 0.01,
                  "the approach autopilot flies her at the " + std::to_string(want) +
                      " kt for her weight");
            for (int tick = 0; tick < 60 * steps_per_second; ++tick) {
                aircraft->set_controls(controller.fly());
                aircraft->step();
                check(controller.learnt() == nullptr,
                      "the learnt landing never has her at " + std::to_string(lbs) + " lb");
            }
        }
        ++walked;
    }
    check(walked == 4, "both sides of both bounds: " + std::to_string(walked) + " of 4");
}

} // namespace

GLIDESLOPE_TEST(the_learnt_landing_is_refused_a_c172p_heavier_or_lighter_than_it_was_trained_at) {
    refused_outside_the_weights_trained_at("c172p", 25.0, 100.0, "1730 to 1880");
}

// **And the C182's**: 2,205 to 2,505 lb, her model with 50 to 200 lb a tank
// (tools/rl/aircraft/c182.txt). A session starts her with 200 lb a tank, at
// the very top of it.
GLIDESLOPE_TEST(the_learnt_landing_is_refused_a_c182_heavier_or_lighter_than_it_was_trained_at) {
    refused_outside_the_weights_trained_at("c182", 50.0, 200.0, "2205 to 2505");
}

// **And the PA-28's**: 1,565 to 1,790 lb, her model with 37.5 to 150 lb a
// tank (tools/rl/aircraft/pa28.txt). A session starts her with full tanks,
// 150 lb each, at the very top of it - and her tanks hold no more, so the
// heavier side is full tanks and 2 lb more on board.
GLIDESLOPE_TEST(the_learnt_landing_is_refused_a_pa28_heavier_or_lighter_than_it_was_trained_at) {
    refused_outside_the_weights_trained_at("pa28", 37.5, 150.0, "1565 to 1790", 2.0);
}

// **And the J-3 Cub's**: 868 to 922 lb, her model - 680 lb empty and her
// 170 lb pilot - with 18 to 72 lb in her one tank (tools/rl/aircraft/j3cub.txt).
// A session starts her with it full, at the very top, and it holds no more:
// the heavier side is a full tank and 2 lb more on board.
GLIDESLOPE_TEST(the_learnt_landing_is_refused_a_j3cub_heavier_or_lighter_than_it_was_trained_at) {
    refused_outside_the_weights_trained_at("j3cub", 18.0, 72.0, "868 to 922", 2.0);
}

// **A copilot's route arriving during a learnt landing replaces it**, as it
// does an approach (sim::Controller::replan): the learnt landing is let go,
// the autopilot is engaged from the controls it had - so no control moves at
// the switch by more than a hand moves it in a step - and the route, a climb
// away along the runway, is flown.
GLIDESLOPE_TEST(a_copilots_route_during_a_learnt_landing_replaces_it_with_no_step_in_its_controls) {
    const auto policy = the_policy();
    auto aircraft = at(*policy, Start{0.0, 0.0, 0.0});
    glideslope::sim::Controller controller(*aircraft, glideslope::test::controls_as_started(*aircraft));
    controller.to_ai_learnt_approach(a_runway(), speeds(), policy);
    Controls before;
    for (int tick = 0; tick < 5 * steps_per_second; ++tick) {
        before = controller.fly();
        aircraft->set_controls(before);
        aircraft->step();
    }
    check(controller.learnt() != nullptr, "the learnt landing has her before the route");
    // Away along the runway, 5 km past its threshold, at 1,500 ft.
    const Runway r = a_runway();
    const double h = r.heading_deg / degrees;
    const double lat = r.threshold_lat_deg + 5000.0 * std::cos(h) / 111195.0;
    const double lon =
        r.threshold_lon_deg + 5000.0 * std::sin(h) / (111195.0 * std::cos(lat / degrees));
    char text[256];
    std::snprintf(text, sizeof text,
                  "aircraft c172p\nstart 0 0 0 0 1\nwaypoint AWAY %.6f %.6f 1500 75\n", lat, lon);
    controller.replan(glideslope::sim::parse_flight_plan(text));
    controller.set_glide(std::nullopt);
    check(controller.learnt() == nullptr, "the learnt landing is let go");
    check(controller.navigator() != nullptr && controller.autopilot() != nullptr,
          "the route is flown by the navigator and the autopilot");
    constexpr double hand = 1.0 / steps_per_second;
    double worst_step = 0.0;
    const double away_then = glideslope::sim::distance_m(
        aircraft->property("position/lat-geod-deg"), aircraft->property("position/long-gc-deg"),
        lat, lon);
    for (int tick = 0; tick < 30 * steps_per_second; ++tick) {
        const Controls now = controller.fly();
        if (tick < steps_per_second) {
            const auto a = before.as_list();
            const auto b = now.as_list();
            for (std::size_t k = 0; k < a.size(); ++k) {
                worst_step = std::max(worst_step, std::abs(b[k] - a[k]));
            }
        }
        before = now;
        aircraft->set_controls(now);
        aircraft->step();
    }
    const double away_now = glideslope::sim::distance_m(
        aircraft->property("position/lat-geod-deg"), aircraft->property("position/long-gc-deg"),
        lat, lon);
    std::printf("  the most any control moved in a step of the second after: %.5f; %.0f m "
                "nearer the route's waypoint in 30 s\n",
                worst_step, away_then - away_now);
    check(worst_step <= hand + 1e-12,
          "no control moved more than a hand's step at the switch: " + std::to_string(worst_step));
    check(away_then - away_now > 500.0, "and the route is flown: " +
                                           std::to_string(away_then - away_now) + " m nearer");
}

// ---- the learnt landing offered in a session --------------------------------

namespace {

// **An aeroplane put somewhere about `runway`'s final**: `out_m` before the
// threshold, `across_m` right of the centreline, `high_m` above the policy's
// glidepath, `heading_off_deg` right of the runway's heading, at `kts` with
// `flaps` out - over level ground at the threshold's elevation.
std::unique_ptr<glideslope::sim::Aircraft> placed(const std::string& model, const Runway& runway,
                                                  const LearntPolicy& policy, double out_m,
                                                  double across_m, double high_m,
                                                  double heading_off_deg, double kts,
                                                  double flaps,
                                                  std::shared_ptr<glideslope::sim::Weather> weather = nullptr,
                                                  double fuel_lbs = -1.0) {
    auto aircraft = std::make_unique<glideslope::sim::Aircraft>(data() / "jsbsim", model);
    const double ground_m = runway.elevation_ft / feet_per_metre;
    aircraft->set_terrain(std::make_shared<glideslope::sim::FunctionTerrain>(
        [ground_m](double, double) { return ground_m; }, [](double, double) { return false; }));
    glideslope::sim::InitialConditions ic = glideslope::sim::final_approach_start(
        runway, out_m, kts, flaps, policy.aim_m, policy.glidepath_deg);
    const double h = runway.heading_deg / degrees;
    ic.latitude_deg +=
        -across_m * std::sin(h) / metres_per_degree_latitude(runway.threshold_lat_deg);
    ic.longitude_deg +=
        across_m * std::cos(h) / metres_per_degree_longitude(runway.threshold_lat_deg);
    ic.altitude_ft += high_m * feet_per_metre;
    ic.heading_deg = runway.heading_deg + heading_off_deg;
    if (weather) {
        aircraft->set_weather(std::move(weather));
    }
    // `fuel_lbs` in each tank; below nothing, as the model has them - full.
    if (fuel_lbs >= 0.0) {
        glideslope::sim::Loading loading;
        for (std::size_t t = 0; t < aircraft->tank_capacities_lbs().size(); ++t) {
            loading.tank_lbs[static_cast<int>(t)] = fuel_lbs;
        }
        aircraft->load(loading);
    }
    aircraft->initialize(ic);
    return aircraft;
}

} // namespace

// **Every aircraft that has a learnt landing is offered it, and no other**:
// the catalogue walked whole, each aircraft's landing looked for as a
// session looks for it. The Cessna 172P and 182S, the J-3 Cub and the PA-28 have one; every other is offered
// none - and every learnt landing in the data is some catalogue aircraft's.
GLIDESLOPE_TEST(the_learnt_landing_is_offered_for_every_aircraft_that_has_one_and_for_no_other) {
    const std::vector<glideslope::sim::CatalogueEntry> catalogue =
        glideslope::sim::read_catalogue(data());
    std::size_t walked = 0;
    std::vector<std::string> offered;
    std::vector<std::string> models;
    for (const glideslope::sim::CatalogueEntry& entry : catalogue) {
        ++walked;
        models.push_back(entry.model);
        const auto policy = glideslope::sim::learnt_landing(data(), entry.model);
        if (policy) {
            check(policy->aircraft == entry.model,
                  entry.id + "'s learnt landing is its own model's");
            offered.push_back(entry.id);
        }
    }
    std::printf("  %zu aircraft walked of %zu; offered the learnt landing: %zu\n", walked,
                catalogue.size(), offered.size());
    check(walked == catalogue.size() && walked == 16,
          "every one of the catalogue's sixteen aircraft was walked: " + std::to_string(walked));
    check(offered == std::vector<std::string>({"c172p", "c182", "j3cub", "pa28"}),
          "the Cessna 172P and 182S, the J-3 Cub and the Piper PA-28 are offered it, and no "
          "other aircraft");
    std::size_t files = 0;
    for (const auto& file : std::filesystem::directory_iterator(data() / "rl")) {
        const std::string name = file.path().filename().string();
        const std::string suffix = "-landing.txt";
        if (name.size() > suffix.size() &&
            name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0) {
            ++files;
            const std::string model = name.substr(0, name.size() - suffix.size());
            check(std::find(models.begin(), models.end(), model) != models.end(),
                  name + " is the learnt landing of an aircraft in the catalogue");
        }
    }
    check(files == offered.size(),
          "one learnt landing in the data for each offered: " + std::to_string(files));
}

// **Offered at its gate, and refused outside it saying why**: the CLI's start
// - two miles out on the centreline and the glidepath at the reference speed
// with the landing flap - and two opposite corners of the gate just inside
// it, are at it; each condition just outside it - too far, too near, either
// side, above and below, turned either way, too slow and too fast, the flaps
// up, and another aeroplane - is refused, with that condition named.
GLIDESLOPE_TEST(an_aeroplane_is_at_the_learnt_landings_gate_only_inside_it_and_is_told_why_not) {
    const auto policy = the_policy();
    const Runway runway = a_runway();
    const double vref = policy->vref_kts;
    const double nm = metres_per_nm;
    const double f = policy->flaps;
    struct Case {
        std::string name;
        std::string model;
        double out_m, across_m, high_m, heading_deg, kts, flaps;
        std::string why; // empty: at the gate
        double cross_kts = 0.0; // the wind: from the left, positive
        double head_kts = 0.0;  // and from ahead
    };
    const std::vector<Case> cases{
        {"the CLI's start", "c172p", 2.0 * nm, 0.0, 0.0, 0.0, vref, f, ""},
        {"near, left, low, turned left, slow", "c172p", 1.75 * nm, -55.0, -18.0, -4.5,
         vref - 2.5, f, ""},
        {"far, right, high, turned right, fast", "c172p", 2.35 * nm, 55.0, 18.0, 4.5,
         vref + 7.5, f, ""},
        {"too far", "c172p", 2.5 * nm, 0.0, 0.0, 0.0, vref, f, "2.5 miles out"},
        {"too near", "c172p", 1.6 * nm, 0.0, 0.0, 0.0, vref, f, "1.6 miles out"},
        {"too far right", "c172p", 2.0 * nm, 65.0, 0.0, 0.0, vref, f, "right of the centreline"},
        {"too far left", "c172p", 2.0 * nm, -65.0, 0.0, 0.0, vref, f, "left of the centreline"},
        {"too high", "c172p", 2.0 * nm, 0.0, 25.0, 0.0, vref, f, "above the glidepath"},
        {"too low", "c172p", 2.0 * nm, 0.0, -25.0, 0.0, vref, f, "below the glidepath"},
        {"turned too far right", "c172p", 2.0 * nm, 0.0, 0.0, 6.0, vref, f,
         "right of the runway's"},
        {"turned too far left", "c172p", 2.0 * nm, 0.0, 0.0, -6.0, vref, f,
         "left of the runway's"},
        {"too slow", "c172p", 2.0 * nm, 0.0, 0.0, 0.0, vref - 4.0, f, "56 kt; the gate is"},
        {"too fast", "c172p", 2.0 * nm, 0.0, 0.0, 0.0, vref + 9.0, f, "69 kt; the gate is"},
        {"the flaps up", "c172p", 2.0 * nm, 0.0, 0.0, 0.0, vref, 0.0, "flaps at 0%"},
        {"another aeroplane", "c182", 2.0 * nm, 0.0, 0.0, 0.0, vref, f, "this is the c182"},
        {"the flaps a little short", "c172p", 2.0 * nm, 0.0, 0.0, 0.0, vref, f - 0.03, "flaps at 97%"},
        {"too much crosswind", "c172p", 2.0 * nm, 0.0, 0.0, 0.0, vref, f, "17 kt of crosswind", 17.0, 0.0},
        {"too much headwind", "c172p", 2.0 * nm, 0.0, 0.0, 0.0, vref, f, "17 kt of headwind", 0.0, 17.0},
        {"too much tailwind", "c172p", 2.0 * nm, 0.0, 0.0, 0.0, vref, f, "7 kt of tailwind", 0.0, -7.0},
        {"too much wind in all", "c172p", 2.0 * nm, 0.0, 0.0, 0.0, vref, f, "17 kt of wind", 12.0, 12.0},
        {"across with the wind behind", "c172p", 2.0 * nm, 0.0, 0.0, 0.0, vref + 2.0, f, "",
         6.0, -4.9},
        {"too much wind in all with it behind", "c172p", 2.0 * nm, 0.0, 0.0, 0.0, vref, f,
         "kt of wind; the gate is within 15", -14.9, -5.0},
    };
    // Every refusal outside_learnt_gate gives, each way it gives it: two in
    // distance, two across, two in height, two in heading, two in speed, the
    // flaps short and up, the aeroplane, and the wind across, ahead and
    // behind, and in all both ahead and behind - eighteen - and four inside.
    // Since 2026-11-03 the gate has no refusal of its own for crosswind
    // with the wind behind (it held it to 2.75 kt); inside: 6 kt across with
    // 4.9 behind, from the left, which until then it refused.
    std::size_t inside = 0;
    std::size_t outside = 0;
    for (const Case& c : cases) {
        const double h = runway.heading_deg / degrees;
        glideslope::sim::Conditions wind;
        wind.wind_north_mps = (c.cross_kts * std::cos(h + 3.14159265358979323846 / 2.0) -
                               c.head_kts * std::cos(h)) * 0.514444;
        wind.wind_east_mps = (c.cross_kts * std::sin(h + 3.14159265358979323846 / 2.0) -
                              c.head_kts * std::sin(h)) * 0.514444;
        const auto aircraft =
            placed(c.model, runway, *policy, c.out_m, c.across_m, c.high_m, c.heading_deg, c.kts,
                   c.flaps, std::make_shared<glideslope::sim::SteadyWeather>(wind));
        // A second flown, so that the instruments have the wind.
        for (int tick = 0; tick < steps_per_second; ++tick) {
            aircraft->step();
        }
        const std::string why = glideslope::sim::outside_learnt_gate(*aircraft, runway, *policy);
        std::printf("  %s: %s\n", c.name.c_str(), why.empty() ? "at the gate" : why.c_str());
        if (c.why.empty()) {
            check(why.empty(), c.name + " is at the gate, not refused: " + why);
            ++inside;
        } else {
            check(why.find(c.why) != std::string::npos,
                  c.name + " is refused for that, '" + c.why + "', not: '" + why + "'");
            ++outside;
        }
    }
    check(inside == 4 && outside == 18, "four inside and eighteen refusals walked: " +
                                            std::to_string(inside) + " and " +
                                            std::to_string(outside));
}

// **A runway of the world's found at its gate, and landed on**: a Cessna 172P
// put two miles out on Sydney's 16R, over ground at its threshold's height,
// is found at the gate of 16R and of no other runway - not 16L beside it, nor
// 34L at its far end - with the heading from that end to the other; handed
// to the learnt landing there, the policy lands her on it within the
// verification's limits and stops her. 2.6 miles out she is refused, the
// runway named and why, and four miles out; in mid-Pacific no runway is near.
GLIDESLOPE_TEST(a_c172p_on_final_to_a_runway_of_the_worlds_is_found_at_its_gate_and_landed_on_it) {
    const auto policy = the_policy();
    const auto surfaces = glideslope::world::runway_surfaces(data());
    // 16R and its other end, 34L: the file's two ends of one runway, so
    // that each end's heading is held, the `le_` and the `he_`.
    std::optional<Runway> sixteen_right;
    std::optional<Runway> thirty_four_left;
    for (std::size_t i = 0; i < surfaces->size(); ++i) {
        const auto& strip = surfaces->at(i).strip;
        if (strip.airport == "YSSY") {
            for (const bool he : {false, true}) {
                const std::string ident = he ? strip.he_ident : strip.le_ident;
                if (ident == "16R") {
                    sixteen_right = glideslope::world::runway_end(*surfaces, i, he, 21.0);
                } else if (ident == "34L") {
                    thirty_four_left = glideslope::world::runway_end(*surfaces, i, he, 21.0);
                }
            }
        }
    }
    check(sixteen_right.has_value() && thirty_four_left.has_value(),
          "Sydney's 16R and 34L are among the world's runways");
    std::printf("  YSSY 34L: heading %.1f\n", thirty_four_left->heading_deg);
    check(std::abs(std::remainder(thirty_four_left->heading_deg - sixteen_right->heading_deg -
                                      180.0,
                                  360.0)) < 0.1,
          "34L points the other way from 16R");
    const Runway runway = *sixteen_right;
    std::printf("  %s: heading %.1f, %.0f m long\n", runway.name.c_str(), runway.heading_deg,
                runway.length_m);
    check(std::abs(std::remainder(runway.heading_deg - 168.0, 360.0)) < 2.0,
          "16R points about 168 degrees true - 155 magnetic - from its threshold to its far end");
    const auto ground = [](double, double) { return 21.0 / feet_per_metre; };

    const auto far = placed("c172p", runway, *policy, 4.0 * metres_per_nm, 30.0, 0.0, 0.0,
                            policy->vref_kts, policy->flaps);
    const glideslope::world::LearntGateFound refused =
        glideslope::world::learnt_gate_runway(*surfaces, *far, *policy, ground);
    std::printf("  four miles out: %s\n", refused.why.c_str());
    check(!refused.runway && refused.why.find("YSSY 16R: 4.0 miles out") == 0,
          "four miles out and 30 m right, 16R is named, not 16L beside it: " + refused.why);
    const auto out = placed("c172p", runway, *policy, 2.6 * metres_per_nm, 0.0, 0.0, 0.0,
                            policy->vref_kts, policy->flaps);
    const glideslope::world::LearntGateFound short_of =
        glideslope::world::learnt_gate_runway(*surfaces, *out, *policy, ground);
    std::printf("  2.6 miles out: %s\n", short_of.why.c_str());
    check(!short_of.runway && short_of.why.find("YSSY 16R: 2.6 miles out") == 0,
          "2.6 miles out, 16R is named and how far out she is: " + short_of.why);
    Runway pacific = runway;
    pacific.threshold_lat_deg = 0.0;
    pacific.threshold_lon_deg = -150.0;
    const auto nowhere = placed("c172p", pacific, *policy, 2.0 * metres_per_nm, 0.0, 0.0, 0.0,
                                policy->vref_kts, policy->flaps);
    check(glideslope::world::learnt_gate_runway(*surfaces, *nowhere, *policy, ground).why ==
              "no runway's threshold is within 4.4 miles",
          "in mid-Pacific, no runway is near");

    auto aircraft = placed("c172p", runway, *policy, 2.0 * metres_per_nm, 0.0, 0.0, 0.0,
                           policy->vref_kts, policy->flaps);
    const glideslope::world::LearntGateFound found =
        glideslope::world::learnt_gate_runway(*surfaces, *aircraft, *policy, ground);
    check(found.runway.has_value() && found.runway->name == "YSSY 16R",
          "at 16R's gate, 16R is found: " + (found.runway ? found.runway->name : found.why));
    check(std::abs(found.runway->heading_deg - runway.heading_deg) < 1e-9 &&
              found.runway->threshold_lat_deg == runway.threshold_lat_deg,
          "its threshold and heading are 16R's");

    Controls pilot = glideslope::sim::trimmed_controls(*aircraft);
    glideslope::sim::Controller controller(*aircraft, pilot);
    controller.to_ai_learnt_approach(*found.runway, speeds(), policy);
    Landing landed;
    for (long tick = 0; tick < 420L * steps_per_second; ++tick) {
        aircraft->set_controls(controller.fly());
        aircraft->step();
        const LearntLander* l = controller.learnt();
        check(l != nullptr, "the learnt landing has her throughout");
        if (l->touched() && !landed.touched) {
            landed.touched = true;
            landed.sink_fpm = l->touchdown_sink_fpm();
            landed.across_m = l->touchdown_across_m();
            landed.along_m = l->touchdown_along_m();
        }
        if (l->stage() == LearntLander::Stage::stopped) {
            landed.stopped = true;
            landed.stopped_along_m = -l->rollout().along_m();
            landed.stopped_across_m = l->rollout().across_m();
            landed.decisions = l->decisions();
            break;
        }
    }
    print("on final to YSSY 16R", landed);
    check(landed.touched && landed.stopped, "she touched down and was stopped");
    check(landed.sink_fpm < 300.0 && std::abs(landed.across_m) < 5.0,
          "within 5 m of 16R's centreline and under 300 ft/min");
    check(landed.along_m > 0.0 && landed.stopped_along_m < runway.length_m &&
              std::abs(landed.stopped_across_m) < runway_half_width_m,
          "touched past the threshold and stopped on the runway");
}

// **Taken back from the learnt landing, no control steps**: handed over at
// the gate and flown ten seconds, then taken back by a pilot whose controls
// are far from the policy's, every control moves at most a hand's step for
// the next two seconds - and the pilot has her, the learnt landing gone.
GLIDESLOPE_TEST(an_aeroplane_taken_back_from_the_learnt_landing_moves_no_control_more_than_a_hand_in_a_step) {
    const auto policy = the_policy();
    auto aircraft = at(*policy, Start{0.0, 0.0, 0.0});
    Controls pilot = glideslope::sim::trimmed_controls(*aircraft);
    glideslope::sim::Controller controller(*aircraft, pilot);
    controller.to_ai_learnt_approach(a_runway(), speeds(), policy);
    Controls before;
    for (int tick = 0; tick < 10 * steps_per_second; ++tick) {
        before = controller.fly();
        aircraft->set_controls(before);
        aircraft->step();
    }
    check(controller.learnt() != nullptr, "the learnt landing has her before the take-back");
    pilot.elevator = 0.6;
    pilot.aileron = 0.5;
    pilot.rudder = -0.5;
    pilot.throttle = 1.0;
    pilot.flaps = 0.0;
    controller.set_pilot(pilot);
    controller.to_pilot();
    check(controller.flying() == glideslope::sim::Controller::Flying::pilot &&
              controller.learnt() == nullptr,
          "the pilot has her, and the learnt landing does not");
    constexpr double hand = 1.0 / steps_per_second;
    double gap = 0.0;
    {
        const auto a = before.as_list();
        const auto b = pilot.as_list();
        for (std::size_t k = 0; k < a.size(); ++k) {
            gap = std::max(gap, std::abs(b[k] - a[k]));
        }
    }
    double worst = 0.0;
    for (int tick = 0; tick < 2 * steps_per_second; ++tick) {
        const Controls now = controller.fly();
        const auto a = before.as_list();
        const auto b = now.as_list();
        for (std::size_t k = 0; k < a.size(); ++k) {
            worst = std::max(worst, std::abs(b[k] - a[k]));
        }
        before = now;
        aircraft->set_controls(now);
        aircraft->step();
    }
    std::printf("  the gap to the pilot's controls %.3f; the most any moved in a step %.5f\n",
                gap, worst);
    check(gap > 10.0 * hand, "there was a gap to close, so the take-back was tested");
    check(worst <= hand + 1e-12,
          "no control moved more than a hand's step: " + std::to_string(worst));
}

// **From every corner of the gate, in every wind it admits, the policy lands
// within its limits.** The gate (sim::LearntGate) is a box in five things -
// how far out, how far across, how far off the glidepath, how far off the
// heading, how fast - and every one of its 32 corners, all five at their
// edges at once, is flown in each of the winds at its own edges: calm, the
// most crosswind it admits from either side, the most headwind and the most
// tailwind, its 15 kt in all from 45 degrees ahead either side, and the most
// crosswind it admits with the most wind behind from either side - nine
// winds, 288 landings, counted. Each must touch down within 5 m of the
// centreline under 300 ft/min, down and upright, and be stopped on the
// runway: the policy's own verification, from the gate's worst. **And each
// is stabilized by 500 ft** (sim::StabilizedApproach), as the gate judges
// the approach autopilot - never two seconds running outside +10/-5 kt of
// the policy's speed between 500 and 50 ft, nor bound past the touchdown
// zone - so that nothing would send it round (LearntLander::unstabilized):
// the approach autopilot flies it to 35 ft, and the policy lands it.
//
// **One test a wind**, 32 landings each: the 160 in one test took over 900 s
// on CI's Ubuntu debug runners, and were stopped there (run 37759639784).
// `the_corner_landings_are_flown_in_the_nine_winds_at_the_gates_edges_and_no_other`
// pins that the nine winds are the gate's edges, each with its test.
namespace {

// **The most across the gate admits with the most behind**: as much as
// keeps the wind in all within its 15 kt with 5 behind, 14.1 kt (until
// 2026-11-03 a limit of its own, 2.75 kt).
double most_across_behind_kts() {
    using Gate = glideslope::sim::LearntGate;
    return std::sqrt(Gate::most_wind_kts * Gate::most_wind_kts -
                     Gate::most_tailwind_kts * Gate::most_tailwind_kts);
}

struct CornerWind {
    const char* name;
    double across_kts; // from the left, positive
    double head_kts;   // down the runway towards her, positive
};

// The gate's nine edge winds, with `most_across_kts` the most across it
// admits: the gate's own 15, or less for an aircraft whose demonstrated
// crosswind is less (sim::learnt_gate_most_crosswind_kts) - the J-3 Cub's
// 12, across and with the wind behind.
std::vector<CornerWind> corner_winds(
    double most_across_kts = glideslope::sim::LearntGate::most_crosswind_kts) {
    using Gate = glideslope::sim::LearntGate;
    const double behind_across = std::min(most_across_kts, most_across_behind_kts());
    return {{"calm", 0.0, 0.0},
            {"across from the left", most_across_kts, 0.0},
            {"across from the right", -most_across_kts, 0.0},
            {"ahead", 0.0, Gate::most_headwind_kts},
            {"behind", 0.0, -Gate::most_tailwind_kts},
            {"quartering ahead from the left", Gate::most_wind_kts / std::sqrt(2.0),
             Gate::most_wind_kts / std::sqrt(2.0)},
            {"quartering ahead from the right", -Gate::most_wind_kts / std::sqrt(2.0),
             Gate::most_wind_kts / std::sqrt(2.0)},
            {"behind and across from the left", behind_across, -Gate::most_tailwind_kts},
            {"behind and across from the right", -behind_across, -Gate::most_tailwind_kts}};
}

// **The 5 per cent rule** checkpoints are chosen by: under 285 ft/min,
// within 4.75 m of the centreline, at least 15 m past the threshold.
std::vector<std::string> outside_the_margin(const Landing& l) {
    std::vector<std::string> out;
    if (!(l.sink_fpm < 285.0)) {
        out.push_back("sank " + std::to_string(l.sink_fpm) + " ft/min, not under 285");
    }
    if (!(std::abs(l.across_m) <= 4.75)) {
        out.push_back(std::to_string(l.across_m) + " m across, not within 4.75");
    }
    if (!(l.along_m >= 15.0)) {
        out.push_back("touched " + std::to_string(l.along_m) + " m along, not 15 past");
    }
    return out;
}

// **Some of the gate's corners**: corner `first` up to, not including,
// `end`, of its 32 - every one unless told.
struct Corners {
    int first = 0;
    int end = 32;
};

// **The J-3 Cub's corners in the most headwind, in halves**: the 32 landings
// in one test took 512 s on Linux debug's runners, over the 500 a pull
// request's test is held to. Corner bit 4 is her speed, so the first half is
// every corner at her slowest and the second every corner at her fastest;
// `the_j3cubs_corner_landings_are_flown_in_every_one_of_the_nine_winds`
// asserts that the two between them are all 32, each once.
const Corners cub_headwind_slow{0, 16};
const Corners cub_headwind_fast{16, 32};

// Flies the gate's 32 corners - or those of `corners` - in `winds` (one),
// each held to the limits and stopped on the runway; and with `margin`, each
// corner not in `margin_named` to the 5 per cent rule too. Returns how many
// were held to it.
std::size_t lands_from_every_corner_in(const std::vector<CornerWind>& winds,
                                       const std::string& wind, bool margin,
                                       const std::vector<int>& margin_named,
                                       const std::string& model = "c172p",
                                       Corners corners = {});

void lands_from_every_corner_in(const std::string& wind, const std::string& model = "c172p",
                                Corners corners = {}) {
    const std::vector<CornerWind> all =
        corner_winds(glideslope::sim::learnt_gate_most_crosswind_kts(*the_policy(model)));
    std::vector<CornerWind> winds;
    std::copy_if(all.begin(), all.end(), std::back_inserter(winds),
                 [&](const CornerWind& w) { return w.name == wind; });
    check(winds.size() == 1, "the wind " + wind + " is one of the gate's");
    lands_from_every_corner_in(winds, wind, false, {}, model, corners);
}

std::size_t lands_from_every_corner_in(const std::vector<CornerWind>& winds,
                                       const std::string& wind, bool margin,
                                       const std::vector<int>& margin_named,
                                       const std::string& model, Corners corners) {
    using Gate = glideslope::sim::LearntGate;
    const auto policy = the_policy(model);
    check(policy->aircraft == model, "the policy is the " + model + "'s");
    const Runway runway = a_runway();
    std::size_t held_to_margin = 0;
    std::size_t flown = 0;
    std::vector<std::string> failures;
    double worst_across = 0.0;
    double worst_sink = 0.0;
    double most_fast_kts = -1e9;
    double most_slow_kts = -1e9;
    double most_unstable_s = 0.0;
    check(0 <= corners.first && corners.first < corners.end && corners.end <= 32,
          "corners " + std::to_string(corners.first) + " to " + std::to_string(corners.end) +
              " are the gate's");
    for (int corner = corners.first; corner < corners.end; ++corner) {
        const auto edge = [&](int bit, double low, double high) {
            return (corner & (1 << bit)) != 0 ? high : low;
        };
        // A whisker inside each edge, so that rounding does not put it out.
        const double out_m = edge(0, Gate::nearest_m + 5.0, Gate::furthest_m - 5.0);
        const double across_m = edge(1, 0.5 - Gate::most_across_m, Gate::most_across_m - 0.5);
        const double high_m =
            edge(2, 0.5 - Gate::most_off_glidepath_m, Gate::most_off_glidepath_m - 0.5);
        const double heading =
            edge(3, 0.1 - Gate::most_off_heading_deg, Gate::most_off_heading_deg - 0.1);
        const double kts = edge(4, policy->vref_kts - Gate::most_under_vref_kts + 0.2,
                                policy->vref_kts + Gate::most_over_vref_kts - 0.2);
        for (const CornerWind& w : winds) {
            // Blowing towards the right of the landing direction, and
            // towards the aeroplane from ahead.
            const double h = runway.heading_deg / degrees;
            const double cross = w.across_kts * 0.514444;
            const double head = w.head_kts * 0.514444;
            glideslope::sim::Conditions conditions;
            conditions.wind_north_mps =
                cross * std::cos(h + 3.14159265358979323846 / 2.0) - head * std::cos(h);
            conditions.wind_east_mps =
                cross * std::sin(h + 3.14159265358979323846 / 2.0) - head * std::sin(h);
            auto aircraft = placed(model, runway, *policy, out_m, across_m, high_m, heading, kts,
                                   policy->flaps,
                                   std::make_shared<glideslope::sim::SteadyWeather>(conditions));
            const std::string why =
                glideslope::sim::outside_learnt_gate(*aircraft, runway, *policy);
            char name[200];
            std::snprintf(name, sizeof name,
                          "%.2f nm, %+.0f m across, %+.0f m high, %+.0f deg, %.1f kt, %s",
                          out_m / metres_per_nm, across_m, high_m, heading, kts, w.name);
            check(why.empty(), std::string(name) + " is at the gate: " + why);
            LearntLander lander(*aircraft, runway, policy, speeds(model));
            Landing l;
            AfterTouch after;
            for (long tick = 0; tick < 420L * steps_per_second; ++tick) {
                aircraft->set_controls(lander.fly());
                aircraft->step();
                if (lander.touched()) {
                    after.see(*aircraft, tick, l);
                } else {
                    // The speed where the gate judges it.
                    const double above_ft = lander.rollout().above_m() * feet_per_metre;
                    if (above_ft <= glideslope::sim::StabilizedApproach::gate_ft &&
                        above_ft >= glideslope::sim::StabilizedApproach::speed_judged_down_to_ft) {
                        const double over = aircraft->state().airspeed_kts - policy->vref_kts;
                        most_fast_kts = std::max(most_fast_kts, over);
                        most_slow_kts = std::max(most_slow_kts, -over);
                    }
                }
                if (lander.stage() == LearntLander::Stage::stopped) {
                    l.stopped = true;
                    l.stopped_along_m = -lander.rollout().along_m();
                    l.stopped_across_m = lander.rollout().across_m();
                    break;
                }
            }
            l.touched = lander.touched();
            l.sink_fpm = lander.touchdown_sink_fpm();
            l.across_m = lander.touchdown_across_m();
            l.along_m = lander.touchdown_along_m();
            ++flown;
            worst_across = std::max(worst_across, std::abs(l.across_m));
            worst_sink = std::max(worst_sink, l.sink_fpm);
            std::vector<std::string> wrong = short_of_the_limits(l);
            for (const std::string& s : not_stopped_on_the_runway(l)) {
                wrong.push_back(s);
            }
            most_unstable_s = std::max(most_unstable_s, lander.most_unstable_s());
            if (!lander.unstabilized().empty() ||
                lander.most_unstable_s() >= glideslope::sim::StabilizedApproach::sustained_s) {
                char unstable[200];
                std::snprintf(unstable, sizeof unstable, "not stabilized: %s, for %.1f s running",
                              lander.unstabilized().c_str(), lander.most_unstable_s());
                wrong.push_back(unstable);
            }
            const bool named = std::find(margin_named.begin(), margin_named.end(), corner) !=
                               margin_named.end();
            if (margin && !named) {
                ++held_to_margin;
                for (const std::string& s : outside_the_margin(l)) {
                    wrong.push_back(s);
                }
            }
            if (margin && named) {
                std::printf("  c%02d, named, not held to the margin: %.0f ft/min, %+.2f m, %.0f m\n",
                            corner, l.sink_fpm, l.across_m, l.along_m);
            }
            if (!wrong.empty()) {
                std::string text = name;
                for (const std::string& s : wrong) {
                    text += "; " + s;
                }
                failures.push_back(text);
                std::printf("  SHORT %s\n", text.c_str());
            }
        }
    }
    const auto given = static_cast<std::size_t>(corners.end - corners.first);
    std::printf("  %zu landings from the gate's corners %d to %d, %s: worst %.2f m across, "
                "%.0f ft/min; from 500 to 50 ft at most %.1f kt fast and %.1f kt slow, "
                "unstabilized %.2f s running at most; %zu short\n",
                flown, corners.first, corners.end - 1, wind.c_str(), worst_across, worst_sink,
                most_fast_kts, most_slow_kts, most_unstable_s, failures.size());
    check(flown == given * winds.size(), "every corner given flown: " + std::to_string(flown) +
                                             " of " + std::to_string(given * winds.size()));
    none_wrong(failures, flown, "landings from the gate's corners fell short");
    return held_to_margin;
}

// **Inside the quarter it was trained at the edge of**: part 13 of the
// policy was trained from near two of the gate's corners with 4.5 to 5 kt
// behind and up to 14.1 across from the left, and chosen on the corners at
// 5 behind and 14.1 across - so those are not a held-out check. These are:
// each corner at 5 kt behind and 5, 7.5, 10 and 12.5 kt across from the
// left, held to the limits and stopped on the runway, and to the 5 per cent
// rule. **Every corner, none named, since 2026-11-04**: flown from the gate
// by the policy, c08 (nearest, furthest left, lowest, turned right,
// slowest) sank 293 and 292 ft/min at 10 and 12.5 kt, inside the limit's
// 300 and not the margin's 285, and was named; its approach flown by the
// approach autopilot, it sinks 150 and 157.
void lands_inside_the_quarter(double across_kts, const std::vector<int>& margin_named) {
    char name[80];
    std::snprintf(name, sizeof name, "5 kt behind and %.1f across from the left", across_kts);
    const std::vector<CornerWind> winds{{name, across_kts, -5.0}};
    const std::size_t held = lands_from_every_corner_in(winds, name, true, margin_named);
    check(held + margin_named.size() == 32,
          "every corner held to the margin or named: " + std::to_string(held) + " and " +
              std::to_string(margin_named.size()) + " of 32");
}

} // namespace

GLIDESLOPE_TEST(the_corner_landings_are_flown_in_the_nine_winds_at_the_gates_edges_and_no_other) {
    using Gate = glideslope::sim::LearntGate;
    const std::vector<CornerWind> winds = corner_winds();
    // Each wind and the test that flies it: the nine below.
    check(winds.size() == 9, "nine winds: " + std::to_string(winds.size()));
    std::size_t edges = 0;
    for (const CornerWind& w : winds) {
        const double in_all = std::hypot(w.across_kts, w.head_kts);
        const bool calm = w.across_kts == 0.0 && w.head_kts == 0.0;
        const bool across = std::abs(w.across_kts) == Gate::most_crosswind_kts && w.head_kts == 0.0;
        const bool ahead = w.across_kts == 0.0 && w.head_kts == Gate::most_headwind_kts;
        const bool behind = w.across_kts == 0.0 && w.head_kts == -Gate::most_tailwind_kts;
        const bool quartering = w.head_kts > 0.0 &&
                                std::abs(std::abs(w.across_kts) - w.head_kts) < 1e-12 &&
                                std::abs(in_all - Gate::most_wind_kts) < 1e-12;
        const bool behind_across = w.head_kts == -Gate::most_tailwind_kts &&
                                   w.across_kts != 0.0 &&
                                   std::abs(in_all - Gate::most_wind_kts) < 1e-12;
        const bool one = calm || across || ahead || behind || quartering || behind_across;
        check(one, std::string(w.name) + " is at an edge");
        check(in_all <= Gate::most_wind_kts + 1e-12,
              std::string(w.name) + " is within the gate's wind in all");
        edges += one ? 1 : 0;
    }
    check(winds[1].across_kts == -winds[2].across_kts && winds[1].across_kts > 0.0,
          "the crosswind from both sides");
    check(winds[5].across_kts == -winds[6].across_kts && winds[5].across_kts > 0.0,
          "quartering ahead from both sides");
    check(winds[7].across_kts == -winds[8].across_kts && winds[7].across_kts > 0.0,
          "across with the wind behind from both sides");
    check(edges == 9, "every wind at an edge: " + std::to_string(edges) + " of 9");
}

// **tools/rl/corners.py flies the gate's crosswind with the wind behind as
// the simulation's gate has it**: its MOST_WIND and MOST_TAILWIND, from
// which it finds that edge, are LearntGate::most_wind_kts and
// most_tailwind_kts, read from its source, so that the corners a checkpoint
// is chosen on are the ones the tests fly.
GLIDESLOPE_TEST(the_corners_the_training_tools_fly_with_the_wind_behind_are_the_gates) {
    using Gate = glideslope::sim::LearntGate;
    const std::filesystem::path script =
        std::filesystem::path(GLIDESLOPE_TEST_SOURCE_DIR).parent_path() / "tools" / "rl" /
        "corners.py";
    std::ifstream in(script);
    check(in.good(), "corners.py is read: " + script.string());
    std::string line;
    int found = 0;
    while (std::getline(in, line)) {
        for (const auto& [name, want] :
             {std::pair<std::string, double>{"MOST_WIND = ", Gate::most_wind_kts},
              std::pair<std::string, double>{"MOST_TAILWIND = ", Gate::most_tailwind_kts}}) {
            if (line.rfind(name, 0) == 0) {
                const double got = std::stod(line.substr(name.size()));
                std::printf("  %s%g (the gate's %g)\n", name.c_str(), got, want);
                check(got == want, "corners.py's " + line + " is the gate's " +
                                       std::to_string(want));
                ++found;
            }
        }
    }
    check(found == 2, "both of corners.py's figures found: " + std::to_string(found) + " of 2");
}

GLIDESLOPE_TEST(the_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_corner_of_its_gate_in_calm_air) {
    lands_from_every_corner_in("calm");
}

GLIDESLOPE_TEST(the_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_corner_of_its_gate_in_the_most_crosswind_from_the_left) {
    lands_from_every_corner_in("across from the left");
}

GLIDESLOPE_TEST(the_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_corner_of_its_gate_in_the_most_crosswind_from_the_right) {
    lands_from_every_corner_in("across from the right");
}

GLIDESLOPE_TEST(the_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_corner_of_its_gate_in_the_most_headwind) {
    lands_from_every_corner_in("ahead");
}

GLIDESLOPE_TEST(the_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_corner_of_its_gate_in_the_most_tailwind) {
    lands_from_every_corner_in("behind");
}

GLIDESLOPE_TEST(the_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_corner_of_its_gate_in_its_most_wind_quartering_ahead_from_the_left) {
    lands_from_every_corner_in("quartering ahead from the left");
}

GLIDESLOPE_TEST(the_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_corner_of_its_gate_in_its_most_wind_quartering_ahead_from_the_right) {
    lands_from_every_corner_in("quartering ahead from the right");
}

GLIDESLOPE_TEST(the_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_corner_of_its_gate_with_the_most_wind_behind_and_across_from_the_left) {
    lands_from_every_corner_in("behind and across from the left");
}

GLIDESLOPE_TEST(the_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_corner_of_its_gate_with_the_most_wind_behind_and_across_from_the_right) {
    lands_from_every_corner_in("behind and across from the right");
}

// **And the C182's, from the same gate, in every one of its nine winds**:
// her policy is offered at it as the C172P's is (sim::LearntGate, around her
// own reference speed). Until 2026-11-05 the most headwind (15 kt) and the
// most wind quartering ahead from the left were left out for her: she
// touched up to 6.8 m right of the centreline there
// (docs/status/2026-11-04-the-c182-s-learnt-landing.md), and was trained on
// (docs/status/2026-11-05-the-c182-s-learnt-landing-at-her-gate-s-corners.md).
// **Her corners' coverage, asserted**: of the gate's nine winds, every one is
// flown for her, and none is left out.
GLIDESLOPE_TEST(the_c182s_corner_landings_are_flown_in_every_one_of_the_nine_winds) {
    const std::vector<std::string> flown{"calm",
                                         "across from the left",
                                         "across from the right",
                                         "ahead",
                                         "behind",
                                         "quartering ahead from the left",
                                         "quartering ahead from the right",
                                         "behind and across from the left",
                                         "behind and across from the right"};
    const std::vector<CornerWind> all = corner_winds();
    std::size_t covered = 0;
    for (const CornerWind& w : all) {
        const bool is_flown = std::find(flown.begin(), flown.end(), w.name) != flown.end();
        check(is_flown, std::string(w.name) + " is flown for her");
        covered += is_flown ? 1U : 0U;
    }
    std::printf("  %zu winds: %zu flown for the C182, none left out\n", all.size(), covered);
    check(all.size() == 9 && covered == 9 && flown.size() == 9,
          "nine winds, nine flown, none left out: " + std::to_string(all.size()) + ", " +
              std::to_string(covered));
}

GLIDESLOPE_TEST(the_c182s_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_corner_of_its_gate_in_calm_air) {
    lands_from_every_corner_in("calm", "c182");
}

GLIDESLOPE_TEST(the_c182s_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_corner_of_its_gate_in_the_most_crosswind_from_the_left) {
    lands_from_every_corner_in("across from the left", "c182");
}

GLIDESLOPE_TEST(the_c182s_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_corner_of_its_gate_in_the_most_crosswind_from_the_right) {
    lands_from_every_corner_in("across from the right", "c182");
}

GLIDESLOPE_TEST(the_c182s_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_corner_of_its_gate_in_the_most_headwind) {
    lands_from_every_corner_in("ahead", "c182");
}

GLIDESLOPE_TEST(the_c182s_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_corner_of_its_gate_in_the_most_tailwind) {
    lands_from_every_corner_in("behind", "c182");
}

GLIDESLOPE_TEST(the_c182s_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_corner_of_its_gate_in_its_most_wind_quartering_ahead_from_the_left) {
    lands_from_every_corner_in("quartering ahead from the left", "c182");
}

GLIDESLOPE_TEST(the_c182s_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_corner_of_its_gate_in_its_most_wind_quartering_ahead_from_the_right) {
    lands_from_every_corner_in("quartering ahead from the right", "c182");
}

GLIDESLOPE_TEST(the_c182s_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_corner_of_its_gate_with_the_most_wind_behind_and_across_from_the_left) {
    lands_from_every_corner_in("behind and across from the left", "c182");
}

GLIDESLOPE_TEST(the_c182s_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_corner_of_its_gate_with_the_most_wind_behind_and_across_from_the_right) {
    lands_from_every_corner_in("behind and across from the right", "c182");
}

// **And the PA-28's, from the same gate, in every one of its nine winds**:
// her policy is offered at it as the others' are (sim::LearntGate, around
// her own reference speed). **Her corners' coverage, asserted**: every one
// of the gate's winds is flown for her, and none is left out.
GLIDESLOPE_TEST(the_pa28s_corner_landings_are_flown_in_every_one_of_the_nine_winds) {
    const std::vector<std::string> flown{"calm",
                                         "across from the left",
                                         "across from the right",
                                         "ahead",
                                         "behind",
                                         "quartering ahead from the left",
                                         "quartering ahead from the right",
                                         "behind and across from the left",
                                         "behind and across from the right"};
    const std::vector<CornerWind> all = corner_winds();
    std::size_t covered = 0;
    for (const CornerWind& w : all) {
        const bool is_flown = std::find(flown.begin(), flown.end(), w.name) != flown.end();
        check(is_flown, std::string(w.name) + " is flown for her");
        covered += is_flown ? 1U : 0U;
    }
    std::printf("  %zu winds: %zu flown for the PA-28, none left out\n", all.size(), covered);
    check(all.size() == 9 && covered == 9 && flown.size() == 9,
          "nine winds, nine flown: " + std::to_string(all.size()) + ", " +
              std::to_string(covered));
}

GLIDESLOPE_TEST(the_pa28s_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_corner_of_its_gate_in_calm_air) {
    lands_from_every_corner_in("calm", "pa28");
}

GLIDESLOPE_TEST(the_pa28s_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_corner_of_its_gate_in_the_most_crosswind_from_the_left) {
    lands_from_every_corner_in("across from the left", "pa28");
}

GLIDESLOPE_TEST(the_pa28s_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_corner_of_its_gate_in_the_most_crosswind_from_the_right) {
    lands_from_every_corner_in("across from the right", "pa28");
}

GLIDESLOPE_TEST(the_pa28s_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_corner_of_its_gate_in_the_most_headwind) {
    lands_from_every_corner_in("ahead", "pa28");
}

GLIDESLOPE_TEST(the_pa28s_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_corner_of_its_gate_in_the_most_tailwind) {
    lands_from_every_corner_in("behind", "pa28");
}

GLIDESLOPE_TEST(the_pa28s_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_corner_of_its_gate_in_its_most_wind_quartering_ahead_from_the_left) {
    lands_from_every_corner_in("quartering ahead from the left", "pa28");
}

GLIDESLOPE_TEST(the_pa28s_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_corner_of_its_gate_in_its_most_wind_quartering_ahead_from_the_right) {
    lands_from_every_corner_in("quartering ahead from the right", "pa28");
}

GLIDESLOPE_TEST(the_pa28s_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_corner_of_its_gate_with_the_most_wind_behind_and_across_from_the_left) {
    lands_from_every_corner_in("behind and across from the left", "pa28");
}

GLIDESLOPE_TEST(the_pa28s_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_corner_of_its_gate_with_the_most_wind_behind_and_across_from_the_right) {
    lands_from_every_corner_in("behind and across from the right", "pa28");
}

// **And the J-3 Cub's, from the same gate, in every one of its nine winds**
// (at her own reference speed). **Her corners' coverage, asserted**: every
// one of the gate's winds is flown for her, and none is left out; and in
// the most headwind, flown in two halves, every one of the 32 corners is in
// one half and only one - her slowest in the first, her fastest in the
// second, as the halves' names say.
GLIDESLOPE_TEST(the_j3cubs_corner_landings_are_flown_in_every_one_of_the_nine_winds) {
    const std::vector<std::string> flown{"calm",
                                         "across from the left",
                                         "across from the right",
                                         "ahead",
                                         "behind",
                                         "quartering ahead from the left",
                                         "quartering ahead from the right",
                                         "behind and across from the left",
                                         "behind and across from the right"};
    const double most_across =
        glideslope::sim::learnt_gate_most_crosswind_kts(*the_policy("j3cub"));
    check(most_across == 12.0, "her gate's crosswind is her demonstrated 12 kt: " +
                                   std::to_string(most_across));
    const std::vector<CornerWind> all = corner_winds(most_across);
    std::size_t covered = 0;
    for (const CornerWind& w : all) {
        const bool is_flown = std::find(flown.begin(), flown.end(), w.name) != flown.end();
        check(is_flown, std::string(w.name) + " is flown for her");
        check(std::abs(w.across_kts) <= most_across,
              std::string(w.name) + " is within her 12 kt across");
        covered += is_flown ? 1U : 0U;
    }
    std::printf("  %zu winds: %zu flown for the J-3 Cub, none left out; at most %.1f kt across\n",
                all.size(), covered, most_across);
    check(all.size() == 9 && covered == 9 && flown.size() == 9,
          "nine winds, nine flown: " + std::to_string(all.size()) + ", " +
              std::to_string(covered));
    // The headwind's halves: the space, 32 corners, stated here, not read
    // from the halves.
    constexpr int corners_there = 32;
    std::size_t once = 0;
    for (int corner = 0; corner < corners_there; ++corner) {
        const bool fast = (corner & (1 << 4)) != 0;
        const bool in_slow = cub_headwind_slow.first <= corner && corner < cub_headwind_slow.end;
        const bool in_fast = cub_headwind_fast.first <= corner && corner < cub_headwind_fast.end;
        check(in_slow != in_fast, "corner " + std::to_string(corner) + " is in one half: " +
                                      (in_slow ? "slow " : "") + (in_fast ? "fast" : ""));
        check(in_fast == fast, "corner " + std::to_string(corner) + " is in the half of its speed");
        once += (in_slow != in_fast) ? 1U : 0U;
    }
    std::printf("  in the most headwind, %zu of %d corners each in one half: %d to %d slow, "
                "%d to %d fast\n",
                once, corners_there, cub_headwind_slow.first, cub_headwind_slow.end - 1,
                cub_headwind_fast.first, cub_headwind_fast.end - 1);
    check(once == corners_there, "every corner of the headwind's in one half: " +
                                     std::to_string(once) + " of 32");
}

// **Her gate admits no more crosswind than she was demonstrated in**: the
// J-3 Cub's 12 kt (assets/figures/j3cub.xml), not the gate's 15. At the
// gate's middle in 13 kt across from either side she is refused for the
// wind, and in 11.5 admitted; a PA-28, demonstrated in 17, is admitted in
// 13 - her gate is training's 15.
GLIDESLOPE_TEST(a_j3cub_in_13_kt_across_is_refused_by_her_learnt_landings_gate_and_a_pa28_is_not) {
    const Runway runway = a_runway();
    struct Case {
        const char* model;
        double across_kts;
        bool admitted;
    };
    const std::vector<Case> cases{{"j3cub", 13.0, false}, {"j3cub", -13.0, false},
                                  {"j3cub", 11.5, true},  {"j3cub", -11.5, true},
                                  {"pa28", 13.0, true},   {"pa28", -13.0, true}};
    std::size_t walked = 0;
    for (const Case& c : cases) {
        const auto policy = the_policy(c.model);
        const double h = runway.heading_deg / degrees;
        const double cross = c.across_kts * 0.514444;
        glideslope::sim::Conditions conditions;
        conditions.wind_north_mps = cross * std::cos(h + 3.14159265358979323846 / 2.0);
        conditions.wind_east_mps = cross * std::sin(h + 3.14159265358979323846 / 2.0);
        const double out_m = (glideslope::sim::LearntGate::nearest_m +
                              glideslope::sim::LearntGate::furthest_m) /
                             2.0;
        auto aircraft =
            placed(c.model, runway, *policy, out_m, 0.0, 0.0, 0.0, policy->vref_kts,
                   policy->flaps, std::make_shared<glideslope::sim::SteadyWeather>(conditions));
        // A tenth of a second flown as trimmed, so that the wind has blown
        // on her: it is applied in her steps, and the gate judges it as her
        // instruments estimate it.
        const Controls trimmed = glideslope::sim::trimmed_controls(*aircraft);
        for (int step = 0; step < steps_per_second / 10; ++step) {
            aircraft->set_controls(trimmed);
            aircraft->step();
        }
        const std::string why = glideslope::sim::outside_learnt_gate(*aircraft, runway, *policy);
        std::printf("  %s in %+.1f kt across: %s\n", c.model, c.across_kts,
                    why.empty() ? "at the gate" : why.c_str());
        if (c.admitted) {
            check(why.empty(), std::string(c.model) + " is at the gate: " + why);
        } else {
            check(why.find("kt of crosswind; the gate is within 12") != std::string::npos,
                  std::string(c.model) + " is refused for the crosswind: " + why);
        }
        ++walked;
    }
    check(walked == cases.size() && walked == 6, "every case: " + std::to_string(walked));
}

GLIDESLOPE_TEST(the_j3cubs_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_corner_of_its_gate_in_calm_air) {
    lands_from_every_corner_in("calm", "j3cub");
}

GLIDESLOPE_TEST(the_j3cubs_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_corner_of_its_gate_in_the_most_crosswind_from_the_left) {
    lands_from_every_corner_in("across from the left", "j3cub");
}

GLIDESLOPE_TEST(the_j3cubs_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_corner_of_its_gate_in_the_most_crosswind_from_the_right) {
    lands_from_every_corner_in("across from the right", "j3cub");
}

// In the most headwind, in halves (`cub_headwind_slow` and `_fast`).
GLIDESLOPE_TEST(the_j3cubs_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_slow_corner_of_its_gate_in_the_most_headwind) {
    lands_from_every_corner_in("ahead", "j3cub", cub_headwind_slow);
}

GLIDESLOPE_TEST(the_j3cubs_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_fast_corner_of_its_gate_in_the_most_headwind) {
    lands_from_every_corner_in("ahead", "j3cub", cub_headwind_fast);
}

GLIDESLOPE_TEST(the_j3cubs_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_corner_of_its_gate_in_the_most_tailwind) {
    lands_from_every_corner_in("behind", "j3cub");
}

GLIDESLOPE_TEST(the_j3cubs_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_corner_of_its_gate_in_its_most_wind_quartering_ahead_from_the_left) {
    lands_from_every_corner_in("quartering ahead from the left", "j3cub");
}

GLIDESLOPE_TEST(the_j3cubs_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_corner_of_its_gate_in_its_most_wind_quartering_ahead_from_the_right) {
    lands_from_every_corner_in("quartering ahead from the right", "j3cub");
}

GLIDESLOPE_TEST(the_j3cubs_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_corner_of_its_gate_with_the_most_wind_behind_and_across_from_the_left) {
    lands_from_every_corner_in("behind and across from the left", "j3cub");
}

GLIDESLOPE_TEST(the_j3cubs_learnt_landing_is_stabilized_by_500_ft_and_lands_within_its_limits_from_every_corner_of_its_gate_with_the_most_wind_behind_and_across_from_the_right) {
    lands_from_every_corner_in("behind and across from the right", "j3cub");
}

GLIDESLOPE_TEST(the_learnt_policy_lands_within_its_margin_from_every_corner_of_its_gate_with_5_kt_behind_and_5_across_from_the_left) {
    lands_inside_the_quarter(5.0, {});
}

GLIDESLOPE_TEST(the_learnt_policy_lands_within_its_margin_from_every_corner_of_its_gate_with_5_kt_behind_and_7_5_across_from_the_left) {
    lands_inside_the_quarter(7.5, {});
}

GLIDESLOPE_TEST(the_learnt_policy_lands_within_its_margin_from_every_corner_of_its_gate_with_5_kt_behind_and_10_across_from_the_left) {
    lands_inside_the_quarter(10.0, {});
}

GLIDESLOPE_TEST(the_learnt_policy_lands_within_its_margin_from_every_corner_of_its_gate_with_5_kt_behind_and_12_5_across_from_the_left) {
    lands_inside_the_quarter(12.5, {});
}

// **From the held-out starts it once touched short from, in headwinds, it
// lands past the threshold.** The policy of 2026-10-20, flown on the C172P
// as she has flown since 2026-10-23, touched down before the threshold from
// five of the starts checkpoints are chosen on (tools/rl/landing.py's
// `held_out_starts`, drawn with seed 20260930): number 27 with 75 lb a tank,
// and numbers 10, 24, 27 and 31 with 100 - every one 9.6 to 13.1 kt ahead,
// outside the gate's 8 kt of then. The gate now admits 15 kt ahead
// (sim::LearntGate). Each is placed as landing.py places it - its distance
// out, across, off the glidepath and off the heading, at the reference speed,
// in its steady wind - found at the gate by the simulation's own check, and
// flown by the simulation's learnt lander: each touches down past the
// threshold within the verification's limits, and is stopped on the runway.
// The values are landing.py's to the last digit, printed by repr. **Number
// 31, 1.65 miles out, is outside the gate since 2026-11-04** (1.7 miles at
// the nearest; sim::LearntGate says why): refused there, it is flown with its
// approach the policy's, as trained, and named; the other four as a session
// flies them, the approach autopilot's to 35 ft.
GLIDESLOPE_TEST(the_learnt_policy_lands_past_the_threshold_from_the_held_out_starts_it_once_touched_short_from_in_headwinds) {
    const auto policy = the_policy();
    const Runway runway = a_runway();
    struct HeldOut {
        int number;
        double fuel_lbs; // in each tank
        double out_m, across_m, high_m, heading_deg, cross_kts, head_kts;
    };
    const std::vector<HeldOut> all{
        {27, 75.0, 3284.9421335702687, 15.936903562790135, -18.30007880704857,
         -1.5295960066939873, -5.284382556014081, 13.08760188181218},
        {10, 100.0, 3784.776822933149, -43.62727059295788, -4.711701866498995,
         0.7680880169915145, 1.5120277570998955, 9.573169437895107},
        {24, 100.0, 4417.250759737752, -6.235542566529716, -12.781757434921865,
         0.12082166140353845, 5.053568642184058, 12.019828868130277},
        {27, 100.0, 3284.9421335702687, 15.936903562790135, -18.30007880704857,
         -1.5295960066939873, -5.284382556014081, 13.08760188181218},
        {31, 100.0, 3063.1176084387725, -23.459628920321933, -12.164981831852293,
         2.29133429650636, 0.9357280741583122, 11.24447552869963},
    };
    std::size_t flown = 0;
    std::size_t over_old_gate = 0;
    std::size_t named = 0;
    double least_along = 1e9;
    std::vector<std::string> failures;
    for (const HeldOut& c : all) {
        const double h = runway.heading_deg / degrees;
        glideslope::sim::Conditions conditions;
        conditions.wind_north_mps = (c.cross_kts * std::cos(h + 3.14159265358979323846 / 2.0) -
                                     c.head_kts * std::cos(h)) * 0.514444;
        conditions.wind_east_mps = (c.cross_kts * std::sin(h + 3.14159265358979323846 / 2.0) -
                                    c.head_kts * std::sin(h)) * 0.514444;
        auto aircraft = placed("c172p", runway, *policy, c.out_m, c.across_m, c.high_m,
                               c.heading_deg, policy->vref_kts, policy->flaps,
                               std::make_shared<glideslope::sim::SteadyWeather>(conditions),
                               c.fuel_lbs);
        char name[160];
        std::snprintf(name, sizeof name, "held out %d, %.0f lb a tank, %.1f kt ahead, %+.1f across",
                      c.number, c.fuel_lbs, c.head_kts, c.cross_kts);
        const std::string why = glideslope::sim::outside_learnt_gate(*aircraft, runway, *policy);
        const bool inside = c.out_m >= glideslope::sim::LearntGate::nearest_m;
        if (inside) {
            check(why.empty(), std::string(name) + " is at the gate: " + why);
        } else {
            check(why.find("miles out; the gate is") != std::string::npos,
                  std::string(name) + " is refused for its distance: " + why);
            ++named;
        }
        over_old_gate += c.head_kts > 8.05 ? 1U : 0U;
        LearntLander lander(*aircraft, runway, policy, speeds(),
                            inside ? LearntLander::Approach::autopilot
                                   : LearntLander::Approach::policy);
        Landing l;
        AfterTouch after;
        for (long tick = 0; tick < 420L * steps_per_second; ++tick) {
            aircraft->set_controls(lander.fly());
            aircraft->step();
            if (lander.touched()) {
                after.see(*aircraft, tick, l);
            } else if (tick >= 300L * steps_per_second) {
                break;
            }
            if (lander.stage() == LearntLander::Stage::stopped) {
                l.stopped = true;
                l.stopped_along_m = -lander.rollout().along_m();
                l.stopped_across_m = lander.rollout().across_m();
                break;
            }
        }
        l.touched = lander.touched();
        l.sink_fpm = lander.touchdown_sink_fpm();
        l.across_m = lander.touchdown_across_m();
        l.along_m = lander.touchdown_along_m();
        l.decisions = lander.decisions();
        ++flown;
        print(name, l);
        least_along = std::min(least_along, l.along_m);
        std::vector<std::string> wrong = short_of_the_limits(l);
        for (const std::string& w : not_stopped_on_the_runway(l)) {
            wrong.push_back(w);
        }
        if (!wrong.empty()) {
            std::string text = name;
            for (const std::string& w : wrong) {
                text += "; " + w;
            }
            failures.push_back(text);
        }
    }
    std::printf("%zu of %zu held-out starts in headwinds within the limits; the least %.0f m "
                "past the threshold\n",
                flown - failures.size(), flown, least_along);
    check(all.size() == 5 && flown == 5, "the five starts flown: " + std::to_string(flown));
    check(over_old_gate == 5, "every one over the old gate's 8 kt ahead: " +
                                  std::to_string(over_old_gate) + " of 5");
    check(named == 1, "one outside the gate, number 31, named: " + std::to_string(named));
    none_wrong(failures, flown, "held-out landings in headwinds fell short");
}

// **The learnt landing is judged by the stabilized-approach gate, and meets
// it** (sim::StabilizedApproach, LearntLander::unstabilized). Built at one of
// its gate's fast corners - 2.4 miles out, 60 m right, 20 m high, 5 degrees
// off, 8 kt over its speed, calm - and handed over as an AI approach offered
// the learnt landing is (`Controller::to_ai_approach` with a policy): the
// gate never finds her unstabilized for its two seconds running, she never
// goes around, and the learnt landing lands and stops her. The policy
// trained before 2026-10-10 passed 500 ft 33 kt fast from here.
GLIDESLOPE_TEST(the_learnt_landing_at_a_fast_corner_of_its_gate_is_stabilized_by_500_ft_and_not_sent_round) {
    using Gate = glideslope::sim::LearntGate;
    const auto policy = the_policy();
    const Runway runway = a_runway();
    auto aircraft = placed("c172p", runway, *policy, Gate::furthest_m - 5.0,
                           Gate::most_across_m - 0.5, Gate::most_off_glidepath_m - 0.5,
                           Gate::most_off_heading_deg - 0.1,
                           policy->vref_kts + Gate::most_over_vref_kts - 0.2, policy->flaps);
    check(glideslope::sim::outside_learnt_gate(*aircraft, runway, *policy).empty(),
          "she is at the gate");
    glideslope::sim::Controller controller(*aircraft, glideslope::sim::trimmed_controls(*aircraft));
    controller.to_ai_approach(runway, speeds(), policy);
    bool handed = false;
    double most_unstable_s = 0.0;
    bool went_around = false;
    bool stopped = false;
    for (long tick = 0; tick < 420L * steps_per_second && !stopped; ++tick) {
        aircraft->set_controls(controller.fly());
        aircraft->step();
        const LearntLander* l = controller.learnt();
        handed = handed || l != nullptr;
        if (l != nullptr) {
            most_unstable_s = std::max(most_unstable_s, l->most_unstable_s());
        }
        went_around = went_around || controller.circuit() != nullptr ||
                      (controller.lander() != nullptr &&
                       controller.lander()->stage() == glideslope::sim::Lander::Stage::go_around);
        stopped = l != nullptr && l->stage() == LearntLander::Stage::stopped;
    }
    std::printf("  unstabilized %.2f s running at most; %s, %s\n", most_unstable_s,
                went_around ? "WENT AROUND" : "no go-around",
                stopped ? "stopped by the learnt landing" : "NOT STOPPED");
    check(handed, "she was handed to the learnt landing at its gate");
    check(most_unstable_s < glideslope::sim::StabilizedApproach::sustained_s,
          "stabilized: never unstabilized for the gate's two seconds running");
    check(!went_around, "the learnt landing was not sent round");
    check(controller.unstable_go_arounds() == 0, "no go-around counted for the gate");
    check(stopped, "the learnt landing stopped her");
}

namespace {

// **Wind shear**: calm until `sheared` is set, then a steady headwind down
// the runway - the test sets it when she is below 400 ft.
class ShearWeather : public glideslope::sim::Weather {
public:
    ShearWeather(const Runway& runway, double headwind_kts) {
        const double h = runway.heading_deg / degrees;
        const double head = headwind_kts * 0.514444;
        shear_.wind_north_mps = -head * std::cos(h);
        shear_.wind_east_mps = -head * std::sin(h);
    }
    glideslope::sim::Conditions at(double, double, double, double) override {
        return sheared ? shear_ : calm_;
    }
    bool sheared = false;

private:
    glideslope::sim::Conditions calm_;
    glideslope::sim::Conditions shear_;
};

} // namespace

// **The gate sends the learnt landing round when it is not stabilized**:
// built explicitly, by wind shear. Handed the learnt landing in calm air at
// the middle of its gate, at 400 ft she meets 25 kt of headwind at once - her
// airspeed jumps 25 kt, past the gate's +10 - and the gate, judging her as it
// judges the approach autopilot, sends her round with the reason ("kt fast"),
// counted as a go-around for the gate, and the go-around's circuit takes her.
// **Seen to fail** with the exemption put back (controller.cpp not asking
// LearntLander::unstabilized): no go-around, landed.
GLIDESLOPE_TEST(a_learnt_landing_not_stabilized_below_500_ft_is_sent_round_by_the_gate) {
    const auto policy = the_policy();
    const Runway runway = a_runway();
    auto weather = std::make_shared<ShearWeather>(runway, 25.0);
    auto aircraft = placed("c172p", runway, *policy, 2.0 * metres_per_nm, 0.0, 0.0, 0.0,
                           policy->vref_kts, policy->flaps, weather);
    check(glideslope::sim::outside_learnt_gate(*aircraft, runway, *policy).empty(),
          "she is at the gate");
    glideslope::sim::Controller controller(*aircraft, glideslope::sim::trimmed_controls(*aircraft));
    controller.to_ai_approach(runway, speeds(), policy);
    bool handed = false;
    bool touched = false;
    std::string why;
    for (long tick = 0; tick < 300L * steps_per_second && why.empty() && !touched; ++tick) {
        aircraft->set_controls(controller.fly());
        aircraft->step();
        const LearntLander* l = controller.learnt();
        handed = handed || l != nullptr;
        if (l != nullptr && !weather->sheared && l->rollout().above_m() * feet_per_metre < 400.0) {
            weather->sheared = true;
        }
        touched = l != nullptr && l->touched();
        if (controller.lander() != nullptr &&
            controller.lander()->stage() == glideslope::sim::Lander::Stage::go_around) {
            why = controller.lander()->why_gone_around();
        }
    }
    std::printf("  sheared %s; %s\n", weather->sheared ? "at 400 ft" : "NEVER",
                why.empty() ? (touched ? "LANDED" : "NOT GONE AROUND") : ("sent round: " + why).c_str());
    check(handed, "she was handed to the learnt landing at its gate");
    check(weather->sheared, "the shear was met below 500 ft");
    check(!touched, "not landed");
    check(why.find("kt fast") != std::string::npos, "sent round for her speed: " + why);
    check(controller.unstable_go_arounds() == 1, "counted as the gate's go-around");
}

// **And once the policy has her, below 35 ft, the gate still judges her**
// (LearntLander::unstabilized, the policy's part): built on a runway 450 m
// long, whose touchdown zone ends a third of the way along, at 150 m. The
// approach autopilot aims at half the zone and is stabilized; the policy,
// aiming at its own 300 m, floats in its round out until her path down the
// glidepath would meet the runway past the zone - for the gate's two
// seconds running, all of them after the policy took her - and the
// controller sends her round for it, counted as the gate's go-around.
// Measured 2026-11-04: unstabilized from about 20 ft, sent round at 8.6
// (flown on, she touches at 160 m). **Seen to fail** with the policy's part
// of the judging taken out (learnt.cpp never setting `unstabilized_` once
// the policy has her): landed.
GLIDESLOPE_TEST(a_learnt_landing_bound_past_the_touchdown_zone_after_the_policy_has_her_is_sent_round_by_the_gate) {
    const auto policy = the_policy();
    Runway runway = a_runway();
    runway.length_m = 450.0;
    auto aircraft = placed("c172p", runway, *policy, 2.0 * metres_per_nm, 0.0, 0.0, 0.0,
                           policy->vref_kts, policy->flaps);
    check(glideslope::sim::outside_learnt_gate(*aircraft, runway, *policy).empty(),
          "she is at the gate");
    glideslope::sim::Controller controller(*aircraft, glideslope::sim::trimmed_controls(*aircraft));
    controller.to_ai_approach(runway, speeds(), policy);
    bool handed = false;
    bool touched = false;
    double lowest_unjudged_ft = 1e9; // the lowest she was flown with no reason to go round
    double sent_ft = -1.0;
    std::string why;
    for (long tick = 0; tick < 300L * steps_per_second && why.empty() && !touched; ++tick) {
        aircraft->set_controls(controller.fly());
        aircraft->step();
        const LearntLander* l = controller.learnt();
        handed = handed || l != nullptr;
        if (l != nullptr) {
            touched = l->touched();
            if (l->unstabilized().empty()) {
                lowest_unjudged_ft =
                    std::min(lowest_unjudged_ft, l->rollout().above_m() * feet_per_metre);
            }
        }
        if (controller.lander() != nullptr &&
            controller.lander()->stage() == glideslope::sim::Lander::Stage::go_around) {
            why = controller.lander()->why_gone_around();
            sent_ft = controller.lander()->above_m() * feet_per_metre;
        }
    }
    std::printf("  flown unjudged down to %.1f ft; %s at %.1f ft\n", lowest_unjudged_ft,
                why.empty() ? (touched ? "LANDED" : "NOT GONE AROUND") : ("sent round: " + why).c_str(),
                sent_ft);
    check(handed, "she was handed to the learnt landing at its gate");
    check(!touched, "not landed");
    check(why.find("touchdown zone") != std::string::npos,
          "sent round for where she would touch: " + why);
    check(sent_ft >= 0.0 && sent_ft < glideslope::sim::LearntLander::policy_takes_her_ft &&
              lowest_unjudged_ft < glideslope::sim::LearntLander::policy_takes_her_ft,
          "sent round below the height the policy takes her at, the policy flying her there");
    check(controller.unstable_go_arounds() == 1, "counted as the gate's go-around");
}

// **An AI's approach is handed to the learnt landing at its gate, and only
// there**: the C172P started three miles out on final - outside the gate -
// trimmed at its approach speed, given to the approach autopilot with the
// learnt landing to hand to (`Controller::to_ai_approach` with a policy, how
// the server's own AI aircraft are landed). The approach autopilot must fly
// her into the gate and hand her over inside it - between 1.7 and 2.4 miles
// out - and the learnt landing must touch her down within its limits and
// stop her on the runway. The same approach given no policy is never handed
// over: the approach autopilot lands her itself.
GLIDESLOPE_TEST(an_ai_approach_is_handed_to_the_learnt_landing_inside_its_gate_and_landed_within_its_limits) {
    const auto policy = the_policy();
    const Runway runway = a_runway();
    std::size_t flown = 0;
    for (const bool offered : {true, false}) {
        auto aircraft =
            std::make_unique<glideslope::sim::Aircraft>(data() / "jsbsim", policy->aircraft);
        aircraft->set_terrain(std::make_shared<glideslope::sim::FunctionTerrain>(
            [](double, double) { return 0.0; }, [](double, double) { return false; }));
        aircraft->initialize(glideslope::sim::final_approach_start(
            runway, 3.0 * metres_per_nm, speeds().vref_kts, speeds().flap, speeds().aim_m, 3.0));
        glideslope::sim::Controller controller(*aircraft,
                                               glideslope::sim::trimmed_controls(*aircraft));
        if (offered) {
            controller.to_ai_approach(runway, speeds(), policy);
        } else {
            controller.to_ai_approach(runway, speeds());
        }
        std::optional<double> handed_out_m;
        Landing out;
        AfterTouch after;
        bool stopped = false;
        for (long tick = 0; tick < 420L * steps_per_second && !stopped; ++tick) {
            aircraft->set_controls(controller.fly());
            aircraft->step();
            const LearntLander* l = controller.learnt();
            if (l != nullptr && !handed_out_m) {
                const glideslope::sim::AircraftState s = aircraft->state();
                const double north = (s.latitude_deg - runway.threshold_lat_deg) *
                                     metres_per_degree_latitude(runway.threshold_lat_deg);
                const double east = (s.longitude_deg - runway.threshold_lon_deg) *
                                    metres_per_degree_longitude(runway.threshold_lat_deg);
                const double h = runway.heading_deg / degrees;
                handed_out_m = -(north * std::cos(h) + east * std::sin(h));
                check(tick > 0, "she was not handed over on the first step, outside the gate");
            }
            if (l != nullptr && l->touched()) {
                after.see(*aircraft, tick, out);
                out.touched = true;
                out.sink_fpm = l->touchdown_sink_fpm();
                out.across_m = l->touchdown_across_m();
                out.along_m = l->touchdown_along_m();
            }
            if (l != nullptr && l->stage() == LearntLander::Stage::stopped) {
                stopped = true;
                out.stopped = true;
                out.stopped_along_m = -l->rollout().along_m();
                out.stopped_across_m = l->rollout().across_m();
                out.decisions = l->decisions();
            }
            if (!offered && controller.lander() != nullptr &&
                controller.lander()->stage() == glideslope::sim::Lander::Stage::stopped) {
                stopped = true;
            }
        }
        ++flown;
        if (!offered) {
            check(!handed_out_m, "an approach given no learnt landing is never handed to one");
            check(stopped, "and the approach autopilot stopped her itself");
            continue;
        }
        check(handed_out_m.has_value(), "the approach was handed to the learnt landing");
        if (!handed_out_m) {
            continue;
        }
        std::printf("  handed over %.2f miles out\n", *handed_out_m / metres_per_nm);
        check(*handed_out_m <= glideslope::sim::LearntGate::furthest_m + 1.0 &&
                  *handed_out_m >= glideslope::sim::LearntGate::nearest_m,
              "handed over inside the gate, not " +
                  std::to_string(*handed_out_m / metres_per_nm) + " miles out");
        print("an AI's approach handed over at the gate", out);
        check(stopped, "the learnt landing stopped her");
        std::vector<std::string> wrong = short_of_the_limits(out);
        for (const std::string& w : not_stopped_on_the_runway(out)) {
            wrong.push_back(w);
        }
        std::vector<std::string> failures;
        if (!wrong.empty()) {
            std::string text = "an AI's approach handed over at the gate:";
            for (const std::string& w : wrong) {
                text += " " + w + ";";
            }
            failures.push_back(text);
        }
        none_wrong(failures, 1, "landings fell short");
    }
    check(flown == 2, "both approaches were flown, offered the learnt landing and not");
}

// **A player put on final with no distance said starts where her gate holds
// her thirty seconds left alone** (sim::learnt_gate_start_m): inside the
// gate, and short of its near edge after thirty seconds at the fastest it
// admits (vref + 8 kt). Every aircraft with a learnt landing: the catalogue
// walked whole, each one's landing looked for as a session looks for it,
// and those walked counted against the learnt landings in the data
// (rl/NAME-landing.txt), so that one added and not walked fails.
GLIDESLOPE_TEST(every_learnt_landings_default_start_on_final_is_inside_its_gate_and_still_inside_it_thirty_seconds_later_at_its_fastest) {
    using glideslope::sim::LearntGate;
    using glideslope::sim::LearntGateStart;
    constexpr double mps_per_kt = 1852.0 / 3600.0;
    std::size_t walked = 0;
    for (const glideslope::sim::CatalogueEntry& entry : glideslope::sim::read_catalogue(data())) {
        const std::string& model = entry.model;
        const auto policy = glideslope::sim::learnt_landing(data(), model);
        if (!policy) {
            continue;
        }
        const double start_m = glideslope::sim::learnt_gate_start_m(*policy);
        const double fastest_m =
            (policy->vref_kts + LearntGate::most_over_vref_kts) * mps_per_kt *
            LearntGateStart::held_s;
        const double at_vref_m = policy->vref_kts * mps_per_kt * LearntGateStart::held_s;
        std::printf("  %s: starts %.3f miles out; 30 s later %.0f m short of the near edge at "
                    "vref, %.0f at its fastest\n",
                    model.c_str(), start_m / 1852.0, start_m - at_vref_m - LearntGate::nearest_m,
                    start_m - fastest_m - LearntGate::nearest_m);
        check(start_m > LearntGate::nearest_m && start_m < LearntGate::furthest_m,
              model + " starts inside the gate");
        check(start_m - fastest_m > LearntGate::nearest_m,
              model + " is still inside it thirty seconds later at its fastest");
        ++walked;
    }
    std::size_t files = 0;
    const std::string suffix = "-landing.txt";
    for (const auto& file : std::filesystem::directory_iterator(data() / "rl")) {
        const std::string name = file.path().filename().string();
        if (name.size() > suffix.size() &&
            name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0) {
            ++files;
        }
    }
    std::printf("  %zu aircraft with a learnt landing walked of %zu in the data\n", walked,
                files);
    check(walked == files && walked > 0,
          "every learnt landing in the data walked: " + std::to_string(walked) + " of " +
              std::to_string(files));
}

// **The turn on final, every way it comes and the bound on it**
// (sim::turn_on_final): one ahead within three miles, flying, on her final,
// not long on it, holds the next; three miles on, landed, gone around, off
// the final or waited out lets her by - each at its edge and just inside it.
// One mile on is not three: a rule of a mile fails here.
GLIDESLOPE_TEST(the_next_player_on_final_waits_until_the_one_ahead_is_three_miles_on_landed_gone_around_off_the_final_or_waited_out) {
    using glideslope::sim::AheadOnFinal;
    using glideslope::sim::TurnOnFinal;
    using glideslope::sim::TurnOnFinalRule;
    const auto holding = [] {
        AheadOnFinal a;
        a.from_start_m = 1000.0;
        a.height_above_ground_ft = 500.0;
        a.above_her_start_ft = -200.0;
        a.across_m = 10.0;
        a.on_final_s = 60.0;
        a.approach_kts = 59.8;
        return a;
    };
    std::size_t cases = 0;
    const auto expect = [&](const AheadOnFinal& a, TurnOnFinal want, const std::string& what) {
        ++cases;
        check(glideslope::sim::turn_on_final(a) == want,
              what + ": " + glideslope::sim::said(glideslope::sim::turn_on_final(a)) +
                  ", wanted " + glideslope::sim::said(want));
    };
    expect(holding(), TurnOnFinal::holds, "on final, a kilometre on");
    AheadOnFinal a = holding();
    a.from_start_m = 1852.0;
    expect(a, TurnOnFinal::holds, "one mile on");
    a.from_start_m = TurnOnFinalRule::in_trail_m - 1.0;
    expect(a, TurnOnFinal::holds, "just short of three miles on");
    a.from_start_m = TurnOnFinalRule::in_trail_m;
    expect(a, TurnOnFinal::three_miles_on, "three miles on");
    a = holding();
    a.height_above_ground_ft = 5.0;
    expect(a, TurnOnFinal::landed, "5 ft over the ground");
    a.height_above_ground_ft = 5.5;
    expect(a, TurnOnFinal::holds, "5.5 ft over it");
    a = holding();
    a.above_her_start_ft = 100.0;
    expect(a, TurnOnFinal::gone_around, "100 ft over her start");
    a.above_her_start_ft = 99.0;
    expect(a, TurnOnFinal::holds, "99 ft over it");
    a = holding();
    a.across_m = -2778.0;
    expect(a, TurnOnFinal::left_final, "1.5 miles left of the final");
    a.across_m = 2700.0;
    expect(a, TurnOnFinal::holds, "2,700 m right of it");
    a = holding();
    a.on_final_s = glideslope::sim::longest_behind_s(59.8);
    a.from_start_m = 2778.0;
    expect(a, TurnOnFinal::waited_out, "on final as long as the bound, 1.5 miles on");
    a.on_final_s -= 1.0;
    expect(a, TurnOnFinal::holds, "a second short of it");
    // **Never on top of her**: past the bound, but within the lateral
    // minimum of where the next would start, she still holds.
    a = holding();
    a.on_final_s = glideslope::sim::longest_behind_s(59.8) + 600.0;
    a.from_start_m = 2700.0;
    expect(a, TurnOnFinal::holds, "ten minutes past the bound, 2,700 m on");
    a.from_start_m = 0.0;
    expect(a, TurnOnFinal::holds, "past the bound, over the start");
    // **The bound itself**: three miles at her approach speed and a minute.
    const double c172p_s = glideslope::sim::longest_behind_s(59.8);
    const double cub_s = glideslope::sim::longest_behind_s(42.9);
    std::printf("  %zu cases; the longest wait behind a C172P %.1f s, behind a J-3 Cub %.1f s\n",
                cases, c172p_s, cub_s);
    check(std::abs(c172p_s - 240.6) < 0.1, "behind a C172P at most 240.6 s");
    check(std::abs(cub_s - 311.7) < 0.1, "behind a J-3 Cub at most 311.7 s");
    check(cases == 14, "fourteen cases: " + std::to_string(cases));
}

// **The other end only into a wind her gate admits**
// (sim::learnt_gate_wind_refuses): at Sydney, 34L points 347.9 and 16R
// 167.9. A southerly of 10 kt (blowing north) is 9.8 kt behind on 34L,
// refused; 9.8 kt ahead on 16R, admitted. A northerly of 10 kt is the other
// way round. Calm is admitted on both; 5 kt straight behind is the edge.
GLIDESLOPE_TEST(a_runways_other_end_is_offered_only_into_a_wind_its_learnt_landings_gate_admits) {
    using glideslope::sim::learnt_gate_wind_refuses;
    const auto policy = the_policy("c172p");
    constexpr double mps = 0.514444;
    std::size_t cases = 0;
    const auto refused = [&](double heading, double north_kts, double east_kts) {
        ++cases;
        return learnt_gate_wind_refuses(policy.get(), heading, north_kts * mps, east_kts * mps);
    };
    const std::string southerly_34l = refused(347.9, 10.0, 0.0);
    std::printf("  southerly on 34L: %s\n", southerly_34l.c_str());
    check(southerly_34l.rfind("10 kt of tailwind", 0) == 0,
          "a southerly is refused on 34L for its tailwind: " + southerly_34l);
    check(refused(167.9, 10.0, 0.0).empty(), "a southerly is admitted on 16R, into it");
    check(refused(347.9, -10.0, 0.0).empty(), "a northerly is admitted on 34L, into it");
    check(!refused(167.9, -10.0, 0.0).empty(), "a northerly is refused on 16R");
    check(refused(347.9, 0.0, 0.0).empty(), "calm is admitted");
    const double h = 347.9 / 57.29577951308232;
    check(refused(347.9, 5.0 * std::cos(h), 5.0 * std::sin(h)).empty(),
          "5 kt straight behind is admitted, the edge");
    check(!refused(347.9, 5.2 * std::cos(h), 5.2 * std::sin(h)).empty(),
          "5.2 kt straight behind is refused");
    check(!refused(347.9 + 90.0, 16.0 * std::cos(h), 16.0 * std::sin(h)).empty(),
          "16 kt straight across is refused, past the gate's 15");
    check(cases == 8, "eight cases: " + std::to_string(cases));
}

// **Every aeroplane with a learnt landing, started on final crabbed into the
// wind, swept knot by knot across: her crosswind limit on final is the most
// in which she is at her gate thirty seconds on, and her figures say so.**
// Started as the server starts a player on final (frontend/server's on-final
// start): Sydney's 16R, where her gate holds her thirty seconds
// (sim::learnt_gate_start_m), at her learnt landing's vref with her landing
// flap, trimmed wings and all in the session's air - a METAR of 20 degrees
// and Q1015, as the server's wind-limit runs fly
// (server_on_final_wind_limits.cmake) - her true airspeed had from a trim
// down the runway, then started again crabbed by sim::on_final_crab_deg,
// held on what her trim found (sim::held_until_moved) and judged by her gate
// (sim::outside_learnt_gate) thirty seconds on. **Every whole knot** from
// calm to the most across her gate admits (sim::learnt_gate_most_crosswind_kts:
// 15, the Cub's 12), from the right (258) and from the left (078); her limit
// is the most up to which every knot held both ways, each at least 2 m
// inside the gate's 60 m across (LearntGateEdge::margin_m), so that no
// build's arithmetic - FMA or none - moves it a knot. It must be her
// on_final_crosswind_kts, and the next knot must fail one way, or hold
// inside the margin - unless the
// limit is her gate's own most. The catalogue walked whole and counted
// against the learnt landings in the data, and every run counted against
// the aeroplanes times the knots times two sides. **Not swept, and why**:
// one temperature and pressure, as the server's wind-limit runs (the limits
// are for the wind); no gusts; her model's own loading; 16R near sea level
// only; the ground flat at the runway's elevation (she is 700 ft over it);
// the server's 16-bit held controls (net::as_sent) not quantised here - the
// server's own runs at each limit and a knot past it check this sweep
// through the server itself.
// The gate's edge across, and the least a limit is kept from it either way.
struct LearntGateEdge {
    static constexpr double across_m = glideslope::sim::LearntGate::most_across_m;
    static constexpr double margin_m = 2.0;
};

GLIDESLOPE_TEST(every_learnt_landings_aeroplane_started_on_final_crabbed_is_at_her_gate_thirty_seconds_on_up_to_her_crosswind_limit_and_not_a_knot_past_it) {
    Runway runway;
    runway.name = "YSSY 16R";
    runway.threshold_lat_deg = -33.929401;
    runway.threshold_lon_deg = 151.171997;
    runway.elevation_ft = 8.0;
    runway.heading_deg = 167.9;
    runway.length_m = 3962.0;
    const double ground_m = runway.elevation_ft / feet_per_metre;
    // Why she is not at her gate thirty seconds on, started crabbed in a
    // wind `kts` from `from_deg`; empty where she is.
    const auto flown = [&](const std::string& model, const LearntPolicy& policy, int from_deg,
                           int kts, double& crab_deg, double& across_m) {
        char text[96];
        std::snprintf(text, sizeof text, "YSSY 111200Z %03d%02dKT 9999 FEW030 20/10 Q1015",
                      from_deg, kts);
        glideslope::world::WeatherReport report;
        report.surface.metar = glideslope::world::parse_metar(text);
        report.surface.latitude_deg = -33.9461;
        report.surface.longitude_deg = 151.1772;
        report.surface.elevation_m = ground_m;
        report.air_seed = glideslope::world::air_seed_of(report.surface.metar);
        const auto air =
            std::make_shared<glideslope::world::ReportedWeather>(report, nullptr, 0.0);
        auto aircraft = std::make_unique<glideslope::sim::Aircraft>(data() / "jsbsim", model);
        aircraft->set_terrain(std::make_shared<glideslope::sim::FunctionTerrain>(
            [ground_m](double, double) { return ground_m; },
            [](double, double) { return false; }));
        aircraft->set_weather(air);
        const auto speeds = glideslope::sim::landing_speeds(data(), model);
        check(speeds.has_value(), model + " has approach speeds");
        glideslope::sim::InitialConditions ic = glideslope::sim::final_approach_start(
            runway, glideslope::sim::learnt_gate_start_m(policy), policy.vref_kts, speeds->flap,
            speeds->aim_m, 3.0);
        ic.trim_lateral = true;
        aircraft->initialize(ic);
        const glideslope::sim::Conditions here =
            air->at(ic.latitude_deg, ic.longitude_deg, ic.altitude_ft / feet_per_metre, 0.0);
        crab_deg = glideslope::sim::on_final_crab_deg(runway.heading_deg, here.wind_north_mps,
                                                      here.wind_east_mps,
                                                      aircraft->property("velocities/vtrue-kts"));
        ic.heading_deg = runway.heading_deg + crab_deg;
        aircraft->initialize(ic);
        across_m = 0.0;
        if (std::string why = glideslope::sim::outside_learnt_gate(*aircraft, runway, policy);
            !why.empty()) {
            return "at her start: " + why;
        }
        const Controls held = glideslope::sim::held_until_moved(*aircraft);
        for (int i = 0; i < 30 * steps_per_second; ++i) {
            aircraft->set_controls(held);
            aircraft->step();
        }
        across_m = glideslope::sim::on_final(*aircraft, runway).across_m;
        return glideslope::sim::outside_learnt_gate(*aircraft, runway, policy);
    };
    std::size_t walked = 0;
    std::size_t runs = 0;
    std::size_t wanted = 0;
    std::vector<std::string> wrong;
    for (const glideslope::sim::CatalogueEntry& entry : glideslope::sim::read_catalogue(data())) {
        const std::string& model = entry.model;
        const auto policy = glideslope::sim::learnt_landing(data(), model);
        if (!policy) {
            continue;
        }
        const int most =
            static_cast<int>(glideslope::sim::learnt_gate_most_crosswind_kts(*policy));
        wanted += static_cast<std::size_t>(most + 1) * 2;
        int limit = -1;
        int first_failed = -1;
        // The most off the centreline either way at each knot, metres.
        std::vector<double> most_across_m;
        for (int kts = 0; kts <= most; ++kts) {
            bool held = true;
            double off_m = 0.0;
            for (const int from : {258, 78}) {
                double crab = 0.0;
                double across = 0.0;
                const std::string why = flown(model, *policy, from, kts, crab, across);
                ++runs;
                off_m = std::max(off_m, std::abs(across));
                std::printf("  %-6s %2d kt from %03d, crabbed %+5.2f degrees, %5.1f m off the "
                            "centreline: %s\n",
                            model.c_str(), kts, from, crab, across,
                            why.empty() ? "at the gate 30 s on" : why.c_str());
                held = held && why.empty();
            }
            most_across_m.push_back(off_m);
            // **Held with a margin**: at the gate, and at least margin_m
            // inside its edge across, so that no build's arithmetic (FMA or
            // none) moves her limit by a knot.
            held = held && off_m <= LearntGateEdge::across_m - LearntGateEdge::margin_m;
            if (first_failed < 0) {
                if (held) {
                    limit = kts;
                } else {
                    first_failed = kts;
                }
            }
        }
        // **Her margins**, recorded: inside the gate's edge at her limit, and
        // where she was a knot past it - at the gate within the margin, or
        // outside it.
        const double inside_m =
            limit >= 0 ? LearntGateEdge::across_m - most_across_m[static_cast<std::size_t>(limit)]
                       : 0.0;
        const double past_m =
            first_failed >= 0
                ? most_across_m[static_cast<std::size_t>(first_failed)] - LearntGateEdge::across_m
                : 0.0;
        std::printf("  %s: at the gate 30 s on, %.0f m inside its edge, up to %d kt across, "
                    "crabbed (%.1f m inside); a knot past, %.1f m %s it; her figures say %.0f\n",
                    model.c_str(), LearntGateEdge::margin_m, limit, inside_m, std::abs(past_m),
                    past_m > 0.0 ? "outside" : "inside", policy->on_final_crosswind_kts);
        if (static_cast<double>(limit) != policy->on_final_crosswind_kts) {
            wrong.push_back(model + " held to " + std::to_string(limit) +
                            " kt across, her figures say " +
                            std::to_string(policy->on_final_crosswind_kts));
        }
        if (limit < most && first_failed != limit + 1) {
            wrong.push_back(model + " was not out of the gate, or inside its margin, a knot past "
                                    "her limit");
        }
        ++walked;
    }
    std::size_t files = 0;
    const std::string suffix = "-landing.txt";
    for (const auto& file : std::filesystem::directory_iterator(data() / "rl")) {
        const std::string name = file.path().filename().string();
        if (name.size() > suffix.size() &&
            name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0) {
            ++files;
        }
    }
    std::printf("  %zu aeroplanes with a learnt landing walked of %zu in the data; %zu runs of "
                "%zu\n",
                walked, files, runs, wanted);
    check(walked == files && walked > 0,
          "every learnt landing in the data walked: " + std::to_string(walked) + " of " +
              std::to_string(files));
    check(runs == wanted && runs > 0,
          "every knot both ways flown: " + std::to_string(runs) + " of " +
              std::to_string(wanted));
    std::string text;
    for (const std::string& w : wrong) {
        text += " " + w + ";";
    }
    check(wrong.empty(), "each limit as measured, and a knot past it failing:" + text);
}
