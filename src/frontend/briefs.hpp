#pragma once

// **What a model is told of an aircraft, from the data** - for the copilot
// (copilot::Brief) and the planner (copilot::PlanRequest), which see no
// figures file themselves (cmake/Copilot.cmake): its catalogue name, its
// speeds from its figures file and its cruise from the catalogue. Shared by
// the client, the server and glideslope_cli, so that each tells a model the
// same.

#include <chrono>
#include <filesystem>
#include <optional>
#include <cstddef>
#include <string>
#include <vector>

#include "copilot/copilot.hpp"
#include "copilot/planner.hpp"
#include "world/weather.hpp"

namespace glideslope::frontend {

// The aircraft `catalogue_id`: its approach speed where it publishes a stall
// (sim::approach_speeds; none for the 747-400 and the F-22A), its climb
// (sim::departure_speeds - published, or measured where nothing published
// gives one), the speeds a plan may fly it at (sim::plan_speeds) and its
// cruise, and the runway it needs to land, dry and wet - 1.15 times the dry
// (sim::wet_landing_factor, 14 CFR 121.195(d)) - and its unfactored landing
// distance and reverse thrust, which size a landing on a runway reported
// contaminated (copilot::landing_refusal), and the most she may weigh to
// hover (sim::hover_most_lbs; 0 with no lift system), which a vertical
// landing is held to. The task is left for the caller. Throws as they do.
copilot::Brief brief_for(const std::filesystem::path& data, const std::string& catalogue_id);

// The same, as a planner's request, with her loadings light enough to hover
// (sim::hover_loadings), one of which a plan landing vertically names; the
// command, airport and runways are left for the caller; `wet`, where its
// runways are wet, is the planner's.
copilot::PlanRequest plan_request_for(const std::filesystem::path& data,
                                      const std::string& catalogue_id,
                                      std::optional<world::WetRunways> wet);

// **Where the weather flown wets the runways**: within world::metar_radius_m
// of its METAR's station, when the METAR wets a runway
// (world::runway_condition_of); nowhere for one that does not, or for none,
// still air. **And the runways its runway-state groups lie on**, once laid
// (WeatherReport::contaminated), each with its condition code. The server's
// and every client's copilot and planner are told it from the weather they
// fly; none where nothing is wet or reported.
std::optional<world::WetRunways> wet_runways(const world::WeatherReport* report);

// **Where the stations around a place wet the runways**, for a planner
// under `--weather around`: the METARs reported around it
// (world::fetch_metars_around - their surface reports alone, no winds
// aloft, which a planner is not told), and of them the nearest station to
// it - its runway-state groups laid on its runways from `all`
// (world::contaminated_runways) - read as wet_runways reads the one
// weather. A single `--weather` station's planner is told its station's;
// this tells one under many the station nearest its airport. `station` is
// that station, empty where none is reported around the place; `wet` none
// where it wets and reports nothing. Throws as fetch_metars_around does
// when the service does not answer.
struct StationWet {
    std::string station;
    std::optional<world::WetRunways> wet;
};
StationWet wet_runways_around(double latitude_deg, double longitude_deg,
                              const world::Fetch& fetch,
                              const std::vector<world::RunwayEnd>& all,
                              std::chrono::milliseconds retry_wait = std::chrono::milliseconds(2000));

// **Where the station nearest a place wets the runways**, of the stations
// flown (`--weather around`, or one station's): the copilot's, judged where
// the aircraft is as it is asked - not the first slot's station, nor the
// last one told. `stations` are the reports flown, each its runways laid
// (null entries, empty slots, passed over); of them the nearest the place
// (sim::distance_m), read as wet_runways reads the one weather. `station`
// is empty, and `wet` none, where there is none.
StationWet wet_runways_nearest(const std::vector<const world::WeatherReport*>& stations,
                               double latitude_deg, double longitude_deg);
// What a copilot was told, in words: "told by YSSY, its nearest station: the
// runways wet near it, and 0 runways reported contaminated" - what the
// server and the headless client say of their copilots.
std::string told_by_nearest(const StationWet& told);

// **Where a plan from an airport may land** (copilot::PlanRequest::fields):
// the airports of `all` within `landing_fields_m` of the first end of
// `airport`'s that says its elevation, nearest first, each with all its ends
// that say theirs - at most `most_landing_airports` airports and
// `most_landing_fields` ends. An airport whose ends would pass that cap is
// passed over whole and the next tried, so that a big neighbour does not
// crowd the smaller ones out. None where the airport has no end with an
// elevation.
inline constexpr double landing_fields_m = 40000.0;
inline constexpr std::size_t most_landing_airports = 4;
inline constexpr std::size_t most_landing_fields = 24;
std::vector<world::RunwayEnd> landing_fields(const std::vector<world::RunwayEnd>& all,
                                             const std::vector<world::RunwayEnd>& airport);

} // namespace glideslope::frontend
