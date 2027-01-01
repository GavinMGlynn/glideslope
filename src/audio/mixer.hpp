#pragma once

// **The mix**: what the listener hears, played sample by sample from each
// aircraft's recordings (audio/sound_set.hpp), pitched and made louder by
// what the flight says (`Heard`), each as her set's rules say. It knows nothing of SDL or of the flight model -
// audio/heard.hpp reads a flight into a Heard, and audio/device.hpp hands the
// mix to SDL - so that a test can drive it, step by step, as a flight does.
//
// Stereo, interleaved left and right, 32-bit float at `rate` frames a second.
// The listener sits in her own aircraft: its sounds are in the middle, and
// another aircraft's are panned by where it is from her and fade with
// distance.
//
// **The events are heard from what changes between one Heard and the next**:
// her gear's motor runs while her gear moves, her flaps' while they do, her
// touchdown is played once from the step a wheel (or her hull) first meets
// the surface, as loud as her set says of her sink - once she has been off it for
// `touchdown_after_off_s` or more, so that a wheel chattering on the
// rollout is not a landing, and a bounce that long is - and her stall
// warning sounds while her angle of attack is at or past her set's for her
// flaps, off the ground.

#include "audio/sound_set.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <vector>

namespace glideslope::audio {

struct EngineHeard {
    bool running = false;
    double drive = 0.0; // RPM for a piston, N1 percent for a turbine
    double power = 0.0; // her throttle, 0 to 1
};

// Another aircraft, from the listener: metres along her own aircraft's
// right, up and forward.
struct OtherHeard {
    std::uint32_t key = 0; // the same aircraft keeps the same key
    const SoundSet* sounds = nullptr;
    double right_m = 0.0;
    double up_m = 0.0;
    double forward_m = 0.0;
};

struct Heard {
    std::vector<EngineHeard> engines;
    double airspeed_kts = 0.0;
    double gear = 1.0;   // 0 up, 1 down
    double flaps = 0.0;  // 0 up, 1 fully down
    bool on_surface = false;
    double sink_fps = 0.0;
    double alpha_deg = 0.0;
    std::vector<OtherHeard> others;
};

// Another aircraft's loudness at `distance_m`, of what she sounds at 50 m and
// nearer; nothing past 20 km.
double other_gain_at(double distance_m);
inline constexpr double other_full_within_m = 50.0;
inline constexpr double other_heard_within_m = 20000.0;
inline constexpr double touchdown_after_off_s = 0.25;

class Mixer {
public:
    // `own` is the listener's aircraft's sound set; it must outlive the mixer.
    Mixer(const SoundSet& own, int rate);

    // What the flight says now: heard from the next sample mixed.
    void hear(const Heard& heard);

    // Mixes `frames` stereo frames into `out` (2 x frames floats), going on
    // from the last.
    void mix(float* out, std::size_t frames);

    int rate() const { return rate_; }

    // What is sounding now, for a test to say what it heard.
    bool gear_moving() const { return gear_moving_; }
    bool flaps_moving() const { return flaps_moving_; }
    bool stall_warning() const { return stall_on_; }
    std::size_t touchdowns() const { return touchdowns_; }

    // **The pitch engine `engine`'s recording `layer` is played at now**,
    // smoothed, of its own: for a test to hold to her set's rule.
    double engine_pitch(std::size_t engine, std::size_t layer) const {
        return engines_.at(engine).at(layer).pitch;
    }

    // **What the mix's sum is scaled by** to full scale: the recordings'
    // volumes are FlightGear's, and four engines' of them together near 1
    // would clip.
    static constexpr double mix_gain = 0.35;

private:
    // A recording being played: where in it, and its pitch and volume,
    // smoothed.
    struct Voice {
        double position = 0.0; // in the recording's own samples
        double pitch = 0.0;
        double volume = 0.0;
        bool started = false;
    };
    // The next sample of `layer`'s recording at `pitch` and `volume`, moved
    // to over 20 ms; looped, or once from its start and then nothing.
    double play(Voice& v, const Layer& layer, double pitch, double volume, bool loop);

    const SoundSet& own_;
    int rate_;
    double smooth_; // the one-pole smoothing a sample, 20 ms
    Heard heard_;
    bool heard_once_ = false;
    std::vector<std::vector<Voice>> engines_; // each engine's, a voice a layer
    std::map<std::uint32_t, std::vector<Voice>> others_;
    Voice wind_, gear_voice_, flaps_voice_, stall_voice_, touchdown_voice_;
    bool gear_moving_ = false;
    bool flaps_moving_ = false;
    bool stall_on_ = false;
    std::size_t touchdowns_ = 0;
    double touchdown_volume_ = 0.0;
    // Frames mixed since she last was on it, counted whole so that a quarter
    // second is exactly one.
    std::size_t off_surface_frames_ = static_cast<std::size_t>(-1) / 2;
};

} // namespace glideslope::audio
