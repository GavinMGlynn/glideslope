#pragma once

// **A copilot's route written as a file**: a plan's `waypoint` and `orbit`
// lines, `glide KT` first if it glides and `land` last if it lands, read as it
// is into the `COPILOT_ROUTE` it would be sent as - checked by nothing here.
// What `glideslope_cli connect --send-route` sends, and what the server's
// `--ai-route` gives an AI aircraft, for tests.

#include "net/messages.hpp"
#include "sim/plan.hpp"

#include <optional>
#include <string>

namespace glideslope::frontend {

// **A plan's route as it is sent**: its waypoints - each flown by, round or
// over as the plan says - its landing or vertical landing, and the glide.
// The one way a copilot's route becomes a `COPILOT_ROUTE`, for a player's
// copilot, the server's own and a route file alike.
net::CopilotRoute route_of(const sim::FlightPlan& plan,
                           std::optional<double> glide_kts = std::nullopt);

// Throws std::runtime_error for a file that cannot be read, and
// sim::FlightPlanError for lines that are not a route's.
net::CopilotRoute route_from_file(const std::string& file);

} // namespace glideslope::frontend
