#pragma once

// **Her engines and flight controls as the wire carries them**
// (`GIVEN_STATE`, net::GivenState) and as the simulation holds them
// (sim::ReplayState), each made from the other: the server says them to a
// client it gives an aircraft, and the client's prediction begins there
// (sim::Prediction::adopt). Shared by the server and the window client so
// that the two cannot carry them differently.

#include "net/state.hpp"
#include "sim/aircraft.hpp"

#include <cmath>
#include <cstdint>
#include <optional>

namespace glideslope::frontend {

// **With her levers** (since protocol 29), as `WATCH` says them
// (frontend::levers_of): said for the aircraft numbered `aircraft`.
inline net::GivenState given_said(const sim::ReplayState& s, std::uint8_t aircraft,
                                  double simulation_time_s, std::uint32_t last_input_applied,
                                  const net::OwnMotion& motion, const net::Watched& levers) {
    net::GivenState out;
    out.aircraft = aircraft;
    out.levers = levers;
    out.levers.aircraft = aircraft;
    out.simulation_time_s = simulation_time_s;
    out.last_input_applied = last_input_applied;
    out.motion = motion;
    const auto said = [](double v) {
        return std::isnan(v) ? std::nullopt : std::optional<double>(v);
    };
    for (std::size_t i = 0; i < s.thruster_rpm.size(); ++i) {
        net::GivenState::Engine e;
        e.rpm = s.thruster_rpm[i];
        e.n1 = said(s.n1[i]);
        e.n2 = said(s.n2[i]);
        e.manifold_pa = said(s.manifold_pa[i]);
        if (s.phase[i] >= 0 && s.phase[i] < 255) {
            e.phase = static_cast<std::uint8_t>(s.phase[i]);
        }
        out.engines.push_back(e);
    }
    out.controls = s.controls;
    out.tank_lbs = s.tank_lbs;
    return out;
}

inline sim::ReplayState given_heard(const net::GivenState& m) {
    sim::ReplayState out;
    const double none = std::nan("");
    for (const net::GivenState::Engine& e : m.engines) {
        out.thruster_rpm.push_back(e.rpm);
        out.n1.push_back(e.n1.value_or(none));
        out.n2.push_back(e.n2.value_or(none));
        out.manifold_pa.push_back(e.manifold_pa.value_or(none));
        out.phase.push_back(e.phase ? static_cast<int>(*e.phase) : -1);
    }
    out.controls = m.controls;
    out.tank_lbs = m.tank_lbs;
    return out;
}

} // namespace glideslope::frontend
