#include "frontend/same_air.hpp"

#include <cstdio>

#include <algorithm>

#include "platform/paths.hpp"
#include "world/digest.hpp"
#include "world/metar.hpp"
#include "world/runway_ground.hpp"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <fstream>
#include <iterator>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace glideslope::frontend {

StationRunways::StationRunways(std::filesystem::path cache, world::Fetch fetch,
                               std::chrono::steady_clock::duration retry_after)
    : load_([cache = std::move(cache), fetch = std::move(fetch)] {
          return world::world_runways(cache, fetch);
      }),
      retry_after_(retry_after) {}

StationRunways::~StationRunways() {
    // Before loading_ is destroyed, which waits for its thread.
    give_up_ = true;
}

bool StationRunways::lay(world::ReportedWeather& air, std::string* why) {
    if (air.runways_laid() || !air.has_runway_states()) {
        return false;
    }
    if (!all_) {
        if (failed_at_ && std::chrono::steady_clock::now() - *failed_at_ < retry_after_) {
            return false;
        }
        if (!loading_.valid()) {
            loading_ = std::async(std::launch::async, [this] {
                const world::FetchesGivenUp given_up(give_up_);
                return std::make_shared<const std::vector<world::RunwayEnd>>(load_());
            });
            return false;
        }
        if (loading_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            return false;
        }
        try {
            all_ = loading_.get();
        } catch (const std::exception& e) {
            failed_at_ = std::chrono::steady_clock::now();
            if (why != nullptr) {
                *why = std::string("the runways cannot be had, and a runway's reported state "
                                   "lies on none until they are asked for again: ") +
                       e.what();
            }
            return false;
        }
    }
    air.lay_runways(*all_);
    return true;
}

namespace {

net::RunwayCondition condition_said(const world::ContaminatedRunway& c) {
    return {c.end.latitude_deg, c.end.longitude_deg, c.end.heading_deg, c.end.length_m,
            static_cast<std::uint8_t>(c.code)};
}

} // namespace

world::ContaminatedRunway condition_heard(const net::RunwayCondition& c) {
    world::ContaminatedRunway out;
    out.end.latitude_deg = c.latitude_deg;
    out.end.longitude_deg = c.longitude_deg;
    out.end.heading_deg = c.heading_deg;
    out.end.length_m = c.length_m;
    out.code = c.code;
    return out;
}

net::RunwayConditions runway_conditions_said(const world::ReportedWeather& air,
                                             double changed_at_s, double now_s,
                                             std::uint8_t station) {
    net::RunwayConditions out;
    out.station = station;
    out.weather_changed_at_s = changed_at_s;
    if (std::isfinite(air.wet_until_s()) && air.wet_until_s() >= 0.0) {
        out.wet_until_s = air.wet_until_s();
    }
    for (const world::ContaminatedRunway& c : air.report().contaminated) {
        out.now.push_back(condition_said(c));
    }
    if (const world::WeatherReport* before = air.blending_from(now_s)) {
        for (const world::ContaminatedRunway& c : before->contaminated) {
            out.before.push_back(condition_said(c));
        }
    }
    return out;
}

bool HeardAir::conditions_heard(const net::RunwayConditions& conditions) {
    if (!slots_ || conditions.station >= slots_->slots().size() ||
        !slots_->slots()[conditions.station]) {
        return false;
    }
    const auto changed = changed_at_s_.find(conditions.station);
    if (changed == changed_at_s_.end() || conditions.weather_changed_at_s != changed->second) {
        return false;
    }
    world::ReportedWeather& reported = *slots_->slots()[conditions.station];
    std::vector<world::ContaminatedRunway> now;
    std::vector<world::ContaminatedRunway> before;
    for (const net::RunwayCondition& c : conditions.now) {
        now.push_back(condition_heard(c));
    }
    for (const net::RunwayCondition& c : conditions.before) {
        before.push_back(condition_heard(c));
    }
    reported.lay(std::move(now), std::move(before),
                   conditions.wet_until_s.value_or(-std::numeric_limits<double>::infinity()));
    return true;
}

world::WeatherReport fit_to_send(world::WeatherReport report) {
    std::string raw = report.surface.metar.raw;
    if (raw.size() <= net::most_metar_bytes) {
        return report;
    }
    while (raw.size() > net::most_metar_bytes) {
        const std::size_t space = raw.rfind(' ');
        raw.resize(space == std::string::npos ? 0 : space);
    }
    report.surface.metar = world::parse_metar(raw);
    return report;
}

std::string weather_logged(const world::WeatherReport* report, double at_s) {
    char at[48];
    std::snprintf(at, sizeof(at), "weather at %.3f s: ", at_s);
    if (report == nullptr) {
        return std::string(at) + "still air\n";
    }
    std::string said = at + report->surface.metar.raw + "\n";
    const std::string wind = world::surface_wind_said(*report);
    if (!wind.empty()) {
        said += at + wind + "\n";
    }
    return said;
}

WeatherSaid weather_said(const world::WeatherReport* report, double changed_at_s,
                         double blend_s, std::uint8_t station, double stations_changed_at_s) {
    WeatherSaid out;
    out.weather.station = station;
    out.weather.stations_changed_at_s = stations_changed_at_s;
    out.weather.changed_at_s = changed_at_s;
    out.weather.blend_s = blend_s;
    if (report == nullptr) {
        return out;
    }
    net::Weather& w = out.weather;
    w.metar = report->surface.metar.raw;
    w.latitude_deg = report->surface.latitude_deg;
    w.longitude_deg = report->surface.longitude_deg;
    w.elevation_m = report->surface.elevation_m;
    if (report->turbulence_severity) {
        w.turbulence_severity = static_cast<std::uint8_t>(*report->turbulence_severity);
    }
    w.air_seed = report->air_seed;
    for (const world::Microburst& b : report->microbursts) {
        w.microbursts.push_back(
            {b.latitude_deg, b.longitude_deg, b.radius_m, b.downdraught_mps, b.start_s,
             b.duration_s});
    }
    if (report->aloft) {
        w.aloft_follows = true;
        net::WeatherAloft a;
        a.station = station;
        a.time = report->aloft->time;
        for (const world::AloftLevel& l : report->aloft->levels) {
            a.levels.push_back(
                {l.pressure_hpa, l.height_m, l.wind_north_mps, l.wind_east_mps, l.temperature_c});
        }
        for (const world::NearGroundWind& g : report->aloft->near_ground) {
            a.near_ground.push_back({g.height_m, g.wind_north_mps, g.wind_east_mps});
        }
        out.aloft = std::move(a);
    }
    return out;
}

namespace {

void write_said(const WeatherSaid& said, std::vector<std::vector<std::uint8_t>>& out) {
    out.push_back(net::write(said.weather));
    if (said.aloft) {
        out.push_back(net::write(*said.aloft));
    }
}

} // namespace

std::vector<std::vector<std::uint8_t>> weather_said_on_joining(const world::StationSlots& slots,
                                                               std::size_t slot_count,
                                                               double blend_s, double now_s) {
    std::vector<std::vector<std::uint8_t>> out;
    const world::StationSlots::Stations& newest = slots.air();
    const double stations_changed_at_s =
        std::isfinite(slots.set_changed_at_s()) ? slots.set_changed_at_s() : 0.0;
    // **The changes of the stations that still reach the air from now on**,
    // the oldest first: the newest, and what each blends from while its
    // blend has not ended. One alone - not mid-change - is each slot now.
    std::vector<const world::StationSlots::Stations*> changes{&newest};
    for (const world::StationSlots::Stations* c = &newest;
         c->from && c->blend_s > 0.0 && now_s < c->at_s + c->blend_s; c = c->from.get()) {
        changes.push_back(c->from.get());
    }
    std::reverse(changes.begin(), changes.end());
    // Each change told as the slots that differ from the one before - a
    // station there in both is the same weather on the server, told once,
    // so that the joiner's is one weather in both too. Not mid-change, every
    // slot, emptied or not.
    const bool mid_change = changes.size() > 1;
    std::vector<const world::ReportedWeather*> joiner;
    for (const world::StationSlots::Stations* c : changes) {
        const bool last = c == &newest;
        // The newest change's slots are the slots now, every one there has
        // been; an older one's as they were.
        const std::size_t n = std::max({last ? slot_count : c->slots.size(),
                                        joiner.size(), c->slots.size()});
        const double at_s = last ? stations_changed_at_s : c->at_s;
        joiner.resize(n, nullptr);
        for (std::size_t i = 0; i < n; ++i) {
            const world::ReportedWeather* air =
                last ? (i < slots.slots().size() ? slots.slots()[i].get() : nullptr)
                     : (i < c->slots.size() ? c->slots[i].get() : nullptr);
            if (mid_change && air == joiner[i]) {
                continue;
            }
            joiner[i] = air;
            const auto slot = static_cast<std::uint8_t>(i);
            // An empty slot names the moment of the change it is told with.
            if (air == nullptr) {
                write_said(weather_said(nullptr, at_s, blend_s, slot, at_s), out);
                continue;
            }
            // **Everything it blends from**, oldest first: a station given a
            // new report while the last still blended blends from that
            // blend, and the joiner's must too.
            for (const world::ReportedWeather* from : air->blending_chain(now_s)) {
                write_said(weather_said(&from->report(), from->changed_at_s(), blend_s, slot,
                                        at_s),
                           out);
            }
            write_said(weather_said(&air->report(), air->changed_at_s(), blend_s, slot, at_s),
                       out);
            // The runways of a station let go since: told now, while the
            // joiner's slot is its; those of the slots now come after every
            // weather, as at every change.
            if (!last) {
                out.push_back(
                    net::write(runway_conditions_said(*air, air->changed_at_s(), now_s, slot)));
            }
        }
    }
    return out;
}

std::optional<world::WeatherReport> weather_heard(const net::Weather& weather,
                                                  const std::optional<net::WeatherAloft>& aloft) {
    if (weather.metar.empty()) {
        return std::nullopt;
    }
    world::WeatherReport r;
    r.surface.metar = world::parse_metar(weather.metar);
    r.surface.latitude_deg = weather.latitude_deg;
    r.surface.longitude_deg = weather.longitude_deg;
    r.surface.elevation_m = weather.elevation_m;
    if (weather.turbulence_severity) {
        r.turbulence_severity = static_cast<int>(*weather.turbulence_severity);
    }
    r.air_seed = weather.air_seed;
    for (const net::Microburst& b : weather.microbursts) {
        world::Microburst m;
        m.latitude_deg = b.latitude_deg;
        m.longitude_deg = b.longitude_deg;
        m.radius_m = b.radius_m;
        m.downdraught_mps = b.downdraught_mps;
        m.start_s = b.start_s;
        m.duration_s = b.duration_s;
        r.microbursts.push_back(m);
    }
    if (aloft) {
        world::WindsAloft a;
        // The forecast is the station's: Open-Meteo's is asked for there.
        a.latitude_deg = weather.latitude_deg;
        a.longitude_deg = weather.longitude_deg;
        a.time = aloft->time;
        for (const net::AloftLevel& l : aloft->levels) {
            a.levels.push_back(
                {l.pressure_hpa, l.height_m, l.wind_north_mps, l.wind_east_mps, l.temperature_c});
        }
        for (const net::NearGroundWind& g : aloft->near_ground) {
            a.near_ground.push_back({g.height_m, g.wind_north_mps, g.wind_east_mps});
        }
        r.aloft = std::move(a);
    }
    return r;
}

bool HeardAir::said(const net::AirSaid& said, std::string* why) {
    if (said.weather) {
        return heard(*said.weather, said.aloft, why);
    }
    return said.runway_conditions && conditions_heard(*said.runway_conditions);
}

bool HeardAir::heard(const net::Weather& weather, const std::optional<net::WeatherAloft>& aloft,
                     std::string* why) {
    std::optional<world::WeatherReport> report;
    try {
        report = weather_heard(weather, aloft);
    } catch (const world::MetarError& e) {
        if (why != nullptr) {
            *why = e.what();
        }
        return false;
    }
    // **Still air from the start is no weather at all**, as on a server
    // given none; after a station, a slot emptied, as the server's is.
    if (!report && !slots_) {
        return true;
    }
    if (!slots_) {
        slots_ = std::make_shared<world::StationSlots>(geoid_, ground_, water_);
        air_ = std::make_shared<SessionClocked>(slots_, clock_);
    }
    changed_at_s_[weather.station] = weather.changed_at_s;
    slots_->set(weather.station, std::move(report), weather.changed_at_s, weather.blend_s,
                weather.stations_changed_at_s);
    return true;
}

namespace {

std::string file_sha256(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        throw std::runtime_error("cannot read " + file.string());
    }
    const std::string text{std::istreambuf_iterator<char>(in), {}};
    return world::sha256_hex(std::span<const std::uint8_t>(
        reinterpret_cast<const std::uint8_t*>(text.data()), text.size()));
}

} // namespace

net::TerrainDataset collision_dataset(const std::filesystem::path& data) {
    const std::string coverage = file_sha256(data / "dem" / "coverage.txt");
    const std::string strips = file_sha256(data / "runways" / "strips.csv");
    const std::string rules = std::to_string(world::collision_ground_rules);
    const std::string lines = "coverage.txt " + coverage + "\nstrips.csv " + strips +
                              "\nground rules " + rules + "\n";
    const std::string hex = world::sha256_hex(std::span<const std::uint8_t>(
        reinterpret_cast<const std::uint8_t*>(lines.data()), lines.size()));
    net::TerrainDataset d;
    d.name = "Copernicus DEM GLO-30 and GLO-90, with runway strips";
    d.version = "coverage " + coverage.substr(0, 8) + ", strips " + strips.substr(0, 8) +
                ", ground rules " + rules;
    for (std::size_t i = 0; i + 1 < hex.size(); i += 2) {
        d.sha256.push_back(static_cast<std::uint8_t>(std::stoul(hex.substr(i, 2), nullptr, 16)));
    }
    return d;
}

std::string hash_hex(const net::TerrainDataset& dataset) {
    static const char digits[] = "0123456789abcdef";
    std::string out;
    for (const std::uint8_t b : dataset.sha256) {
        out += digits[b >> 4];
        out += digits[b & 0x0F];
    }
    return out;
}

std::string describe(const net::TerrainDataset& dataset) {
    return dataset.name + " (" + dataset.version + "), SHA-256 " + hash_hex(dataset);
}

world::GroundAt air_ground(const std::shared_ptr<world::CollisionGround>& collision,
                           std::shared_ptr<world::TilesAhead> ahead,
                           const world::Geoid* geoid) {
    // The runways the collision ground has, kept as long as it is.
    const std::shared_ptr<const world::RunwaySurfaces> runways(collision,
                                                               &collision->runways());
    auto ground = std::make_shared<world::CollisionGround>(
        std::make_shared<world::Dem>(ahead->coverage(), *ahead, geoid), runways);
    return [ground = std::move(ground), ahead = std::move(ahead)](double lat, double lon) {
        if (!ahead->had(lat, lon)) {
            throw world::GroundNotHad("the ground's tiles there are being fetched");
        }
        return ground->height_above_geoid(lat, lon);
    };
}

world::WaterAt air_water(const std::shared_ptr<world::CollisionGround>& collision,
                         std::shared_ptr<world::TilesAhead> ahead,
                         const world::Geoid* geoid) {
    const std::shared_ptr<const world::RunwaySurfaces> runways(collision,
                                                               &collision->runways());
    auto ground = std::make_shared<world::CollisionGround>(
        std::make_shared<world::Dem>(ahead->coverage(), *ahead, geoid), runways);
    return [ground = std::move(ground), ahead = std::move(ahead)](double lat, double lon) {
        if (!ahead->water_had(lat, lon)) {
            throw world::GroundNotHad("the ground's water mask there is being fetched");
        }
        const world::Water w = ground->water(lat, lon);
        return w == world::Water::ocean || w == world::Water::lake;
    };
}

std::optional<std::string> dem_source_said() {
    const std::string source = platform::dem_source();
    if (source.empty()) {
        return std::nullopt;
    }
    return "the DEM's tiles are fetched from GLIDESLOPE_DEM_SOURCE, " + source +
           ", not the Copernicus bucket";
}

bool same_ground(const net::TerrainDataset& a, const net::TerrainDataset& b) {
    // The hash is what is compared; the name and version are for a person.
    return a.sha256 == b.sha256;
}

void AirFlown::note(const std::array<double, 3>& wind, double latitude_deg,
                    double longitude_deg, const world::StationSlots& stations) {
    if (!stations.any()) {
        return;
    }
    double moved = -1.0;
    if (last_wind_) {
        moved = std::hypot(wind[0] - (*last_wind_)[0], wind[1] - (*last_wind_)[1],
                           wind[2] - (*last_wind_)[2]);
    }
    last_wind_ = wind;
    last_wind_step_mps_ = std::max(0.0, moved);
    std::vector<std::pair<double, double>> places;
    std::vector<std::string> names;
    for (const auto& slot : stations.slots()) {
        if (slot) {
            places.emplace_back(slot->report().surface.latitude_deg,
                                slot->report().surface.longitude_deg);
            names.push_back(slot->report().surface.metar.station);
        }
    }
    const std::vector<double> shares = world::station_weights(places, latitude_deg, longitude_deg);
    const auto most =
        static_cast<std::size_t>(std::max_element(shares.begin(), shares.end()) - shares.begin());
    if (steps_ == 0) {
        first_station_ = names[most];
        first_share_ = shares[most];
    }
    double first_share = 0.0;
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (names[i] == first_station_) {
            first_share = shares[i];
        }
    }
    least_first_share_ = std::min(least_first_share_, first_share);
    if (moved > worst_wind_step_mps_) {
        worst_wind_step_mps_ = moved;
        worst_at_step_ = steps_;
        first_share_at_worst_ = first_share;
    }
    last_station_ = names[most];
    last_share_ = shares[most];
    ++steps_;
}

std::string AirFlown::said() const {
    char line[400];
    std::snprintf(line, sizeof line,
                  "air flown: %zu steps, the wind changing by at most %.5f m/s in one, at step "
                  "%zu, where the first's share was %.3f; most of it %s's at the first (%.3f of "
                  "it), %s's at the last (%.3f of it), the first's share at least %.3f",
                  steps_, worst_wind_step_mps_, worst_at_step_, first_share_at_worst_,
                  first_station_.c_str(), first_share_,
                  last_station_.c_str(), last_share_, least_first_share_);
    return line;
}

std::vector<AirPoint> air_points(const std::filesystem::path& points) {
    std::ifstream in(points);
    if (!in) {
        throw std::runtime_error("cannot read the points " + points.string());
    }
    std::vector<AirPoint> out;
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        AirPoint p;
        std::istringstream words(line);
        std::string rest;
        if (!(words >> p.time_s >> p.latitude_deg >> p.longitude_deg >> p.height_m) ||
            (words >> rest)) {
            throw std::runtime_error("not TIME LAT LON HEIGHT in " + points.string() + ": " +
                                     line);
        }
        out.push_back(p);
    }
    if (out.empty()) {
        throw std::runtime_error("no points in " + points.string());
    }
    return out;
}

std::string air_at_points(sim::Weather& air, const std::vector<AirPoint>& points) {
    std::string out;
    char line[512];
    for (const AirPoint& p : points) {
        const sim::Conditions c = air.at(p.latitude_deg, p.longitude_deg, p.height_m, p.time_s);
        std::snprintf(line, sizeof line, "%.3f %.6f %.6f %.1f: %a %a %a %a %a %d %a %d %a\n",
                      p.time_s, p.latitude_deg, p.longitude_deg, p.height_m, c.wind_north_mps,
                      c.wind_east_mps, c.wind_down_mps, c.temperature_offset_c,
                      c.sea_level_pressure_hpa, c.turbulence_severity, c.wind_at_20ft_mps,
                      c.runway_condition, c.gust_factor_kt);
        out += line;
    }
    return out;
}

} // namespace glideslope::frontend
