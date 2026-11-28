#pragma once

// **A scripted player, for the tests of a lesson flown by her own hands**
// (`--test-lesson-pilot`): after the hand-over, the window client's stick
// is this, worked out from her own predicted aircraft each time an input is
// sent - a person's inputs, sent as any are, and nothing else. The server
// never moves her for it; it judges what these inputs fly.
//
// Three hands:
//
// - **well**: a turn to the left as the turns lesson teaches it - rolled
//   to thirty degrees of bank, held level through sixty-five degrees of
//   turn, and rolled out.
// - **badly**: the same turn at sixty degrees of bank, past the band the
//   lesson holds a turn to, so that her debrief names it.
// - **steady**: wings level and the height held, whatever the lesson -
//   the hand a test flies every lesson with, for a while, before handing
//   her to the AI.
//
// Each holds the wings with the ailerons and the climb rate with the
// elevator (proportional and integral, the integral its trim), at a set
// throttle, the gear down; everything else is the stick as it was.

#include "sim/aircraft.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>

namespace glideslope::frontend {

enum class LessonTestHand { well, badly, steady };

inline std::optional<LessonTestHand> lesson_test_hand(const std::string& name) {
    if (name == "well") {
        return LessonTestHand::well;
    }
    if (name == "badly") {
        return LessonTestHand::badly;
    }
    if (name == "steady") {
        return LessonTestHand::steady;
    }
    return std::nullopt;
}

class LessonTestPilot {
public:
    explicit LessonTestPilot(LessonTestHand hand) : hand_(hand) {}

    // The stick for this input, from her state; `dt_s` since the last.
    sim::Controls fly(const sim::AircraftState& s, sim::Controls stick, double dt_s) {
        if (!start_heading_deg_) {
            start_heading_deg_ = s.heading_deg;
        }
        // Turned, signed, negative to the left, free of the wrap at north.
        double turned = s.heading_deg - *start_heading_deg_;
        turned = std::remainder(turned, 360.0);
        turned_deg_ = turned;
        if (hand_ != LessonTestHand::steady && turned <= -65.0) {
            rolled_out_ = true;
        }
        const double bank = hand_ == LessonTestHand::steady || rolled_out_ ? 0.0
                            : hand_ == LessonTestHand::well                ? -30.0
                                                                           : -60.0;
        stick.aileron =
            std::clamp(0.04 * (bank - s.roll_deg) - 0.3 * s.p_radps, -0.6, 0.6);
        stick.rudder = 0.0;
        // Level: the climb rate's error, through a trim that integrates it.
        const double error_fpm = 0.0 - s.climb_rate_fpm;
        if (s.height_above_ground_ft > 20.0) {
            trim_ = std::clamp(trim_ + 0.00006 * error_fpm * dt_s, -0.6, 0.6);
        }
        stick.elevator = std::clamp(trim_ + 0.0004 * error_fpm - 0.5 * s.q_radps, -1.0, 1.0);
        stick.throttle = 0.7;
        stick.gear = 1.0;
        return stick;
    }

    double turned_deg() const { return turned_deg_; }
    bool rolled_out() const { return rolled_out_; }

private:
    LessonTestHand hand_;
    std::optional<double> start_heading_deg_;
    double turned_deg_ = 0.0;
    bool rolled_out_ = false;
    double trim_ = 0.0;
};

} // namespace glideslope::frontend
