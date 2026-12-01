#pragma once

// **The controls an aircraft was started with**, for every test that hands a
// controller, an autopilot or the aircraft itself controls made from nothing:
// sim::Controls as it is, and the gear lever where her start put it.
//
// sim::Controls::gear is 1, down, so controls made from nothing lowered the
// gear of every aircraft whose gear retracts, whatever her start said - and
// many airborne tests flew gear-down without meaning to (2026-12-02). A test
// that means the gear somewhere else says so (`c.gear = 1.0`), and
// tests/tools/gear_stated.py checks every one states it, one way or the other.

#include "sim/aircraft.hpp"

namespace glideslope::test {

// `aircraft` initialised: her gear lever as her start left it - 0 up or 1
// down, and 1 for gear that does not retract, as JSBSim has it.
inline sim::Controls controls_as_started(const sim::Aircraft& aircraft) {
    sim::Controls c;
    c.gear = aircraft.property("gear/gear-cmd-norm");
    return c;
}

// Controls made from nothing with the gear lever at `gear`, said: for where
// there is no aircraft started yet to read it from - a controller made
// before its aircraft is - so that the gear is stated even there.
inline sim::Controls controls_with_gear(double gear) {
    sim::Controls c;
    c.gear = gear;
    return c;
}

} // namespace glideslope::test
