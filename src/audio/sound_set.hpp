#pragma once

// **An aircraft's sounds, as data** (assets/sound/<id>.sound, one for every
// aircraft in the catalogue, by its id): the recordings the mix
// (audio/mixer.hpp) plays for her engines, the air past her, her gear and
// flap motors, her stall warning and her touchdown, and how each is pitched
// and made louder. The recordings are FlightGear's (assets/sound/recordings/,
// docs/ASSETS.md), each played as FlightGear's own sound file for her plays
// it: its pitch and its volume each a figure her flight gives, times a
// factor, plus an offset, held between a least and a most.
//
//   kind piston|turbine
//                     her engines' drive: RPM, from the flight model's
//                     engine-rpm, or N1 percent, from its n1
//   ROLE FILE pitch BY FACTOR OFFSET MIN MAX volume BY FACTOR OFFSET MIN MAX
//                     a recording, FILE in recordings/, its pitch and volume
//                     each a Rule below - its pitch held between 0.01 and
//                     2, as SimGear holds it - looped, but for a
//                     touchdown, played once from its start - where ROLE is
//     engine          heard for each of her engines while it runs; a set may
//                     give several, played together (an idle and a running
//                     recording, faded by their volumes)
//     wind            the air past her
//     gear            her gear's motor, while it moves; only an aircraft
//                     whose gear retracts gives it
//     flaps           her flaps' motor, while they move; only an aircraft
//                     whose flap lever works flaps gives it
//     stall-warning   while she is off the ground at or past the angle of
//                     attack her own flight model's lift curve gives
//                     (sim/lift_peak.hpp), worked out as her set is loaded for
//                     her to be flown (`own_sound_set`)
//     touchdown       her wheels or her hull meeting the surface
//   and BY is what the figure is:
//     drive           her engine's drive, RPM or N1 (an engine's only)
//     log-drive       its base-10 logarithm, as FlightGear's type="log"
//     power           her throttle, 0 to 1 (an engine's only)
//     airspeed        knots
//     sink            feet a second down, at the touchdown
//     one             1: the recording's own pitch, or a fixed volume
//   heard-as-other DRIVE
//                     another aircraft's engine is heard at this drive,
//                     because what a state update carries of her says
//                     nothing of her engine
//
// with `#` beginning a comment. Volumes are FlightGear's, of the recording's
// own loudness; the mix scales its sum to full scale (audio/mixer.hpp).

#include "audio/recording.hpp"

#include <algorithm>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace glideslope::audio {

struct SoundSetError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

enum class EngineKind { piston, turbine };

// What a figure is of.
enum class By { drive, log_drive, power, airspeed, sink, one };

// **A figure her flight gives, as SimGear reckons a pitch** (simgear/sound/
// xmlsound.cxx, pitch()): the figure times the factor's size, held between
// a least and a most - no most where it is 0 - and added to the offset, or
// taken from it where the factor is below 0. A volume is reckoned the same,
// and then held to at most 1 (Layer::volume_at).
struct Rule {
    By by = By::one;
    double factor = 0.0;
    double offset = 1.0;
    double min = 0.0;
    double max = 1.0;
    double of(double value) const;
};

// What a recording's rules read: each figure her flight gives now.
struct Figures {
    double drive = 0.0;
    double power = 0.0;
    double airspeed_kts = 0.0;
    double sink_fps = 0.0;
};
double value_of(By by, const Figures& figures);

// A recording, and how it is pitched and made louder.
struct Layer {
    std::string file; // in recordings/
    std::shared_ptr<const Recording> recording;
    Rule pitch;
    Rule volume;
    // Held between 0.01 and 2, as SimGear's sample holds every pitch
    // (simgear/sound/sample.hxx, set_pitch).
    double pitch_at(const Figures& f) const {
        return std::clamp(pitch.of(value_of(pitch.by, f)), 0.01, 2.0);
    }
    // Held between 0 and 1, as SimGear holds a sound's volume
    // (xmlsound.cxx, volume()). Where a volume's factor is below 0 it is
    // taken from the offset - a fade of this project's own: SimGear adds it
    // (its subtract for a volume is "v + offset"), and no set here uses one
    // but to fade, each saying so.
    double volume_at(const Figures& f) const {
        return std::clamp(volume.of(value_of(volume.by, f)), 0.0, 1.0);
    }
};

struct SoundSet {
    std::string id;
    EngineKind engine = EngineKind::piston;
    std::vector<Layer> engines; // each played for each of her engines
    Layer wind;
    std::optional<Layer> gear;  // only where her gear retracts
    std::optional<Layer> flaps; // only where her flap lever works flaps
    Layer stall_warning;
    Layer touchdown;
    // Where her warning sounds, degrees of alpha, clean and with her flaps
    // fully down - between them by her flaps (`stall_warning_alpha_deg`).
    // Not in her file: `own_sound_set` reads them from her flight model.
    double stall_alpha_clean_deg = 90.0;
    double stall_alpha_flaps_deg = 90.0;
    double stall_warning_alpha_deg(double flaps_down) const {
        return stall_alpha_clean_deg + flaps_down * (stall_alpha_flaps_deg - stall_alpha_clean_deg);
    }
    double heard_as_other_drive = 0.0;
};

// A recording by its file's name: recordings/ read from disk, or a test's own.
using LoadRecording =
    std::function<std::shared_ptr<const Recording>(const std::string& file)>;

// A set's text to the set, each recording it names loaded by `load`. Throws
// SoundSetError, saying the line, where a line is unknown or wrong, a figure
// is not one its role has, a recording cannot be read, or a role every set
// gives - kind, engine, wind, stall-warning, touchdown, heard-as-other - is
// missing.
SoundSet parse_sound_set(const std::string& id, std::string_view text, const LoadRecording& load);
// data/sound/<id>.sound, its recordings from data/sound/recordings/ - each
// read once a process, however many sets name it.
SoundSet read_sound_set(const std::filesystem::path& data, const std::string& id);
// **Hers, for her to be flown**: read as above, and her stall warning's
// angles read from her flight model (sim::lift_peak), clean and flaps down,
// at her catalogue airspeed and her warning margin (sim::stall_warning_margin).
SoundSet own_sound_set(const std::filesystem::path& data, const std::string& id,
                       const std::string& model, double airspeed_kts);

} // namespace glideslope::audio
