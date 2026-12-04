#include "net/told.hpp"

#include <utility>

namespace glideslope::net {

Told::Heard Told::hear(std::span<const std::uint8_t> body) {
    const std::optional<Message> kind = kind_of(body);
    if (!kind) {
        return Heard::nothing;
    }
    switch (*kind) {
    case Message::session: {
        Session m;
        if (read(body, m)) {
            session_ = std::move(m);
            return Heard::session;
        }
        return Heard::nothing;
    }
    case Message::lobby: {
        Lobby m;
        if (read(body, m)) {
            lobby_ = std::move(m);
            return Heard::lobby;
        }
        return Heard::nothing;
    }
    case Message::terrain_dataset: {
        TerrainDataset m;
        if (read(body, m)) {
            dataset_ = std::move(m);
            return Heard::dataset;
        }
        return Heard::nothing;
    }
    case Message::weather: {
        Weather m;
        if (!read(body, m)) {
            return Heard::nothing;
        }
        if (m.aloft_follows) {
            waiting_for_aloft_ = std::move(m);
            return Heard::nothing;
        }
        waiting_for_aloft_.reset();
        took(std::move(m), std::nullopt);
        return Heard::weather;
    }
    case Message::weather_aloft: {
        WeatherAloft m;
        // The forecast for the slot of the weather it completes, or none.
        if (!waiting_for_aloft_ || !read(body, m) || m.station != waiting_for_aloft_->station) {
            return Heard::nothing;
        }
        Weather w = std::move(*waiting_for_aloft_);
        waiting_for_aloft_.reset();
        took(std::move(w), std::move(m));
        return Heard::weather;
    }
    case Message::runway_conditions: {
        RunwayConditions m;
        if (!read(body, m)) {
            return Heard::nothing;
        }
        last_station_ = m.station;
        Station& s = stations_[m.station];
        s.runway_conditions = std::move(m);
        ++s.runway_conditions_heard;
        ++runway_conditions_heard_;
        return Heard::runway_conditions;
    }
    case Message::law_state: {
        LawState m;
        if (!read(body, m)) {
            return Heard::nothing;
        }
        law_state_ = std::move(m);
        ++law_states_heard_;
        return Heard::law_state;
    }
    case Message::given_state: {
        GivenPart m;
        if (!read(body, m)) {
            return Heard::nothing;
        }
        if (m.state.none) {
            given_parts_.clear();
            given_state_ = std::move(m.state);
            ++given_states_heard_;
            return Heard::given_state;
        }
        if (!given_parts_.empty()) {
            const GivenPart& other = given_parts_.begin()->second;
            if (other.state.aircraft != m.state.aircraft ||
                other.state.simulation_time_s != m.state.simulation_time_s ||
                other.parts != m.parts || other.controls != m.controls) {
                given_parts_.clear();
            }
        }
        given_parts_[m.part] = std::move(m);
        const GivenPart& any = given_parts_.begin()->second;
        if (given_parts_.size() != any.parts) {
            return Heard::nothing;
        }
        // Whole: the first's, and every run in turn, each where the one
        // before it ended, ending at the count.
        GivenState whole = given_parts_.at(0).state;
        whole.controls.clear();
        for (const auto& [number, part] : given_parts_) {
            if (part.first != whole.controls.size()) {
                given_parts_.clear();
                return Heard::nothing;
            }
            whole.controls.insert(whole.controls.end(), part.state.controls.begin(),
                                  part.state.controls.end());
        }
        const bool complete = whole.controls.size() == any.controls;
        given_parts_.clear();
        if (!complete) {
            return Heard::nothing;
        }
        given_state_ = std::move(whole);
        ++given_states_heard_;
        return Heard::given_state;
    }
    case Message::aircraft:
    case Message::controller_swap:
    case Message::watch:
    case Message::copilot_route:
    case Message::take_over_refused:
    case Message::learnt_landing_refused:
    case Message::traffic_instruction:
    case Message::ask_lesson:
    case Message::lesson:
        return Heard::nothing;
    }
    return Heard::nothing;
}

std::optional<AirSaid> Told::air_said(Heard heard) const {
    if (heard == Heard::weather) {
        return AirSaid{weather(), aloft(), std::nullopt};
    }
    if (heard == Heard::runway_conditions) {
        return AirSaid{std::nullopt, std::nullopt, runway_conditions()};
    }
    return std::nullopt;
}

void Told::took(Weather weather, std::optional<WeatherAloft> aloft) {
    last_station_ = weather.station;
    Station& s = stations_[weather.station];
    s.before = std::move(s.weather);
    s.before_aloft = std::move(s.aloft);
    s.weather = std::move(weather);
    s.aloft = std::move(aloft);
    ++s.weathers;
    ++weathers_;
}

} // namespace glideslope::net
