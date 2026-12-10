#include "frontend/briefs.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

#include "sim/catalogue.hpp"
#include "sim/departure.hpp"
#include "sim/figures.hpp"
#include "sim/lander.hpp"
#include "sim/learnt.hpp"
#include "sim/plan.hpp"
#include "sim/runway_condition.hpp"

namespace glideslope::frontend {

copilot::Brief brief_for(const std::filesystem::path& data, const std::string& catalogue_id) {
    const sim::CatalogueEntry entry = sim::find_aircraft(data, catalogue_id);
    copilot::Brief b;
    b.aircraft = entry.id;
    b.aircraft_name = entry.name;
    // **The speed she will be flown down final at**, for the loading she
    // will have - her model's own, which is what a server flies - not her
    // figures' speed for theirs: the B-2A's book 124 kt is for 177,160 lb,
    // and at her model's 327,000 the AI flies 168.5 (sim::approach_kts_flown).
    if (sim::publishes_approach_speed(data, entry.model)) {
        b.approach_kts = std::round(sim::approach_kts_flown(data, entry.model));
    }
    const sim::PlanSpeeds plannable = sim::plan_speeds(data, entry.model);
    b.slowest_kts = plannable.slowest_kts;
    b.fastest_kts = plannable.fastest_kts;
    b.climb_kts = sim::departure_speeds(data, entry.model).climb_kts;
    b.cruise_kts = entry.start_airspeed_kts;
    b.glide_slowest_kts = sim::glide_slowest_kts(data, entry.model);
    b.landing_need_m = sim::landing_need_m(data, entry.model);
    b.wet_landing_need_m = sim::wet_landing_need_m(data, entry.model);
    b.landing_distance_m = sim::landing_distance_m(data, entry.model);
    b.reverse_thrust = entry.reverse_idle_kts.has_value();
    b.hover_most_lbs = sim::hover_most_lbs(data, entry.model).value_or(0.0);
    return b;
}

std::optional<world::WetRunways> wet_runways(const world::WeatherReport* report) {
    if (report == nullptr) {
        return std::nullopt;
    }
    const bool wet =
        world::runway_condition_of(report->surface.metar) != sim::dry_runway;
    if (!wet && report->contaminated.empty()) {
        return std::nullopt;
    }
    return world::WetRunways{report->surface.latitude_deg,
                             report->surface.longitude_deg,
                             wet ? world::metar_radius_m : 0.0, report->contaminated};
}

StationWet wet_runways_around(double latitude_deg, double longitude_deg,
                              const world::Fetch& fetch,
                              const std::vector<world::RunwayEnd>& all,
                              std::chrono::milliseconds retry_wait) {
    const std::vector<world::SurfaceReport> reports =
        world::fetch_metars_around(latitude_deg, longitude_deg, fetch, retry_wait);
    const auto away = [&](const world::SurfaceReport& r) {
        return sim::distance_m(latitude_deg, longitude_deg, r.latitude_deg, r.longitude_deg);
    };
    const auto nearest = std::min_element(
        reports.begin(), reports.end(),
        [&](const world::SurfaceReport& a, const world::SurfaceReport& b) {
            return away(a) < away(b);
        });
    if (nearest == reports.end()) {
        return {};
    }
    world::WeatherReport report;
    report.surface = *nearest;
    if (!report.surface.metar.runway_states.empty()) {
        report.contaminated = world::contaminated_runways(
            report.surface.metar, world::runways_at(all, report.surface.metar.station));
    }
    return {report.surface.metar.station, wet_runways(&report)};
}

StationWet wet_runways_nearest(const std::vector<const world::WeatherReport*>& stations,
                               double latitude_deg, double longitude_deg) {
    const world::WeatherReport* nearest = nullptr;
    double nearest_m = 0.0;
    for (const world::WeatherReport* r : stations) {
        if (r == nullptr) {
            continue;
        }
        const double d = sim::distance_m(latitude_deg, longitude_deg, r->surface.latitude_deg,
                                         r->surface.longitude_deg);
        if (nearest == nullptr || d < nearest_m) {
            nearest = r;
            nearest_m = d;
        }
    }
    if (nearest == nullptr) {
        return {};
    }
    return {nearest->surface.metar.station, wet_runways(nearest)};
}

std::string told_by_nearest(const StationWet& told) {
    const std::size_t contaminated = told.wet ? told.wet->contaminated.size() : 0;
    return "told by " + told.station + ", its nearest station: " +
           (told.wet && told.wet->radius_m > 0.0 ? "the runways wet near it"
                                                 : "no runway wet by its weather") +
           ", and " + std::to_string(contaminated) + " runway" + (contaminated == 1 ? "" : "s") +
           " reported contaminated";
}

copilot::PlanRequest plan_request_for(const std::filesystem::path& data,
                                      const std::string& catalogue_id,
                                      std::optional<world::WetRunways> wet) {
    const copilot::Brief b = brief_for(data, catalogue_id);
    copilot::PlanRequest r;
    r.aircraft = b.aircraft;
    r.aircraft_name = b.aircraft_name;
    r.approach_kts = b.approach_kts;
    r.slowest_kts = b.slowest_kts;
    r.fastest_kts = b.fastest_kts;
    r.climb_kts = b.climb_kts;
    r.cruise_kts = b.cruise_kts;
    r.landing_need_m = b.landing_need_m;
    r.wet_landing_need_m = b.wet_landing_need_m;
    r.landing_distance_m = b.landing_distance_m;
    r.reverse_thrust = b.reverse_thrust;
    r.wet_runways = wet;
    r.hover_most_lbs = b.hover_most_lbs;
    r.hover_loadings = sim::hover_loadings(data, sim::find_aircraft(data, catalogue_id).model);
    return r;
}

std::vector<world::RunwayEnd> landing_fields(const std::vector<world::RunwayEnd>& all,
                                             const std::vector<world::RunwayEnd>& airport) {
    const auto from = std::find_if(airport.begin(), airport.end(),
                                   [](const world::RunwayEnd& e) { return copilot::plannable(e); });
    if (from == airport.end()) {
        return {};
    }
    // Each airport's ends with an elevation within the radius, nearest
    // first, and the airport as near as its nearest end.
    struct Airport {
        double nearest_m = 0.0;
        std::vector<std::pair<double, const world::RunwayEnd*>> ends;
    };
    std::vector<std::pair<std::string, Airport>> airports;
    for (const world::RunwayEnd& end : all) {
        if (!copilot::plannable(end)) {
            continue;
        }
        const double d = sim::distance_m(from->latitude_deg, from->longitude_deg, end.latitude_deg,
                                         end.longitude_deg);
        if (d > landing_fields_m) {
            continue;
        }
        auto at = std::find_if(airports.begin(), airports.end(),
                               [&](const auto& a) { return a.first == end.airport; });
        if (at == airports.end()) {
            airports.push_back({end.airport, Airport{d, {}}});
            at = airports.end() - 1;
        }
        at->second.nearest_m = std::min(at->second.nearest_m, d);
        at->second.ends.emplace_back(d, &end);
    }
    std::stable_sort(airports.begin(), airports.end(), [](const auto& x, const auto& y) {
        return x.second.nearest_m < y.second.nearest_m;
    });
    // **Whole airports, nearest first**: one with more ends than are left
    // under the cap is passed over, not cut short, and the next tried.
    std::vector<world::RunwayEnd> out;
    std::size_t taken = 0;
    for (auto& [name, a] : airports) {
        if (taken == most_landing_airports) {
            break;
        }
        if (out.size() + a.ends.size() > most_landing_fields) {
            continue;
        }
        std::stable_sort(a.ends.begin(), a.ends.end(),
                         [](const auto& x, const auto& y) { return x.first < y.first; });
        for (const auto& e : a.ends) {
            out.push_back(*e.second);
        }
        ++taken;
    }
    return out;
}

} // namespace glideslope::frontend
