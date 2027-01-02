#include "as_started.hpp"
#include "harness.hpp"

#include "platform/input.hpp"
#include "sim/aircraft.hpp"
#include "sim/catalogue.hpp"
#include "sim/terrain.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <memory>
#include <utility>
#include <filesystem>
#include <string>
#include <vector>

using glideslope::platform::Control;
using glideslope::platform::ControlMapper;
using glideslope::platform::KeyboardControls;
using glideslope::sim::Controls;
using glideslope::test::check;

namespace {

constexpr int steps_per_second = 120;
constexpr int key_count = 512;

std::filesystem::path data() {
    return std::filesystem::path(GLIDESLOPE_TEST_DATA_DIR).parent_path();
}

// The keys are kept in a plain array rather than a std::vector<bool>, which
// is bit-packed and has no bool* to hand to SDL's shape of interface.
struct Keys {
    bool held[key_count] = {};
    void down(SDL_Scancode code) { held[static_cast<std::size_t>(code)] = true; }
    void up(SDL_Scancode code) { held[static_cast<std::size_t>(code)] = false; }
};

// Where a lever gets to after `seconds` of a key being held.
double after(SDL_Scancode code, double from, double Controls::*lever, double seconds) {
    KeyboardControls keyboard;
    Controls c;
    c.*lever = from;
    Keys keys;
    keys.down(code);
    const int steps = static_cast<int>(seconds * steps_per_second);
    for (int i = 0; i < steps; ++i) {
        keyboard.apply(c, 1.0 / steps_per_second, keys.held, key_count);
    }
    return c.*lever;
}

// The aircraft's engine speed after flying `seconds` with these controls,
// starting from its catalogue start in the air.
double rpm_after(const std::string& id, const Controls& flying, double seconds,
                 double& kcas) {
    const auto entry = glideslope::sim::find_aircraft(data(), id);
    glideslope::sim::Aircraft aircraft(data() / "jsbsim", entry.model);
    glideslope::sim::InitialConditions ic;
    ic.latitude_deg = -33.9;
    ic.longitude_deg = 151.2;
    ic.altitude_ft = 5000.0;
    ic.airspeed_kts = entry.start_airspeed_kts;
    ic.engine_running = true;
    ic.gear = 0.0;
    aircraft.initialize(ic);
    const int steps = static_cast<int>(seconds * steps_per_second);
    for (int i = 0; i < steps; ++i) {
        aircraft.set_controls(flying);
        aircraft.step();
    }
    kcas = aircraft.state().airspeed_kts;
    return aircraft.property("propulsion/engine[0]/engine-rpm");
}

} // namespace

// **Every lever the keyboard names is moved by its keys, and stays where it
// is put.** A lever that sprang back when the key came up would be no use for
// leaning a mixture or coarsening a propeller.
GLIDESLOPE_TEST(the_keyboard_moves_every_lever_it_names_and_leaves_it_where_it_is_put) {
    struct Lever {
        std::string name;
        double Controls::*field;
        SDL_Scancode less;
        SDL_Scancode more;
    };
    const std::vector<Lever> levers{
        {"throttle", &Controls::throttle, SDL_SCANCODE_PAGEDOWN, SDL_SCANCODE_PAGEUP},
        {"mixture", &Controls::mixture, SDL_SCANCODE_COMMA, SDL_SCANCODE_PERIOD},
        {"propeller", &Controls::propeller, SDL_SCANCODE_LEFTBRACKET,
         SDL_SCANCODE_RIGHTBRACKET},
        {"speedbrake", &Controls::speedbrake, SDL_SCANCODE_SEMICOLON,
         SDL_SCANCODE_APOSTROPHE},
        {"reverse", &Controls::reverse, SDL_SCANCODE_BACKSLASH, SDL_SCANCODE_SLASH}};

    std::size_t walked = 0;
    for (const Lever& lever : levers) {
        // Down from the middle, and up from it, a second of holding each.
        const double down = after(lever.less, 0.5, lever.field, 1.0);
        const double up = after(lever.more, 0.5, lever.field, 1.0);
        check(down < 0.5, lever.name + " goes down: " + std::to_string(down));
        check(up > 0.5, lever.name + " goes up: " + std::to_string(up));

        // It stops at its ends rather than running past them.
        check(after(lever.less, 0.5, lever.field, 10.0) == 0.0,
              lever.name + " stops at nought");
        check(after(lever.more, 0.5, lever.field, 10.0) == 1.0,
              lever.name + " stops at one");

        // And it stays where it was put once the key comes up.
        KeyboardControls keyboard;
        Controls c;
        c.*lever.field = 0.5;
        Keys keys;
        keys.down(lever.more);
        for (int i = 0; i < steps_per_second; ++i) {
            keyboard.apply(c, 1.0 / steps_per_second, keys.held, key_count);
        }
        const double left_at = c.*lever.field;
        keys.up(lever.more);
        for (int i = 0; i < 2 * steps_per_second; ++i) {
            keyboard.apply(c, 1.0 / steps_per_second, keys.held, key_count);
        }
        check(c.*lever.field == left_at,
              lever.name + " stayed at " + std::to_string(left_at) +
                  " when the key came up, and is now " +
                  std::to_string(c.*lever.field));
        ++walked;
    }
    check(walked == levers.size(), "every lever the keyboard names was walked");
    check(walked == 5, "there are five of them, not " + std::to_string(walked));
    // And they are every lever pair the keyboard's own table has: one that
    // gained a pair without being walked here is noticed.
    std::size_t pairs = 0;
    for (const auto& k : glideslope::platform::keyboard_bindings()) {
        pairs += k.mode == glideslope::platform::Mode::lever ? 1u : 0u;
    }
    check(pairs == walked, "the keyboard has " + std::to_string(pairs) +
                               " lever pairs, and " + std::to_string(walked) +
                               " were walked");
}

// **And a binding moves each of them too.** The propeller, the speedbrake
// lever and the reverse lever are the ones that had none at all; this holds
// the whole set, so that losing one is noticed.
GLIDESLOPE_TEST(a_binding_moves_every_lever_the_controls_have) {
    std::ifstream in(data() / "input" / "bindings.txt", std::ios::binary);
    check(in.good(), "the bindings file is there");
    const std::string text((std::istreambuf_iterator<char>(in)),
                           std::istreambuf_iterator<char>());
    const auto bindings = glideslope::platform::parse_bindings(text);

    const std::vector<std::pair<Control, std::string>> levers{
        {Control::throttle, "throttle"},
        {Control::mixture, "mixture"},
        {Control::propeller, "propeller"},
        {Control::speedbrake, "speedbrake"},
        {Control::reverse, "reverse"}};
    std::size_t walked = 0;
    for (const auto& [control, name] : levers) {
        std::size_t bound = 0;
        for (const auto& b : bindings) {
            bound += b.control == control ? 1u : 0u;
        }
        check(bound > 0, name + " is bound to something");
        ++walked;
    }
    check(walked == 5, "every lever was looked for: five, not " + std::to_string(walked));

    // And the binding actually reaches the control: the quadrant's second
    // lever is the propeller, as the file says.
    ControlMapper mapper(bindings);
    glideslope::platform::DeviceState quadrant;
    quadrant.kind = glideslope::platform::DeviceKind::throttle;
    quadrant.axes.assign(8, 0.0);
    quadrant.buttons.assign(16, false);
    quadrant.hats.assign(1, 0);
    Controls c;
    quadrant.axes[1] = -1.0; // a lever forward reads -1
    mapper.apply({quadrant}, c);
    check(std::abs(c.propeller - 1.0) < 1e-9,
          "the quadrant's second lever forward puts the propeller at one, not " +
              std::to_string(c.propeller));
    quadrant.axes[1] = 1.0;
    mapper.apply({quadrant}, c);
    check(std::abs(c.propeller) < 1e-9,
          "and back puts it at nought, not " + std::to_string(c.propeller));

    // **The speedbrake lever, from a quadrant and from a stick.** The
    // quadrant's last lever pulled back opens them, as an airliner's does;
    // forward stows them.
    quadrant.axes[7] = 1.0;
    mapper.apply({quadrant}, c);
    check(std::abs(c.speedbrake - 1.0) < 1e-9,
          "the quadrant's last lever back puts the speedbrakes fully out, not " +
              std::to_string(c.speedbrake));
    quadrant.axes[7] = -1.0;
    mapper.apply({quadrant}, c);
    check(std::abs(c.speedbrake) < 1e-9,
          "and forward stows them, not " + std::to_string(c.speedbrake));
    // Its buttons step a quarter at a press, out and in.
    const auto press = [&](glideslope::platform::DeviceState& device, std::size_t button) {
        device.buttons[button] = true;
        mapper.apply({device}, c);
        device.buttons[button] = false;
        mapper.apply({device}, c);
    };
    press(quadrant, 14);
    press(quadrant, 14);
    check(std::abs(c.speedbrake - 0.5) < 1e-9,
          "two presses of the quadrant's button put them half out, as a B-2A's approach "
          "wants, not " +
              std::to_string(c.speedbrake));
    press(quadrant, 13);
    check(std::abs(c.speedbrake - 0.25) < 1e-9,
          "and one of the other brings them a quarter in, not " +
              std::to_string(c.speedbrake));

    ControlMapper stick_mapper(bindings);
    glideslope::platform::DeviceState stick;
    stick.kind = glideslope::platform::DeviceKind::flight_stick;
    stick.axes.assign(8, 0.0);
    stick.buttons.assign(16, false);
    stick.hats.assign(1, 0);
    Controls s;
    stick_mapper.apply({stick}, s);
    const double before = s.speedbrake;
    for (int i = 0; i < 4; ++i) {
        stick.buttons[14] = true;
        stick_mapper.apply({stick}, s);
        stick.buttons[14] = false;
        stick_mapper.apply({stick}, s);
    }
    check(before == 0.0 && std::abs(s.speedbrake - 1.0) < 1e-9,
          "four presses of the stick's button put them fully out from stowed, not " +
              std::to_string(s.speedbrake));
    stick.buttons[13] = true;
    stick_mapper.apply({stick}, s);
    check(std::abs(s.speedbrake - 0.75) < 1e-9,
          "and its other button brings them in, to " + std::to_string(s.speedbrake));

    // **The reverse lever, from each device's last button**: maximum reverse
    // while it is held, stowed when it is let go, on both kinds of device.
    std::size_t devices = 0;
    for (const auto kind : {glideslope::platform::DeviceKind::flight_stick,
                            glideslope::platform::DeviceKind::throttle}) {
        ControlMapper reverse_mapper(bindings);
        glideslope::platform::DeviceState device;
        device.kind = kind;
        device.axes.assign(8, 0.0);
        device.buttons.assign(16, false);
        device.hats.assign(1, 0);
        Controls r;
        reverse_mapper.apply({device}, r);
        const double stowed = r.reverse;
        device.buttons[15] = true;
        reverse_mapper.apply({device}, r);
        const double held = r.reverse;
        device.buttons[15] = false;
        reverse_mapper.apply({device}, r);
        const std::string name = glideslope::platform::help_name(kind);
        check(stowed == 0.0 && held == 1.0 && r.reverse == 0.0,
              name + "'s last button: reverse " + std::to_string(stowed) + " before, " +
                  std::to_string(held) + " held, " + std::to_string(r.reverse) +
                  " let go - not 0, 1, 0");
        ++devices;
    }
    check(devices == 2, "both kinds of device were looked at");
}

// **The Short S.23's airscrews in coarse pitch keep its engines inside their
// rating.** Flown with the levers where the flight deck would have them -
// coarse pitch, the mixture at NORMAL rather than through the gate to
// take-off boost - the Pegasus turns within the 2,600 rpm it is rated at.
// Before there was a lever to move, a pilot flew it in fine pitch through the
// gate and it turned 3,185.
GLIDESLOPE_TEST(the_short_s23_in_coarse_pitch_at_normal_boost_turns_within_its_rated_rpm) {
    Controls cruising;
    cruising.gear = 0.0;
    cruising.throttle = 1.0;
    cruising.mixture = 0.5;   // NORMAL, not through the gate
    cruising.propeller = 0.0; // COARSE
    double kcas = 0.0;
    const double rpm = rpm_after("short_s23", cruising, 90.0, kcas);
    std::printf("  short_s23 coarse, NORMAL: %.0f rpm at %.0f knots\n", rpm, kcas);
    check(rpm > 100.0, "the engines are turning at all");
    check(rpm <= 2600.0,
          "the Pegasus is rated at 2,600 rpm and turns " + std::to_string(rpm) +
              " in coarse pitch at normal boost");

    // And in fine pitch through the gate it turns faster, which is what the
    // lever is for: if these were the same the lever would do nothing.
    Controls climbing = cruising;
    climbing.mixture = 1.0;   // through the gate
    climbing.propeller = 1.0; // FINE
    double fine_kcas = 0.0;
    const double fine = rpm_after("short_s23", climbing, 90.0, fine_kcas);
    std::printf("  short_s23 fine, through the gate: %.0f rpm at %.0f knots\n", fine,
                fine_kcas);
    check(fine > rpm + 50.0,
          "fine pitch through the gate turns faster than coarse at normal: " +
              std::to_string(fine) + " against " + std::to_string(rpm));
}

// **The Mosquito's rpm follows its lever.** A constant-speed airscrew governs
// to the rpm the lever asks for, so moving the lever must move the engine.
// **The S.23 started again starts with the flaps the start asks, either
// way.** Her flaps are wound by a motor - an integrator, which a start's
// stopped time does not move - so started again she kept the flaps her last
// flight left: put back on the approach after the AI's landing she began at
// 0.0004 where her lesson asked for full. Here she winds them out in the
// air, then is started again with them up, and again with them out.
GLIDESLOPE_TEST(the_short_s23_started_again_starts_with_the_flaps_asked_and_not_those_she_flew_with) {
    const auto entry = glideslope::sim::find_aircraft(data(), "short_s23");
    glideslope::sim::Aircraft aircraft(data() / "jsbsim", entry.model);
    glideslope::sim::InitialConditions ic;
    ic.latitude_deg = -33.9;
    ic.longitude_deg = 151.2;
    ic.altitude_ft = 5000.0;
    ic.airspeed_kts = entry.start_airspeed_kts;
    ic.engine_running = true;
    ic.gear = 0.0;
    aircraft.initialize(ic);
    // Wound out by her own motor, a minute to full.
    Controls out = glideslope::test::controls_as_started(aircraft);
    out.throttle = 0.7;
    out.flaps = 1.0;
    for (int i = 0; i < 70 * steps_per_second; ++i) {
        aircraft.set_controls(out);
        aircraft.step();
    }
    const double flown = aircraft.property("fcs/flap-pos-norm");
    std::printf("  flown with the lever out for 70 s: flap %.4f\n", flown);
    check(flown > 0.98, "her motor wound her flaps out, to " + std::to_string(flown));
    // **Started again with them up**, as her take-off begins.
    ic.flaps = 0.0;
    aircraft.initialize(ic);
    const double up = aircraft.property("fcs/flap-pos-norm");
    std::printf("  started again with flaps 0: flap %.4f\n", up);
    check(up < 0.001, "started with her flaps up, she has them at " + std::to_string(up));
    // **And again with them out**, as her approach begins.
    ic.flaps = 1.0;
    aircraft.initialize(ic);
    const double down = aircraft.property("fcs/flap-pos-norm");
    std::printf("  started again with flaps 1: flap %.4f\n", down);
    check(down > 0.999, "started with her flaps out, she has them at " + std::to_string(down));
}

// **Every aircraft started again after a flight starts her flight controls
// as a fresh one does**, every way she is started - in the air untrimmed,
// trimmed, and with her flaps out, standing on the runway (the S.23 on
// the water), and put back from another's state before she was ever
// started - every one of her flight-control
// components - her filters, actuators, integrators and pids, the F-22A's
// rate loops and the S.23's boost loops among them - from the start's state
// and not from where her last flight left it. Each is flown twenty seconds
// with her stick, rudder, throttle and flaps held over, to wind up whatever
// her controls integrate, loaded again as she was, her controls set as the
// fresh one's, and started again that way. Every component is held against the same
// start in a fresh aircraft, exactly, and again after two seconds flown
// with her controls neutral, every component and her motion - her engines,
// begun afresh too, and her integrators seeded from her start as it ends.
// **Left out, by name**, what reads what a start does not set again: the
// S.23's wave (hydro/environment/wave/), which reads the simulation's
// clock, and the F-22A's g load, which reads her pilot's acceleration as
// JSBSim reports it at a start, from the run before the last.
GLIDESLOPE_TEST(every_aircraft_started_again_after_a_flight_starts_her_flight_controls_as_a_fresh_one_does) {
    constexpr std::size_t roster_size = 16;
    const auto roster = glideslope::sim::read_catalogue(data());
    check(roster.size() == roster_size, "the roster is " + std::to_string(roster_size) +
                                            " aircraft, not " +
                                            std::to_string(roster.size()));
    // The clock: her wave reads simulation/sim-time-sec, which a start does
    // not set again. And the F-22A's g load, which reads her pilot's
    // acceleration: JSBSim reports it at a start from the run before the
    // last (FGAuxiliary runs ahead of FGAccelerations), standing 164 g and
    // 3e-6 of it apart; her motion and every other component agree. Each
    // must leave out something somewhere, or it is stale.
    constexpr std::array<const char*, 3> left_out_names{
        "hydro/environment/wave/", "fcs/g-load-corrected", "fcs/g-load-norm"};
    std::array<std::size_t, left_out_names.size()> left_out_count{};
    const auto left_out = [&](const std::string& name) {
        for (std::size_t i = 0; i < left_out_names.size(); ++i) {
            if (name.starts_with(left_out_names[i])) {
                ++left_out_count[i];
                return true;
            }
        }
        return false;
    };
    Controls wind_up;
    wind_up.gear = 1.0;
    wind_up.throttle = 1.0;
    wind_up.elevator = 0.15;
    wind_up.aileron = 0.2;
    wind_up.rudder = 0.2;
    wind_up.flaps = 1.0;
    const auto fly = [](glideslope::sim::Aircraft& a, const Controls& c, int seconds) {
        for (int i = 0; i < seconds * steps_per_second; ++i) {
            a.set_controls(c);
            a.step();
        }
    };
    const auto values = [](const glideslope::sim::Aircraft& a,
                           const std::vector<std::string>& names) {
        std::vector<double> out;
        for (const std::string& n : names) {
            out.push_back(a.property(n));
        }
        return out;
    };
    // **Restored**: an aircraft first put back from another's state (a
    // late joiner's copy, a prediction's), never started, flown, and then
    // started - with her flaps out, as the S.23's battery shows it.
    enum class Way { untrimmed, trimmed, flapped, standing, restored };
    constexpr std::array<Way, 5> ways{Way::untrimmed, Way::trimmed, Way::flapped,
                                      Way::standing, Way::restored};
    constexpr std::array<const char*, 5> way_names{" untrimmed", " trimmed", " flaps out",
                                                   " standing", " restored"};
    std::size_t starts = 0;
    std::size_t wound = 0;
    std::vector<std::string> wrong;
    for (const Way way : ways) {
        const bool trimmed = way == Way::trimmed;
        for (const auto& entry : roster) {
            glideslope::sim::InitialConditions air;
            air.latitude_deg = -33.9;
            air.longitude_deg = 151.2;
            air.altitude_ft = 5000.0;
            air.airspeed_kts = entry.start_airspeed_kts;
            air.engine_running = true;
            air.gear = 0.0;
            glideslope::sim::InitialConditions ic = air;
            ic.trim = trimmed;
            if (way == Way::flapped || way == Way::restored) {
                ic.flaps = 1.0;
            }
            if (way == Way::standing) {
                // On the runway, or on the water for a flying boat, as the
                // instructor sets her down.
                ic.altitude_ft = entry.seaplane ? 6.0 : 0.0;
                ic.airspeed_kts = 0.0;
                ic.gear = 1.0;
            }
            // Flown on after her start with the stick and pedals let go, her
            // gear where her start put it.
            Controls neutral;
            neutral.throttle = 0.6;
            neutral.gear = ic.gear;
            const std::string start =
                entry.id + way_names[static_cast<std::size_t>(way)];
            const auto ground = [&](glideslope::sim::Aircraft& a) {
                if (way == Way::standing) {
                    const bool water = entry.seaplane;
                    a.set_terrain(std::make_shared<glideslope::sim::FunctionTerrain>(
                        [](double, double) { return 0.0; },
                        [water](double, double) { return water; }));
                }
            };

            glideslope::sim::Aircraft fresh(data() / "jsbsim", entry.model);
            ground(fresh);
            glideslope::sim::Loading loading;
            for (std::size_t t = 0; t < fresh.tank_capacities_lbs().size(); ++t) {
                const int i = static_cast<int>(t);
                loading.tank_lbs[i] =
                    fresh.property("propulsion/tank[" + std::to_string(i) + "]/contents-lbs");
            }
            const std::vector<std::string> names = fresh.flight_control_outputs();
            fresh.set_controls(neutral);
            fresh.initialize(ic);
            const std::vector<double> fresh_start = values(fresh, names);
            fly(fresh, neutral, 2);
            const std::vector<double> fresh_flown = values(fresh, names);
            const auto fresh_state = fresh.state();

            glideslope::sim::Aircraft again(data() / "jsbsim", entry.model);
            ground(again);
            if (way == Way::restored) {
                glideslope::sim::Aircraft flown(data() / "jsbsim", entry.model);
                flown.initialize(air);
                fly(flown, wind_up, 2);
                again.restore(flown.capture());
            } else {
                again.initialize(air);
            }
            fly(again, wind_up, 20);
            const std::vector<double> after_flight = values(again, names);
            again.load(loading);
            again.set_controls(neutral);
            again.initialize(ic);
            const std::vector<double> again_start = values(again, names);
            fly(again, neutral, 2);
            const std::vector<double> again_flown = values(again, names);
            const auto again_state = again.state();

            std::size_t moved = 0;
            std::size_t apart = 0;
            double worst = 0.0;
            std::string worst_name;
            const auto hold = [&](const std::string& name, double f, double g) {
                // To a part in a thousand million: a trim's search ends a
                // rounding apart (the C182's pitch trim sum by 4e-16).
                if (!(std::abs(f - g) <= 1e-9 * std::max(1.0, std::abs(f)))) {
                    std::printf("    %s: %s %.9g where a fresh one has %.9g\n", start.c_str(),
                                name.c_str(), g, f);
                    ++apart;
                    if (!(std::abs(f - g) <= worst)) {
                        worst = std::abs(f - g);
                        worst_name = name;
                    }
                }
            };
            for (std::size_t k = 0; k < names.size(); ++k) {
                if (left_out(names[k])) {
                    continue;
                }
                if (after_flight[k] != fresh_start[k]) {
                    ++moved;
                }
                hold(names[k], fresh_start[k], again_start[k]);
                hold(names[k], fresh_flown[k], again_flown[k]);
            }
            const double height_ft = std::abs(fresh_state.altitude_ft - again_state.altitude_ft);
            const double pitch_deg = std::abs(fresh_state.pitch_deg - again_state.pitch_deg);
            const double roll_deg = std::abs(fresh_state.roll_deg - again_state.roll_deg);
            std::printf("  %-24s %3zu components, %3zu moved by the flight, %3zu apart "
                        "(worst %s by %.6g); 2 s on: %.3g ft, %.3g deg pitch, %.3g deg "
                        "roll apart\n",
                        start.c_str(), names.size(), moved, apart, worst_name.c_str(), worst,
                        height_ft, pitch_deg, roll_deg);
            // Her motion to a millionth of a foot and of a degree: the
            // C182's and the Cub's trims end a rounding apart.
            const bool as_fresh =
                apart == 0 && height_ft < 1e-6 && pitch_deg < 1e-6 && roll_deg < 1e-6;
            if (!as_fresh) {
                wrong.push_back(start);
            }
            ++starts;
            if (moved > 0) {
                ++wound;
            }
        }
    }
    check(starts == ways.size() * roster_size,
          "every aircraft was started again every way: " + std::to_string(starts) + " of " +
              std::to_string(ways.size() * roster_size));
    for (std::size_t i = 0; i < left_out_names.size(); ++i) {
        check(left_out_count[i] > 0, std::string("nothing is left out as ") +
                                         left_out_names[i] + ": it is stale");
    }
    check(wound == starts, "the flight moved some of every aircraft's flight controls: " +
                               std::to_string(wound) + " of " + std::to_string(starts));
    std::string named;
    for (const std::string& w : wrong) {
        named += " " + w;
    }
    check(wrong.empty(), "started again after a flight, not as a fresh one:" + named);
}

GLIDESLOPE_TEST(the_mosquitos_rpm_follows_its_propeller_lever) {
    Controls flying;
    flying.gear = 0.0;
    flying.throttle = 0.7;
    flying.mixture = 1.0;

    double kcas = 0.0;
    flying.propeller = 1.0;
    const double high = rpm_after("mosquito-fb6", flying, 60.0, kcas);
    flying.propeller = 0.4;
    const double low = rpm_after("mosquito-fb6", flying, 60.0, kcas);
    std::printf("  mosquito-fb6: lever at 1.0 gives %.0f rpm, at 0.4 gives %.0f\n",
                high, low);

    check(high > 100.0 && low > 100.0, "the engines are turning at both settings");
    check(high > low + 100.0,
          "the lever forward turns the airscrew faster: " + std::to_string(high) +
              " against " + std::to_string(low));
}

// **The flaps from the keyboard**: F lowers them a notch a press and R
// raises them one, a third of their travel - up, 10, 20 and the landing flap,
// which is exactly full, as the learnt landing's gate asks - stopping at
// either end; a key held is one press, not one a frame. Every press from
// every notch is walked: four notches, two keys, eight presses. And a stick
// and a quadrant can each set them, so that no way of flying lacks them.
GLIDESLOPE_TEST(the_keyboard_sets_the_flaps_a_notch_a_press_to_exactly_full_and_back_up) {
    const auto press = [](double from, SDL_Scancode key, int frames_held) {
        KeyboardControls keyboard;
        Controls c;
        c.flaps = from;
        Keys keys;
        keys.down(key);
        for (int i = 0; i < frames_held; ++i) {
            keyboard.apply(c, 1.0 / steps_per_second, keys.held, key_count);
        }
        keys.up(key);
        keyboard.apply(c, 1.0 / steps_per_second, keys.held, key_count);
        return c.flaps;
    };
    std::size_t walked = 0;
    for (int notch = 0; notch <= 3; ++notch) {
        const double at = notch / 3.0;
        for (const auto& [key, by] : {std::pair{SDL_SCANCODE_F, 1}, std::pair{SDL_SCANCODE_R, -1}}) {
            const double want = std::clamp(notch + by, 0, 3) / 3.0;
            // Held for two seconds, still one notch.
            const double got = press(at, key, 2 * steps_per_second);
            check(got == want, std::string(key == SDL_SCANCODE_F ? "F" : "R") + " from " +
                                   std::to_string(at) + " put the flaps at " +
                                   std::to_string(got) + ", not " + std::to_string(want));
            ++walked;
        }
    }
    check(walked == 8, "every press from every notch was walked: " + std::to_string(walked));
    // Three presses from up is the landing flap, exactly.
    KeyboardControls keyboard;
    Controls c;
    Keys keys;
    for (int i = 0; i < 3; ++i) {
        keys.down(SDL_SCANCODE_F);
        keyboard.apply(c, 1.0 / steps_per_second, keys.held, key_count);
        keys.up(SDL_SCANCODE_F);
        keyboard.apply(c, 1.0 / steps_per_second, keys.held, key_count);
    }
    check(c.flaps == 1.0, "three presses of F put the flaps at " + std::to_string(c.flaps));

    std::ifstream in(data() / "input" / "bindings.txt", std::ios::binary);
    const auto bindings = glideslope::platform::parse_bindings(
        std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()));
    std::size_t kinds = 0;
    for (const auto kind : {glideslope::platform::DeviceKind::flight_stick,
                            glideslope::platform::DeviceKind::throttle}) {
        const bool bound = std::any_of(bindings.begin(), bindings.end(), [&](const auto& b) {
            return b.device == kind && b.control == Control::flaps;
        });
        check(bound, std::string(kind == glideslope::platform::DeviceKind::throttle ? "a quadrant"
                                                                                    : "a stick") +
                         " has the flaps bound");
        ++kinds;
    }
    check(kinds == 2, "both kinds of device were looked at");
}

// **The landing gear from the keyboard**: G puts the lever down where it is
// up and up where it is down, at a press; held, it is one press. Pressed in
// the air in every aeroplane whose gear retracts, her wheels themselves go
// down and lock, and come up again at the next press; the others ignore it.
// Until 2027-01-02 no key moved it, and a player begun in the air with her
// wheels up could not put them down.
GLIDESLOPE_TEST(the_keyboard_puts_every_retractable_gear_down_and_up_again_with_g) {
    std::size_t retract = 0;
    std::size_t fixed = 0;
    for (const auto& entry : glideslope::sim::read_catalogue(data())) {
        glideslope::sim::Aircraft aircraft(data() / "jsbsim", entry.model);
        glideslope::sim::InitialConditions ic;
        ic.latitude_deg = -33.9;
        ic.longitude_deg = 151.2;
        ic.altitude_ft = 8000.0;
        ic.airspeed_kts = entry.start_airspeed_kts;
        ic.engine_running = true;
        ic.gear = 0.0;
        aircraft.initialize(ic);
        if (!aircraft.gear_retracts()) {
            ++fixed;
            continue;
        }
        KeyboardControls keyboard;
        Controls c;
        c.throttle = entry.start_throttle;
        c.gear = 0.0;
        Keys keys;
        // Held for half a second, then let go and flown on hands off for
        // twenty seconds in all, longer than any of them takes.
        const auto press = [&] {
            keys.down(SDL_SCANCODE_G);
            for (int i = 0; i < 20 * steps_per_second; ++i) {
                if (i == steps_per_second / 2) {
                    keys.up(SDL_SCANCODE_G);
                }
                keyboard.apply(c, 1.0 / steps_per_second, keys.held, key_count);
                aircraft.set_controls(c);
                aircraft.step();
            }
            check(aircraft.property("gear/wow") < 0.5, entry.id + " is still in the air");
            return aircraft.property("gear/gear-pos-norm");
        };
        const double down = press();
        check(c.gear == 1.0 && down > 0.999,
              entry.id + ": G puts her wheels down: lever " + std::to_string(c.gear) +
                  ", wheels " + std::to_string(down));
        const double up = press();
        check(c.gear == 0.0 && up < 0.001,
              entry.id + ": G again brings them up: lever " + std::to_string(c.gear) +
                  ", wheels " + std::to_string(up));
        ++retract;
    }
    std::printf("  %zu aeroplanes' gear put down and up, %zu with none to move\n", retract, fixed);
    check(retract == 11 && fixed == 5,
          "eleven retract and five do not: " + std::to_string(retract) + " and " +
              std::to_string(fixed));
}

// **The STOVL mode selector from the keyboard**: H selects STOVL mode and N
// conventional flight, each at a press and left where it is thrown; a key
// held is one throw. Every key from every position is walked: two
// positions, two keys, four throws - and a frame with neither key leaves it.
GLIDESLOPE_TEST(the_keyboard_selects_stovl_mode_with_h_and_conventional_flight_with_n) {
    std::size_t walked = 0;
    for (const double from : {0.0, 1.0}) {
        for (const auto& [key, want] :
             {std::pair{SDL_SCANCODE_H, 1.0}, std::pair{SDL_SCANCODE_N, 0.0}}) {
            KeyboardControls keyboard;
            Controls c;
            c.stovl = from;
            Keys keys;
            keys.down(key);
            for (int i = 0; i < 2 * steps_per_second; ++i) {
                keyboard.apply(c, 1.0 / steps_per_second, keys.held, key_count);
            }
            keys.up(key);
            for (int i = 0; i < steps_per_second; ++i) {
                keyboard.apply(c, 1.0 / steps_per_second, keys.held, key_count);
            }
            check(c.stovl == want, std::string(key == SDL_SCANCODE_H ? "H" : "N") + " from " +
                                       std::to_string(from) + " left the selector at " +
                                       std::to_string(c.stovl) + ", not " +
                                       std::to_string(want));
            ++walked;
        }
    }
    check(walked == 4, "every key from every position was walked: " + std::to_string(walked));
}

