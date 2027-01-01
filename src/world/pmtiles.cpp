#include "world/pmtiles.hpp"

#include "world/inflate.hpp"

#include <algorithm>
#include <cstring>
#include <string>
#include <utility>

namespace glideslope::world {

namespace {

// **The most a directory or a tile decompresses to.** A directory of the
// world's buildings is under a megabyte; a tile of a city's centre, a few.
constexpr std::size_t max_decompressed = std::size_t{64} << 20;

// A root and at most three levels of leaves under it (the spec's limit).
constexpr int max_depth = 4;

std::uint64_t le64(std::span<const std::uint8_t> b, std::size_t at) {
    std::uint64_t v = 0;
    for (std::size_t i = 0; i < 8; ++i) {
        v |= std::uint64_t{b[at + i]} << (8 * i);
    }
    return v;
}

void put_le64(std::vector<std::uint8_t>& out, std::uint64_t v) {
    for (int i = 0; i < 8; ++i) {
        out.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
    }
}

PmtilesCompression compression_of(std::uint8_t byte) {
    if (byte > 4) {
        throw PmtilesError("a PMTiles header names compression " + std::to_string(byte) +
                           ", which the format has not");
    }
    return static_cast<PmtilesCompression>(byte);
}

class VarintReader {
public:
    explicit VarintReader(std::span<const std::uint8_t> b) : b_(b) {}
    std::uint64_t next() {
        std::uint64_t v = 0;
        for (int shift = 0; shift < 64; shift += 7) {
            if (at_ == b_.size()) {
                throw PmtilesError("a PMTiles directory is cut short");
            }
            const std::uint8_t c = b_[at_++];
            v |= std::uint64_t{c & 0x7fu} << shift;
            if ((c & 0x80u) == 0) {
                return v;
            }
        }
        throw PmtilesError("a PMTiles directory has a number longer than 64 bits");
    }
    bool done() const {
        return at_ == b_.size();
    }

private:
    std::span<const std::uint8_t> b_;
    std::size_t at_ = 0;
};

void put_varint(std::vector<std::uint8_t>& out, std::uint64_t v) {
    while (v >= 0x80) {
        out.push_back(static_cast<std::uint8_t>((v & 0x7f) | 0x80));
        v >>= 7;
    }
    out.push_back(static_cast<std::uint8_t>(v));
}

std::uint32_t to_u32(std::uint64_t v, const char* what) {
    if (v > 0xffffffffu) {
        throw PmtilesError(std::string("a PMTiles directory entry's ") + what +
                           " is past 32 bits");
    }
    return static_cast<std::uint32_t>(v);
}

// The entry whose tiles hold `id` or whose leaf may, or nothing.
const PmtilesEntry* entry_for(const std::vector<PmtilesEntry>& entries, std::uint64_t id) {
    auto after = std::upper_bound(
        entries.begin(), entries.end(), id,
        [](std::uint64_t wanted, const PmtilesEntry& e) { return wanted < e.tile_id; });
    if (after == entries.begin()) {
        return nullptr;
    }
    const PmtilesEntry& e = *(after - 1);
    if (e.run_length > 0 && id - e.tile_id >= e.run_length) {
        return nullptr;
    }
    return &e;
}

} // namespace

std::uint64_t pmtiles_tile_id(unsigned z, std::uint32_t x, std::uint32_t y) {
    if (z > pmtiles_max_zoom) {
        throw PmtilesError("zoom " + std::to_string(z) + " is past the finest a tile id is made for");
    }
    const std::uint64_t n = std::uint64_t{1} << z;
    if (x >= n || y >= n) {
        throw PmtilesError("tile " + std::to_string(x) + "," + std::to_string(y) +
                           " is off zoom level " + std::to_string(z));
    }
    // Every tile of the levels above: (4^z - 1) / 3.
    const std::uint64_t before = ((std::uint64_t{1} << (2 * z)) - 1) / 3;
    std::uint64_t tx = x;
    std::uint64_t ty = y;
    std::uint64_t d = 0;
    for (std::uint64_t s = n / 2; s > 0; s /= 2) {
        const std::uint64_t rx = (tx & s) != 0 ? 1 : 0;
        const std::uint64_t ry = (ty & s) != 0 ? 1 : 0;
        d += s * s * ((3 * rx) ^ ry);
        if (ry == 0) {
            if (rx == 1) {
                tx = s - 1 - tx;
                ty = s - 1 - ty;
            }
            std::swap(tx, ty);
        }
    }
    return before + d;
}

PmtilesHeader read_pmtiles_header(std::span<const std::uint8_t> bytes) {
    if (bytes.size() < pmtiles_header_bytes) {
        throw PmtilesError("a PMTiles archive is shorter than its header");
    }
    if (std::memcmp(bytes.data(), "PMTiles", 7) != 0) {
        throw PmtilesError("not a PMTiles archive");
    }
    if (bytes[7] != 3) {
        throw PmtilesError("a PMTiles archive of version " + std::to_string(bytes[7]) +
                           ", not 3");
    }
    PmtilesHeader h;
    h.root_offset = le64(bytes, 8);
    h.root_length = le64(bytes, 16);
    h.metadata_offset = le64(bytes, 24);
    h.metadata_length = le64(bytes, 32);
    h.leaf_offset = le64(bytes, 40);
    h.leaf_length = le64(bytes, 48);
    h.tile_data_offset = le64(bytes, 56);
    h.tile_data_length = le64(bytes, 64);
    h.internal_compression = compression_of(bytes[97]);
    h.tile_compression = compression_of(bytes[98]);
    h.tile_type = bytes[99];
    h.min_zoom = bytes[100];
    h.max_zoom = bytes[101];
    return h;
}

std::vector<std::uint8_t> write_pmtiles_header(const PmtilesHeader& h) {
    std::vector<std::uint8_t> out{'P', 'M', 'T', 'i', 'l', 'e', 's', 3};
    for (const std::uint64_t v :
         {h.root_offset, h.root_length, h.metadata_offset, h.metadata_length, h.leaf_offset,
          h.leaf_length, h.tile_data_offset, h.tile_data_length}) {
        put_le64(out, v);
    }
    // Addressed tiles, tile entries and tile contents: not read here.
    for (int i = 0; i < 3; ++i) {
        put_le64(out, 0);
    }
    out.push_back(0); // clustered
    out.push_back(static_cast<std::uint8_t>(h.internal_compression));
    out.push_back(static_cast<std::uint8_t>(h.tile_compression));
    out.push_back(h.tile_type);
    out.push_back(h.min_zoom);
    out.push_back(h.max_zoom);
    out.resize(pmtiles_header_bytes, 0); // bounds and centre: not read here
    return out;
}

std::vector<PmtilesEntry> read_pmtiles_directory(std::span<const std::uint8_t> bytes) {
    VarintReader r(bytes);
    const std::uint64_t n = r.next();
    // Each entry takes at least four bytes; a count past that is a lie.
    if (n > bytes.size() / 4) {
        throw PmtilesError("a PMTiles directory says it has more entries than it could hold");
    }
    std::vector<PmtilesEntry> entries(static_cast<std::size_t>(n));
    std::uint64_t id = 0;
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const std::uint64_t delta = r.next();
        if (i > 0 && delta == 0) {
            throw PmtilesError("a PMTiles directory's tile ids do not rise");
        }
        id += delta;
        entries[i].tile_id = id;
    }
    for (PmtilesEntry& e : entries) {
        e.run_length = to_u32(r.next(), "run length");
    }
    for (PmtilesEntry& e : entries) {
        e.length = to_u32(r.next(), "length");
    }
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const std::uint64_t v = r.next();
        if (v == 0) {
            if (i == 0) {
                throw PmtilesError("a PMTiles directory's first entry follows nothing");
            }
            entries[i].offset = entries[i - 1].offset + entries[i - 1].length;
        } else {
            entries[i].offset = v - 1;
        }
    }
    if (!r.done()) {
        throw PmtilesError("a PMTiles directory runs on past its entries");
    }
    return entries;
}

std::vector<std::uint8_t> write_pmtiles_directory(const std::vector<PmtilesEntry>& entries) {
    std::vector<std::uint8_t> out;
    put_varint(out, entries.size());
    std::uint64_t id = 0;
    for (const PmtilesEntry& e : entries) {
        put_varint(out, e.tile_id - id);
        id = e.tile_id;
    }
    for (const PmtilesEntry& e : entries) {
        put_varint(out, e.run_length);
    }
    for (const PmtilesEntry& e : entries) {
        put_varint(out, e.length);
    }
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const bool follows =
            i > 0 && entries[i].offset == entries[i - 1].offset + entries[i - 1].length;
        put_varint(out, follows ? 0 : entries[i].offset + 1);
    }
    return out;
}

std::vector<std::uint8_t> pmtiles_decompress(std::span<const std::uint8_t> bytes,
                                             PmtilesCompression compression) {
    switch (compression) {
    case PmtilesCompression::none:
        return {bytes.begin(), bytes.end()};
    case PmtilesCompression::gzip:
        return inflate_gzip(bytes, max_decompressed);
    case PmtilesCompression::brotli:
        throw PmtilesError("a PMTiles archive compressed with Brotli, which is not read here");
    case PmtilesCompression::zstd:
        throw PmtilesError("a PMTiles archive compressed with Zstandard, which is not read here");
    case PmtilesCompression::unknown:
        break;
    }
    throw PmtilesError("a PMTiles archive whose compression is unknown");
}

PmtilesArchive::PmtilesArchive(PmtilesRead read) : read_(std::move(read)) {}

void PmtilesArchive::open() {
    if (header_) {
        return;
    }
    const std::vector<std::uint8_t> start = read_(0, pmtiles_root_within);
    const PmtilesHeader h = read_pmtiles_header(start);
    if (h.root_offset > start.size() || h.root_length > start.size() - h.root_offset) {
        throw PmtilesError("a PMTiles root directory is not within the archive's first 16 KiB");
    }
    const auto root_bytes = std::span<const std::uint8_t>(start).subspan(
        static_cast<std::size_t>(h.root_offset), static_cast<std::size_t>(h.root_length));
    root_ = read_pmtiles_directory(pmtiles_decompress(root_bytes, h.internal_compression));
    header_ = h;
}

const PmtilesHeader& PmtilesArchive::header() {
    open();
    return *header_;
}

std::optional<PmtilesArchive::Place> PmtilesArchive::locate(unsigned z, std::uint32_t x,
                                                            std::uint32_t y) {
    open();
    const PmtilesHeader& h = *header_;
    if (z < h.min_zoom || z > h.max_zoom) {
        return std::nullopt;
    }
    const std::uint64_t id = pmtiles_tile_id(z, x, y);
    const std::vector<PmtilesEntry>* directory = &root_;
    for (int depth = 0; depth < max_depth; ++depth) {
        const PmtilesEntry* e = entry_for(*directory, id);
        if (e == nullptr) {
            return std::nullopt;
        }
        if (e->run_length > 0) {
            return Place{h.tile_data_offset + e->offset, e->length};
        }
        // **Copied before anything is let go**: past the first level `e` is
        // in a leaf held here, which letting the leaves go frees.
        const std::uint64_t leaf_at = e->offset;
        const std::uint32_t leaf_length = e->length;
        auto held = leaves_.find(leaf_at);
        if (held == leaves_.end()) {
            const std::vector<std::uint8_t> bytes = read_(h.leaf_offset + leaf_at, leaf_length);
            if (bytes.size() != leaf_length) {
                throw PmtilesError("a PMTiles leaf directory runs past the end of its archive");
            }
            std::vector<PmtilesEntry> leaf =
                read_pmtiles_directory(pmtiles_decompress(bytes, h.internal_compression));
            if (leaves_.size() >= max_leaves) {
                leaves_.clear();
            }
            held = leaves_.emplace(leaf_at, std::move(leaf)).first;
        }
        directory = &held->second;
    }
    throw PmtilesError("a PMTiles archive's directories are deeper than the format allows");
}

std::optional<std::vector<std::uint8_t>> PmtilesArchive::tile(unsigned z, std::uint32_t x,
                                                              std::uint32_t y) {
    const std::optional<Place> place = locate(z, x, y);
    if (!place) {
        return std::nullopt;
    }
    const std::vector<std::uint8_t> bytes = read_(place->offset, place->length);
    if (bytes.size() != place->length) {
        throw PmtilesError("a PMTiles tile runs past the end of its archive");
    }
    return pmtiles_decompress(bytes, header_->tile_compression);
}

} // namespace glideslope::world
