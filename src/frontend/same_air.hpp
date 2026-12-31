#pragma once

// **The same air and the same ground on the server and every client**
// (REQUIREMENTS.md section 6.3): what the server sends of its weather and its
// collision ground, made from what it flies, and what a client makes of it -
// in one place, shared by the server and both clients, so that the two ends
// cannot turn a message into different air.
//
// `src/net/` holds the messages and nothing of the world; turning a
// `world::WeatherReport` into a `net::Weather` is the server's, and turning it
// back the client's (net/messages.hpp). Both are here.

#include "net/messages.hpp"
#include "net/told.hpp"
#include "sim/weather.hpp"
#include "world/dem.hpp"
#include "world/download.hpp"
#include "world/geoid.hpp"
#include "world/runway_ground.hpp"
#include "world/weather.hpp"

#include <filesystem>
#include <array>
#include <atomic>
#include <chrono>
#include <functional>
#include <map>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace glideslope::frontend {

// **A report made fit to send**: its METAR cut, word by word from the end, to
// what a `WEATHER` may carry (net::most_metar_bytes), and read again, so that
// the server flies what it sends - a report cut on the wire alone would be
// one the server flew and its clients did not. A report that fits is
// returned as it was.
world::WeatherReport fit_to_send(world::WeatherReport report);

// **What the server logs as the weather changes**, at `at_s` on the session's
// clock: "weather at T s: <METAR>", or "still air" with no report; and, where
// the METAR gives no wind, a second line naming what stands in for it
// (world::surface_wind_said) - at the first fetch, at every re-fetch of
// `--weather STATION`, and for a `--metar`.
std::string weather_logged(const world::WeatherReport* report, double at_s);

// **The runways a report's runway states lie on**, laid on the air flown
// once they are had - and never waited for. OurAirports' runways
// (world::world_runways) are fetched and read on a thread of their own, begun
// the first time the air flown has a runway's state, so that air without one
// reaches no network; the stepping thread and the frame loop only look
// whether they have come. **Until they have**, a state reported lies on no
// runway, and the runways are as the weather alone says - wet in rain, dry
// otherwise - and from the step after they come, on the runway it names.
// **Runways that cannot be had are asked for again an hour later**
// (`retry_after`), not at once - every try is a fetch's own retries - and not
// never, as a server runs for days; `lay` says why at each failure. Let go
// while they are being fetched, the fetch is given up (world::FetchesGivenUp)
// and only that is waited for.
class StationRunways {
public:
    using Load = std::function<std::vector<world::RunwayEnd>()>;
    static constexpr std::chrono::steady_clock::duration default_retry_after =
        std::chrono::hours(1);
    StationRunways(std::filesystem::path cache, world::Fetch fetch,
                   std::chrono::steady_clock::duration retry_after = default_retry_after);
    // Any other source, for a test: a slow one, or one that fails.
    explicit StationRunways(Load load,
                            std::chrono::steady_clock::duration retry_after = default_retry_after)
        : load_(std::move(load)), retry_after_(retry_after) {}
    ~StationRunways();
    StationRunways(const StationRunways&) = delete;
    StationRunways& operator=(const StationRunways&) = delete;

    // **Lays the runways on `air` if it wants them and they are had**: true
    // when it has just laid them - what `air` flies has changed. Never waits.
    bool lay(world::ReportedWeather& air, std::string* why = nullptr);

private:
    Load load_;
    std::atomic<bool> give_up_{false};
    std::future<std::shared_ptr<const std::vector<world::RunwayEnd>>> loading_;
    std::shared_ptr<const std::vector<world::RunwayEnd>> all_;
    std::chrono::steady_clock::duration retry_after_;
    // When the last try failed; none, if none has.
    std::optional<std::chrono::steady_clock::time_point> failed_at_;
};

// **A runway a server said its air lays a condition on**, as a client has
// it: the end and the code, nothing else of the runway being said.
world::ContaminatedRunway condition_heard(const net::RunwayCondition& c);

// **What a server says of the runways its air lays a condition on**
// (net::RunwayConditions), for the weather that took over at `changed_at_s`,
// at `now_s` on the session's clock.
net::RunwayConditions runway_conditions_said(const world::ReportedWeather& air,
                                             double changed_at_s, double now_s,
                                             std::uint8_t station = 0);

// What the server sends of the weather it flies: still air (an empty METAR)
// for none, and the forecast above the station as a `WEATHER_ALOFT` where the
// report has one. `changed_at_s` and `blend_s` are when it took over on the
// session's clock and how long it blends in over (net::Weather); `station`
// its slot, and `stations_changed_at_s` when the server's stations last
// changed (world::StationSlots).
struct WeatherSaid {
    net::Weather weather;
    std::optional<net::WeatherAloft> aloft;
};
WeatherSaid weather_said(const world::WeatherReport* report, double changed_at_s,
                         double blend_s, std::uint8_t station = 0,
                         double stations_changed_at_s = 0.0);

// **Everything a client joining is told of a server's weather**, as the
// messages' bodies (`WEATHER`, `WEATHER_ALOFT`, `RUNWAY_CONDITIONS`), in
// order. Not while the stations change: each of `slot_count` slots - every
// one the server has had - its weather now, after what it blends from while
// it does (world::ReportedWeather::blending_from), an empty slot naming the
// moment the stations last changed. **Joining while the stations change**,
// before the newest change's blend has ended: first each change of the
// stations that still reaches the air - what the newest blends from, and
// what that blends from while its own blend has not ended, the oldest first
// - told as the slots that differ from the change before, at the moment of
// its change, each station let go since with its runways after it; then the
// slots the newest differs in. So the joiner's world::StationSlots makes the
// server's changes from the server's stations, and does not fly the new
// stations whole until the blend ends. Each weather names when it took over
// (world::ReportedWeather::changed_at_s), and an emptied slot the moment of
// its change. The runways of the slots now are not in it: they are told as
// at every change (runway_conditions_said).
std::vector<std::vector<std::uint8_t>> weather_said_on_joining(const world::StationSlots& slots,
                                                               std::size_t slot_count,
                                                               double blend_s, double now_s);

// **What a client makes of it**: the report the server flies, read with the
// same rules, or nothing for still air. Throws world::MetarError for a METAR
// these rules cannot read, which a server of this version never sends.
std::optional<world::WeatherReport> weather_heard(const net::Weather& weather,
                                                  const std::optional<net::WeatherAloft>& aloft);

// **The collision ground's identity** (REQUIREMENTS.md section 4.1): the
// Copernicus DEM as this build knows it - `dem/coverage.txt`, made from the
// two buckets' pinned tile lists - with the runway strips the ground under
// runways is made from (`runways/strips.csv`) and the rules it is made by
// (world::collision_ground_rules). The hash is SHA-256 over a line for each:
// "coverage.txt <its SHA-256>\nstrips.csv <its SHA-256>\nground rules <n>\n".
// Throws std::runtime_error if either file cannot be read.
net::TerrainDataset collision_dataset(const std::filesystem::path& data);
// Its hash as hexadecimal, and the whole of it as a line for a person.
std::string hash_hex(const net::TerrainDataset& dataset);
std::string describe(const net::TerrainDataset& dataset);

// **The ground the air is flown over**, on the server and every client
// alike: the collision ground's height above the sea, where `ahead` has its
// tiles; elsewhere world::GroundNotHad, the tiles asked for, so that the
// air's ground - its lift reaching 32 km up and down the wind - never waits
// on the network (world::GroundLift says what is flown meanwhile).
// Read through a Dem of its own over `ahead`'s tiles, which never fetches
// (world::TilesAhead), with `collision`'s runways.
world::GroundAt air_ground(const std::shared_ptr<world::CollisionGround>& collision,
                           std::shared_ptr<world::TilesAhead> ahead,
                           const world::Geoid* geoid);
// **Where the air's thermals do not rise from**: the collision ground's water
// body mask - the sea or a lake, a runway being land - where `ahead` has
// it; elsewhere world::GroundNotHad, the mask asked for, and the place taken
// as land until it comes. A river is land: a thermal's foot is wider than
// most rivers the mask marks.
world::WaterAt air_water(const std::shared_ptr<world::CollisionGround>& collision,
                         std::shared_ptr<world::TilesAhead> ahead,
                         const world::Geoid* geoid);
bool same_ground(const net::TerrainDataset& a, const net::TerrainDataset& b);


// **Whether the collision ground's tiles come from a stand-in**: with
// GLIDESLOPE_DEM_SOURCE set (world::dem_fetched_from), the line every program
// says as it prepares its ground - "the DEM's tiles are fetched from
// GLIDESLOPE_DEM_SOURCE, <it>, not the Copernicus bucket" - so that a ground
// a test served is never taken for the bucket's; nothing, when it is not.
std::optional<std::string> dem_source_said();

// **Weather on the session's clock**: the air at the session's time, not at
// the aircraft's own. Each JSBSim instance counts its own time from when it
// was made, and an aircraft made later - a player joining, a wreck flying
// again - would fly gusts, a blend and a microburst at a time of its own,
// apart from the aircraft alongside it. `clock` reads the session's time.
class SessionClocked : public sim::Weather {
public:
    SessionClocked(std::shared_ptr<sim::Weather> air, std::function<double()> clock)
        : air_(std::move(air)), clock_(std::move(clock)) {}
    sim::Conditions at(double latitude_deg, double longitude_deg, double height_m,
                       double) override {
        return air_->at(latitude_deg, longitude_deg, height_m, clock_());
    }

private:
    std::shared_ptr<sim::Weather> air_;
    std::function<double()> clock_;
};

// **A client's copy of the server's air**: each whole weather heard
// (net::Told), into the slot it is for (world::StationSlots), made into the
// air a predicted aircraft flies - the same stations the server flies, over `ground`
// (the collision ground, as on the server: glideslope_server's Fleet::fly_in),
// on the session's `clock`, blended from when the server blended it and over
// as long - so that the client flies the server's weather and not a fetch of
// its own. Still air from the start is no weather at all, as on a server given
// none; still air after a weather is the standard atmosphere with no wind,
// because an aircraft given no weather keeps the last it was given.
class HeardAir {
public:
    HeardAir(const world::Geoid* geoid, world::GroundAt ground, std::function<double()> clock,
             world::WaterAt water = {})
        : geoid_(geoid), ground_(std::move(ground)), water_(std::move(water)),
          clock_(std::move(clock)) {}

    // **A METAR these rules cannot read is refused**, and the air flown
    // before it kept: false, with why. A server of this version never sends
    // one, and a client is not to be ended by one that does.
    bool heard(const net::Weather& weather, const std::optional<net::WeatherAloft>& aloft,
               std::string* why = nullptr);

    // **The runways the server's air lays a condition on**, and until when
    // the runways near the station stay wet - laid on the weather flown if
    // they are for it (the one that took over when they say), and dropped
    // otherwise: false. So a client flies the server's runways without
    // fetching any, and a client joined after the rain the wet runway the
    // server still flies.
    bool conditions_heard(const net::RunwayConditions& conditions);

    // **One thing the server said of its air** (net::AirSaid), taken as it
    // was said: a weather flown (`heard`), or runways laid
    // (`conditions_heard`). Both clients make their air so, each thing in
    // the order said - a slot told three weathers on joining is made three
    // changes, as the server made them. False, with why for a weather, for
    // what was not taken.
    bool said(const net::AirSaid& said, std::string* why = nullptr);

    // What an aircraft is to fly: null for still air from the start.
    const std::shared_ptr<sim::Weather>& air() const { return air_; }
    // **The station most of the air at a place is**, for drawing its sky;
    // null for still air.
    std::shared_ptr<world::ReportedWeather> reported(double latitude_deg,
                                                     double longitude_deg) const {
        return slots_ ? slots_->nearest(latitude_deg, longitude_deg) : nullptr;
    }
    // The stations flown; null for still air from the start.
    const std::shared_ptr<world::StationSlots>& stations() const { return slots_; }

private:
    const world::Geoid* geoid_;
    world::GroundAt ground_;
    world::WaterAt water_;
    std::function<double()> clock_;
    std::shared_ptr<world::StationSlots> slots_;
    // When each slot's weather took over, as its server said.
    std::map<std::uint8_t, double> changed_at_s_;
    std::shared_ptr<sim::Weather> air_;
};

// **The air an aircraft flew, step by step, of stations** (world::StationSlots):
// how much the wind changed in the worst step, which station was most of the
// air at the first step and the last, and the least share the first had - a
// flight from one station towards another (server_stations.cmake,
// window_stations.cmake). Both the headless client and the window's flight
// say it the same way.
class AirFlown {
public:
    // After each step: the wind the aircraft flew, metres a second north,
    // east and down, where it is, and the stations it flew.
    void note(const std::array<double, 3>& wind_mps, double latitude_deg, double longitude_deg,
              const world::StationSlots& stations);
    // Steps noted; nought, none.
    std::size_t steps() const { return steps_; }
    // How much the wind changed in the last step noted; nought after the
    // first.
    double last_wind_step_mps() const { return last_wind_step_mps_; }
    // "air flown: N steps, the wind changing by at most W m/s in one, at step
    // K, where the first's share was R; most of it X's at the first (F of
    // it), Y's at the last (S of it), the first's share at least L" - where
    // the worst step came, so that a reader sees whether it was in the blend.
    std::string said() const;

private:
    std::optional<std::array<double, 3>> last_wind_;
    double last_wind_step_mps_ = 0.0;
    double worst_wind_step_mps_ = 0.0;
    std::size_t worst_at_step_ = 0;
    double first_share_at_worst_ = 0.0;
    std::size_t steps_ = 0;
    std::string first_station_;
    double first_share_ = 0.0;
    std::string last_station_;
    double last_share_ = 0.0;
    double least_first_share_ = 1.0;
};

// **The air at given moments and places, to the last bit**, for a test to
// compare one program's air with another's (`--test-say-air`): what a
// client flies of its server's stations against what the server flies.
// `points` is a file of lines "TIME LAT LON HEIGHT" - seconds on the
// session's clock, degrees, metres above the ellipsoid; a blank line or one
// beginning '#' is passed over. Throws std::runtime_error for a file that
// cannot be read or a line that is not four numbers, or one with none.
struct AirPoint {
    double time_s = 0.0;
    double latitude_deg = 0.0;
    double longitude_deg = 0.0;
    double height_m = 0.0;
};
std::vector<AirPoint> air_points(const std::filesystem::path& points);
// A line for each point, in order: the point, and every field of
// sim::Conditions there and then - each double as C's "%a", exactly.
std::string air_at_points(sim::Weather& air, const std::vector<AirPoint>& points);

} // namespace glideslope::frontend
