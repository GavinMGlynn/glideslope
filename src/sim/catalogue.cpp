#include "sim/catalogue.hpp"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <sstream>
#include <vector>

namespace glideslope::sim {

std::string_view name_of(AircraftClass of) {
    switch (of) {
    case AircraftClass::light_aircraft:
        return "light-aircraft";
    case AircraftClass::seaplane:
        return "seaplane";
    case AircraftClass::second_world_war:
        return "second-world-war";
    case AircraftClass::business_jet:
        return "business-jet";
    case AircraftClass::airliner:
        return "airliner";
    case AircraftClass::fighter:
        return "fighter";
    case AircraftClass::bomber:
        return "bomber";
    }
    return "";
}

std::optional<AircraftClass> class_from_name(std::string_view name) {
    if (name == "light-aircraft") {
        return AircraftClass::light_aircraft;
    }
    if (name == "seaplane") {
        return AircraftClass::seaplane;
    }
    if (name == "second-world-war") {
        return AircraftClass::second_world_war;
    }
    if (name == "business-jet") {
        return AircraftClass::business_jet;
    }
    if (name == "airliner") {
        return AircraftClass::airliner;
    }
    if (name == "fighter") {
        return AircraftClass::fighter;
    }
    if (name == "bomber") {
        return AircraftClass::bomber;
    }
    return std::nullopt;
}

std::optional<double> flap_limit_kts(const std::vector<std::pair<double, double>>& limits,
                                     double flap_deg) {
    if (limits.empty() || flap_deg <= flap_in_deg) {
        return std::nullopt;
    }
    for (const auto& [deg, kts] : limits) {
        if (deg >= flap_deg - flap_in_deg) {
            return kts;
        }
    }
    return limits.back().second;
}

CatalogueEntry parse_catalogue_entry(const std::string& id, std::string_view text) {
    CatalogueEntry e;
    e.id = id;
    bool started = false;
    bool classed = false;
    std::istringstream in{std::string(text)};
    int line_number = 0;
    for (std::string line; std::getline(in, line);) {
        ++line_number;
        if (const auto hash = line.find('#'); hash != std::string::npos) {
            line.erase(hash);
        }
        std::istringstream words(line);
        std::vector<std::string> w;
        for (std::string word; words >> word;) {
            w.push_back(word);
        }
        if (w.empty()) {
            continue;
        }
        const auto wrong = [&](const std::string& why) {
            return CatalogueError(id + ".aircraft, line " +
                                  std::to_string(line_number) + ": " + why);
        };
        const auto number = [&](const std::string& word, const char* what, double low,
                                double high) {
            char* end = nullptr;
            const double v = std::strtod(word.c_str(), &end);
            if (word.empty() || *end != '\0' || !(v >= low && v <= high)) {
                throw wrong(std::string(what) + " must be a number from " +
                            std::to_string(low) + " to " + std::to_string(high) +
                            ", not \"" + word + "\"");
            }
            return v;
        };
        if (w[0] == "name") {
            if (w.size() < 2) {
                throw wrong("name TEXT");
            }
            e.name.clear();
            for (std::size_t i = 1; i < w.size(); ++i) {
                e.name += (i > 1 ? " " : "") + w[i];
            }
        } else if (w[0] == "model") {
            if (w.size() != 2) {
                throw wrong("model NAME");
            }
            e.model = w[1];
        } else if (w[0] == "start") {
            if (w.size() != 3) {
                throw wrong("start AIRSPEED_KT THROTTLE");
            }
            e.start_airspeed_kts = number(w[1], "the airspeed", 1.0, 1000.0);
            e.start_throttle = number(w[2], "the throttle", 0.0, 1.0);
            started = true;
        } else if (w[0] == "class") {
            if (w.size() != 2) {
                throw wrong("class NAME");
            }
            const auto of = class_from_name(w[1]);
            if (!of) {
                throw wrong("no class \"" + w[1] + "\"");
            }
            e.aircraft_class = *of;
            classed = true;
        } else if (w[0] == "seaplane") {
            if (w.size() != 1) {
                throw wrong("seaplane, alone");
            }
            e.seaplane = true;
        } else if (w[0] == "mixture-lever") {
            if (w.size() != 2) {
                throw wrong("mixture-lever FULL_RICH_BELOW_FT");
            }
            e.mixture_lever = true;
            e.full_rich_below_ft = number(w[1], "the height", 0.0, 20000.0);
        } else if (w[0] == "airscrew-coarse-above") {
            if (w.size() != 2) {
                throw wrong("airscrew-coarse-above KCAS");
            }
            e.coarse_above_kcas = number(w[1], "the speed", 0.0, 1000.0);
        } else if (w[0] == "speedbrakes") {
            if (w.size() != 1) {
                throw wrong("speedbrakes, alone");
            }
            e.speedbrakes = true;
        } else if (w[0] == "reversers") {
            if (w.size() != 2) {
                throw wrong("reversers IDLE_BY_KT");
            }
            e.reverse_idle_kts = number(w[1], "the speed reverse is brought to idle at", 20.0, 120.0);
        } else if (w[0] == "gear-extended") {
            if (w.size() != 2) {
                throw wrong("gear-extended KCAS");
            }
            e.gear_extended_kts = number(w[1], "her gear-extended speed", 60.0, 400.0);
        } else if (w[0] == "squat-switch") {
            if (w.size() != 1) {
                throw wrong("squat-switch, alone");
            }
            e.squat_switch = true;
        } else if (w[0] == "told") {
            if (w.size() < 2 || w.size() > 1 + most_told || !e.told.empty()) {
                throw wrong("told NAME..., one line of 1 to " + std::to_string(most_told));
            }
            e.told.assign(w.begin() + 1, w.end());
        } else if (w[0] == "flap-limit") {
            if (w.size() != 3) {
                throw wrong("flap-limit DEG KCAS");
            }
            const double deg = number(w[1], "the flap", flap_in_deg, 90.0);
            const double kts = number(w[2], "her flap limit speed", 40.0, 400.0);
            for (const auto& [at, limit] : e.flap_limits_kts) {
                if (at == deg) {
                    throw wrong("a second flap-limit for " + w[1] + " degrees");
                }
            }
            e.flap_limits_kts.emplace_back(deg, kts);
            std::sort(e.flap_limits_kts.begin(), e.flap_limits_kts.end());
        } else if (w[0] == "yaw-damper") {
            if (w.size() != 3) {
                throw wrong("yaw-damper PER_DEGPS INTEGRAL_RATE");
            }
            e.yaw_damper_per_degps = number(w[1], "the yaw damper's gain", 0.0, 1.0);
            e.rudder_integral_rate = number(w[2], "the rudder integral's rate", 0.0, 1.0);
        } else if (w[0] == "brakes") {
            if (w.size() != 3) {
                throw wrong("brakes TYRE_PSI ANTI_SKID");
            }
            WheelBrakes b;
            b.tyre_pressure_psi = number(w[1], "the tyre pressure", 1.0, 1000.0);
            if (w[2] == "fully-modulating") {
                b.anti_skid = AntiSkid::fully_modulating;
            } else if (w[2] == "quasi-modulating") {
                b.anti_skid = AntiSkid::quasi_modulating;
            } else if (w[2] == "on-off") {
                b.anti_skid = AntiSkid::on_off;
            } else if (w[2] == "none") {
                b.anti_skid = AntiSkid::none;
            } else {
                throw wrong("no anti-skid \"" + w[2] +
                            "\": fully-modulating, quasi-modulating, on-off or none");
            }
            e.brakes = b;
        } else {
            throw wrong("no command \"" + w[0] + "\"");
        }
    }
    if (e.name.empty() || e.model.empty() || !started || !classed) {
        throw CatalogueError(id + ".aircraft must give the aircraft's name, model, "
                                  "start and class");
    }
    if (!e.seaplane && !e.brakes) {
        throw CatalogueError(id + ".aircraft must give its brakes - its tyres' pressure and "
                                  "its anti-skid - as it is not a seaplane");
    }
    return e;
}

std::vector<CatalogueEntry> read_catalogue(const std::filesystem::path& data) {
    std::vector<CatalogueEntry> entries;
    const std::filesystem::path dir = data / "aircraft";
    std::error_code error;
    for (const auto& file : std::filesystem::directory_iterator(dir, error)) {
        if (file.path().extension() != ".aircraft") {
            continue;
        }
        std::ifstream in(file.path(), std::ios::binary);
        if (!in) {
            throw CatalogueError("cannot read " + file.path().string());
        }
        CatalogueEntry e =
            parse_catalogue_entry(file.path().stem().string(),
                                  std::string(std::istreambuf_iterator<char>(in), {}));
        const std::filesystem::path model =
            data / "jsbsim" / "aircraft" / e.model / (e.model + ".xml");
        if (!std::filesystem::exists(model)) {
            throw CatalogueError(e.id + ".aircraft names the model " + e.model +
                                 ", which is not in " + (data / "jsbsim").string());
        }
        entries.push_back(std::move(e));
    }
    if (error) {
        throw CatalogueError("cannot read " + dir.string() + ": " + error.message());
    }
    std::sort(
        entries.begin(), entries.end(),
        [](const CatalogueEntry& a, const CatalogueEntry& b) { return a.id < b.id; });
    return entries;
}

CatalogueEntry find_aircraft(const std::filesystem::path& data, const std::string& id) {
    for (CatalogueEntry& e : read_catalogue(data)) {
        if (e.id == id) {
            return e;
        }
    }
    throw CatalogueError("no aircraft " + id + " in " + (data / "aircraft").string());
}

std::optional<CatalogueEntry> known_aircraft(const std::filesystem::path& data,
                                             const std::string& id) {
    for (CatalogueEntry& e : read_catalogue(data)) {
        if (e.id == id) {
            return e;
        }
    }
    return std::nullopt;
}

} // namespace glideslope::sim
