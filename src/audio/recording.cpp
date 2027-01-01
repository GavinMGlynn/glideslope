#include "audio/recording.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>

namespace glideslope::audio {

namespace {

std::uint32_t le32(std::span<const std::uint8_t> b, std::size_t at) {
    return std::uint32_t{b[at]} | (std::uint32_t{b[at + 1]} << 8) |
           (std::uint32_t{b[at + 2]} << 16) | (std::uint32_t{b[at + 3]} << 24);
}

std::uint16_t le16(std::span<const std::uint8_t> b, std::size_t at) {
    return static_cast<std::uint16_t>(b[at] | (b[at + 1] << 8));
}

void put32(std::vector<std::uint8_t>& out, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) {
        out.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
    }
}

void put16(std::vector<std::uint8_t>& out, std::uint16_t v) {
    out.push_back(static_cast<std::uint8_t>(v));
    out.push_back(static_cast<std::uint8_t>(v >> 8));
}

} // namespace

Recording read_wav(std::span<const std::uint8_t> bytes) {
    if (bytes.size() < 12 || std::memcmp(bytes.data(), "RIFF", 4) != 0 ||
        std::memcmp(bytes.data() + 8, "WAVE", 4) != 0) {
        throw RecordingError("not a WAV file");
    }
    std::uint16_t format = 0;
    std::uint16_t channels = 0;
    std::uint32_t rate = 0;
    std::uint16_t bits = 0;
    bool have_format = false;
    std::span<const std::uint8_t> data;
    bool have_data = false;
    std::size_t at = 12;
    while (at <= bytes.size() && bytes.size() - at >= 8) {
        const std::uint32_t size = le32(bytes, at + 4);
        const std::size_t body = at + 8;
        if (size > bytes.size() - body) {
            // A data chunk that says it is longer than the file is read as far
            // as the file goes only if it is the last chunk: some writers leave
            // its size at what they meant to write. Anything else is refused.
            if (std::memcmp(bytes.data() + at, "data", 4) == 0) {
                data = bytes.subspan(body);
                have_data = true;
                break;
            }
            throw RecordingError("a WAV chunk runs past the end of the file");
        }
        if (std::memcmp(bytes.data() + at, "fmt ", 4) == 0) {
            if (size < 16) {
                throw RecordingError("a WAV format chunk is shorter than 16 bytes");
            }
            format = le16(bytes, body);
            channels = le16(bytes, body + 2);
            rate = le32(bytes, body + 4);
            bits = le16(bytes, body + 14);
            have_format = true;
        } else if (std::memcmp(bytes.data() + at, "data", 4) == 0) {
            data = bytes.subspan(body, size);
            have_data = true;
        }
        at = body + size + (size & 1); // chunks are padded to an even length
    }
    if (!have_format || !have_data) {
        throw RecordingError("a WAV file without its format or its data");
    }
    if (format != 1) {
        throw RecordingError("a WAV file of format " + std::to_string(format) + ", not PCM");
    }
    if (channels != 1 && channels != 2) {
        throw RecordingError("a WAV file of " + std::to_string(channels) + " channels");
    }
    if (bits != 8 && bits != 16) {
        throw RecordingError("a WAV file of " + std::to_string(bits) + "-bit samples");
    }
    if (rate < 1000 || rate > 192000) {
        throw RecordingError("a WAV file at " + std::to_string(rate) + " samples a second");
    }
    const std::size_t frame = std::size_t{channels} * (bits / 8u);
    const std::size_t frames = data.size() / frame;
    if (frames == 0) {
        throw RecordingError("a WAV file with no samples");
    }
    Recording r;
    r.rate = static_cast<int>(rate);
    r.samples.resize(frames);
    for (std::size_t f = 0; f < frames; ++f) {
        float sum = 0.0f;
        for (std::size_t c = 0; c < channels; ++c) {
            const std::size_t i = f * frame + c * (bits / 8u);
            if (bits == 8) {
                sum += (static_cast<float>(data[i]) - 128.0f) / 128.0f;
            } else {
                sum += static_cast<float>(static_cast<std::int16_t>(le16(data, i))) / 32768.0f;
            }
        }
        r.samples[f] = sum / static_cast<float>(channels);
    }
    return r;
}

Recording read_wav(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw RecordingError("cannot read " + path.string());
    }
    const std::vector<std::uint8_t> bytes(std::istreambuf_iterator<char>(in), {});
    try {
        return read_wav(bytes);
    } catch (const RecordingError& e) {
        throw RecordingError(path.string() + ": " + e.what());
    }
}

std::vector<std::uint8_t> write_wav(const Recording& recording) {
    const auto data_bytes = static_cast<std::uint32_t>(recording.samples.size() * 2);
    std::vector<std::uint8_t> out{'R', 'I', 'F', 'F'};
    put32(out, 36 + data_bytes);
    out.insert(out.end(), {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '});
    put32(out, 16);
    put16(out, 1);
    put16(out, 1);
    put32(out, static_cast<std::uint32_t>(recording.rate));
    put32(out, static_cast<std::uint32_t>(recording.rate) * 2);
    put16(out, 2);
    put16(out, 16);
    out.insert(out.end(), {'d', 'a', 't', 'a'});
    put32(out, data_bytes);
    for (const float s : recording.samples) {
        const auto v = static_cast<std::int16_t>(
            std::lround(std::clamp(static_cast<double>(s), -1.0, 32767.0 / 32768.0) * 32768.0));
        put16(out, static_cast<std::uint16_t>(v));
    }
    return out;
}

} // namespace glideslope::audio
