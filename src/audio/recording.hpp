#pragma once

// **A recording**: one channel of samples and the rate they were made at,
// read from a WAV file - RIFF, PCM, 8 or 16 bits, one channel or two (mixed
// down). The aircraft's sounds are FlightGear's recordings, committed as they
// were fetched (assets/sound/recordings/, docs/ASSETS.md).

#include <cstdint>
#include <filesystem>
#include <span>
#include <stdexcept>
#include <vector>

namespace glideslope::audio {

struct RecordingError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

struct Recording {
    int rate = 0;                // samples a second
    std::vector<float> samples;  // -1 to 1
    double seconds() const {
        return rate > 0 ? static_cast<double>(samples.size()) / rate : 0.0;
    }
};

// A WAV file's bytes to its recording. Its chunks are walked: "fmt " and
// "data" wherever they are, and any other - LIST, fact, cue - passed over.
// Throws RecordingError for anything but 8- or 16-bit PCM of one or two
// channels, a chunk running past the file, or no samples.
Recording read_wav(std::span<const std::uint8_t> bytes);
Recording read_wav(const std::filesystem::path& path);

// A recording to a 16-bit PCM WAV of one channel: for a test's recordings.
std::vector<std::uint8_t> write_wav(const Recording& recording);

} // namespace glideslope::audio
