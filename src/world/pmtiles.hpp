#pragma once

// A PMTiles archive, version 3: one file of map tiles, read a range at a time.
//
// **What it is** (github.com/protomaps/PMTiles, spec/v3/spec.md): a 127-byte
// header; a root directory, within the first 16 KiB; optional metadata; leaf
// directories; and the tiles. A directory is a list of entries, each a tile's
// id - its place along the Hilbert curve of its zoom level, after every tile of
// the levels above - with where its bytes are and how many tiles after it share
// them, or, with a run of none, where a leaf directory of more entries is. A
// tile is found in at most a few reads: the root, a leaf or two, the tile. That
// is what lets a 181 GB archive of the world's buildings be read over HTTP by
// asking for ranges of it, with nothing converted or hosted here.
//
// Only what the buildings need is read: directories and tiles that are stored
// or gzipped. Brotli and Zstandard, which the format allows, are refused by
// name rather than misread.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <vector>

namespace glideslope::world {

struct PmtilesError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// The finest zoom level a tile id can be made for here: 4^27 tiles would
// overflow the 64-bit ids that come before them.
inline constexpr unsigned pmtiles_max_zoom = 26;

// The tile id of tile (z, x, y), x east and y south as a web map counts them.
// Throws PmtilesError past pmtiles_max_zoom, or for x or y off the level.
std::uint64_t pmtiles_tile_id(unsigned z, std::uint32_t x, std::uint32_t y);

// The bytes the header is, at the start of the archive.
inline constexpr std::size_t pmtiles_header_bytes = 127;
// How much of the start of the archive holds the header and root directory.
inline constexpr std::size_t pmtiles_root_within = 16384;

enum class PmtilesCompression : std::uint8_t { unknown = 0, none = 1, gzip = 2, brotli = 3, zstd = 4 };

struct PmtilesHeader {
    std::uint64_t root_offset = 0;
    std::uint64_t root_length = 0;
    std::uint64_t metadata_offset = 0;
    std::uint64_t metadata_length = 0;
    std::uint64_t leaf_offset = 0;
    std::uint64_t leaf_length = 0;
    std::uint64_t tile_data_offset = 0;
    std::uint64_t tile_data_length = 0;
    PmtilesCompression internal_compression = PmtilesCompression::none;
    PmtilesCompression tile_compression = PmtilesCompression::none;
    std::uint8_t tile_type = 0; // 1 is Mapbox Vector Tiles
    std::uint8_t min_zoom = 0;
    std::uint8_t max_zoom = 0;
};

// Reads the header from the archive's first bytes. Throws PmtilesError if they
// are fewer than pmtiles_header_bytes, not PMTiles, or not version 3.
PmtilesHeader read_pmtiles_header(std::span<const std::uint8_t> bytes);
// The header as its 127 bytes: for a test's archive, and the stand-in's.
std::vector<std::uint8_t> write_pmtiles_header(const PmtilesHeader& header);

struct PmtilesEntry {
    std::uint64_t tile_id = 0;
    std::uint64_t offset = 0; // from the tile data's start, or the leaves'
    std::uint32_t length = 0;
    // How many tiles from tile_id share these bytes; 0 for a leaf directory.
    std::uint32_t run_length = 0;
    bool operator==(const PmtilesEntry&) const = default;
};

// A directory, decompressed, to its entries, in tile id order. Throws
// PmtilesError if it is cut short, runs on past its entries, or its ids do not
// rise.
std::vector<PmtilesEntry> read_pmtiles_directory(std::span<const std::uint8_t> bytes);
// Entries to a directory, uncompressed: for a test's archive, and the
// stand-in's. Each entry's offset is written as following the one before it
// wherever it does, as the format allows.
std::vector<std::uint8_t> write_pmtiles_directory(const std::vector<PmtilesEntry>& entries);

// Decompresses a directory's or tile's bytes as the header says they are
// compressed. Throws PmtilesError for Brotli, Zstandard or an unknown
// compression, and InflateError for gzip that is not.
std::vector<std::uint8_t> pmtiles_decompress(std::span<const std::uint8_t> bytes,
                                             PmtilesCompression compression);

// The bytes of the archive from `offset`, `length` of them, or fewer only where
// the archive ends first. Throws whatever the fetch throws.
using PmtilesRead =
    std::function<std::vector<std::uint8_t>(std::uint64_t offset, std::uint64_t length)>;

// **An archive read through `read`**: its header and root on the first tile
// asked for, and each leaf directory as a tile needs it, kept for the tiles
// after. Not for use from two threads at once.
class PmtilesArchive {
public:
    explicit PmtilesArchive(PmtilesRead read);

    // **Where tile (z, x, y)'s bytes are in the archive**, from its start, or
    // nothing if it has none there: the directories read, and not the tile.
    // Throws as tile() does.
    struct Place {
        std::uint64_t offset = 0;
        std::uint32_t length = 0;
    };
    std::optional<Place> locate(unsigned z, std::uint32_t x, std::uint32_t y);

    // Tile (z, x, y), decompressed, or nothing if the archive has none there.
    // Throws PmtilesError if the archive is malformed - a directory leading
    // nowhere, or deeper than the format's limit - and whatever `read` throws.
    std::optional<std::vector<std::uint8_t>> tile(unsigned z, std::uint32_t x, std::uint32_t y);

    // The header, read if it has not been.
    const PmtilesHeader& header();

    // Leaf directories held, for a test.
    std::size_t leaves_held() const {
        return leaves_.size();
    }

    // **The most leaf directories kept**: a world's archive has thousands, each
    // tens of kilobytes decompressed; a flight needs a handful at a time. Past
    // this they are all let go, and the next tile reads its leaf again.
    static constexpr std::size_t max_leaves = 64;

private:
    void open();

    PmtilesRead read_;
    std::optional<PmtilesHeader> header_;
    std::vector<PmtilesEntry> root_;
    std::map<std::uint64_t, std::vector<PmtilesEntry>> leaves_;
};

} // namespace glideslope::world
