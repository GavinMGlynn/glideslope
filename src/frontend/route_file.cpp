#include "frontend/route_file.hpp"

#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <stdexcept>

namespace glideslope::frontend {

net::CopilotRoute route_of(const sim::FlightPlan& plan, std::optional<double> glide_kts) {
    net::CopilotRoute route;
    route.glide_kts = glide_kts;
    for (const sim::Waypoint& w : plan.waypoints) {
        net::RouteWaypoint p;
        p.name = w.name;
        p.latitude_deg = w.latitude_deg;
        p.longitude_deg = w.longitude_deg;
        p.altitude_ft = w.altitude_ft;
        p.airspeed_kts = w.airspeed_kts;
        p.fly_over = w.fly_over;
        if (w.orbit) {
            p.orbit = net::RouteWaypoint::Orbit{
                w.orbit->radius_m, static_cast<std::uint8_t>(w.orbit->turns), w.orbit->right};
        }
        route.waypoints.push_back(p);
    }
    if (const auto& l = plan.landing) {
        route.landing = net::RouteLanding{l->name, l->threshold_lat_deg, l->threshold_lon_deg,
                                          l->elevation_ft, l->heading_deg, l->length_m};
    }
    if (const auto& v = plan.vertical_landing) {
        route.vertical_landing =
            net::RouteVerticalLanding{v->name, v->latitude_deg, v->longitude_deg, v->hover_s};
    }
    return route;
}

net::CopilotRoute route_from_file(const std::string& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        throw std::runtime_error("cannot read " + file);
    }
    std::string text{std::istreambuf_iterator<char>(in), {}};
    std::optional<double> glide_kts;
    if (text.rfind("glide ", 0) == 0) {
        const auto end = text.find('\n');
        glide_kts = std::strtod(text.substr(6, end - 6).c_str(), nullptr);
        text = end == std::string::npos ? std::string() : text.substr(end + 1);
    }
    const sim::FlightPlan plan = sim::parse_flight_plan("aircraft any\nstart 0 0 0 0 1\n" + text);
    return route_of(plan, glide_kts);
}

} // namespace glideslope::frontend
