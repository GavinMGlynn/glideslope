#include "audio/mixer.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace glideslope::audio {

double other_gain_at(double distance_m) {
    if (!(distance_m < other_heard_within_m)) {
        return 0.0;
    }
    return distance_m <= other_full_within_m ? 1.0 : other_full_within_m / distance_m;
}

Mixer::Mixer(const SoundSet& own, int rate)
    : own_(own), rate_(rate), smooth_(1.0 - std::exp(-1.0 / (0.02 * rate))) {}

void Mixer::hear(const Heard& heard) {
    if (heard_once_) {
        gear_moving_ = own_.gear.has_value() && std::abs(heard.gear - heard_.gear) > 1e-6;
        flaps_moving_ = own_.flaps.has_value() && std::abs(heard.flaps - heard_.flaps) > 1e-6;
        if (heard.on_surface && !heard_.on_surface && static_cast<double>(off_surface_frames_) >=
                                                             touchdown_after_off_s * rate_) {
            Figures f;
            f.sink_fps = heard.sink_fps;
            f.airspeed_kts = heard.airspeed_kts;
            touchdown_volume_ = own_.touchdown.volume_at(f);
            // From its start, at its pitch and loudness at once: a voice
            // first played rises to neither.
            touchdown_voice_ = Voice{};
            touchdown_voice_.started = true;
            touchdown_voice_.pitch = own_.touchdown.pitch_at(f);
            touchdown_voice_.volume = touchdown_volume_;
            ++touchdowns_;
        }
    }
    if (heard.on_surface) {
        off_surface_frames_ = 0;
    }
    stall_on_ = !heard.on_surface &&
                heard.alpha_deg >= own_.stall_warning_alpha_deg(heard.flaps);
    engines_.resize(heard.engines.size(), std::vector<Voice>(own_.engines.size()));
    for (auto it = others_.begin(); it != others_.end();) {
        const bool still = std::any_of(heard.others.begin(), heard.others.end(),
                                       [&](const OtherHeard& o) { return o.key == it->first; });
        it = still ? std::next(it) : others_.erase(it);
    }
    heard_ = heard;
    heard_once_ = true;
}

double Mixer::play(Voice& v, const Layer& layer, double pitch, double volume, bool loop) {
    const Recording& r = *layer.recording;
    if (!v.started) {
        // First heard at what it is asked, not risen to it from nothing.
        v.pitch = pitch;
        v.started = true;
    }
    v.pitch += smooth_ * (pitch - v.pitch);
    v.volume += smooth_ * (volume - v.volume);
    const auto n = static_cast<double>(r.samples.size());
    if (v.position >= n) {
        if (!loop) {
            return 0.0;
        }
        v.position = std::fmod(v.position, n);
    }
    // Between its two samples either side, the one after the last wrapping
    // to the first where it loops.
    const auto i = static_cast<std::size_t>(v.position);
    const double t = v.position - static_cast<double>(i);
    const std::size_t j = i + 1 < r.samples.size() ? i + 1 : (loop ? 0 : i);
    const double s = (1.0 - t) * static_cast<double>(r.samples[i]) + t * static_cast<double>(r.samples[j]);
    v.position += v.pitch * static_cast<double>(r.rate) / static_cast<double>(rate_);
    return v.volume * s;
}

void Mixer::mix(float* out, std::size_t frames) {
    const double centre = std::sqrt(0.5);
    const double engines = static_cast<double>(std::max<std::size_t>(heard_.engines.size(), 1));
    Figures air;
    air.airspeed_kts = std::max(heard_.airspeed_kts, 0.0);
    if (!heard_.on_surface) {
        off_surface_frames_ += frames;
    }
    for (std::size_t f = 0; f < frames; ++f) {
        double middle = 0.0;
        for (std::size_t i = 0; i < engines_.size(); ++i) {
            const EngineHeard& e = heard_.engines[i];
            Figures fig = air;
            fig.drive = e.drive;
            fig.power = std::clamp(e.power, 0.0, 1.0);
            for (std::size_t k = 0; k < own_.engines.size(); ++k) {
                const Layer& layer = own_.engines[k];
                const double volume = e.running ? layer.volume_at(fig) / std::sqrt(engines) : 0.0;
                middle += play(engines_[i][k], layer, layer.pitch_at(fig), volume, true);
            }
        }
        middle += play(wind_, own_.wind, own_.wind.pitch_at(air), own_.wind.volume_at(air), true);
        if (own_.gear) {
            middle += play(gear_voice_, *own_.gear, own_.gear->pitch_at(air),
                           gear_moving_ ? own_.gear->volume_at(air) : 0.0, true);
        }
        if (own_.flaps) {
            middle += play(flaps_voice_, *own_.flaps, own_.flaps->pitch_at(air),
                           flaps_moving_ ? own_.flaps->volume_at(air) : 0.0, true);
        }
        middle += play(stall_voice_, own_.stall_warning, own_.stall_warning.pitch_at(air),
                       stall_on_ ? own_.stall_warning.volume_at(air) : 0.0, true);
        if (touchdown_voice_.started) {
            middle += play(touchdown_voice_, own_.touchdown, own_.touchdown.pitch_at(air),
                           touchdown_volume_, false);
        }
        double left = centre * middle;
        double right = centre * middle;
        for (const OtherHeard& o : heard_.others) {
            if (o.sounds == nullptr) {
                continue;
            }
            const double d = std::sqrt(o.right_m * o.right_m + o.up_m * o.up_m +
                                       o.forward_m * o.forward_m);
            const double pan = d > 1e-6 ? std::clamp(o.right_m / d, -1.0, 1.0) : 0.0;
            const double angle = (pan + 1.0) * std::numbers::pi / 4.0;
            Figures fig;
            fig.drive = o.sounds->heard_as_other_drive;
            fig.power = 0.7;
            auto& voices = others_[o.key];
            voices.resize(o.sounds->engines.size());
            double s = 0.0;
            for (std::size_t k = 0; k < o.sounds->engines.size(); ++k) {
                const Layer& layer = o.sounds->engines[k];
                s += play(voices[k], layer, layer.pitch_at(fig),
                          layer.volume_at(fig) * other_gain_at(d), true);
            }
            left += std::cos(angle) * s;
            right += std::sin(angle) * s;
        }
        out[2 * f] = static_cast<float>(std::clamp(mix_gain * left, -1.0, 1.0));
        out[2 * f + 1] = static_cast<float>(std::clamp(mix_gain * right, -1.0, 1.0));
    }
}

} // namespace glideslope::audio
