#pragma once

// **What the server holds a player's aircraft on until her first input, as
// her client is told it** (`WATCH` of her own, net::Watched), shared by both
// clients: the controls a prediction begins on (sim::Prediction::
// held_by_server), so that a law made on her first input - STOVL mode
// selected - is seeded in the prediction as the server seeds its own. The
// server holds her on these controls to the bit: it holds each as a 16-bit
// fraction, as the levers are said (glideslope_server, `Fleet::give`). Her
// held trim, which no control sets, is not: the server holds it as her trim
// found it, and tells it as the nearest 16-bit fraction, so her prediction's
// is within half of 1/32767 of the server's.

#include "net/state.hpp"
#include "sim/aircraft.hpp"

#include <cstdio>
#include <optional>
#include <string>

namespace glideslope::frontend {

// **Her controls put where the levers say**: the stick and pedals, the
// pitch, roll and yaw trim, the throttle, the flaps, the mixture and propeller
// levers, and the gear and speedbrake lever where she has them - every control the server holds her on until her first input
// (glideslope_server's held_until_moved) - leaving the rest of `c` as it is.
// A client's inputs begin from these and move from there, so that her first
// input keeps the trim she was held on: begun from its own pitch trim,
// aileron and rudder, as both clients' were until 2026-10-21, a client's
// first input put her trim at nought.
inline void keep_held(const net::Watched& levers, sim::Controls& c) {
    c.aileron = levers.aileron;
    c.elevator = levers.elevator;
    c.rudder = levers.rudder;
    c.pitch_trim = levers.pitch_trim;
    c.roll_trim = levers.roll_trim;
    c.yaw_trim = levers.yaw_trim;
    c.throttle = levers.throttle;
    c.flaps = levers.flaps;
    c.mixture = levers.mixture;
    c.propeller = levers.propeller;
    if (levers.gear) {
        c.gear = *levers.gear;
    }
    if (levers.speedbrake) {
        c.speedbrake = *levers.speedbrake;
    }
}

// **Where her controls are, as her levers say them** (`WATCH`): what the
// server tells a client riding along in the aircraft numbered `index`, her
// own client among them - each as her flight model has it, the pitch trim
// among them, and the roll and yaw trim (since protocol 0F).
inline net::Watched levers_of(const sim::Aircraft& m, std::uint8_t index) {
    net::Watched w;
    w.aircraft = index;
    w.aileron = m.property("fcs/aileron-cmd-norm");
    w.elevator = -m.property("fcs/elevator-cmd-norm");
    w.rudder = m.property("fcs/rudder-cmd-norm");
    w.throttle = m.property("fcs/throttle-cmd-norm[0]");
    w.flaps = m.property("fcs/flap-cmd-norm");
    if (m.gear_retracts()) {
        w.gear = m.property("gear/gear-cmd-norm");
    }
    if (m.speedbrakes()) {
        w.speedbrake = m.property("fcs/speedbrake-cmd-norm");
    }
    // **The pitch trim negated, the roll and yaw trim not**, as
    // sim::Aircraft::set_controls puts them: a model sums its pitch trim
    // with fcs/elevator-cmd-norm (the C172P's "Pitch Trim Sum"), positive
    // stick forward, where sim::Controls' elevator and pitch trim are
    // positive back - so both are put negated, and read back so; it sums
    // its roll and yaw trim with fcs/aileron-cmd-norm and
    // fcs/rudder-cmd-norm, which are put as they are, right positive. Each
    // read back as it was put, every aircraft
    // (every_aircraft_a_players_first_input_sends_is_what_the_server_held_her_on,
    // which counts aircraft held on a pitch trim and on a roll trim, so that
    // a sign wrong on either fails it).
    w.pitch_trim = -m.property("fcs/pitch-trim-cmd-norm");
    w.roll_trim = m.property("fcs/roll-trim-cmd-norm");
    w.yaw_trim = m.property("fcs/yaw-trim-cmd-norm");
    // And her held trim, where her model has one: no control sets it.
    w.held_trim = m.held_trim();
    // Her mixture and propeller levers, as an airborne start set them.
    if (m.has_property("fcs/mixture-cmd-norm[0]")) {
        w.mixture = m.property("fcs/mixture-cmd-norm[0]");
    }
    if (m.has_property("fcs/advance-cmd-norm[0]")) {
        w.propeller = m.property("fcs/advance-cmd-norm[0]");
    }
    // And where her flaps are, which a client joining her begins them at.
    // Over their travel (sim::Aircraft::flaps_at, since protocol 26): a
    // kinematic's own output, which a client can put them back at.
    if (const auto at = m.flaps_at()) {
        w.flaps_at = *at;
    }
    return w;
}

// **Her levers as `GIVEN_STATE` tells them**: what her client's own
// controller starts from. Normally her controller's applied levers
// (levers_of, not this): her client's controller repeats the hand's-pace
// ramp from there to what it is fed - told `held` instead, a C172P taken
// over while hers ran the flap command in had her prediction's flaps begun
// at the lever. **While a STOVL law flies her**, these: her model's levers
// - her flaps' travel and held trim, which no control sets - with every
// lever keep_held puts as `held` has it, the input the server flies her
// law on until her client's first, since the law overwrites her model's
// levers with its own commands (which `LAW_STATE` carries). Told her
// model's, a client joining an F-35B mid-bank on her key flew her law on
// the law's commands where the server flew the input before. Without a
// law, a join on her key with the first datagrams lost is flown on her
// model's levers until its first input: only a transient, which the
// server's updates put right, as nothing unseen carries over
// (docs/status/2026-12-14-the-f35b-lost-join-flew-her-law-on-a-stick-of-its-own.md).
inline net::Watched levers_held(net::Watched levers, const sim::Controls& held) {
    levers.aileron = held.aileron;
    levers.elevator = held.elevator;
    levers.rudder = held.rudder;
    levers.pitch_trim = held.pitch_trim;
    levers.roll_trim = held.roll_trim;
    levers.yaw_trim = held.yaw_trim;
    levers.throttle = held.throttle;
    levers.flaps = held.flaps;
    levers.mixture = held.mixture;
    levers.propeller = held.propeller;
    if (levers.gear) {
        levers.gear = held.gear;
    }
    if (levers.speedbrake) {
        levers.speedbrake = held.speedbrake;
    }
    return levers;
}

// The controls the levers say, on a model's own for the rest.
inline sim::Controls held_as_told(const net::Watched& levers) {
    sim::Controls c;
    keep_held(levers, c);
    return c;
}

// **Every lever `keep_held` puts, said by name**, twelve: the stick and
// pedals, the three trims, the throttle, flaps, mixture and propeller, the
// gear and the speedbrake - "none" for a gear or speedbrake her levers do
// not say. What a test reads to hold a stick to the levers it was put at.
inline std::string levers_said(double aileron, double elevator, double rudder,
                               double pitch_trim, double roll_trim, double yaw_trim,
                               double throttle, double flaps, double mixture, double propeller,
                               std::optional<double> gear, std::optional<double> speedbrake) {
    std::string out;
    const auto say = [&](const char* name, std::optional<double> v) {
        char text[48];
        if (v) {
            std::snprintf(text, sizeof text, "%s%s %.4f", out.empty() ? "" : " ", name, *v);
        } else {
            std::snprintf(text, sizeof text, "%s%s none", out.empty() ? "" : " ", name);
        }
        out += text;
    };
    say("aileron", aileron);
    say("elevator", elevator);
    say("rudder", rudder);
    say("pitch_trim", pitch_trim);
    say("roll_trim", roll_trim);
    say("yaw_trim", yaw_trim);
    say("throttle", throttle);
    say("flaps", flaps);
    say("mixture", mixture);
    say("propeller", propeller);
    say("gear", gear);
    say("speedbrake", speedbrake);
    return out;
}
// **Her brakes and STOVL selector, said by name** after her levers: what
// `GIVEN_STATE` says the server holds her on besides them (since protocol
// 36), which a test holds a client's flown controls to.
inline std::string brakes_and_selector_said(double left_brake, double right_brake,
                                            double selector) {
    char text[96];
    std::snprintf(text, sizeof text, "left_brake %.4f right_brake %.4f selector %.4f",
                  left_brake, right_brake, selector);
    return text;
}
inline std::string levers_said(const net::Watched& w) {
    return levers_said(w.aileron, w.elevator, w.rudder, w.pitch_trim, w.roll_trim, w.yaw_trim,
                       w.throttle, w.flaps, w.mixture, w.propeller, w.gear, w.speedbrake);
}
inline std::string levers_said(const sim::Controls& c) {
    return levers_said(c.aileron, c.elevator, c.rudder, c.pitch_trim, c.roll_trim, c.yaw_trim,
                       c.throttle, c.flaps, c.mixture, c.propeller, c.gear, c.speedbrake);
}

} // namespace glideslope::frontend
