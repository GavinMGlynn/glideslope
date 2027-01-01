#include "audio/sound_set.hpp"

#include "sim/lift_peak.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <mutex>
#include <fstream>
#include <iterator>
#include <sstream>
#include <vector>

namespace glideslope::audio {

double Rule::of(double value) const {
    // As SimGear reckons one: the factor times the figure held between the
    // least and the most - no most where it is 0 - then added to the
    // offset, or taken from it where the factor is below 0.
    double p = std::abs(factor) * value;
    if (max > 0.0 && p > max) {
        p = max;
    } else if (p < min) {
        p = min;
    }
    return factor < 0.0 ? offset - p : offset + p;
}

double value_of(By by, const Figures& f) {
    switch (by) {
    case By::drive:
        return f.drive;
    case By::log_drive:
        return std::log10(std::max(f.drive, 1e-6));
    case By::power:
        return f.power;
    case By::airspeed:
        return f.airspeed_kts;
    case By::sink:
        return f.sink_fps;
    case By::one:
        break;
    }
    return 1.0;
}

SoundSet parse_sound_set(const std::string& id, std::string_view text, const LoadRecording& load) {
    SoundSet s;
    s.id = id;
    bool kind = false;
    bool wind = false;
    bool touchdown = false;
    bool stall = false;
    bool other = false;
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
            return SoundSetError(id + ".sound, line " + std::to_string(line_number) + ": " +
                                 why);
        };
        const auto number = [&](std::size_t i, const char* what, double low, double high) {
            if (i >= w.size()) {
                throw wrong(std::string("no ") + what);
            }
            char* end = nullptr;
            const double v = std::strtod(w[i].c_str(), &end);
            if (*end != '\0' || !(v >= low && v <= high)) {
                throw wrong(std::string(what) + " must be a number from " +
                            std::to_string(low) + " to " + std::to_string(high) + ", not \"" +
                            w[i] + "\"");
            }
            return v;
        };
        const auto layer = [&](bool engine_figures) {
            if (w.size() != 14 || w[2] != "pitch" || w[8] != "volume") {
                throw wrong(w[0] + " FILE pitch BY FACTOR OFFSET MIN MAX volume BY FACTOR "
                                   "OFFSET MIN MAX");
            }
            const auto by = [&](std::size_t i) {
                static const std::vector<std::pair<std::string, By>> names{
                    {"drive", By::drive}, {"log-drive", By::log_drive}, {"power", By::power},
                    {"airspeed", By::airspeed}, {"sink", By::sink}, {"one", By::one}};
                for (const auto& [name, b] : names) {
                    if (w[i] == name) {
                        if (!engine_figures && (b == By::drive || b == By::log_drive ||
                                                b == By::power)) {
                            throw wrong("only an engine's recording follows her " + name);
                        }
                        if (b == By::sink && w[0] != "touchdown") {
                            throw wrong("only a touchdown follows her sink");
                        }
                        return b;
                    }
                }
                throw wrong("unknown figure \"" + w[i] + "\"");
            };
            const auto rule = [&](std::size_t i, double most) {
                Rule r;
                r.by = by(i);
                r.factor = number(i + 1, "factor", -1000, 1000);
                r.offset = number(i + 2, "offset", -1000, 1000);
                r.min = number(i + 3, "least", 0, most);
                r.max = number(i + 4, "most", 0, most);
                if (r.max > 0.0 && r.max < r.min) {
                    throw wrong("a most below its least");
                }
                return r;
            };
            Layer l;
            l.file = w[1];
            l.pitch = rule(3, 8.0);
            l.volume = rule(9, 4.0);
            try {
                l.recording = load(l.file);
            } catch (const RecordingError& e) {
                throw wrong(e.what());
            }
            if (!l.recording) {
                throw wrong("no recording " + l.file);
            }
            return l;
        };
        if (w[0] == "kind") {
            if (w.size() != 2 || (w[1] != "piston" && w[1] != "turbine")) {
                throw wrong("expected kind piston|turbine");
            }
            s.engine = w[1] == "piston" ? EngineKind::piston : EngineKind::turbine;
            kind = true;
        } else if (w[0] == "engine") {
            s.engines.push_back(layer(true));
        } else if (w[0] == "wind") {
            s.wind = layer(false);
            wind = true;
        } else if (w[0] == "gear") {
            s.gear = layer(false);
        } else if (w[0] == "flaps") {
            s.flaps = layer(false);
        } else if (w[0] == "touchdown") {
            s.touchdown = layer(false);
            touchdown = true;
        } else if (w[0] == "stall-warning") {
            s.stall_warning = layer(false);
            stall = true;
        } else if (w[0] == "heard-as-other") {
            if (w.size() != 2) {
                throw wrong("expected heard-as-other DRIVE");
            }
            s.heard_as_other_drive = number(1, "drive", 1, 100000);
            other = true;
        } else {
            throw wrong("unknown line \"" + w[0] + "\"");
        }
    }
    const auto missing = [&](bool had, const char* what) {
        if (!had) {
            throw SoundSetError(id + ".sound gives no " + what);
        }
    };
    missing(kind, "kind");
    missing(!s.engines.empty(), "engine");
    missing(wind, "wind");
    missing(touchdown, "touchdown");
    missing(stall, "stall-warning");
    missing(other, "heard-as-other");
    return s;
}

SoundSet read_sound_set(const std::filesystem::path& data, const std::string& id) {
    const std::filesystem::path path = data / "sound" / (id + ".sound");
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw SoundSetError("cannot read " + path.string());
    }
    return parse_sound_set(id, std::string(std::istreambuf_iterator<char>(in), {}),
                           [&data](const std::string& file) {
                               // **Each recording read once a process**: a flight
                               // loads her own set and every other aircraft's.
                               static std::mutex mutex;
                               static std::map<std::filesystem::path,
                                               std::shared_ptr<const Recording>>
                                   read;
                               const std::filesystem::path file_path =
                                   data / "sound" / "recordings" / file;
                               const std::lock_guard lock(mutex);
                               auto& r = read[file_path];
                               if (!r) {
                                   r = std::make_shared<const Recording>(read_wav(file_path));
                               }
                               return r;
                           });
}

SoundSet own_sound_set(const std::filesystem::path& data, const std::string& id,
                       const std::string& model, double airspeed_kts) {
    SoundSet s = read_sound_set(data, id);
    const double margin = sim::stall_warning_margin(data, model);
    s.stall_alpha_clean_deg =
        sim::lift_peak(data / "jsbsim", model, airspeed_kts, 0.0, margin).warning_alpha_deg;
    s.stall_alpha_flaps_deg =
        sim::lift_peak(data / "jsbsim", model, airspeed_kts, 1.0, margin).warning_alpha_deg;
    return s;
}

} // namespace glideslope::audio
